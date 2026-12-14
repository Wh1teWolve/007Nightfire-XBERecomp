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
sys.path[:0] = [os.path.join(REPO, "tools", "wheel_icons", "game"), os.path.join(REPO, "tools", "xray"),
                os.path.join(REPO, "tools", "hd_textures")]
import game_icons  # noqa: E402
import make_xray  # noqa: E402

GUN, HOLDER = ("FAMAS", 1309), ("Case", 2036)  # the models' names and vertex counts
# the gun's materials by their number on its mesh; the stand has others
GUN_PICTURES = {27: "Mid_Grey_tile", 28: "FAMAS_All", 29: "Metal_Blue_Tile"}
HOLDER_PICTURES = {0: "HKOICW_Metal", 1: "Metal_Tile_Blight", 2: "Metal_Tile"}
BUTTONS = {"HKOICW_Metal": [(152, 196, 172, 222), (146, 223, 168, 243), (122, 229, 146, 250)]}  # the holder's, which the gun has not
PLAIN = (92, 157)
# the gun's black parts, which show as holes beside the other guns': the handguard, and the stock's underside and butt.
# They become a dark grey, the more so the blacker they are
BODY = "FAMAS_All"
BLACK = {BODY: [(0, 70, 225, 98), (0, 152, 66, 186), (64, 152, 192, 190), (210, 97, 232, 190)],
         "Mid_Grey_tile": [(0, 0, 32, 32)]}
GREY, BLACKNESS = (40, 42, 45), 34.0
# and its blue metal is a dark grey, as the real one's
NEUTRAL, BLUE = (1.03, 1.0, 0.96), {BODY, "Metal_Blue_Tile", "Mid_Grey_tile"}
LIGHTER = 1.5  # than the one on the stand, whose metal is nearly black in a match's light
# where along the barrel its sleeve, its thin part and its muzzle start, with its end, and where they go: a quarter of
# the gun is in front of the carrying handle, as on the real one
BARREL, SHORTER = (0.40, 0.528, 0.931, 1.166), (0.40, 0.477, 0.557, 0.697)

# the stock of the one in hand goes on behind the eye, so that its end never shows: what is behind the first goes back by
# the second
BUTT, LONGER = -0.68, 0.3

# the carrying handle, taller from here up by this much
HANDLE, TALLER = 0.249, 1.4
# the rear sight between its rails: the ring, and two panels under it, on a black plate. The places in its picture,
# two rows of four, with the lit tops of the stock, the round posts and the sight's dark metal
SIGHT = "Sight"  # after the others by name: the first one has the steel's shine
PANEL, GLASS, HOLE, EDGE, TOP, RIDGE, POST, DARK = (0, 0), (1, 0), (0, 1), (1, 1), (2, 0), (2, 1), (3, 0), (3, 1)
SLIDE = "Slide"  # the gun's own picture for the cocking handle, the last of all: the game moves it by itself
# the large bolt painted on the rear rail, its middle as y and z and half its size, goes under a piece of plain metal
# from this box of the picture, which the cocking handle's narrow faces have as well
BOLT, METAL = (0.2987, -0.2123, 0.0275, 0.0215), (231, 12, 247, 27)
CORNER = {(0.395, -0.256): (0.411, -0.256), (0.424, -0.228): (0.424, -0.243)}  # of the rails, at the top rear: y, z
OWN_PICTURES = {}  # by name, those not the game's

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


def picture(files, name, changed=True):
    """A DXT1 texture of the game's by its name: its size, and its levels, the first as the game has it."""
    if name in OWN_PICTURES:
        return OWN_PICTURES[name]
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
            if changed and name in BLUE:
                return w, h, make_xray.levels(finished(image, name, w))
            if name in BUTTONS:
                return w, h, make_xray.levels(plain(image, BUTTONS[name]))
            return w, h, first + make_xray.levels(image)[size:]
    sys.exit(f"the picture {name} was not found")


