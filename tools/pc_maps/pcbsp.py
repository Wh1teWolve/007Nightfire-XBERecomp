"""Reads the PC version's level files (BSP version 42)."""
import re
import struct
import numpy as np

UNIT = 0.0254  # a PC unit is an inch, the Xbox version counts in metres


class Level:
    def __init__(self, path):
        d = open(path, "rb").read()
        if struct.unpack_from("<I", d)[0] != 42:
            raise SystemExit(f"{path}: not a PC Nightfire level")
        lump = [d[o:o + s] for o, s in (struct.unpack_from("<2I", d, 4 + 8 * i) for i in range(18))]
        names = lambda b: [b[i:i + 64].split(b"\0")[0].decode("latin1").lower() for i in range(0, len(b), 64)]
        self.entities = [dict(re.findall(r'"([^"]*)"\s+"([^"]*)"', m[1]))
                         for m in re.finditer(r"\{(.*?)\}", lump[0].decode("latin1"), re.S)]
        self.planes = np.frombuffer(lump[1], np.dtype([("n", "<f4", 3), ("d", "<f4"), ("t", "<i4")]))
        self.textures = names(lump[2])
        self.materials = names(lump[3])
        self.verts = np.frombuffer(lump[4], "<f4").reshape(-1, 3).astype(np.float64)
        self.indices = np.frombuffer(lump[6], "<u4")
        # plane, first vertex, vertices, first index, indices, flags, texture, material, texture axes, light axes, styles, light
        self.faces = np.frombuffer(lump[9], "<u4").reshape(-1, 12)
        self.light = np.frombuffer(lump[10], np.uint8)
        self.brushes = np.frombuffer(lump[15], "<i4").reshape(-1, 3)  # contents, first side, sides
        self.sides = np.frombuffer(lump[16], "<i4").reshape(-1, 2)  # face, plane
        self.axes = np.frombuffer(lump[17], "<f4").reshape(-1, 2, 4).astype(np.float64)
        self.nodes = np.frombuffer(lump[8], np.dtype([("plane", "<i4"), ("sides", "<i4", 2), ("box", "<f4", 6)]))  # a side below 0 is leaf -1 - it
        # contents, where its row of the leaves seen from it starts, bounds, its faces and brushes (first, how many)
        self.leaves = np.frombuffer(lump[11], np.dtype([("kind", "<i4"), ("seen", "<i4"), ("box", "<f4", 6), ("faces", "<u4", 2), ("brushes", "<u4", 2)]))
        self.seen, self.leaf_faces = lump[7], np.frombuffer(lump[12], "<u4")
        # bounds, 4 unused, first leaf, leaves, first face, faces
        self.models = [struct.unpack_from("<6f8i", lump[14], 56 * i) for i in range(len(lump[14]) // 56)]

    def model_faces(self, i):
        return range(self.models[i][12], self.models[i][12] + self.models[i][13])

    def rows(self):
        """Bytes in a row of the leaves seen from one: a bit for each, from leaf 1 on."""
        starts = np.unique(self.leaves["seen"][self.leaves["seen"] >= 0])
        return int(np.diff(starts).min()) if len(starts) > 1 else len(self.seen)

    def leaves_in(self, lo, hi):
        """The open leaves a box touches."""
        out, todo = [], [0]
        mid, half = (np.add(lo, hi)) / 2, np.subtract(hi, lo) / 2
        while todo:
            i = todo.pop()
            if i < 0:
                if self.leaves["seen"][-1 - i] >= 0:
                    out.append(-1 - i)
                continue
            p = self.planes[self.nodes["plane"][i]]
            far, reach = mid @ p["n"] - p["d"], half @ np.abs(p["n"])
            todo += [int(k) for k, near in zip(self.nodes["sides"][i], (far > -reach, far < reach)) if near]
        return sorted(out)

    def visible(self, f):
        return f[4] > 0 and not self.textures[f[6]].startswith("special/")

    def lightmap(self, f):
        """(light picture, its axes, its corner) of a face."""
        if f[11] == 0xffffffff:
            return None
        v = self.verts[f[1]:f[1] + f[2]]
        a = self.axes[f[9]]
        st = v @ a[:, :3].T + a[:, 3]
        lo = np.floor(st.min(0) + 1e-3).astype(int)
        w, h = np.ceil(st.max(0) - 1e-3).astype(int) - lo + 1
        return self.light[f[11]:f[11] + w * h * 3].reshape(h, w, 3), a, lo

    def brush_faces(self, b):
        """The polygons of a brush, from its planes: (side's texture, normal, corners)."""
        _, first, count = self.brushes[b]
        side = [(self.textures[self.faces[self.sides[i][0]][6]], self.planes[self.sides[i][1]]) for i in range(first, first + count)]
        out = []
        for k, (tex, p) in enumerate(side):
            n, d = p["n"].astype(np.float64), float(p["d"])
            a = np.cross(n, [0, 0, 1] if abs(n[2]) < 0.9 else [1, 0, 0])
            a /= np.linalg.norm(a)
            c = np.cross(n, a)
            poly = [n * d + (a * x + c * y) * 20000 for x, y in ((1, 1), (-1, 1), (-1, -1), (1, -1))]
            for j, (_, q) in enumerate(side):
                if j != k and poly:
                    poly = clip(poly, q["n"].astype(np.float64), float(q["d"]))
            if len(poly) > 2:
                out.append((tex, n, np.array(poly)))
        return out


def clip(poly, n, d):
    """The part of a polygon behind a plane."""
    out = []
    s = [float(p @ n - d) for p in poly]
    for i, p in enumerate(poly):
        q, a, b = poly[(i + 1) % len(poly)], s[i], s[(i + 1) % len(poly)]
        if a <= 0.01:
            out.append(p)
        if (a > 0.01 and b < -0.01) or (a < -0.01 and b > 0.01):
            out.append(p + (q - p) * (a / (a - b)))
    return out if len(out) > 2 else []


def waypoints(path):
    """The computer players' points of a .wpt file: (points, links as pairs of point numbers)."""
    d = open(path, "rb").read()
    if d[:7] != b"Bondbot":
        raise SystemExit(f"{path}: not a PC Nightfire route file")
    count, = struct.unpack_from("<I", d, 16)
    points = [struct.unpack_from("<3f", d, 52 + 16 * i + 4) for i in range(count)]
    links, at = set(), 52 + 16 * count
    for i in range(count):
        n, = struct.unpack_from("<H", d, at)
        links |= {(min(i, j), max(i, j)) for j in struct.unpack_from(f"<{n}H", d, at + 2) if i != j}
        at += 2 + 2 * n
    return points, sorted(links)
