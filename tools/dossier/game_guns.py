"""The guns of the game's own files, in others' hands, with their pictures: for the dossier's pictures.

The unpacked files are records one after another, each a u32 of its size (low 24 bits) and kind (high 8) and then its
body: 0x10 a list of the pictures the next model uses (12 bytes each: a flag, a byte, width - 1, height - 1, ...),
0x18 a picture ("KXT"), 0x0D a model ("KXE"). A model's group of triangles names a picture by its place in the list.
Pictures a file has already given an earlier model are not given again, so the pictures after a list are only the
ones it has not had yet: the others are found by name further back in the same file.
"""
import json
import os
import re
import struct
import subprocess

import numpy as np

import game_icons
import make_famas
import make_xray
import render

# name, vertices, and the pictures of the list a file has given before, by their place in it (a picture's name)
MODELS = {
    "Ppk_3rd_LOD0": (719, {}),
    "Handgun_3rd_LOD0": (844, {}),
    "Goldengun_3rd_LOD0": (1355, {}),
    "Glock_3rd_LOD0": (508, {}),
    "Deagle_silver_3rd_LOD0": (577, {}),
    "Deagle_3rd_LOD0": (569, {}),
    "Mp5k_3rd_LOD0": (1069, {}),
    "Smg_3rd_LOD0": (1072, {}),
    "Rifle_3rd_LOD0": (909, {}),
    "Hkoicw_3rd_LOD0": (1192, {}),
    "Spas12_3rd_LOD0": (992, {}),
    "L96a1_white_3rd_LOD0": (948, {1: "Metal_Tile", 2: "Metal_Bullets", 3: "Metal_Dark_sheen"}),
    "Sniper_3rd_LOD0": (912, {}),
    "Grenade_launcher_3rd_LOD0": (1291, {}),
    "Launcher": (1429, {1: "Plastic_Dark_Diamond", 4: "Metal_TileRib", 6: "Holes_Black", 7: "Plastic_Sight", 9: "RL_New"}),  # the AT-420 Sentinel, first person: the game has no other
    "Rlaunch_3rd_LOD0": (1243, {}),
    "Beamlaser_3rd_LOD0": (2148, {2: "Metal_Tile_Sil1", 8: "Metal_Dark_sheen", 11: "Foregrip"}),
}
PICTURE, LIST = 0x18, 0x10


def unpacked(assets, cache):
    """Every unpacked file that holds one of MODELS, unpacked once and kept in cache: {model: [(path, offset)]}."""
    manifest = os.path.join(cache, "guns.json")
    if os.path.exists(manifest):
        found = json.load(open(manifest))
        if set(found) >= set(MODELS) and all(os.path.exists(p) for places in found.values() for p, _ in places):
            return found
    game_icons.CACHE = cache
    os.makedirs(cache, exist_ok=True)
    game_icons.make_blob(os.path.join(assets, "default.xbe"))
    exe = game_icons.build_unpacker()
    found = {name: [] for name in MODELS}
    for part in range(3):
        archive = os.path.join(assets, "eurocom", "filesys.d%02d" % part)
        if not os.path.exists(archive):
            break
        print("unpacking", os.path.basename(archive), flush=True)
        lines = []
        with open(archive, "rb") as f:
            at = 0
            while True:
                head = f.read(0x800)
                if len(head) < 12:
                    break
                if head[:4] == b"KXC\x04" and head[8:11] == b"EDL":
                    lines.append(f"{archive} {at} {os.path.join(cache, 'g%02d_%08x.bin' % (part, at))}\n")
                at += 0x800
        listing = os.path.join(cache, "list.txt")
        open(listing, "w").writelines(lines)
        out = subprocess.run([exe, cache, listing], capture_output=True, text=True, check=True).stdout
        for line in out.splitlines():
            path, keep = line.split()[0], False
            for o, name, nv in game_icons.records(open(path, "rb").read()):
                if MODELS.get(name, (None,))[0] == nv:
                    found[name].append((path, o))
                    keep = True
            if not keep:
                os.remove(path)
    missing = [k for k, v in found.items() if not v]
    if missing:
        print("not found:", ", ".join(missing))
    json.dump(found, open(manifest, "w"), indent=1)
    return found


def name_of(b, o):
    return b[o + 0x34:o + 0x54].split(b"\0")[0].decode("latin1")


def size_of(b, o):
    return struct.unpack_from("<2I", b, o + 12)