def finished(image, name, width):
    """As the gun in hand has it, at any size."""
    a = np.asarray(greyer(image, BLACK.get(name, ()), width)).astype(float)
    light = a @ (0.3, 0.55, 0.15)
    warm = np.clip((a[..., 0] - a[..., 2] - 12) / 12, 0, 1)[..., None]  # the cartridge's brass
    a = a * warm + light[..., None] * NEUTRAL * LIGHTER * (1 - warm)
    return Image.fromarray(a.clip(0, 255).round().astype("u1"))


def greyer(image, boxes, width):
    """With the black in the boxes grey, at any size; they are those of a picture that wide."""
    a = np.asarray(image.convert("RGB")).astype(float)
    k = a.shape[1] // width
    for x0, y0, x1, y1 in boxes:
        box = a[y0 * k:y1 * k, x0 * k:x1 * k]
        black = np.clip(1 - box.max(-1, keepdims=True) / BLACKNESS, 0, 1)
        box += np.array(GREY) * black
    return Image.fromarray(a.clip(0, 255).round().astype("u1"))


def flat(corners, uvs, out, cell):
    """A face with a normal of its own, as a Part; out is a way it faces. The game has normals point inwards."""
    p = np.array(corners, float)
    n = np.cross(p[1] - p[0], p[2] - p[0])
    n *= -np.sign(n @ np.array(out, float)) / np.linalg.norm(n)
    tris = np.array([(0, i, i + 1) for i in range(1, len(p) - 1)])
    uvs = (np.array(cell) + 0.03 + 0.94 * np.clip(np.array(uvs, float), 0, 1)) / (4, 2)
    return Part(p, np.repeat(n[None], len(p), 0), uvs, tris, SIGHT)


def raised(shape, back, front, edge, cell, uv=None):
    """What stands out to the rear from one depth to the other: its outline, its sloping edge and its face."""
    shape = np.array(shape, float)
    low, size = shape.min(0), np.ptp(shape, 0)
    middle = low + size / 2
    inner = middle + (shape - middle) * (1 - 2 * edge / size)
    parts = [flat([(x, y, front) for x, y in inner], (uv or (lambda q: (q - low) / size))(inner) * (1, -1) + (0, 1), (0, 0, -1), cell)]
    rings = [[(x, y, z) for x, y in o] for o, z in ((shape, back), (shape, front + edge), (inner, front))]
    for a, b, c in ((rings[0], rings[1], PANEL), (rings[1], rings[2], EDGE)):
        for i in range(len(shape)):
            j = (i + 1) % len(shape)
            face = [a[i], a[j], b[j], b[i]]
            away = np.mean(face, 0)[:2] - middle
            parts.append(flat(face, [(0.2, 0.5), (0.8, 0.5), (0.8, 0.4), (0.2, 0.4)], (*away, -0.01), c))
    return parts


def post(x, z, radius, low, high):
    """An upright round one."""
    parts, n = [], 20
    a = np.arange(n + 1) * 2 * np.pi / n
    for i in range(n):
        corners = [(x + radius * np.sin(b), y, z + radius * np.cos(b)) for b, y in ((a[i], low), (a[i + 1], low), (a[i + 1], high), (a[i], high))]
        u = [i / n, (i + 1) / n, (i + 1) / n, i / n]
        middle = (a[i] + a[i + 1]) / 2
        parts.append(flat(corners, np.c_[u, (1, 1, 0, 0)], (np.sin(middle), 0, np.cos(middle)), POST))
    return parts


def bolt(side, x, y, z, radius):
    """A small round head on the gun's side, dark round its rim."""
    parts, n = [], 16
    a = np.arange(n) * 2 * np.pi / n

    def ring(r, out):
        return np.c_[np.full(n, side * (x + out)), y + r * np.cos(a), z + r * np.sin(a)]

    rims = [ring(radius * 1.35, 0.0004), ring(radius, 0.0006), ring(radius, 0.004), ring(radius * 0.8, 0.005)]
    for k, cell in enumerate((HOLE, DARK, EDGE)):
        for i in range(n):
            j = (i + 1) % n
            away = (rims[k + 1][i] + rims[k + 1][j]) / 2 - (side * x, y, z)
            way = (side, 0, 0) if k == 0 else (side * (k == 2), away[1] / radius, away[2] / radius)
            parts.append(flat([rims[k][i], rims[k][j], rims[k + 1][j], rims[k + 1][i]], [(0.4, 0.4), (0.6, 0.4), (0.6, 0.6), (0.4, 0.6)], way, cell))
    parts.append(flat(rims[3], np.c_[0.5 + 0.4 * np.sin(a), 0.5 - 0.4 * np.cos(a)], (side, 0, 0), DARK))
    return parts


