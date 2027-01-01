"""Bond's combat suit with its straps, rings, buckles and pockets as shapes instead of paint: the console's own body, to the
last triangle, and the gear worn over it, for the missions' mesh and the one of the multiplayer levels.

    python tools/combat_suit/make_suit.py [--assets DIR] [--out DIR] [--hd DIR]

Reads the levels from the game's archives in the assets folder and the suit's two pictures from the HD textures where they
are made (tools/hd_textures), else the game's own. Writes bond_combat.mission.xrm and bond_combat_match.rounded.xrm to OUT,
the game's xray folder. They hold the game's art: they stay out of git, and only your own copy has them."""
import argparse
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
sys.path[:0] = [str(HERE), str(TOOLS / "pc_content"), str(TOOLS / "mission_skins"), str(TOOLS / "hd_textures")]
import carried  # noqa: E402
import characters  # noqa: E402
import models  # noqa: E402
import shapes  # noqa: E402
from cloth import STRIPS, WIDE, Cloth, Gear  # noqa: E402
from mission_pictures import from_archives, items, textures  # noqa: E402
from shapes import pad, rect, run, slab, web  # noqa: E402
from stance import STANCE  # noqa: E402

MADE_AS = 1  # goes up when the suit is made otherwise, so the setup makes it again

MISSION, ITEM, VERTICES = "07000001.bin", "01000092", 1438
MATCH, MATCH_NAME = "07000023.bin", b"Mp_bond_combat\0"
USE = 11  # kRounded in src/game/xray.cpp
WORN = 0x100  # kWorn there: a group drawn apart, with bones of its own
VEST, TROUSERS = 4, 5  # the mesh's groups
PICTURES = {VEST: "newcombatvest", TROUSERS: "bond_combat_newpant"}

# Where a strap's own paint goes in the gear's picture: row, height, column, axis of its length, start, whether it goes round;
# then its middle, its length and the stretches of it without metal
STRAPS = {
    "band": (680, 58, 0, 0, 0, True, 607.5, 1024, ((0, 58), (246, 444), (642, 785), (990, 1024))),
    104: (746, 48, 10, 1, 140, False, 104, 470, ((190, 224), (312, 396), (484, 532))),
    588: (746, 48, 520, 1, 140, False, 588, 470, ((190, 224), (312, 396), (484, 532))),
    "chest": (802, 68, 10, 0, 118, False, 212, 456, ((156, 186), (424, 536))),
    848: (812, 48, 520, 1, 140, False, 848, 470, ((190, 224), (318, 500))),
}
LEFT_POCKET = (146, 256, 334, 536)  # its ribs and rim stay painted: only its flap and clasp are made


