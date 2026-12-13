"""Makes the FAMAS one can carry from your own copy of the game.

    python tools/famas/make_famas.py [--assets DIR] [--out DIR]

The game has the FAMAS only as a gun on a stand in its matches. This takes it off the stand, shortens its barrel to the
real one's, gives it the grip and the trigger guard of the AIMS-20, whose arms and animations it is held with, and
writes it to resources/xray/famas.pcg, where nightfire.exe looks for it (src/game/pc_guns.cpp). It is the game's
art: it stays out of git, and only your own build has it. Needs what tools/wheel_icons/game does to unpack the game.
"""
import argparse
import os
import re
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [os.path.join(REPO, "tools", "wheel_icons", "game"), os.path.join(REPO, "tools", "xray")]
import game_icons  # noqa: E402
import make_xray  # noqa: E402

GUN, HOLDER = ("FAMAS", 1309), ("Case", 2036)  # the models' names and vertex counts
# the gun's materials by their number on its mesh; the stand has others
GUN_PICTURES = {27: "Mid_Grey_tile", 28: "FAMAS_All", 29: "Metal_Blue_Tile"}
HOLDER_PICTURES = {0: "HKOICW_Metal", 1: "Metal_Tile_Blight", 2: "Metal_Tile"}
BUTTONS = {"HKOICW_Metal": [(152, 196, 172, 222), (146, 223, 168, 243), (122, 229, 146, 250)]}  # the holder's, which the gun has not
PLAIN = (92, 157)
# where along the barrel its sleeve, its thin part and its muzzle start, with its end, and where they go: a quarter of
# the gun is in front of the carrying handle, as on the real one
BARREL, SHORTER = (0.40, 0.528, 0.931, 1.166), (0.40, 0.477, 0.557, 0.697)

# from the gun's space to the AIMS-20's, whose barrel points up by this much
TILT = 8.5
SCALE = 1.05
MOVE = (0.0, -0.155, 0.0)
MAGAZINE = (-0.001, -0.148, -0.551)  # where the AIMS-20's magazine is in that space
MAGAZINE_TILT = 0.0
# and to the size and place in others' hands
OTHERS, OTHERS_MOVE = 0.455, (0.0, -0.015, -0.004)


def turned(p, degrees):
    """About x, the muzzle up."""
    a = np.radians(degrees)
    return p @ np.array([[1, 0, 0], [0, np.cos(a), np.sin(a)], [0, -np.sin(a), np.cos(a)]]).T


def unpack_normals(n):
    n = n.astype(np.int64)

    def part(v, bits):
        return np.where(v >= 1 << (bits - 1), v - (1 << bits), v) / ((1 << (bits - 1)) - 1)

    return np.c_[part(n & 0x7FF, 11), part(n >> 11 & 0x7FF, 11), part(n >> 22 & 0x3FF, 10)]


def pack_normals(n):
    n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)

    def part(v, bits):
        return (np.round(v * ((1 << (bits - 1)) - 1)).astype(int) & ((1 << bits) - 1)).astype(np.uint64)

    return (part(n[:, 0], 11) | part(n[:, 1], 11) << np.uint64(11) | part(n[:, 2], 10) << np.uint64(22)).astype("<u4")