def line(points, width, way, cell=EDGE):
    """A worn edge that catches the light: a thin band down from a line of places."""
    down = np.array(width, float)
    return [flat([a, b, b + down, a + down], [(0.2, 0.5), (0.8, 0.5), (0.8, 0.6), (0.2, 0.6)], way, cell)
            for a, b in zip(np.array(points[:-1], float), np.array(points[1:], float))]


def slide_part(m, piece):
    """The game's cocking handle in one picture, the gun's. Its sides share corners, whose normals are no side's."""
    plain = m.material[piece] != 28
    corners = m.tris[piece].ravel()
    places, normals, uvs = m.places[corners], m.normals[corners].copy(), m.uvs[corners].copy()
    (u0, v0, u1, v1), tiled = METAL, np.repeat(plain, 3)
    size = uvs[tiled].max(0) - uvs[tiled].min(0)
    uvs[tiled] = (np.array((u0, v0)) + (uvs[tiled] - uvs[tiled].min(0)) / size * (u1 - u0, v1 - v0)) / 256
    normals[~tiled] = np.c_[-np.sign(places[~tiled, 0]), np.zeros(((~tiled).sum(), 2))]
    return Part(places, normals, uvs, np.arange(len(corners)).reshape(-1, 3), SLIDE)


def small_parts():
    """What else the real one shows: the round posts in the handle's window, the bolts and the lit edges."""
    parts = post(0.0015, -0.160, 0.0185, 0.246, 0.357) + post(0.0015, 0.284, 0.0185, 0.246, 0.357)
    for side in (-1, 1):
        parts += bolt(side, 0.0335, 0.352, -0.212, 0.0070) + bolt(side, 0.0335, 0.247, -0.243, 0.0045)
        (y, z, high, wide), (u0, v0, u1, v1) = BOLT, METAL
        cover = flat([(side * 0.0338, y + a * high, z + b * wide) for a, b in ((-1, -1), (-1, 1), (1, 1), (1, -1))], np.zeros((4, 2)), (side, 0, 0), PANEL)
        cover.name, cover.uvs = BODY, np.array([(u1, v1), (u0, v1), (u0, v0), (u1, v0)]) / 256
        parts.append(cover)
        # the handguard's ledge, the frame before the stock and the stock's long edge
        parts += line([(side * 0.0695, 0.1845, 0.350), (side * 0.0705, 0.2015, -0.044), (side * 0.0462, 0.2015, -0.180)], (0, -0.0035, 0), (side, 0.3, 0))
        parts += line([(side * 0.0458, 0.140, -0.2655), (side * 0.0458, 0.211, -0.2505), (side * 0.0410, 0.256, -0.2505)], (0, 0, -0.006), (side, 0, 0))
    parts += line([(0.0408, 0.2562, -0.290), (0.0408, 0.2562, -0.483)], (0.0009, -0.0030, 0), (1, 0.5, 0))
    return parts