def vest(cloth, gear):
    def ring(points, w, h, r=16):
        return run(points, w, h, True, r=r)

    for x in (104, 588, 848):
        low = x < 800
        cloth.strap(gear, [(x, 150), (x, 600 if low else 548)], 48, 4, 0 if low else 6, 54, STRAPS[x][:6])
    cloth.removed.append(np.array([[(x - 30, 96), (x + 30, 96), (x + 30, 160)] for x in (104, 588, 848)]
                                  + [[(x - 30, 96), (x + 30, 160), (x - 30, 160)] for x in (104, 588, 848)], float))
    cloth.strap(gear, [(0, 608), (1024, 608)], 56, 6, 1.5, 60, STRAPS["band"][:6])
    cloth.strap(gear, [(118, 210), (572, 210)], 50, 2.4, 0.8, 74, STRAPS["chest"][:6])
    for x0, x1 in ((66, 151), (540, 626), (806, 892)):  # rings and hooks at the shoulders
        cloth.piece(gear, ring([(x0, 103), (x1, 103), (x1, 169), (x0, 169)], 13, 9), 7)
        hook = [(x0 + 9, 230), (x0 + 1, 242), (x0 + 1, 264), (x0 + 14, 281), (x1 - 16, 281), (x1 - 3, 264), (x1 - 3, 242), (x1 - 11, 230)]
        cloth.piece(gear, run(hook, 13, 9), 6 if x0 < 800 else 13)
    for x0, x1 in ((70, 138), (555, 622)):  # sliders
        cloth.piece(gear, ring([(x0, 411), (x1, 411), (x1, 468), (x0, 468)], 13, 10)
                    + run([(x0 + 4, 438), (x1 - 4, 438)], 16, 9, prof=web(16, 3)), 2)
    middle = (346, 209)  # the chest's buckle, with the strap's end beside it
    cloth.piece(gear, rect(282, 167, 411, 249, 7, 4)
                + run([(288, 173), (405, 173), (405, 243), (288, 243)], 12, 10, True, prof=web(12, 3), r=4)
                + rect(321, 166, 387, 247, 14, 5, 2, 6), 1, material="dark", size=0.74, about=middle)
    cloth.piece(gear, pad([(190, 211), (212, 188), (286, 188), (286, 236), (212, 236)], 4.5, 3, r=8), 6, material="cloth",
                size=0.74, about=middle)
    for turned in (False, True):  # the waist's two buckles
        def q(points):
            return [(692 - x if turned else x, y) for x, y in points]
        cloth.piece(gear, run(q([(138, 568), (197, 568), (197, 652), (138, 652)]), 13, 13, True, prof=web(13, 3), r=4)
                    + run(q([(169, 572), (169, 648)]), 22, 10, prof=web(22))
                    + pad(q([(200, 566), (217, 572), (236, 597), (236, 611), (217, 648), (200, 652)]), 14, 5, 2), 5, material="dark")
    cloth.piece(gear, slab(384, 270, 496, 494, 14, 8, 3, 24)
                + pad([(381, 266), (498, 266), (498, 322), (474, 354), (410, 354), (381, 322)], 19, 6, 2, 8)
                + rect(426, 306, 452, 332, 23, 3, 0, 4), material="cloth", drape=True)  # the right pocket
    cloth.piece(gear, pad([(160, 264), (320, 264), (320, 328), (283, 364), (198, 364), (160, 328)], 7, 5, 1), clean=False,
                material="cloth")  # the left one's flap, and its clasp over the flap's edge
    cloth.piece(gear, pad([(206, 365), (272, 365), (277, 370), (277, 384), (270, 446), (211, 446), (204, 384), (204, 367)], 13, 3.5, 2, r=2),
                clean=False, material="dark", on_last=True, up=19)
    for x0, x1 in ((68, 136), (553, 620)):  # loops over the waist's band
        cloth.piece(gear, run([(x0, 574), (x0, 547), (x1, 547), (x1, 574)], 10, 8), 2)
    t = np.linspace(0, 2 * np.pi, 17)[:-1]  # the back's frame and loop
    cloth.piece(gear, run(np.c_[842 + 41 * np.cos(t), 608 + 45 * np.sin(t)], 13, 8, True, r=4) + run([(770, 567), (896, 567)], 13, 7)
                + run([(806, 562), (806, 528), (888, 528), (888, 562)], 11, 7, r=6) + run([(770, 650), (815, 650)], 13, 7), 2)
    cloth.piece(gear, run([(972, 562), (930, 562), (919, 575), (919, 640), (930, 652), (972, 652)], 12, 11), 4)


def trousers(cloth, gear):
    """The thigh's pocket. The hips bend too much for more: belt, leg straps and hip pockets stay as the console has them."""
    cloth.piece(gear, slab(641, 358, 797, 521, 17, 9, 4) + slab(636, 353, 802, 414, 23, 7, 2) + slab(697, 440, 743, 519, 22, 5, 1)
                + slab(689, 400, 751, 462, 28, 6, 2), material="cloth", drape=True)


# --- pictures ---------------------------------------------------------------------------------------------------------


def blur(a, r):
    for _ in range(3):
        for x in (0, 1):
            p = [(0, 0), (0, 0)]
            p[x] = (r + 1, r)
            q = np.cumsum(np.pad(a.astype(np.float64), p, "edge"), x)
            n = a.shape[x]
            a = (np.take(q, range(2 * r + 1, 2 * r + 1 + n), x) - np.take(q, range(n), x)) / (2 * r + 1)
    return a


