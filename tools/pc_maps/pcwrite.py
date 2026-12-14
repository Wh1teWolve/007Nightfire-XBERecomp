"""Puts a level together in the PC version's format (version 42) out of what another game's file holds."""
import struct
import numpy as np

SKY, UNSEEN = "special/sky", "special/nodraw"
SOLID_LEAF, OPEN_LEAF = 2, 1
PLAYER_WALL, WALL = 0x10000, 0x40000000  # brushes: stops players; ours, stops all though nothing of it is drawn


class Level:
    def __init__(self):
        self.entities, self.planes, self.textures, self.materials = [], [], [], []
        self.verts, self.indices, self.faces, self.axes = [], [], [], []
        self.light, self.brushes, self.sides, self.models = bytearray(), [], [], []
        self.count = 0  # corners so far
        self.nodes, self.leaves, self.leaf_faces, self.seen = [], [], [], b""
        self.sides_face = {}

    @staticmethod
    def number(names, name):
        if name not in names:
            names.append(name)
        return names.index(name)

    def plane(self, n, d):
        self.planes.append((*map(float, n), float(d), 3))
        return len(self.planes) - 1

    def face(self, corners, n, texture, st, light=None, material="wld_lightmap"):
        """corners in order round it; light: (axes, the grid of it from the corners' least on), as pcbsp.lightmap has it."""
        corners = np.asarray(corners, float)
        at, grid = len(self.axes), None
        self.axes += [np.asarray(st, "<f4"), np.zeros((2, 4), "<f4") if light is None else np.asarray(light[0], "<f4")]
        offset = 0xffffffff
        if light is not None:
            offset = len(self.light)
            self.light += np.clip(np.rint(light[1]), 0, 255).astype(np.uint8).tobytes()
        first = len(self.indices)
        for k in range(1, len(corners) - 1):
            self.indices += [0, k, k + 1]
        self.faces.append((self.plane(n, np.dot(n, corners.mean(0))), self.count, len(corners), first, len(self.indices) - first, 0,
                           self.number(self.textures, texture), self.number(self.materials, material), at, at + 1, 0xffffff00, offset))
        self.verts.append(corners.astype("<f4"))
        self.count += len(corners)
        return len(self.faces) - 1

    def triangle(self, p, uv, colours, texture, size, material="wld_lightmap"):
        """A triangle with a place in the picture (0 to 1) and a light for each corner, None when it is too thin."""
        p, colours = np.asarray(p, float), np.asarray(colours, float)
        e = p[1:] - p[0]
        n = np.cross(e[0], e[1])
        long = np.linalg.norm(n)
        if long < 1e-2:
            return None
        # vectors with which a corner's share in the triangle is a product
        own = np.linalg.pinv(e).T
        share = np.c_[own, -(own @ p[0])]
        uv = np.asarray(uv, float) * size
        st = (uv[1:] - uv[0]).T @ share
        st[:, 3] += uv[0]
        grid = np.array([[colours[0], colours[1]], [colours[2], np.clip(colours[1] + colours[2] - colours[0], 0, 255)]])
        share[:, 3] += 1e-4  # or a corner just below 0 starts the grid one earlier
        return self.face(p, n / long, texture, st, (share, grid), material)

    def brush(self, contents, planes):
        """planes: (normal, distance) with the normals outwards."""
        first = len(self.sides)
        for n, d in planes:
            self.sides.append((0, self.plane(n, d)))
        self.brushes.append((contents, first, len(planes)))

    def model(self, first, lo=None, hi=None):
        """The faces from first on as a model: its number."""
        if lo is None:
            v = np.concatenate([self.verts[i] for i in range(first, len(self.faces))]) if first < len(self.faces) else np.zeros((1, 3))
            lo, hi = v.min(0), v.max(0)
        self.models.append((*map(float, lo), *map(float, hi), 0, 0, 0, 0, 0, 0, first, len(self.faces) - first))
        return len(self.models) - 1

    def write(self, path):
        if not self.nodes:  # all in one open leaf
            v = np.concatenate(self.verts)
            box = [*v.min(0), *v.max(0)]
            self.nodes = [(self.plane((0, 0, 1), -1e5), -2, -1, *box)]
            self.leaves = [(SOLID_LEAF, -1, *[0] * 6, 0, 0, 0, 0), (OPEN_LEAF, 0, *box, 0, len(self.faces), 0, 0)]
            self.leaf_faces, self.seen = list(range(len(self.faces))), b"\xff"
        names = lambda words: b"".join(w.encode("latin1", "replace")[:63].ljust(64, b"\0") for w in words)
        text = "".join("{\n" + "".join(f'"{k}" "{v}"\n' for k, v in e.items()) + "}\n" for e in self.entities)
        pack = lambda rows, form: b"".join(struct.pack("<" + form, *r) for r in rows)
        u32 = lambda a: np.asarray(a, "<u4").tobytes()
        lumps = [text.encode("latin1", "replace") + b"\0", pack(self.planes, "4fi"), names(self.textures), names(self.materials),
                 np.concatenate(self.verts).tobytes(), b"", u32(self.indices), bytes(self.seen), pack(self.nodes, "3i6f"), u32(self.faces),
                 bytes(self.light), pack(self.leaves, "2i6f4I"), u32(self.leaf_faces), b"", pack(self.models, "6f8i"),
                 pack(self.brushes, "3i"), pack(self.sides, "2i"), np.array(self.axes, "<f4").tobytes()]
        data, table = b"", b""
        parts, at = [], 148
        for x in lumps:
            table += struct.pack("<2I", at, len(x))
            x += b"\0" * (-len(x) % 4)
            parts.append(x)
            at += len(x)
        open(path, "wb").write(struct.pack("<I", 42) + table + b"".join(parts))


def unpack_rows(vis, start, length):
    """A row of what is seen: a 0 byte is followed by how many of them there are."""
    out = bytearray()
    while len(out) < length and start + 1 < len(vis):
        b = vis[start]
        if b:
            out.append(b)
            start += 1
        else:
            out += bytes(vis[start + 1] or 1)
            start += 2
    return bytes(out[:length]).ljust(length, b"\0")


def newell(p):
    """The normal of a polygon, by the order of its corners."""
    q = np.roll(p, -1, 0)
    n = np.cross(p, q).sum(0)
    return n / max(np.linalg.norm(n), 1e-9)


def relight(axes, corners, grid, lo):
    """A light picture that starts at lo, cut to what pcbsp.lightmap expects of these corners."""
    st = corners @ axes[:, :3].T + axes[:, 3]
    first = np.floor(st.min(0) + 1e-3).astype(int)
    w, h = np.ceil(st.max(0) - 1e-3).astype(int) - first + 1
    x = np.clip(np.arange(w) + first[0] - lo[0], 0, grid.shape[1] - 1)
    y = np.clip(np.arange(h) + first[1] - lo[1], 0, grid.shape[0] - 1)
    return grid[np.ix_(y, x)]