def sight_parts():
    """The rear sight and the panels, in the gun's own space."""
    side, low, high, back = 0.0245, 0.262, 0.418, -0.232

    def box(x, y0, y1, cut=0.0):
        return [(-x, y0), (-x, y1 - cut), (cut - x, y1), (x - cut, y1), (x, y1 - cut), (x, y0)] if cut else \
            [(-x, y0), (-x, y1), (x, y1), (x, y0)]

    def circle(radius):
        a = np.arange(28) * 2 * np.pi / 28
        return np.c_[np.cos(a), np.sin(a)] * radius + (0, ring_at)

    ring_at, plate, hole = 0.390, -0.243, -0.236
    # the plate behind it all, which fills the space between the rails, and its top
    parts = [flat([(x, y, back) for x, y in box(side, low - 0.02, high)], box(0.5, 0, 1), (0, 0, -1), HOLE),
             flat([(-side, high, back), (side, high, back), (side, high, -0.19), (-side, high, -0.19)], box(0.5, 0, 1), (0, 1, 0), PANEL)]
    for x in (-side, side):  # the rails' inner sides
        outline = [(0.255, -0.256), (0.411, -0.256), (0.424, -0.243), (0.424, -0.19), (0.255, -0.19)]
        parts.append(flat([(x, y, z) for y, z in outline], [(0.5, 0.9 - (y - 0.255) * 4) for y, z in outline], (-x, 0, 0), PANEL))
    parts += raised(box(0.0178, 0.270, 0.302), back, -0.244, 0.0014, PANEL)
    parts += raised(box(0.0178, 0.308, 0.350), back, -0.244, 0.0014, PANEL)
    parts += raised(box(0.0060, 0.352, 0.370), back, plate + 0.002, 0.001, DARK)  # the sight's foot
    # the ring, round the dark glass
    out, rim, inner = circle(0.0185), circle(0.0174), circle(0.0140)
    for i in range(28):
        j = (i + 1) % 28
        away = np.append(np.mean(out[[i, j]], 0) - (0, ring_at), 0)
        uv = [(0.2, 0.5), (0.8, 0.5), (0.8, 0.4), (0.2, 0.4)]
        for a, az, b, bz, way, cell in ((out, back, out, plate, away, DARK), (out, plate, rim, plate - 0.003, away - (0, 0, 0.01), EDGE),
                                        (rim, plate - 0.003, inner, plate - 0.003, (0, 0, -1), DARK),
                                        (inner, plate - 0.003, inner, hole, -away, HOLE)):
            parts.append(flat([(*a[i], az), (*a[j], az), (*b[j], bz), (*b[i], bz)], uv, way, cell))
    parts.append(flat([(x, y, hole) for x, y in inner], (inner - (0, ring_at)) / 0.028 * (1, -1) + 0.5, (0, 0, -1), GLASS))
    return parts


def lit_tops(parts):
    """The stock's top and the ridge before it, off the metal's picture and on their own lighter ones."""
    out = []
    for p in parts:
        corners, up = p.places[p.tris], -p.normals[p.tris].mean(1)[:, 1]
        z = corners[..., 2]
        ridge = (up > 0.25) & (z.min(1) > -0.295) & (z.max(1) < -0.245) & (corners[..., 1].min(1) > 0.25) & (np.abs(corners[..., 0]).max(1) < 0.042)
        ridge &= np.ptp(corners[..., 0], 1) > 0.05
        top = (up > 0.6) & (z.max(1) < -0.26) & (corners[..., 1].min(1) > 0.15) & ~ridge
        # the ridge's slope to the rear is in its own shadow, and its ends are no holes
        away = -p.normals[p.tris].mean(1)
        shadow = ridge & (away[:, 2] < -0.5)
        ends = (np.abs(away[:, 0]) > 0.7) & (away[:, 1] > 0.2) & (z.min(1) > -0.295) & (z.max(1) < -0.245) & (corners[..., 1].min(1) > 0.25)
        ridge &= ~shadow
        top &= ~ends
        for own, cell in ((top, TOP), (ridge, RIDGE), (shadow, HOLE), (ends, PANEL), (~(top | ridge | shadow | ends), None)):
            if not own.any():
                continue
            q = Part(p.places, p.normals, p.uvs, p.tris[own], p.name if cell is None else SIGHT)
            if cell is not None:
                u = np.c_[(q.places[:, 0] + 0.06) / 0.12, (-0.26 - q.places[:, 2]) / 0.5]
                q.uvs = (np.array(cell) + 0.03 + 0.94 * np.clip(u, 0, 1)) / (4, 2)
            out.append(q)
    return out


