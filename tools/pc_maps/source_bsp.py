"""Reads a level of Valve's Source engine, as Counter-Strike: Source and its like have them, and makes one of the PC
version's kind out of it: its walls and ground, their light, its pictures, what stands about in it, and what stops players.

Nothing of Valve's is in here: the pictures and models come out of the level's own pack, and out of the games if they are
installed on the same computer. What is in neither gets a plain colour."""
import itertools
import lzma
import re
import struct
import numpy as np
import pcwrite
import studio
import vtf
from cs_level import Materials, Pictures, carry_over, entities_of, sky_for, vector

SKY_FLAGS, UNSEEN_FLAGS, LADDER = 2 | 4, 0x40 | 0x80 | 0x100 | 0x200, 0x20000000
SOLID, GLASS_BRUSH, GRATE, PLAYER_CLIP = 1, 2, 8, 0x10000
PROP_FACES = (700, 500, 350, 250, 180, 120)  # the most triangles of a model that stands about,
ALL_PROPS = 55000  # the first of these with which all together have no more than this
PICTURES = 5 << 20  # bytes; with more than that all pictures are made smaller
# what hangs in a level without being seen or without being of use here
NOT_SEEN = re.compile("buyzone|bomb_target|hostage|areaportal|occluder|dust|smoke|precip|vehicle|nav_|clip_|no_|fish|water|useable|capture|trigger")
BLENDS = 6  # steps in which ground goes from one of its two pictures to the other
# What stands in for a model of a game that is not there: the PC version's, with how far its origin is above its wheels.
# Without one only the shadow of theirs would be seen, which is in the light of the ground.
CARS = re.compile(r"props_vehicles/(car\d|van\d|truck|.*(sedan|hatchback|taxi|pickup))(?!.*(glass|door|wheel|tire|part))")
STAND_INS, THEIRS_ABOVE = (("models/carv01.mdl", 32.0), ("models/carv02.mdl", 31.0)), 28.0
MODELS = ("prop_physics", "prop_dynamic", "prop_static", "prop_detail", "prop_ragdoll", "prop_door")


def turned(angles):
    """The turn of a thing with the engine's pitch, yaw and roll."""
    p, y, r = np.radians(angles)
    sp, cp, sy, cy, sr, cr = np.sin(p), np.cos(p), np.sin(y), np.cos(y), np.sin(r), np.cos(r)
    return np.array([[cp * cy, sr * sp * cy - cr * sy, cr * sp * cy + sr * sy], [cp * sy, sr * sp * sy + cr * cy, cr * sp * sy - sr * cy], [-sp, sr * cp, cr * cp]])


