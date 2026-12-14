"""Reads a level of Valve's first engine (Half-Life, Counter-Strike 1.6; BSP version 30) and makes one of the PC version's
kind out of it. Its pictures come out of the level itself, out of .wad files put into custom_maps\\textures, and out of
the games if they are installed on the same computer. What is in none of them gets a plain colour."""
import os
import re
import struct
import numpy as np
from PIL import Image
import pcwrite
import vtf
from cs_level import Pictures, carry_over, entities_of, sky_for, vector

NOT_DRAWN = ("sky", "aaatrigger", "clip", "null", "origin", "hint", "skip", "bevel", "nodraw", "black_hidden")
HINTS = (("crate|wood|plank|box", "wood"), ("metal|steel|iron|pipe|vent|duct", "metal"), ("glass|window", "glass"), ("grass", "grass"), ("snow", "snow"),
         ("sand|dirt|mud|ground", "grnd"), ("tile", "tileflr"), ("brick|conc|stone|rock|wall|cstrike", "conc"))
GAMES = ("cstrike", "cstrike_downloads", "czero", "valve", "valve_hd", "dod", "tfc")


def picture(b, at):
    """A picture of 256 colours with its name: (name, size, RGBA or None when only its name is there)."""
    name = b[at:at + 16].split(b"\0")[0].decode("latin1").lower()
    w, h, start = struct.unpack_from("<3I", b, at + 16)
    small, = struct.unpack_from("<I", b, at + 36)
    if not start or not 0 < w <= 4096 or not 0 < h <= 4096 or at + small + w * h // 64 + 2 + 768 > len(b):
        return name, (w, h), None
    pixels = np.frombuffer(b, np.uint8, w * h, at + start).reshape(h, w)
    colours = np.frombuffer(b, np.uint8, 768, at + small + w * h // 64 + 2).reshape(256, 3)
    alpha = np.where(pixels == 255, 0, 255) if name.startswith("{") else np.full((h, w), 255)
    return name, (w, h), np.dstack([colours[pixels], alpha]).astype(np.uint8)


class Wad:
    def __init__(self, path):
        self.path, self.files = path, {}
        with open(path, "rb") as f:
            magic, count, at = struct.unpack("<4s2I", f.read(12))
            if magic != b"WAD3":
                return
            f.seek(at)
            b = f.read(32 * count)
        for i in range(len(b) // 32):
            where, size, _, kind, packed = struct.unpack_from("<3I2B", b, 32 * i)
            if kind in (0x43, 0x40) and not packed:
                self.files[b[32 * i + 16:32 * i + 32].split(b"\0")[0].decode("latin1").lower()] = where, size

    def read(self, name):
        where, size = self.files[name]
        with open(self.path, "rb") as f:
            f.seek(where)
            return picture(f.read(size), 0)[2]


def wads(world, folder):
    """The level's .wad files that are on this computer, then all others put in the folder."""
    wanted = [re.split(r"[\\/]", p)[-1].lower() for p in world.get("wad", "").split(";") if p.strip()]
    places = [folder] if folder else []
    places += [os.path.join(lib, "Half-Life", game) for lib in vtf.libraries() for game in GAMES]
    found = {}
    for place in places:
        for f in sorted(os.listdir(place)) if os.path.isdir(place) else []:
            if f.lower().endswith(".wad") and (f.lower() in wanted or place == folder):
                found.setdefault(f.lower(), os.path.join(place, f))
    return [Wad(found[f]) for f in sorted(found, key=lambda f: wanted.index(f) if f in wanted else 99)]


class Gold:
    def __init__(self, path):
        d = open(path, "rb").read()
        heads = [struct.unpack_from("<2i", d, 4 + 8 * i) for i in range(15)]
        if any(o < 0 or n < 0 or o + n > len(d) for o, n in heads):
            raise SystemExit("this level is not whole: some of its parts would lie past its end")
        if d[heads[0][0]:heads[0][0] + 64].count(b"{") == 0 and b"{" in d[heads[1][0]:heads[1][0] + 64]:
            heads[0], heads[1] = heads[1], heads[0]  # Blue Shift has these two the other way round
        lump = lambda i: d[heads[i][0]:sum(heads[i])]

        def table(i, form):
            b, form = lump(i), np.dtype(form)
            return np.frombuffer(b, form, len(b) // form.itemsize)
        self.entities = entities_of(lump(0).decode("latin1"))
        self.planes = table(1, [("n", "<f4", 3), ("d", "<f4"), ("t", "<i4")])
        self.verts, self.vis, self.light = table(3, "<f4").reshape(-1, 3).astype(float), lump(4), lump(8)
        self.nodes = table(5, [("plane", "<i4"), ("sides", "<i2", 2), ("lo", "<i2", 3), ("hi", "<i2", 3), ("face", "<u2"), ("faces", "<u2")])
        self.texinfo = table(6, [("st", "<f4", (2, 4)), ("tex", "<i4"), ("flags", "<i4")])
        self.faces = table(7, [("plane", "<u2"), ("side", "<u2"), ("edge", "<i4"), ("edges", "<u2"), ("tex", "<u2"), ("styles", "u1", 4), ("light", "<i4")])
        self.leaves = table(10, [("kind", "<i4"), ("seen", "<i4"), ("lo", "<i2", 3), ("hi", "<i2", 3), ("face", "<u2"), ("faces", "<u2"), ("sound", "V4")])
        self.marks, self.edges, self.surfedges = table(11, "<u2"), table(12, "<u2").reshape(-1, 2), table(13, "<i4")
        self.models = table(14, [("lo", "<f4", 3), ("hi", "<f4", 3), ("origin", "<f4", 3), ("heads", "<i4", 4), ("leaves", "<i4"), ("face", "<i4"), ("faces", "<i4")])
        b = lump(2)
        count, = struct.unpack_from("<I", b)
        self.textures = [picture(b, o) if 0 <= o <= len(b) - 40 else ("", (64, 64), None) for o in struct.unpack_from(f"<{count}i", b, 4)]

    def polygon(self, f):
        e = self.surfedges[f["edge"]:f["edge"] + f["edges"]]
        return self.verts[np.where(e >= 0, self.edges[abs(e), 0], self.edges[abs(e), 1])]


def shown(light):
    """Light as that engine has it, 255 for the most, as the PC version's level has it, 128 for full."""
    return 170 * (np.asarray(light, float) / 255) ** 0.8


def convert(path, out, pictures, folder=None):
    """folder: where .wad files may lie. Writes the level to out and its pictures into the folder pictures."""
    s, level, shelf = Gold(path), pcwrite.Level(), Pictures(pictures)
    world = s.entities[0] if s.entities else {}
    level.entities.append({"classname": "worldspawn", "skydome": sky_for(world.get("skyname", "")), "skyterrain": "none", "custom_map": "1"})
    shelves, looks, missing = wads(world, folder), {}, set()

    def look(number):
        """(name, its size in the level) of a picture."""
        if number not in looks:
            name, size, im = s.textures[number]
            if im is None:
                im = next((w.read(name) for w in shelves if name in w.files), None)
            hint = next((h for words, h in HINTS if re.search(words, name)), "")
            if im is None:
                missing.add(name)
                shade = sum(map(ord, name)) % 5 * 9
                looks[number] = shelf.flat(name, (60, 84, 92) if name.startswith("!") else (104 + shade, 100 + shade, 92 + shade), hint), np.maximum(size, 1)
            else:
                size = im.shape[1], im.shape[0]
                looks[number] = shelf.put(name, Image.fromarray(im) if name.startswith("{") else Image.fromarray(im[..., :3]), hint), np.array(size)
        return looks[number]

    def put(i, water=False, kind="wld_lightmap"):
        f = s.faces[i]
        info, corners = s.texinfo[f["tex"]], s.polygon(f)
        name = s.textures[info["tex"]][0]
        if len(corners) < 3 or name.startswith(("!", "*", "water")) != water:
            return []
        n = s.planes[f["plane"]]["n"].astype(float) * (-1 if f["side"] else 1)
        if name.startswith(NOT_DRAWN):
            return [level.face(corners, n, pcwrite.SKY, np.zeros((2, 4)))] if name == "sky" else []
        picture_name, size = look(int(info["tex"]))
        st, lit = info["st"].astype(float), None
        if f["light"] >= 0 and f["styles"][0] != 255 and not info["flags"] & 1:
            axes = st / 16
            at = corners @ axes[:, :3].T + axes[:, 3]
            lo = np.floor(at.min(0) + 1e-4).astype(int)
            w, h = np.ceil(at.max(0) - 1e-4).astype(int) - lo + 1
            if 0 < w * h < 5000 and f["light"] + w * h * 3 <= len(s.light):
                grid = shown(np.frombuffer(s.light, np.uint8, w * h * 3, int(f["light"])).reshape(h, w, 3))
                lit = axes, pcwrite.relight(axes, corners.astype("<f4").astype(float), grid, lo)
        return [level.face(corners, n, picture_name, st * (shelf.sizes[picture_name] / size)[:, None], lit, kind)]

    def hang(kind, first, place=(0, 0, 0), **more):
        if len(level.faces) > first:
            level.entities.append({"classname": kind, "model": f"*{level.model(first)}", "origin": "%.2f %.2f %.2f" % tuple(place), **more})

    ids = range(s.models[0]["face"], s.models[0]["face"] + s.models[0]["faces"])
    made = {i: put(i) for i in ids}
    level.model(0)
    first = len(level.faces)
    for i in ids:
        put(i, True)
    hang("func_illusionary", first)
    ladders = 0
    for e in s.entities:
        name, m = e.get("classname", ""), re.fullmatch(r"\*(\d+)", e.get("model", ""))
        if not m or not 0 < int(m[1]) < len(s.models):
            continue
        box, at = s.models[int(m[1])], vector(e.get("origin", ""))
        if name == "func_ladder":
            ladders += 1
            level.entities.append({"classname": "func_ladder", "model": f"*{level.model(len(level.faces), box['lo'], box['hi'])}", "origin": "%.2f %.2f %.2f" % tuple(at)})
        if name == "trigger_hurt" and float(e.get("dmg", 0) or 0) >= 50:
            level.entities.append({"classname": "trigger_hurt", "model": f"*{level.model(len(level.faces), box['lo'], box['hi'])}", "origin": "%.2f %.2f %.2f" % tuple(at)})
        if not name.startswith(("func_", "momentary_")) or re.search("ladder|buyzone|bomb_target|hostage|escape|vip|friction|monsterclip|mortar|tank|trackchange|grencatch|water", name):
            continue
        mode, shows = e.get("rendermode", "0"), float(e.get("renderamt", 255) or 0)
        if mode in ("1", "2", "5") and shows < 1:
            continue  # it is there, but not seen
        kind = "wld_masked" if mode == "4" else "wld_glass" if mode in ("1", "2", "5") and shows < 250 or e.get("material") == "0" and "break" in name else "wld_lightmap"
        first = len(level.faces)
        for i in range(box["face"], box["face"] + box["faces"]):
            put(i, kind=kind)
        if name.startswith("func_door"):
            way = e.get("angles", f"0 {e.get('angle', 0)} 0")
            hang("func_door_rotating" if "rotating" in name else "func_door", first, at, spawnflags=str(int(e.get("spawnflags", "0") or 0) & 1), angles="0 %g 0" % vector(way)[1],
                 **{k: e[k] for k in ("lip", "distance", "wait") if k in e})
        else:
            hang("func_illusionary" if name == "func_illusionary" or int(e.get("skin", "0") or 0) < 0 else "func_breakable" if "break" in name else "func_wall", first, at)
    defends = ("info_player_start",) if any(e.get("classname") == "info_player_deathmatch" for e in s.entities) and any(
        re.search("bomb|hostage|buyzone|vip|escape|mapparam", e.get("classname", "")) for e in s.entities) else ()
    carry_over(s.entities, level, [(m["lo"], m["hi"]) for m in s.models], defends, ("info_player_deathmatch",))

    if len(s.vis):
        size, rows, starts = (len(s.leaves) - 1 + 7) // 8, b"", {}
        for n in s.nodes:
            pl = s.planes[n["plane"]]
            level.nodes.append((level.plane(pl["n"], pl["d"]), *[int(x) for x in n["sides"]], *[float(x) for x in (*n["lo"], *n["hi"])]))
        for leaf, l in enumerate(s.leaves):
            inside = -1
            if l["kind"] != -2 and 0 <= l["seen"] < len(s.vis) and leaf:
                inside = starts.get(int(l["seen"]), len(rows))
                if inside == len(rows):
                    starts[int(l["seen"])] = inside
                    rows += pcwrite.unpack_rows(s.vis, int(l["seen"]), size)
            mine = sorted({k for i in s.marks[l["face"]:l["face"] + l["faces"]] for k in made.get(int(i), [])})
            level.leaves.append((pcwrite.OPEN_LEAF if inside >= 0 else pcwrite.SOLID_LEAF, inside, *[float(x) for x in (*l["lo"], *l["hi"])], len(level.leaf_faces), len(mine), 0, 0))
            level.leaf_faces += mine
        level.seen = rows
    level.write(out)
    print(f"GoldSrc level: {len(level.faces)} faces, {len(looks)} pictures, {ladders} ladders")
    if missing:
        print(f"{len(missing)} pictures are not in the level nor in a .wad file that is there, so they are plain:", ", ".join(sorted(missing)[:8]))
    if world.get("wad") and missing:
        print("it names these .wad files; they may be put into custom_maps\\textures:", world["wad"])
