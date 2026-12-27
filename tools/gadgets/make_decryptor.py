"""Makes the Decryptor's body: a model of our own, in the place of the game's in Bond's hand.

    python tools/gadgets/make_decryptor.py [--out FILE]

It writes src/data/decryptor.pcg, which the build copies beside the exe as models/decryptor.pcg
(src/game/decryptor_model.cpp reads it): the body, its screen, and what shines, the letters of the keys and two lamps.
The body's shape and picture, made in Blender, are in tools/gadgets/decryptor. The hand and its movements are the game's,
so the keys lie where the console's do.

The model's own axes: x right, -y towards the eyes and z up, as one looks at it.
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

import make_grapple_gun as tool

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = "C:/Windows/Fonts/bahnschrift.ttf"

# the console's half with the keys in its mesh, metres: the middle of the keys, and the ways right, up and out of it
MIDDLE = np.array([0, -.0092, -.0132])
RIGHT, UP, OUT = np.array([[.02316, -.35119, .93602], [.00615, .93630, .35115], [-.99971, -.00238, .02384]])
KEYS_OUT = .010             # how far out of it the tops of the keys are
SCALE, DEEP = .56, .39      # metres to one of the model's; it is held flatter than it was drawn

KEYS = [(-.0675 + .045 * (i % 4), -.0915 - .0453 * (i // 4)) for i in range(16)]
KEY_TOP, KEYS_MIDDLE = -.0625, -.1595
SIGNS = "123A456B789CF0ED"
LAMPS = (-.088, .0135), (-.064, .0135)
SCREEN = -.1135, .0435, .1135, .2595, -.0530     # left, foot, right, top, and how far out

SIDE = 512
AMBER, PALE, CAP = (255, 170, 62), (255, 214, 140), (21, 22, 24)


def placed(p):
    return MIDDLE + SCALE * (p[..., :1] * RIGHT + (p[..., 2:] - KEYS_MIDDLE) * UP) + (KEYS_OUT + DEEP * (KEY_TOP - p[..., 1:2])) * OUT


def turned(n):
    n = n[..., :1] / SCALE * RIGHT + n[..., 2:] / SCALE * UP - n[..., 1:2] / DEEP * OUT
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def quads(places):
    """Flat faces to the eyes: left, foot, right, top, how far out, and u0 v0 u1 v1 of each."""
    points, uvs = [], []
    for x0, z0, x1, z1, y, u0, v0, u1, v1 in places:
        p, t = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)], [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]
        points += [[p[i] for i in f] for f in ((0, 1, 2), (0, 2, 3))]
        uvs += [[t[i] for i in f] for f in ((0, 1, 2), (0, 2, 3))]
    points = np.array(points, float)
    return points, np.tile([0., -1, 0], (len(points), 3, 1)), np.array(uvs, float)


def shining():
    """The sixteen keys, five in a row, and then a lamp."""
    k, cell = 4, SIDE // 5
    out = Image.new("RGB", (SIDE, SIDE), CAP)
    font = ImageFont.truetype(FONT, 58 * k)
    for i, sign in enumerate(SIGNS + "*"):
        im = Image.new("RGB", (cell * k, cell * k), AMBER if sign == "*" else CAP)
        d, c = ImageDraw.Draw(im), cell * k / 2
        if sign == "*":
            d.ellipse((c * .35, c * .35, c * 1.3, c * 1.3), PALE)
            im = im.filter(ImageFilter.GaussianBlur(8 * k))
        else:
            d.text((c, c), sign, PALE if sign.isdigit() else AMBER, font, "mm")
            halo = im.filter(ImageFilter.GaussianBlur(7 * k)).point(lambda v: int(v * .5))
            im = ImageChops.add(im, ImageChops.subtract(halo, Image.new("RGB", im.size, tuple(v // 2 for v in CAP))))
        out.paste(im.resize((cell, cell), Image.LANCZOS), (i % 5 * cell, i // 5 * cell))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data", "decryptor.pcg"))
    args = ap.parse_args()
    parts = []

    def add(name, points, normals, uvs, image):
        parts.append(tool.record(placed(points), turned(normals), uvs, np.zeros(len(points), int), image)[0])
        print(f"{name}: {len(points)} triangles")

    m = np.load(os.path.join(HERE, "decryptor", "model.npz"))
    uvs = m["uvs"].astype(float)
    uvs[..., 1] = 1 - uvs[..., 1]
    add("body", m["points"].astype(float), m["normals"].astype(float), uvs,
        Image.open(os.path.join(HERE, "decryptor", "picture.png")).convert("RGB"))
    add("screen", *quads([(*SCREEN, 0, 0, 1, 1)]), Image.new("RGB", (4, 4), (60, 34, 10)))
    cell, e = (SIDE // 5) / SIDE, .008
    at = lambda i: (i % 5 * cell + e, i // 5 * cell + e, (i % 5 + 1) * cell - e, (i // 5 + 1) * cell - e)
    places = [(x - .0150, z - .0138, x + .0150, z + .0138, KEY_TOP - .0007, *at(i)) for i, (x, z) in enumerate(KEYS)]
    places += [(x - .0043, z - .0043, x + .0043, z + .0043, -.0597, *at(16)) for x, z in LAMPS]
    add("shining", *quads(places), shining())
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(b"DCR1" + b"".join(parts))
    print(os.path.getsize(args.out), "bytes:", args.out)


if __name__ == "__main__":
    main()