def unpacked(b):
    if b[:4] != b"LZMA":
        return b
    full, size = struct.unpack_from("<2I", b, 4)
    if full > 1 << 30:
        raise SystemExit("a part of this level says it is larger than a gigabyte")
    bits, window = b[12], struct.unpack_from("<I", b, 13)[0]
    how = [{"id": lzma.FILTER_LZMA1, "dict_size": max(window, 4096), "lc": bits % 9, "lp": bits // 9 % 5, "pb": bits // 45}]
    return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=how).decompress(b[17:17 + size], full)


def shown(linear):
    """Light as Source has it, 1 for full, as the PC version's level has it, 128 for full."""
    return np.clip(128 * np.maximum(linear, 0) ** (1 / 2.2), 0, 255)


def bands(corners):
    """Cuts a triangle where its last column passes from one step to the next: (step, corners) of each piece."""
    s = corners[:, -1]
    for step in range(int(np.floor(s.min() + 0.5)), int(np.floor(s.max() + 0.5)) + 1):
        part = corners
        for way, line in ((1, step - 0.5), (-1, step + 0.5)):
            out, far = [], way * (part[:, -1] - line)
            for a, b, x, y in zip(part, np.roll(part, -1, 0), far, np.roll(far, -1)):
                if x >= 0:
                    out.append(a)
                if x > 0 > y or x < 0 < y:
                    # from the same end whichever triangle asks, or the two beside an edge would not meet
                    (c, u), (d, w) = ((a, x), (b, y)) if x > 0 else ((b, y), (a, x))
                    out.append(c + (d - c) * (u / (u - w)))
            part = np.array(out).reshape(-1, corners.shape[1])
            if len(part) < 3:
                break
        if len(part) >= 3 and (np.ptp(s) == 0 or np.ptp(part[:, -1]) > 1e-9):
            yield step, part


def corners_of(planes):
    """The corners of a brush."""
    out = []
    for a, b, c in itertools.combinations(planes, 3):
        m = np.array([a[0], b[0], c[0]])
        if abs(np.linalg.det(m)) > 1e-4:
            p = np.linalg.solve(m, [a[1], b[1], c[1]])
            if all(n @ p <= d + 0.1 for n, d in planes):
                out.append(p)
    return np.array(out) if len(out) >= 4 else None


class Source:
    def __init__(self, path):
        d = open(path, "rb").read()
        self.version, = struct.unpack_from("<i", d, 4)
        if d[:4] != b"VBSP" or not 17 <= self.version <= 21:
            raise SystemExit(f"this Source level is of version {self.version}; 17 to 21 can be read")
        heads = [struct.unpack_from("<4i", d, 8 + 16 * i) for i in range(64)]
        whole = lambda: all(h[0] >= 0 and h[1] >= 0 and h[0] + h[1] <= len(d) for h in heads)
        if not whole():
            heads = [(b, c, a, e) for a, b, c, e in heads]  # Left 4 Dead 2 has the version first
            if not whole():
                raise SystemExit("this level is not whole: some of its parts would lie past its end")
        self.heads, self.d = heads, d

        def lump(i):
            o, n = heads[i][:2]
            return unpacked(d[o:o + n])

        def table(i, form):
            b, form = lump(i), np.dtype(form)
            return np.frombuffer(b, form, len(b) // form.itemsize)
        self.entities = entities_of(lump(0).decode("latin1"))
        self.planes = table(1, [("n", "<f4", 3), ("d", "<f4"), ("t", "<i4")])
        self.texdata = table(2, [("colour", "<f4", 3), ("name", "<i4"), ("size", "<i4", 2), ("view", "<i4", 2)])
        self.verts = table(3, "<f4").reshape(-1, 3).astype(float)
        self.vis = lump(4)
        self.nodes = table(5, [("plane", "<i4"), ("sides", "<i4", 2), ("lo", "<i2", 3), ("hi", "<i2", 3), ("face", "<u2"), ("faces", "<u2"), ("area", "<i2"), ("pad", "<i2")])
        self.texinfo = table(6, [("st", "<f4", (2, 4)), ("light", "<f4", (2, 4)), ("flags", "<i4"), ("data", "<i4")])
        face = [("plane", "<u2"), ("side", "u1"), ("on", "u1"), ("edge", "<i4"), ("edges", "<i2"), ("tex", "<i2"), ("disp", "<i2"), ("fog", "<i2"), ("styles", "u1", 4),
                ("light", "<i4"), ("area", "<f4"), ("lo", "<i4", 2), ("size", "<i4", 2), ("first", "<i4"), ("prims", "<u2"), ("prim", "<u2"), ("smooth", "<u4")]
        self.faces, self.light = table(7, face), lump(8)
        if not len(self.light):  # lit only for a high range
            bright = table(58, face)
            self.faces, self.light = bright if len(bright) else self.faces, lump(53)
        leaf = [("kind", "<i4"), ("cluster", "<i2"), ("area", "<i2"), ("lo", "<i2", 3), ("hi", "<i2", 3), ("face", "<u2"), ("faces", "<u2"), ("brush", "<u2"), ("brushes", "<u2"), ("water", "<i2")]
        self.leaves = table(10, leaf + ([("cube", "V24")] if heads[10][2] == 0 else []) + [("pad", "<i2")])
        self.edges, self.surfedges = table(12, "<u2").reshape(-1, 2), table(13, "<i4")
        self.models = table(14, [("lo", "<f4", 3), ("hi", "<f4", 3), ("origin", "<f4", 3), ("node", "<i4"), ("face", "<i4"), ("faces", "<i4")])
        self.leaf_faces, self.leaf_brushes = table(16, "<u2"), table(17, "<u2")
        self.brushes = table(18, "<i4").reshape(-1, 3)  # first side, sides, contents
        self.sides = table(19, [("plane", "<u2"), ("tex", "<i2"), ("disp", "<i2"), ("bevel", "<i2")])
        self.disps = table(26, [("start", "<f4", 3), ("vert", "<i4"), ("tri", "<i4"), ("power", "<i4"), ("rest", "V152")])
        self.disp_verts = table(33, [("way", "<f4", 3), ("far", "<f4"), ("alpha", "<f4")])
        self.pack = lump(40)
        words = lump(43)
        self.tex_names = [words[a:words.index(b"\0", a)].decode("latin1").lower().replace("\\", "/") for a in table(44, "<i4")]

    def polygon(self, f):
        e = self.surfedges[f["edge"]:f["edge"] + f["edges"]]
        return self.verts[np.where(e >= 0, self.edges[abs(e), 0], self.edges[abs(e), 1])]

    def material(self, tex):
        """(flags, name, its colour, its size) of a texinfo."""
        if tex < 0:
            return 0x80, "", (0.3,) * 3, (64, 64)
        t = self.texinfo[tex]
        data = self.texdata[t["data"]]
        return int(t["flags"]), self.tex_names[data["name"]], data["colour"], np.maximum(data["size"], 1)

    def leaf_at(self, p):
        i = 0
        while i >= 0:
            n = self.nodes[i]
            pl = self.planes[n["plane"]]
            i = int(n["sides"][0 if pl["n"] @ p - pl["d"] >= 0 else 1])
        return -1 - i

    def leaves_in(self, lo, hi):
        out, todo, mid, half = [], [0], (lo + hi) / 2, (hi - lo) / 2
        while todo:
            i = todo.pop()
            if i < 0:
                out.append(-1 - i)
                continue
            n = self.nodes[i]
            p = self.planes[n["plane"]]
            far, reach = mid @ p["n"] - p["d"], half @ abs(p["n"])
            todo += [int(n["sides"][0])] * bool(far > -reach) + [int(n["sides"][1])] * bool(far < reach)
        return out

    def leaves_under(self, node):
        out, todo = [], [node]
        while todo:
            i = todo.pop()
            if i < 0:
                out.append(-1 - i)
            else:
                todo += [int(k) for k in self.nodes[i]["sides"]]
        return out

    def props(self):
        """What the level itself has standing about: (model, place, angles, size, skin, solid)."""
        o, n = self.heads[35][:2]
        if n < 4:
            return
        for i in range(min(struct.unpack_from("<i", self.d, o)[0], 64)):
            kind, _, version, at, size = struct.unpack_from("<4s2H2i", self.d, o + 4 + 16 * i)
            if kind != b"prps":
                continue
            b = unpacked(self.d[at:at + size]) if 0 <= at < len(self.d) else b""
            if len(b) < 12:
                return
            count, = struct.unpack_from("<i", b)
            names = [b[4 + 128 * k:132 + 128 * k].split(b"\0")[0].decode("latin1").lower() for k in range(count)]
            at = 4 + 128 * len(names)
            at += 4 + 2 * struct.unpack_from("<i", b, at)[0]
            count, = struct.unpack_from("<i", b, at)
            at += 4
            each = (len(b) - at) // max(count, 1)
            if not 56 <= each <= 128:
                print(f"what stands about in this level is written in a way not known: {version}, {each}")
                return
            for k in range(count):
                p = struct.unpack_from("<6f3H2Bi", b, at + each * k)
                scale = struct.unpack_from("<f", b, at + each * k + 76)[0] if version >= 11 and each >= 80 else 1.0
                if p[6] < len(names):
                    yield names[p[6]], np.array(p[:3]), np.array(p[3:6]), scale if 0.05 < scale < 50 else 1.0, p[11], p[9]


class Maker:
    """Puts a Source level's parts into a level of the PC version's kind."""

    def __init__(self, s, files, level, shelf):
        self.s, self.files, self.level, self.shelf = s, files, level, shelf
        self.looks = Materials(files, shelf)
        self.lights = []  # (middle, normal, light) of each lit wall
        self.made = {}  # the new faces of each of the world's
        self.walls = self.clips = 0
        cameras = [vector(e["origin"]) for e in s.entities if e.get("classname") == "sky_camera" and "origin" in e]
        self.little = {int(s.leaves[s.leaf_at(p)]["area"]) & 511 for p in cameras} - {0}

    def small(self, leaf):
        """Whether it is in the little model of what lies beyond the level."""
        return (int(self.s.leaves[leaf]["area"]) & 511) in self.little

    def lightmap(self, f):
        w, h = int(f["size"][0]) + 1, int(f["size"][1]) + 1
        if f["light"] < 0 or f["styles"][0] == 255 or not 0 < w * h <= 70000 or f["light"] + 4 * w * h > len(self.s.light):
            return None
        raw = np.frombuffer(self.s.light, np.uint8, 4 * w * h, int(f["light"])).reshape(h, w, 4)
        return shown(raw[..., :3] * 2.0 ** raw[..., 3:].astype(np.int8) / 255)

    def ground(self, f, corners, n, grid, look, st, flat):
        """The triangles of ground that is not flat."""
        s = self.s
        d = s.disps[f["disp"]]
        k = 2 ** int(d["power"]) + 1
        if len(corners) != 4 or not 2 <= d["power"] <= 4 or d["vert"] < 0 or d["vert"] + k * k > len(s.disp_verts):
            return []
        c = np.roll(corners, -int(np.linalg.norm(corners - d["start"], axis=1).argmin()), 0)
        t = np.linspace(0, 1, k)
        left, right = c[0] + (c[1] - c[0]) * t[:, None], c[3] + (c[2] - c[3]) * t[:, None]
        base = left[:, None] + (right - left)[:, None] * t[None, :, None]
        v = s.disp_verts[d["vert"]:d["vert"] + k * k].reshape(k, k)
        p = base + v["way"] * v["far"][..., None]
        uv = (base @ st[:, :3].T + st[:, 3]) / flat
        if grid is None:
            lit = np.full((k, k, 3), 128.0)
        else:
            y, x = np.meshgrid(t * (grid.shape[0] - 1), t * (grid.shape[1] - 1), indexing="ij")
            y0, x0 = y.astype(int), x.astype(int)
            y1, x1 = np.minimum(y0 + 1, grid.shape[0] - 1), np.minimum(x0 + 1, grid.shape[1] - 1)
            fy, fx = (y - y0)[..., None], (x - x0)[..., None]
            lit = (grid[y0, x0] * (1 - fx) + grid[y0, x1] * fx) * (1 - fy) + (grid[y1, x0] * (1 - fx) + grid[y1, x1] * fx) * fy
        share = np.clip(v["alpha"] / 255.0, 0, 1) * BLENDS
        near = np.floor(share) + 0.5  # no slivers where a corner is all but on the line between two steps
        share = np.where(abs(share - near) < 0.1, near, share)
        ids = []
        for i, j in itertools.product(range(k - 1), repeat=2):
            a, b, e, g = (i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1)
            for tri in ((a, b, e), (a, e, g)) if (i + j) % 2 == 0 else ((a, b, g), (b, e, g)):
                if np.cross(p[tri[1]] - p[tri[0]], p[tri[2]] - p[tri[0]]) @ n < 0:
                    tri = tri[0], tri[2], tri[1]
                if not look[1]:
                    ids.append(self.level.triangle([p[x] for x in tri], [uv[x] for x in tri], [lit[x] for x in tri], look[0], self.shelf.sizes[look[0]], look[2]))
                    continue
                for step, part in bands(np.array([[*p[x], *uv[x], *lit[x], share[x]] for x in tri])):
                    name = look[0] if step == 0 else look[1] if step == BLENDS else self.shelf.mixed(look[0], look[1], step / BLENDS)
                    for q in range(1, len(part) - 1):
                        w = part[[0, q, q + 1]]
                        ids.append(self.level.triangle(w[:, :3], w[:, 3:5], w[:, 5:8], name, self.shelf.sizes[name], look[2]))
        return [x for x in ids if x is not None]

    def put(self, i, water=False):
        """One of their faces: its new numbers. Water only when it is asked for."""
        s, level = self.s, self.level
        f = s.faces[i]
        flags, name, colour, flat = s.material(int(f["tex"]))
        corners = s.polygon(f)
        if len(corners) < 3:
            return []
        n = s.planes[f["plane"]]["n"].astype(float)  # its own side's, whichever side of the node it is on
        if flags & SKY_FLAGS or name.startswith("tools/toolsskybox"):
            return [] if water else [level.face(corners, n, pcwrite.SKY, np.zeros((2, 4)))]
        if flags & UNSEEN_FLAGS or name.startswith("tools/") and "black" not in name:
            return []
        look = self.looks.get(name, colour)
        if (look[2] == "water") != water:
            return []
        info, grid = s.texinfo[f["tex"]], self.lightmap(f)
        if grid is not None:
            self.lights.append((corners.mean(0), n, np.median(grid, (0, 1))))
        st = info["st"].astype(float)
        if f["disp"] >= 0:
            return self.ground(f, corners, n, grid, look, st, flat)
        lit = None
        if grid is not None:
            axes = info["light"].astype(float)
            lit = axes, pcwrite.relight(axes, corners.astype("<f4").astype(float), grid, f["lo"])
        return [level.face(corners, n, look[0], st * (self.shelf.sizes[look[0]] / flat)[:, None], lit, "wld_lightmap" if water else look[2])]

    def hang(self, kind, first, place=(0, 0, 0), **more):
        """What was put since a face, as a thing of its own."""
        if len(self.level.faces) > first:
            self.level.entities.append({"classname": kind, "model": f"*{self.level.model(first)}", "origin": "%.2f %.2f %.2f" % tuple(place), **more})

    def world(self):
        s = self.s
        whole, beyond, within = s.models[0], set(), set()
        for leaf, l in enumerate(s.leaves):
            (beyond if self.small(leaf) else within).update(s.leaf_faces[l["face"]:l["face"] + l["faces"]].tolist())
        ids = [i for i in range(whole["face"], whole["face"] + whole["faces"]) if i not in beyond - within]
        # rough ground is in no leaf's list
        ids = [i for i in ids if s.faces[i]["disp"] < 0 or not self.little or not self.small(s.leaf_at(s.polygon(s.faces[i]).mean(0) + s.planes[s.faces[i]["plane"]]["n"] * 4))]
        for i in ids:
            self.made[i] = self.put(i)
        self.level.model(0)
        first = len(self.level.faces)
        for i in ids:
            self.put(i, True)
        self.hang("func_illusionary", first)

    def hanging(self):
        s = self.s
        for e in s.entities:
            name, m = e.get("classname", ""), re.fullmatch(r"\*(\d+)", e.get("model", ""))
            if not m or not 0 < int(m[1]) < len(s.models) or not name.startswith(("func_", "momentary_", "prop_")):
                continue
            if NOT_SEEN.search(name) or e.get("startdisabled") == "1" and name == "func_brush":
                continue
            box, at = s.models[int(m[1])], vector(e.get("origin", ""))
            if self.small(s.leaf_at((box["lo"] + box["hi"]) / 2 + at)):
                continue
            first = len(self.level.faces)
            for i in range(box["face"], box["face"] + box["faces"]):
                self.put(i)
            if name.startswith("func_door"):
                way = vector(e.get("movedir", e.get("angles", "")))
                self.hang(name if name == "func_door_rotating" else "func_door", first, at, spawnflags=str(int(e.get("spawnflags", "0") or 0) & 1),
                          angles="0 %g 0" % way[1], **{k: e[k] for k in ("lip", "distance", "wait") if k in e})
            else:
                through = name == "func_illusionary" or e.get("solidity") == "1"
                self.hang("func_illusionary" if through else "func_breakable" if "break" in name else "func_wall", first, at)

    def stops(self):
        """Brushes: what stops players, and walls of which nothing is seen."""
        s, used, ladders = self.s, set(), 0
        for leaf in s.leaves_under(int(s.models[0]["node"])):
            l = s.leaves[leaf]
            used.update(s.leaf_brushes[l["brush"]:l["brush"] + l["brushes"]].tolist())
        for b in sorted(used):
            at, count, contents = (int(x) for x in s.brushes[b])
            sides = [x for x in s.sides[at:at + count] if not x["bevel"] & 0xff]
            if not sides:
                continue
            planes = [(s.planes[x["plane"]]["n"].astype(float), float(s.planes[x["plane"]]["d"])) for x in sides]
            seen = [s.material(int(x["tex"])) for x in sides]
            if contents & LADDER or any("invisibleladder" in x[1] for x in seen):
                p = corners_of(planes)
                if p is not None:
                    ladders += 1
                    self.level.entities.append({"classname": "func_ladder", "model": f"*{self.level.model(len(self.level.faces), p.min(0), p.max(0))}", "origin": "0 0 0"})
                continue
            firm = contents & (SOLID | GLASS_BRUSH | GRATE) and all(x[0] & (UNSEEN_FLAGS | SKY_FLAGS) or x[1].startswith("tools/") and "black" not in x[1] for x in seen)
            if contents & PLAYER_CLIP or firm and any(x[0] & SKY_FLAGS for x in seen):
                self.level.brush(pcwrite.PLAYER_WALL, planes)
                self.clips += 1
            elif firm:
                self.level.brush(pcwrite.WALL | 10, planes)
                self.walls += 1
        return ladders

    def models(self):
        """What stands about. Returns how many, of how many kinds, with how many triangles, and which are not there."""
        s, level = self.s, self.level
        middles, facing, colours = (np.array([x[k] for x in self.lights]).reshape(-1, 3) for k in range(3))

        def light_at(p):
            if not len(middles):
                return np.full(3, 110.0)
            away = np.linalg.norm(middles - p, axis=1) + 40 + 1e4 * (((p - middles) * facing).sum(1) < 0)
            near = np.argsort(away)[:12]
            return np.average(colours[near], axis=0, weights=(colours[near].mean(1) + 10) / away[near])  # more by what is bright: half of these are in the shade of the thing itself

        stands = list(s.props())
        for e in s.entities:
            if e.get("classname", "").startswith(MODELS) and e.get("model", "").lower().endswith(".mdl") and e.get("startdisabled") != "1" and "origin" in e:
                number = lambda k, d: int(float(e.get(k, d) or d))
                stands.append((e["model"].lower(), vector(e["origin"]), vector(e.get("angles", "")), 1.0, number("skin", 0), number("solid", 6)))
        stands = [x for x in stands if not self.small(s.leaf_at(x[1]))]
        known, stood, triangles, absent = {}, 0, 0, set()
        for model in {x[0] for x in stands}:
            if model not in known:
                try:
                    known[model] = studio.Model(self.files, model)
                    known[model].walls = [w for w in (studio.planes_round(h) for h in known[model].hulls) if w]
                except (ValueError, struct.error, IndexError, KeyError):
                    known[model] = None
            if not known[model] or not any(known[model].details):
                absent.add(model)
        for model in [m for m in absent if "oildrum" in m]:
            self.looks.known["ours/drum"] = self.shelf.put("ours drum", studio.Drum.picture(), "metal"), None, "wld_lightmap"
            known[model] = studio.Drum()
            absent.remove(model)
        self.stand_ins([x for x in stands if x[0] in absent and CARS.search(x[0])])
        absent = {m for m in absent if not CARS.search(m)}
        stands = [x for x in stands if x[0] not in absent and known[x[0]]]
        for most in PROP_FACES:
            made = {model: known[model].at_most(most) for model in {x[0] for x in stands}}
            count = {model: sum(len(y.triangles) for y in x) for model, x in made.items()}
            if sum(count[x[0]] for x in stands) <= ALL_PROPS:
                break
        # what is still too much: the smallest are left out
        stands.sort(key=lambda x: -np.ptp(known[x[0]].box, axis=0).max() * x[3])
        fits = int(np.searchsorted(np.cumsum([count[x[0]] for x in stands]), ALL_PROPS, "right"))
        if fits < len(stands):
            print(f"{len(stands) - fits} of the smallest things that stand about are left out: there are {len(stands)}")
        for model, at, angles, scale, skin, solid in stands[:fits]:
            m, meshes = known[model], made[model]
            stood += 1
            r = turned(angles)
            first, lit = len(level.faces), light_at(r @ m.box.mean(0) * scale + at)
            for mesh in meshes:
                path, said = m.materials(self.files, mesh.skin, skin)
                if "nodraw" in path or said and said.get("%compilenodraw") == "1":
                    continue
                look, v = self.looks.found(path, said), m.v[mesh.vertices]
                p, n = v["p"].astype(float) @ r.T * scale + at, v["n"].astype(float) @ r.T
                shade = np.clip(lit * (0.95 + 0.2 * n[:, 2:]), 45, 255)  # brighter from above
                kind = look[2] if look[2] == "wld_masked" else "wld_lightmap"
                for t in mesh.triangles:
                    if np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]) @ n[t].sum(0) < 0:
                        t = t[[0, 2, 1]]
                    for t in (t, t[[0, 2, 1]]) if said and said.get("$nocull") == "1" else (t,):  # leaves are seen from both sides
                        triangles += level.triangle(p[t], v["uv"][t], shade[t], look[0], self.shelf.sizes[look[0]], kind) is not None
            self.hang("func_illusionary", first, together="1")
            if solid and np.ptp(m.box, axis=0).max() * scale > 20:  # nobody stands on a bottle
                shapes = m.walls
                if not shapes and solid in (2, 3) and np.ptp(m.box, axis=0).max() * scale < 400:
                    shapes = [[(np.eye(3)[k] * q, float(m.box[1][k] if q > 0 else -m.box[0][k])) for k in range(3) for q in (-1, 1)]]
                stuff = 4 if re.search("crate|wood|wagon|door|basket|barrel|table|chair", model) else 10
                for planes in shapes:
                    level.brush(pcwrite.WALL | stuff, [(r @ n, d * scale + (r @ n) @ at) for n, d in planes])
                    self.walls += 1
        return stood, len(known), triangles, absent

    def stand_ins(self, cars):
        """The PC version's cars where theirs are not there."""
        for model, at, angles, scale, _, _ in cars:
            name, above = STAND_INS[sum(model.encode()) % len(STAND_INS)]
            r = turned(angles)
            place = at + r @ [0, 0, above - THEIRS_ABOVE]
            self.level.entities.append({"classname": "item_generic", "model": name, "origin": "%.2f %.2f %.2f" % tuple(place), "angles": "%g %g %g" % (-angles[0], *angles[1:])})  # a model's pitch goes up
            # its body, and what is above it
            for lo, hi in (((-84, -36, -above), (88, 36, 6)), ((-58, -31, 6), (40, 31, above - 2))):
                self.level.brush(pcwrite.WALL | 10, [(r @ (np.eye(3)[k] * q), float(hi[k] if q > 0 else -lo[k]) + (r @ (np.eye(3)[k] * q)) @ place) for k in range(3) for q in (-1, 1)])
                self.walls += 1
        if cars:
            print(f"{len(cars)} cars of a game that is not there are the PC version's")

    def sight(self):
        """Where one sees what from."""
        s, level = self.s, self.level
        if len(s.vis) < 8 or struct.unpack_from("<i", s.vis)[0] <= 0:
            return
        count, = struct.unpack_from("<i", s.vis)
        size, cluster, rows, starts = (len(s.leaves) - 1 + 7) // 8, s.leaves["cluster"].astype(int), b"", {}
        valid = (cluster >= 0) & (cluster < count)
        for c in np.unique(cluster[valid]):
            row = pcwrite.unpack_rows(s.vis, struct.unpack_from("<i", s.vis, 4 + 8 * int(c))[0], (count + 7) // 8)
            bits = np.unpackbits(np.frombuffer(row, np.uint8), bitorder="little")[:count].astype(bool)
            leaves = np.zeros(len(s.leaves), bool)
            leaves[valid] = bits[cluster[valid]]
            starts[int(c)] = len(rows)
            rows += np.packbits(leaves[1:], bitorder="little").tobytes().ljust(size, b"\0")
        for n in s.nodes:
            pl = s.planes[n["plane"]]
            level.nodes.append((level.plane(pl["n"], pl["d"]), *[int(x) for x in n["sides"]], *[float(x) for x in (*n["lo"], *n["hi"])]))
        lists = [[] for _ in s.leaves]
        for leaf, l in enumerate(s.leaves):
            for i in s.leaf_faces[l["face"]:l["face"] + l["faces"]]:
                lists[leaf] += self.made.get(int(i), [])
        for i, ids in self.made.items():
            if s.faces[i]["disp"] >= 0 and ids:
                p = np.concatenate([level.verts[k] for k in ids])
                for leaf in s.leaves_in(p.min(0) - 1, p.max(0) + 1):
                    lists[leaf] += ids
        for leaf, l in enumerate(s.leaves):
            inside, ids = starts.get(int(l["cluster"]), -1), sorted(set(lists[leaf]))
            level.leaves.append((pcwrite.OPEN_LEAF if inside >= 0 else pcwrite.SOLID_LEAF, inside, *[float(x) for x in (*l["lo"], *l["hi"])], len(level.leaf_faces), len(ids), 0, 0))
            level.leaf_faces += ids
        level.seen = rows


def convert(path, out, pictures, folder=None, most=256):
    """folder: where more materials\\ and models\\ may lie. Writes the level to out and its pictures into the folder pictures, each no larger than most."""
    s, level = Source(path), pcwrite.Level()
    sky = s.entities[0].get("skyname", "") if s.entities else ""
    level.entities.append({"classname": "worldspawn", "skydome": sky_for(sky), "skyterrain": "none", "custom_map": "1"})
    make = Maker(s, vtf.Files(s.pack, folder, s.version >= 21), level, Pictures(pictures, most))
    make.world()
    make.hanging()
    ladders = make.stops()
    stood, kinds, triangles, absent = make.models()
    if most > 128 and make.shelf.bytes > PICTURES:
        print(f"its pictures would take {make.shelf.bytes >> 20} megabytes, so they are made half as large")
        return convert(path, out, pictures, folder, most // 2)
    carry_over(s.entities, level, [(m["lo"], m["hi"]) for m in s.models])
    make.sight()
    level.write(out)
    rough = sum(s.faces[i]["disp"] >= 0 for i in make.made)
    print(f"Source level, version {s.version}: {len(level.faces)} faces, {rough} pieces of rough ground, {stood} models of {kinds} kinds with {triangles} triangles,"
          f" {make.clips} player walls, {make.walls} unseen walls, {ladders} ladders")
    if make.looks.missing:
        print(f"{len(make.looks.missing)} pictures are not in the level nor in an installed game, so they are plain:", ", ".join(sorted(make.looks.missing)[:8]))
    if absent:
        print(f"{len(absent)} models are not there:", ", ".join(sorted(absent)[:8]))