def picture(a):
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).convert("RGBA")


def straps_paint(im):
    """The straps' own paint, copied out free of metal: it goes on under that, turned back and forth."""
    src = im.copy()
    t = np.linspace(0, 1, 17)[None, 1:-1, None]
    src[226:250, 159:174] = src[226:250, 158:159] * (1 - t) + src[226:250, 174:175] * t  # a ring's tip on the left strap
    for row, height, column, axis, start, wraps, middle, length, plain in STRAPS.values():
        a = src if axis == 0 else src.transpose(1, 0, 2)
        low = int(middle - height / 2)
        a = a[low:low + height]
        at = np.arange(length) + start
        got, total = np.zeros((height, length, 3)), np.zeros(length)
        for p, q in plain:
            span = q - p - 1
            t = (at - p) % (2 * span)
            t = np.where(t > span, 2 * span - t, t) + p
            w = np.exp(-np.maximum(np.maximum(p - at, at - q + 1), 0) / 4.0) + 1e-30
            got += a[:, t % WIDE] * w[None, :, None]
            total += w
        got /= total[None, :, None]
        side = 0 if wraps else 6
        im[row - 4:row + height + 4, column - side:column + length + side] = np.pad(got, ((4, 4), (side, side), (0, 0)), "edge")


def gear_picture(im, group):
    """The suit's picture with strips of webbing, cloth edge and metal for the raised pieces' sides."""
    im, rng, x = im.copy(), np.random.default_rng(7), np.arange(WIDE)[None]
    if group == VEST:
        straps_paint(im)

    def noise(rows, soft, r):
        n = np.tile(rng.normal(size=(rows, WIDE)), (1, 3))
        n = blur(n, 1) if r < 2 else n
        k = np.cumsum(n, 1)
        n = (k[:, WIDE + r:2 * WIDE + r] - k[:, WIDE - r:2 * WIDE - r]) / (2 * r) ** 0.5
        return n / n.std() * soft

    def strip(material, colour, light):
        row, rows = STRIPS[material]
        a = np.clip(np.array(colour, float) * light(np.arange(rows)[:, None].astype(float), rows)[..., None], 0, 255)
        im[row - 4:row + rows + 4] = np.pad(a, ((4, 4), (0, 0), (0, 0)), "edge")

    def webbing(y, h):
        return ((1 + .12 * np.cos(2 * np.pi * (x / 8 + .5 * ((y // 4) % 2))) + noise(h, .08, 24)) * np.where(y < 2, 1.3, 1)
                * (1 - .4 * y / h))

    def edge(y, h):  # woven, with a seam
        weave = .10 * np.cos(np.pi * (x + y) / 2) + .05 * np.cos(np.pi * (x - y) / 2)
        seam = np.where((y >= 7) & (y < 9), np.where(x % 14 < 9, 1.7, .65), 1)
        return ((1 + weave + noise(h, .10, 20)) * np.where(y < 3, 1.55, 1) * seam * np.where((y >= 14) & (y < 16), .55, 1)
                * (1 - .35 * y / h))

    def metal(y, h):
        return (1 + noise(h, .10, 40) + noise(h, .05, 2)) * np.interp(y, [0, 3, 8, 16, h], [1.25, 1.1, .75, .5, .3])

    def dark(y, h):
        return ((1 + noise(h, .08, 40) + noise(h, .05, 2)) * np.interp(y, [0, 2, 5, 20, h], [1.5, 1.25, .85, .65, .45])
                * np.where((y >= 11) & (y < 13), .6, 1))

    strip("web", (24, 27, 26), webbing)
    strip("cloth", (30, 31, 31), edge)
    strip("metal", (100, 102, 103), metal)
    strip("dark", (58, 53, 54), dark)
    return picture(im)


def filled(shapes_):
    """Which places of the picture these triangles cover, round its sides too."""
    m = Image.new("L", (WIDE, WIDE))
    d = ImageDraw.Draw(m)
    for s in shapes_:
        for t in s.reshape(-1, 3, 2):
            for turn in (-WIDE, 0, WIDE):
                d.polygon([(float(x) + turn, float(y)) for x, y in t], fill=255)
    return m, d


def cloth_picture(im, group, removed, shaded):
    """The suit's picture without the painted pieces, and soft shadows where the made ones stand."""
    mask, draw = filled(removed)
    if group == VEST:  # the left pocket's ribs go on up to its top, where the flap and the clasp were painted
        im, ribs = im.copy(), im[462:508, 166:326]
        t = np.arange(194) % 90
        im[268:462, 166:326] = ribs[np.where(t < 45, 45 - t, t - 45)[::-1]]
        draw.rectangle(LEFT_POCKET, fill=0)
    hole = np.array(mask.filter(ImageFilter.MaxFilter(29))) > 0
    if group == VEST:
        x0, y0, x1, y1 = LEFT_POCKET
        hole[y0 + 2:y1 - 2, x0 + 2:x1 - 2] = False
    done, fill = np.zeros(hole.shape, np.float32), np.zeros_like(im)
    for r in (4, 8, 16, 32, 64):  # from the nearest cloth that is there
        w = blur((~hole).astype(np.float32), r)
        new = (w > .02) & (done == 0) & hole
        for k in range(3):
            fill[..., k] = np.where(new, blur(np.where(hole, 0, im[..., k]), r) / np.maximum(w, 1e-4), fill[..., k])
        done[new] = 1
    for k in range(3):
        fill[..., k] = blur(np.where(hole, fill[..., k], im[..., k]), 5)
    plain = im[840:950, 150:600] if group == VEST else im[560:700, 420:600]
    grain = plain - np.stack([blur(plain[..., i], 8) for i in range(3)], -1)
    h, w = grain.shape[:2]
    tile = np.concatenate([np.concatenate([g, g[:, ::-1]], 1) for g in (grain, grain[::-1])], 0)
    tile = np.tile(tile, (WIDE // (2 * h) + 1, WIDE // (2 * w) + 1, 1))[:WIDE, :WIDE]
    soft = blur(hole.astype(np.float32), 2)[..., None]
    out = im * (1 - soft) + (fill + tile * .8) * soft
    foot = (np.asarray(filled(shaded)[0]) > 0).astype(np.float32)
    shadow = np.maximum(np.roll(blur(foot, 7), 6, 0), blur(foot, 4))
    return picture(out * (1 - .5 * np.clip(shadow * 1.25, 0, 1))[..., None])


# --- the mesh ---------------------------------------------------------------------------------------------------------


def standing(box):
    """The mesh's places as he stands, for the parts the gear is on (the only ones whose bones STANCE has)."""
    places, w = box.places, box.raw[:, 7]
    share = (w >> 16) / 65535
    out = np.zeros((len(places), 3))
    for constant, (x, y, z, k, *at) in STANCE.items():
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y + z * k), 2 * (x * z - y * k)],
                         [2 * (x * y - z * k), 1 - 2 * (x * x + z * z), 2 * (y * z + x * k)],
                         [2 * (x * z + y * k), 2 * (y * z - x * k), 1 - 2 * (x * x + y * y)]])
        part = np.where((w & 255) == constant, share, 0) + np.where((w >> 8 & 255) == constant, 1 - share, 0)
        out += (places @ turn + at) * part[:, None]
    return out


def loose_pouch(triangles, places, at):
    """Which triangles are the pouch at the hip, a loose box in the vest's group with the left chest pocket's paint."""
    welded = np.unique(np.rint(places * 1e5).astype(int), axis=0, return_inverse=True)[1].ravel()[triangles]
    piece = np.arange(len(triangles))
    while True:
        least = np.full(welded.max() + 1, len(piece))
        np.minimum.at(least, welded.ravel(), np.repeat(piece, 3))
        joined = least[welded].min(1)
        if (joined == piece).all():
            break
        piece = joined
    out = np.zeros(len(triangles), bool)
    for p in np.unique(piece):
        u, v = at[piece == p].reshape(-1, 2).T
        if (piece == p).sum() < 60 and v.max() < 540 and u.min() > 140 and u.max() < 340:
            out[piece == p] = True
    return out


def joined(strips):
    """Strips as one, each starting on an even place."""
    s = []
    for t in strips:
        if s:
            s += [s[-1]] + [t[0]] * (1 + (len(s) % 2 == 1))
        s += [int(i) for i in t]
    return s


def draws_of(triangles, carried_by):
    """Whole pieces shared out to draws, each with no more bones than a draw has places: (bones, its triangles)."""
    piece = np.arange(len(carried_by))

    def root(i):
        while piece[i] != i:
            piece[i] = piece[piece[i]]
            i = piece[i]
        return i

    for a, b, c in triangles:
        first = root(a)
        piece[root(b)] = first
        piece[root(c)] = first
    roots = np.array([root(i) for i in range(len(piece))])
    need = {}
    for r, bones in zip(roots, carried_by):
        need.setdefault(r, set()).update(bones)
    draws = []
    for r, bones in sorted(need.items(), key=lambda y: -len(y[1])):
        if len(bones) > carried.MOST:
            raise ValueError("a piece with too many bones")
        draw = next((d for d in draws if len(d[0] | bones) <= carried.MOST), None)
        if draw is None:
            draws.append(draw := (set(), set()))
        draw[0].update(bones)
        draw[1].add(r)
    return [(sorted(bones), np.isin(roots[triangles[:, 0]], list(own))) for bones, own in draws]


def first_of(keys):
    _, first, which = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    return first, which.ravel()


def suit(box, pictures):
    """The missions' mesh with the gear: an .xrm file's bytes."""
    raw, uv = box.raw, box.raw[:, 5:7].copy().view(np.float32).astype(float)
    rest, normals = box.places, -models.unpack_normals(box.raw[:, 3])  # the mesh's point inwards
    vertices, groups = raw.copy(), [(entry, list(strip)) for entry, strip in box.groups]
    textures_, images, pouches, worn, bones_of = [-1] * len(groups), [], [], [], []
    places = standing(box)
    parts = {g: np.array(models.triangles(box.groups[g][1])).reshape(-1, 3) for g in PICTURES}
    centre = places[np.unique(parts[VEST])].mean(0)
    for g, dressed in ((VEST, vest), (TROUSERS, trousers)):
        entry, all_ = groups[g][0], parts[g]
        at = uv[all_]
        at = (at - np.floor(at.mean(1))[:, None]) * WIDE
        pouch = loose_pouch(all_, places, at) if g == VEST else np.zeros(len(all_), bool)
        cloth, gear = Cloth(places, rest, normals, uv, all_[~pouch]), Gear()
        dressed(cloth, gear)
        images += [cloth_picture(pictures[g], g, cloth.removed, cloth.shaded), gear_picture(pictures[g], g)]
        textures_[g], gear_image = len(images) - 2, len(images) - 1

        v, n, at, stiff, t = np.array(gear.v), carried.unit(np.array(gear.n)), np.array(gear.uv), np.array(gear.stiff), np.array(gear.t)
        first, which = first_of(np.c_[stiff, np.rint(v * 2e5), np.rint(n * 50), np.rint(at * 4096)])
        t = which[t]
        t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
        v, n, at, stiff = v[first], n[first], at[first], stiff[first]
        first, spot = first_of(np.c_[stiff, np.rint(v * 2e5)])  # one spot, one way to move: seams stay shut
        carried_by = cloth.carriers(v[first], stiff[first])

        def turned(p, out, tris):
            return np.einsum("ij,ij->i", np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]]), out[tris].sum(1))
        wrong = np.sign(turned(v, n, t)) != np.sign(np.sign(turned(rest, normals, all_)).sum())
        t[wrong] = t[wrong][:, ::-1]

        for bones, own in draws_of(spot[t], carried_by):
            place = {b: carried.CONSTANTS[i] for i, b in enumerate(bones)}
            used, tris = np.unique(t[own], return_inverse=True)
            q = np.zeros((len(used), 8), np.uint32)
            q[:, :3], q[:, 3] = characters.words(v[used] - centre), models.pack_normals(-n[used])
            q[:, 4], q[:, 5:7] = raw[all_[0, 0], 4], characters.words(at[used])
            for i, x in enumerate(used):
                by = list(carried_by[spot[x]].items())
                (a, share), (b, _) = by[0], by[-1]
                q[i, 7] = place[a] | place[b] << 8 | int(round(share * 65535)) << 16
            strip = joined([[int(i) + len(vertices) for i in s] for s in shapes.strips(tris.reshape(-1, 3))])
            vertices = np.vstack([vertices, q])
            worn.append(((models.with_count(entry, strip), strip), gear_image | WORN))
            bones_of.append([cloth.bone(*b) for b in bones])
        if pouch.any():  # the console's own pouch keeps its picture
            strip = joined(shapes.strips(all_[~pouch]))
            groups[g] = models.with_count(entry, strip), strip
            strip = joined(shapes.strips(all_[pouch]))
            images.append(picture(pictures[g]))
            pouches.append(((models.with_count(entry, strip), strip), len(images) - 1))
    for group, texture in pouches + worn:
        groups.append(group)
        textures_.append(texture)
    body = characters.packed(USE, box, vertices, groups, images, textures_)
    return body + carried.block(bones_of, places, centre)