class Mesh:
    """Of an unpacked file: places, normals and uvs by vertex, triangles and the number of each one's material."""

    def __init__(self, b, o):
        nv, ni, groups = struct.unpack_from("<3I", b, o + 8)
        raw = np.frombuffer(b, "<u4", nv * 7, o + 0x60).reshape(-1, 7)
        self.places = raw[:, :3].copy().view("<f4").astype(float)
        self.normals = unpack_normals(raw[:, 3])
        self.uvs = raw[:, 5:].copy().view("<f4").astype(float)
        strip = np.frombuffer(b, "<u2", ni, o + 0x60 + nv * 28 + 3).astype(int)
        table, p = o + 0x60 + nv * 28 + 6 + ni * 2, 0
        tris, material = [], []
        for g in range(groups):
            number, _, count = struct.unpack_from("<HHI", b, table + 12 * g)
            s = strip[p:p + count + 2]
            p += count + 2
            for k in range(count):
                t = s[k:k + 3]
                if len(set(t)) == 3:
                    tris.append(t if k % 2 == 0 else t[[1, 0, 2]])
                    material.append(number)
        self.tris, self.material = np.array(tris), np.array(material)

    def pieces(self):
        """Triangles that share places, as lists of their numbers."""
        weld = np.unique(self.places.round(4), axis=0, return_inverse=True)[1].ravel()
        group = list(range(weld.max() + 1))

        def root(i):
            while group[i] != i:
                i = group[i]
            return i

        for t in self.tris:
            for v in t[1:]:
                group[root(weld[v])] = root(weld[t[0]])
        of = np.array([root(weld[t[0]]) for t in self.tris])
        return [np.flatnonzero(of == k) for k in np.unique(of)]