def sight_picture():
    """What they are painted with, in four quarters: the panels' metal, the glass, the black behind and the worn edges."""
    n = 128
    y, x = np.mgrid[0:n, 0:n] / (n - 1)
    grain = np.random.default_rng(7).normal(0, 1.2, (n, n))
    panel = 33 + 7 * (1 - y) + grain - 10 * np.clip(0.06 - np.minimum.reduce([x, y, 1 - x, 1 - y]), 0, 1) / 0.06
    r = np.hypot(x - 0.5, y - 0.5) * 2
    glass = 9 + 26 * np.clip(1 - np.hypot(x - 0.58, y - 0.62) * 3.4, 0, 1) + 14 * np.clip(1 - np.abs(r - 0.62) * 14, 0, 1) * np.clip(y * 1.6 - 0.3, 0, 1)
    quarters = np.block([[panel, glass], [np.full((n, n), 7.0) + grain * 0.3, 56 + grain]])
    # a soft light along the middle, less so to the rear
    top = 74 + 62 * np.exp(-((x - 0.66) / 0.34) ** 2) * (1 - 0.5 * y) + grain
    round_post = 13 + 34 * np.clip(1 - np.abs((x * 4 % 1) - 0.5) * 3.2, 0, 1) ** 2 * (0.45 + 0.55 * y) + grain * 0.5
    dark = 28 + 12 * (1 - y) + grain
    quarters *= 1.35  # with the gun's metal (LIGHTER); the lit tops are light enough
    quarters = np.block([quarters, np.block([[top, round_post], [np.full((n, n), 98.0) - 24 * y + grain, dark]])])
    image = (quarters[..., None] * NEUTRAL).clip(0, 255).round().astype("u1")
    return 4 * n, 2 * n, make_xray.levels(Image.fromarray(image))