# --- the game's files -------------------------------------------------------------------------------------------------


def skinned_mesh(b, start, end, found):
    at = b.find(b"KXE\x06", start, end)
    while at >= 0 and not found(at):
        at = b.find(b"KXE\x06", at + 4, end)
    if at < 0:
        sys.exit("the combat suit was not found in the game's files")
    return models.BoxMesh(b, at)


def sharp(b, name, plain, hd):
    """A picture of the suit, 1024 places wide: the HD textures' where there is one."""
    from textures import KXT, KXT_FORMATS, KXT_NAME, KXT_TEXELS, BLOCK, Texture
    for m in KXT.finditer(b):
        at = m.start()
        if b[at + KXT_NAME:at + KXT_NAME + 32].split(b"\0")[0] != name.encode():
            continue
        width, height, kind = struct.unpack_from("<3I", b, at + 12)
        size = width // 4 * (height // 4) * BLOCK[KXT_FORMATS[kind]]
        stem = Texture(KXT_FORMATS[kind], width, height, b[at + KXT_TEXELS:at + KXT_TEXELS + size], b"", name, False, False).stem
        path = os.path.join(hd, stem + ".dds")
        if os.path.exists(path):
            print(f"{name}: from the HD textures")
            plain = Image.open(path)
        break
    return np.asarray(plain.convert("RGB").resize((WIDE, WIDE), Image.LANCZOS)).astype(np.float32)


