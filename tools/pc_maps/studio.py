"""The models of Valve's Source engine that stand about in a level."""
import collections
import struct
import numpy as np

Mesh = collections.namedtuple("Mesh", "skin vertices triangles")


class Drum:
    """An oil drum of our own, standing on its origin, for levels whose game is not there to take theirs from."""
    HIGH, WIDE, SIDES, skins = 45.0, 13.5, 12, [["drum"]]

    def __init__(self):
        rows, tris = [], []
        turn = np.linspace(0, 2 * np.pi, self.SIDES + 1)
        ring = np.c_[np.cos(turn), np.sin(turn)]
        for k, (x, y) in enumerate(ring):
            for z in (0, 1):
                rows.append(((x * self.WIDE, y * self.WIDE, z * self.HIGH), (x, y, 0), (2 * k / self.SIDES, 0.75 * (1 - z))))
        for k in range(self.SIDES):
            tris += [(2 * k, 2 * k + 2, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 1)]
        for z in (0, 1):
            first = len(rows)
            rows += [((x * self.WIDE, y * self.WIDE, z * self.HIGH), (0, 0, 2 * z - 1), (0.5 + x * 0.4, 0.875 + y * 0.12)) for x, y in ring[:-1]]
            tris += [(first, first + k, first + k + 1) for k in range(1, self.SIDES - 1)]
        self.v = np.array(rows, [("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2)])
        self.box = np.array([self.v["p"].min(0), self.v["p"].max(0)], float)
        self.details = [[Mesh(0, np.arange(len(rows)), np.array(tris))]]
        flat = self.WIDE * np.cos(np.pi / self.SIDES)
        self.walls = [[(np.array([np.cos(a), np.sin(a), 0]), flat) for a in (turn[:-1] + turn[1:]) / 2] + [(np.array([0, 0, 1.0]), self.HIGH), (np.array([0, 0, -1.0]), 0.0)]]

    def at_most(self, most):
        return self.details[0]

    def materials(self, files, skin, family=0):
        return "ours/drum", None

    @staticmethod
    def picture():
        """Its side above, its lid in the lowest quarter."""
        from PIL import Image
        rng = np.random.default_rng(5)
        y, x = np.mgrid[0:128, 0:128] / 128
        noise = sum(np.asarray(Image.fromarray(rng.random((n, n)).astype("f4")).resize((128, 128), Image.BICUBIC)) / k for k, n in ((2, 8), (3, 24), (6, 80)))
        rust = np.clip((noise - 0.5) * 5 + 1.6 * abs(y / 0.375 - 1) ** 6 * (y < 0.75), 0, 1)[..., None] * 0.85
        out = np.array([74, 92, 98]) * (1 - rust) + np.array([104, 66, 42]) * rust
        for at in (0.01, 0.25, 0.5, 0.74):  # the hoops
            out *= (1 + 0.3 * np.exp(-((y - at) / 0.012) ** 2) - 0.35 * np.exp(-((y - at - 0.025) / 0.012) ** 2))[..., None]
        return Image.fromarray((out * (0.85 + 0.3 * noise[..., None])).clip(0, 255).astype(np.uint8))


class Model:
    def __init__(self, files, name):
        mdl, vvd = files.read(name), files.read(name[:-4] + ".vvd")
        vtx = next((b for b in (files.read(name[:-4] + e) for e in (".dx90.vtx", ".dx80.vtx", ".sw.vtx", ".vtx")) if b), None)
        if not mdl or not vvd or not vtx or mdl[:4] != b"IDST":
            raise ValueError("not all of it is there")
        word = lambda b, at: b[at:b.index(b"\0", at)].decode("latin1")
        get = lambda b, form, at: struct.unpack_from("<" + form, b, at)
        textures, at, folders, where, slots, families, skins = get(mdl, "7i", 204)
        names = [word(mdl, at + 64 * i + get(mdl, "i", at + 64 * i)[0]) for i in range(textures)]
        self.folders = [word(mdl, get(mdl, "i", where + 4 * i)[0]) for i in range(folders)]
        self.skins = [[names[k] if k < textures else "" for k in get(mdl, f"{slots}h", skins + 2 * slots * f)] for f in range(max(families, 1))] if slots else [names]
        self.box = np.array(get(mdl, "6f", 104)).reshape(2, 3)
        fixes, table, data = get(vvd, "3i", 48)
        v = np.frombuffer(vvd, np.dtype([("bones", "V16"), ("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2)]), get(vvd, "i", 16)[0] if not fixes else -1, data) if not fixes \
            else np.frombuffer(vvd[data:data + (len(vvd) - data) // 48 * 48], np.dtype([("bones", "V16"), ("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2)]))
        if fixes:
            v = np.concatenate([v[s:s + n] for _, s, n in (get(vvd, "3i", table + 12 * i) for i in range(fixes))])
        self.v = v
        parts, part_at = get(mdl, "2i", 232)
        x_parts, x_at = get(vtx, "2i", 28)
        newer = get(mdl, "i", 4)[0] >= 49
        for wide in (33, 25) if newer else (25, 33):  # bytes of a group of strips: CS:GO's have two more numbers
            try:
                self.read(get, mdl, vtx, wide, parts, part_at, x_parts, x_at)
                break
            except (ValueError, struct.error, IndexError):
                self.details = []
        else:
            raise ValueError("its triangles are written in a way not known")
        self.hulls = list(hulls(files.read(name[:-4] + ".phy") or b""))

    def read(self, get, mdl, vtx, wide, parts, part_at, x_parts, x_at):
        self.details = []  # from the finest: lists of Mesh
        for p in range(min(parts, x_parts)):
            models, _, model_at = get(mdl, "3i", part_at + 16 * p + 4)
            x_models, x_model = get(vtx, "2i", x_at + 8 * p)
            if not models or not x_models:
                continue
            m, xm = part_at + 16 * p + model_at, x_at + 8 * p + x_model  # the first of a part's
            meshes, mesh_at, _, first = get(mdl, "4i", m + 72)
            lods, lod_at = get(vtx, "2i", xm)
            for lod in range(lods):
                while len(self.details) <= lod:
                    self.details.append([])
                at_lod = xm + lod_at + 12 * lod
                x_meshes, x_mesh = get(vtx, "2i", at_lod)
                for k in range(min(meshes, x_meshes)):
                    skin, _, _, offset = get(mdl, "4i", m + mesh_at + 116 * k)
                    at_mesh = at_lod + x_mesh + 9 * k
                    groups, group_at = get(vtx, "2i", at_mesh)
                    ids, tris, base = [], [], 0
                    for g in range(groups):
                        o = at_mesh + group_at + wide * g
                        nv, va, ni, ia = get(vtx, "4i", o)
                        if not nv and not ni:
                            continue
                        if min(nv, va, ni, ia) < 0 or ni % 3:
                            raise ValueError("no group of strips")
                        raw = np.frombuffer(vtx, np.uint8, nv * 9, o + va).reshape(nv, 9)
                        ids.append(raw[:, 4].astype(int) + raw[:, 5].astype(int) * 256 + offset + first // 48)
                        tris.append(np.frombuffer(vtx, "<u2", ni, o + ia).astype(int).reshape(-1, 3) + base)
                        if len(tris[-1]) and tris[-1].max() >= base + nv or ids[-1].max() >= len(self.v):
                            raise ValueError("no group of strips")
                        base += nv
                    if ids and base:
                        self.details[lod].append(Mesh(skin, np.concatenate(ids), np.concatenate(tris)))

    def at_most(self, most):
        """Its meshes in the finest make with no more triangles than that: its own, or made from the coarsest it has by
        putting corners near to each other together."""
        filled = [x for x in self.details if x]
        count = lambda meshes: sum(len(y.triangles) for y in meshes)
        good = next((x for x in filled if count(x) <= most), None)
        if good:
            return good
        meshes = min(filled, key=count)
        for cells in (32, 24, 16, 12, 8, 6, 5, 4, 3, 2):
            out = []
            for m in meshes:
                p = self.v["p"][m.vertices]
                size = max(np.ptp(self.box, axis=0).max(), 1) / cells
                cell = np.round((p - self.box[0]) / size).astype(int)
                _, first, which = np.unique(np.c_[cell, self.v["n"][m.vertices] > 0.3, self.v["n"][m.vertices] < -0.3, np.round(self.v["uv"][m.vertices] * 5)], axis=0, return_index=True, return_inverse=True)
                t, place = which.reshape(-1)[m.triangles], cell[first]
                a, b, c = (place[t[:, k]] for k in range(3))
                t = t[(a != b).any(1) & (b != c).any(1) & (a != c).any(1)]
                if len(t):
                    t = t[np.unique(np.sort(t, 1), axis=0, return_index=True)[1]]
                    out.append(Mesh(m.skin, m.vertices[first], t))
            if out and count(out) <= most:
                return out
        return out

    def materials(self, files, skin, family=0):
        row = self.skins[family if 0 <= family < len(self.skins) else 0]
        name = (row[skin] if skin < len(row) else "").replace("\\", "/").lower()
        for folder in self.folders + [""]:
            path = (folder.replace("\\", "/") + "/" + name).lower().strip("/").replace("//", "/")
            if said := files.material(path):
                return path, said
        return name, None


def hulls(b):
    """The convex pieces a .phy has for what hits the model: the planes of each, outwards."""
    if len(b) < 16:
        return
    head, _, solids = struct.unpack_from("<3i", b)
    at = head
    for _ in range(solids):
        if at + 4 > len(b):
            return
        size, = struct.unpack_from("<i", b, at)
        start, end = at + 4, at + 4 + size
        at = end
        if b[start:start + 4] != b"VPHY":
            continue
        p = start + 28 + 48  # the pieces, up to where their corners start
        stop = end
        while p + 16 <= stop:
            corners, _, bits, count = struct.unpack_from("<iiih", b, p)
            stop = min(stop, p + corners)
            t = np.frombuffer(b, "<u2", count * 8, p + 16).reshape(count, 8)[:, [2, 4, 6]].astype(int)
            where = p + corners
            p += 16 + 16 * count
            if bits & 3 or count < 4:  # the hull round others
                continue
            v = np.frombuffer(b, "<f4", (t.max() + 1) * 4, where).reshape(-1, 4)[:, :3].astype(float)
            yield (np.c_[v[:, 0], v[:, 2], -v[:, 1]] / 0.0254)[np.unique(t)]


def planes_round(points):
    """The planes of the convex hull round some points: (normal, distance), None if they are flat."""
    points = np.unique(np.round(points, 2), axis=0)
    if len(points) < 4 or len(points) > 400:
        lo, hi = points.min(0), points.max(0)
        return [(np.eye(3)[k] * s, (hi[k] if s > 0 else -lo[k])) for k in range(3) for s in (-1, 1)]
    middle, out = points.mean(0), []
    if np.linalg.matrix_rank(points - middle, 0.3) < 3:
        return None
    import itertools
    i, j, k = np.array(list(itertools.combinations(range(len(points)), 3))).T if len(points) <= 48 else _some(points)
    n = np.cross(points[j] - points[i], points[k] - points[i])
    long = np.linalg.norm(n, axis=1)
    keep = long > 0.05
    n, d = n[keep] / long[keep][:, None], None
    d = (n * points[i[keep]]).sum(1)
    turn = n @ middle > d
    n[turn], d[turn] = -n[turn], -d[turn]
    for a in range(0, len(n), 20000):
        ok = (points @ n[a:a + 20000].T <= d[a:a + 20000] + 0.05).all(0)
        for m, e in zip(n[a:a + 20000][ok], d[a:a + 20000][ok]):
            if not any(m @ q > 0.9995 and abs(e - f) < 0.3 for q, f in out):
                out.append((m, e))
    return out if len(out) >= 4 else None


def _some(points):
    """For many points those that are outermost one way or another."""
    ways = np.array([[np.cos(a) * np.cos(b), np.sin(a) * np.cos(b), np.sin(b)] for a in np.arange(0, 6.28, 0.5) for b in np.arange(-1.5, 1.6, 0.5)])
    import itertools
    keep = np.unique((points @ ways.T).argmax(0))[:48]
    return keep[np.array(list(itertools.combinations(range(len(keep)), 3)))].T