def picture(files, name):
    """A DXT1 texture of the game's by its name: its size, and its levels, the first as the game has it."""
    for b in files:
        for m in re.finditer(b"KXT\x06", b):
            o = m.start()
            if b[o + 0x34:o + 0x54].split(b"\0")[0] != name.encode():
                continue
            w, h = struct.unpack_from("<2I", b, o + 12)
            size = w * h // 2
            first = b[o + 88:o + 88 + size]
            blocks = np.frombuffer(first, np.dtype([("c", "<u2", 2), ("i", "<u4")])).reshape(h // 4, w // 4)
            c = make_xray.from565(blocks["c"].astype(int))
            four = blocks["c"][..., 0] > blocks["c"][..., 1]
            mix = np.where(four[..., None], (2 * c[..., 0, :] + c[..., 1, :]) / 3, c.mean(-2))
            last = np.where(four[..., None], (c[..., 0, :] + 2 * c[..., 1, :]) / 3, 0)
            colours = np.stack([c[..., 0, :], c[..., 1, :], mix, last], -2)
            at = blocks["i"][..., None] >> (2 * np.arange(16, dtype=np.uint32)) & 3
            pixels = np.take_along_axis(colours, at[..., None].astype(int), -2).reshape(h // 4, w // 4, 4, 4, 3)
            image = Image.fromarray(pixels.transpose(0, 2, 1, 3, 4).reshape(h, w, 3).round().astype("u1"))
            if name in BUTTONS:
                return w, h, make_xray.levels(plain(image, BUTTONS[name]))
            return w, h, first + make_xray.levels(image)[size:]
    sys.exit(f"the picture {name} was not found")


def plain(image, boxes):
    """With the boxes painted over, with the plain metal above them."""
    a = np.asarray(image).copy()
    for x0, y0, x1, y1 in boxes:
        a[y0:y1, x0:x1] = a[PLAIN[1]:PLAIN[1] + y1 - y0, PLAIN[0]:PLAIN[0] + x1 - x0]
    return Image.fromarray(a)


def strip_of(tris):
    """One strip of separate triangles, each where the strip's winding is even."""
    out = []
    for t in tris:
        t = [int(v) for v in t]
        if out:
            out += [out[-1], t[0]]
            if len(out) % 2:
                out.append(t[0])
        out += t
    return out


class Part:
    """Triangles of one picture with their own vertices."""

    def __init__(self, places, normals, uvs, tris, name):
        used, t = np.unique(tris, return_inverse=True)
        self.places, self.normals, self.uvs, self.tris = places[used], normals[used], uvs[used], t.reshape(-1, 3)
        self.name = name

    def moved(self, scale, tilt, move):
        out = object.__new__(Part)
        out.places = turned(self.places * scale, tilt) + np.array(move)
        out.normals = turned(self.normals, tilt)
        out.uvs, out.tris, out.name = self.uvs, self.tris, self.name
        return out


def model(parts, files):
    """A mesh as the game draws its own, then its pictures, one a group."""
    names = sorted({p.name for p in parts})
    vertices, strips, count = [], [], 0
    for name in names:
        tris = []
        for p in parts:
            if p.name != name:
                continue
            v = np.zeros((len(p.places), 7), "<u4")
            v[:, :3] = p.places.astype("<f4").view("<u4")
            v[:, 3], v[:, 4], v[:, 5:] = pack_normals(p.normals), 0xFFFFFFFF, p.uvs.astype("<f4").view("<u4")
            vertices.append(v)
            # an even triangle of a strip faces along its normals
            a, b, c = (p.places[p.tris[:, i]] for i in range(3))
            away = (np.cross(b - a, c - a) * p.normals[p.tris].sum(1)).sum(1) < 0
            t = p.tris.copy()
            t[away] = t[away][:, [0, 2, 1]]
            tris += (t + count).tolist()
            count += len(p.places)
        strips.append(strip_of(tris))
    indices = [i for s in strips for i in s]
    mesh = struct.pack("<8I", 0x0645584B, 0, count, len(indices), len(strips), 0, 0, 0).ljust(0x60, b"\0")
    mesh += np.concatenate(vertices).tobytes() + b"\0" + np.array(indices, "<u2").tobytes() + b"\0" * 3
    for i, s in enumerate(strips):
        mesh += struct.pack("<HHII", 0, 0xFFFF, len(s) - 2, 0x1E0 if i else 0x007B01E0)
    out = struct.pack("<I", len(mesh)) + mesh + struct.pack("<I", len(names))
    for name in names:
        w, h, levels = picture(files, name)
        out += struct.pack("<III", w, h, len(levels)) + levels
    return out


def gun_parts(m):
    """The gun off its stand, in its own space: what is fixed, and the magazine."""
    places = m.places.copy()
    own = places[:, 2] > BARREL[0]
    places[own, 2] = np.interp(places[own, 2], BARREL, SHORTER)
    fixed, magazine = [], []
    for piece in m.pieces():
        if not set(m.material[piece]) <= set(GUN_PICTURES):
            continue
        low = m.places[m.tris[piece].ravel(), 1].min()
        for number, name in GUN_PICTURES.items():
            own = piece[m.material[piece] == number]
            if len(own):
                (magazine if low < 0 else fixed).append(Part(places, m.normals, m.uvs, m.tris[own], name))
    return fixed, magazine


def grip_parts(m):
    """The AIMS-20's grip and the guard round its trigger, in its own space."""
    corners = m.places[m.tris]
    own = (corners[..., 1].max(1) < 0.06) & (corners[..., 2].min(1) > -0.235) & (corners[..., 2].max(1) < 0.13)
    return [Part(m.places, m.normals, m.uvs, m.tris[own & (m.material == n)], name) for n, name in HOLDER_PICTURES.items()
            if (own & (m.material == n)).any()]


def find(assets):
    game_icons.CACHE = os.path.join(REPO, "out", "famas")
    game_icons.MODELS = {"gun": (*GUN, 1, (), 0), "holder": (*HOLDER, 1, (), 0)}
    found = game_icons.find_models(assets)
    if len(found) < 2:
        sys.exit("the game's archives are not complete")
    return [(open(found[k][0], "rb").read(), found[k][1]) for k in ("gun", "holder")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "xray"))
    args = ap.parse_args()
    (gun_file, gun_at), (holder_file, holder_at) = find(args.assets)
    files = [gun_file, holder_file]
    fixed, magazine = gun_parts(Mesh(gun_file, gun_at))
    held = [p.moved(SCALE, TILT, MOVE) for p in fixed] + grip_parts(Mesh(holder_file, holder_at))
    loaded = [p.moved(SCALE, TILT, MOVE) for p in magazine]
    in_hand = [p.moved(1, 0, np.negative(MAGAZINE)).moved(1, MAGAZINE_TILT, (0, 0, 0)) for p in loaded]
    others = [p.moved(OTHERS, -TILT, OTHERS_MOVE) for p in held + loaded]
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "famas.pcg"), "wb") as f:
        f.write(b"PCG3" + model(held, files) + model(in_hand, files) + model(others, files))
    print("written to", os.path.join(args.out, "famas.pcg"))


if __name__ == "__main__":
    main()