def main():
    repo = TOOLS.parent
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=str(repo / "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=str(repo / "resources" / "xray"))
    ap.add_argument("--hd", default=str(repo / "resources" / "textures" / "hd"), help="the HD textures, if there are any")
    args = ap.parse_args()
    read = from_archives(args.assets)
    level, match = read(MISSION), read(MATCH)
    start, size = items(level)[ITEM]
    box = skinned_mesh(level, start, start + size, lambda at: struct.unpack_from("<I", level, at + 8)[0] == VERTICES)
    small = skinned_mesh(match, 0, len(match), lambda at: match.startswith(MATCH_NAME, at + 0x2C))
    plain = textures(level)
    made = suit(box, {g: sharp(level, name, plain[name], args.hd) for g, name in PICTURES.items()})
    # a match draws the missions' mesh of him in place of its own (src/game/mission_bodies.cpp): the same, under that one's marks
    matched = made[:8] + struct.pack("<3I", small.vertices, small.indices, characters.fingerprint(small.bytes)) + made[20:]
    os.makedirs(args.out, exist_ok=True)
    for name, data in (("bond_combat.mission.xrm", made), ("bond_combat_match.rounded.xrm", matched)):
        path = os.path.join(args.out, name)
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
        print("written", path)


if __name__ == "__main__":
    main()