def sharper(files, folder):
    """The HD pack knows a picture by its bytes: those changed here get the pack's picture with the same change."""
    import make_pack
    import textures

    def stem(w, h, levels):
        return os.path.join(folder, textures.Texture(textures.DXT1, w, h, levels[:w * h // 2], None, "", False, False).stem + ".dds")

    for name in BLUE:
        theirs = stem(*picture(files, name, False))
        if not os.path.exists(theirs):
            continue
        w, h, levels = picture(files, name)
        big = np.array(Image.open(theirs).convert("RGBA"))
        big[..., :3] = np.asarray(finished(Image.fromarray(big[..., :3]), name, w))
        with open(stem(w, h, levels), "wb") as f:
            f.write(make_pack.dds(big))
        print("written to", stem(w, h, levels))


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
    """The gun off its stand, in its own space: what is fixed, the magazine and the cocking handle."""
    places = m.places.copy()
    own = places[:, 2] > BARREL[0]
    places[own, 2] = np.interp(places[own, 2], BARREL, SHORTER)
    # the ridge before the stock is wider
    behind = (places[:, 1] > 0.2555) & (np.abs(places[:, 0]) < 0.041) & (np.abs(places[:, 2] + 0.270) < 0.003)
    places[behind, 2] -= 0.014
    fixed, magazine, slide = [], [], []
    for piece in m.pieces():
        if not set(m.material[piece]) <= set(GUN_PICTURES):
            continue
        low, high = (f(m.places[m.tris[piece].ravel(), 1]) for f in (np.min, np.max))
        own = np.unique(m.tris[piece])
        if high > 0.36:  # the carrying handle
            places[own, 1] += np.maximum(places[own, 1] - HANDLE, 0) * (TALLER - 1)
            for (y0, z0), to in CORNER.items():
                places[own[np.hypot(places[own, 1] - y0, places[own, 2] - z0) < 0.002], 1:] = to
            # without what closed it at the rear, where the sight goes
            x, y, z = (m.places[m.tris[piece]][..., i] for i in range(3))
            piece = piece[~((np.ptp(x, 1) > 0.04) & (np.abs(x).max(1) < 0.025) & (z.max(1) < -0.2))]
        if 0.3 < high < 0.35 and low > 0.24:
            slide.append(slide_part(m, piece))
            continue
        for number, name in GUN_PICTURES.items():
            own = piece[m.material[piece] == number]
            if len(own):
                (magazine if low < 0 else fixed).append(Part(places, m.normals, m.uvs, m.tris[own], name))
    return fixed, magazine, slide


def grip_parts(m):
    """The AIMS-20's grip and the guard round its trigger, in its own space, with what they hang from: it goes up into
    the FAMAS, which is wider, so that nothing shows between the two."""
    corners = m.places[m.tris]
    x, y, z = np.abs(corners[..., 0]).max(1), corners[..., 1].max(1), corners[..., 2]
    own = (y < 0.06) & (z.min(1) > -0.235) & (z.max(1) < 0.13)
    own |= (x < 0.0245) & (y < 0.115) & (z.min(1) > -0.235) & (z.max(1) < 0.25) & (m.material < 2)
    places = m.places.copy()
    places[:, 1] = np.minimum(places[:, 1], 0.08)  # not out of its top
    # the guard's front, which stood a little before its sides, closes them
    front = np.unique(m.tris[own & (m.material == 2)])
    front = front[(m.places[front, 2] > 0.1) & (np.abs(m.places[front, 0]) < 0.0175)]
    places[front] = np.c_[np.sign(places[front, 0]) * 0.0185, np.where(places[front, 1] > -0.02, 0.05, places[front, 1]), np.full(len(front), 0.111)]
    return [Part(places, m.normals, m.uvs, m.tris[own & (m.material == n)], name) for n, name in HOLDER_PICTURES.items()
            if (own & (m.material == n)).any()]


def find(assets):
    game_icons.CACHE = os.path.join(REPO, ".local", "famas")
    game_icons.MODELS = {"gun": (*GUN, 1, (), 0), "holder": (*HOLDER, 1, (), 0)}
    found = game_icons.find_models(assets)
    if len(found) < 2:
        sys.exit("the game's archives are not complete")
    return [(open(found[k][0], "rb").read(), found[k][1]) for k in ("gun", "holder")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "xray"))
    ap.add_argument("--hd", metavar="DIR", help="the HD texture pack's folder, which gets the changed pictures too")
    args = ap.parse_args()
    (gun_file, gun_at), (holder_file, holder_at) = find(args.assets)
    files = [gun_file, holder_file]
    if args.hd:
        sharper(files, args.hd)
    fixed, magazine, slide = gun_parts(Mesh(gun_file, gun_at))
    OWN_PICTURES[SIGHT] = sight_picture()
    OWN_PICTURES[SLIDE] = picture(files, BODY)
    fixed = lit_tops(fixed) + sight_parts() + small_parts() + slide
    grip = grip_parts(Mesh(holder_file, holder_at))
    whole = [p.moved(SCALE, TILT, MOVE) for p in fixed] + grip
    held = [p.moved(1, 0, (0, 0, 0)) for p in fixed]
    for p in held:
        p.places[p.places[:, 2] < BUTT, 2] -= LONGER
    held = [p.moved(SCALE, TILT, MOVE) for p in held] + grip
    loaded = [p.moved(SCALE, TILT, MOVE) for p in magazine]
    in_hand = [p.moved(1, 0, np.negative(MAGAZINE)).moved(1, MAGAZINE_TILT, (0, 0, 0)) for p in loaded]
    others = [p.moved(OTHERS, -TILT, OTHERS_MOVE) for p in whole + loaded]
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "famas.pcg"), "wb") as f:
        f.write(b"PCG3" + model(held, files) + model(in_hand, files) + model(others, files))
        # the cocking handle by itself: the game leaves out the last group of the first one, and moves this
        f.write(model([p.moved(SCALE, TILT, MOVE) for p in slide], files))
    print("written to", os.path.join(args.out, "famas.pcg"))


if __name__ == "__main__":
    main()