def texels(b, o):
    """A picture as float RGB: DXT1, or A8R8G8B8 in the console's order."""
    w, h = size_of(b, o)
    if b[o + 0x14] == 8:
        y, x = np.mgrid[:h, :w]
        at = sum((x >> i & 1) << 2 * i | (y >> i & 1) << 2 * i + 1 for i in range(max(w, h).bit_length()))
        return np.frombuffer(b, "u1", w * h * 4, o + 88).reshape(-1, 4)[at.ravel()].reshape(h, w, 4)[..., 2::-1].astype(float)
    dds = b"DDS " + struct.pack("<7I44x", 124, 0x81007, h, w, w * h // 2, 0, 1)
    dds += struct.pack("<II4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    from PIL import Image
    import io
    return np.asarray(Image.open(io.BytesIO(dds + b[o + 88:o + 88 + w * h // 2])).convert("RGB")).astype(float)


def picture_list(b, at):
    """The list before the model at `at`: each place's size, and the pictures given after it."""
    lo = max(0, at - 0x200000)
    tags = [(lo + m.start(), m.group()) for m in re.finditer(rb"KX[A-Z]\x06|[\x10-\xff]\x00\x00\x10", b[lo:at])]
    given = []
    for o, tag in reversed(tags):
        if tag.startswith(b"KXT"):
            given.append(o)
        elif tag.startswith(b"KX"):
            return None
        elif (b[o] - 4) % 12 == 0 and b[o] >= 16 and b[o + 10:o + 12] == b"\x01\x00":
            sizes = [tuple(v + 1 for v in struct.unpack_from("<HH", b, o + 6 + 12 * i)) for i in range((b[o] - 4) // 12)]
            return sizes, given[::-1]
    return None


def model(found, name, flash_free=True):
    """A game model as render.Model, from the file that gives the most of its pictures itself."""
    best = None
    for path, at in found[name]:
        b = open(path, "rb").read()
        listed = picture_list(b, at)
        if listed and (best is None or len(listed[1]) > len(best[2][1])):
            best = (b, at, listed)
    b, at, (sizes, given) = best
    hints = MODELS[name][1]
    mesh = make_famas.Mesh(b, at)
    used = set(np.unique(mesh.material).tolist())
    pictures = {}
    # each picture given goes to the next place of its size, past those given before (hints) and those no triangle
    # uses (the flashes' at the muzzle); a picture the list gives another size goes to the next place it uses
    given = [o for o in given if name_of(b, o) not in hints.values()]
    if len(given) == len(sizes):
        places = dict(enumerate(given))
    else:
        free, places = [s for s in sorted(used) if s not in hints and s < len(sizes)], {}
        for o in given:
            fits = [s for s in free if sizes[s] == size_of(b, o)]
            if fits or free:
                places[(fits or free)[0]] = o
                free = free[free.index((fits or free)[0]) + 1:]
    for slot, wanted in hints.items():
        # in the same file before the model, or failing that in another
        for other in [b, *(open(p, "rb").read() for p in {p for p, _ in found[name]})]:
            earlier = [m.start() for m in re.finditer(rb"KXT\x06", other[:at] if other is b else other)
                       if name_of(other, m.start()) == wanted]
            fits = [o for o in earlier if size_of(other, o) == sizes[slot]]
            if fits or earlier:
                places[slot] = (other, (fits or earlier)[-1])
                break
    places = {k: v if isinstance(v, tuple) else (b, v) for k, v in places.items()}
    for slot in sorted(used):
        if slot in places:
            pictures[slot] = texels(*places[slot])
        else:
            print(f"  {name}: no picture for place {slot} ({sizes[slot] if slot < len(sizes) else '?'})")
            pictures[slot] = np.full((4, 4, 3), 70.0)
    names = {slot: name_of(*places[slot]) for slot in sorted(places) if slot in used}
    p, n = mesh.places, -mesh.normals  # the game's normals point into its models
    # its length along x, its left side towards the eye
    return render.Model(np.c_[-p[:, 2], p[:, 1], p[:, 0]], np.c_[-n[:, 2], n[:, 1], n[:, 0]], mesh.uvs, mesh.tris,
                        mesh.material, pictures), names


def pc_model(path, which, parts=None):
    """A model of a .pcg (by its place among them), with its pictures; of its groups only the parts named, if any."""
    b = open(path, "rb").read()
    o = [m.start() for m in re.finditer(struct.pack("<I", 0x0645584B), b)][which]
    size = struct.unpack_from("<I", b, o - 4)[0]
    nv, ni, groups = struct.unpack_from("<3I", b, o + 8)
    raw = np.frombuffer(b, "<u4", nv * 7, o + 0x60).reshape(-1, 7)
    places = raw[:, :3].copy().view("<f4").astype(float)
    normals = -make_famas.unpack_normals(raw[:, 3])
    uvs = raw[:, 5:].copy().view("<f4").astype(float)
    strip = np.frombuffer(b, "<u2", ni, o + 0x60 + nv * 28 + 1).astype(int)
    table, p = o + size - 12 * groups, 0
    tris, material = [], []
    for g in range(groups):
        count = struct.unpack_from("<I", b, table + 12 * g + 4)[0]
        s = strip[p:p + count + 2]
        p += count + 2
        for k in range(count):
            if len({*s[k:k + 3]}) == 3 and (parts is None or g in parts):
                tris.append(s[k:k + 3])
                material.append(g)
    at, pictures = o + size + 4, {}
    for i in range(struct.unpack_from("<I", b, o + size)[0]):
        w, h, n = struct.unpack_from("<3I", b, at)
        pictures[i] = texels_of_dxt(w, h, b[at + 12:at + 12 + n])
        at += 12 + n
    return render.Model(np.c_[-places[:, 2], places[:, 1], -places[:, 0]],
                        np.c_[-normals[:, 2], normals[:, 1], -normals[:, 0]], uvs, np.array(tris), np.array(material),
                        pictures)


def texels_of_dxt(w, h, data):
    fake = bytearray(88) + data
    struct.pack_into("<2I", fake, 12, w, h)
    return texels(bytes(fake), 0)
