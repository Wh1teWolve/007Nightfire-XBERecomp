"""Makes the phone gadget's body: a model of our own, in the place of the game's phone in Bond's hand.

    python tools/gadgets/make_phone.py [--out FILE]

It writes src/data/phone.pcg, which the build copies beside the exe as models/phone.pcg (src/game/phone_model.cpp reads
it): the half with the screen, the screen, the half with the keys, and the keys that shine. The game's hand, its
movements and its screen's texture stay as they are, so each part lies in the space of the mesh it stands in for.

Centimetres, as one looks at each half: x right, y up and z towards the eyes, from the middle of the console's screen.
The model tools' own axes (make_grapple_gun.py) are their (z, y, -x).
"""
import argparse
import os
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import make_grapple_gun as tool
from make_grapple_gun import Shape, soft

# the console's screen in its mesh, metres: its middle, and the ways right, up and out of it
MIDDLE = np.array([.0077, .0567, .0138])
ACROSS, UPWARD = np.array([-.0092, .0203, -.0786]), np.array([-.0046, .0750, .0199])
SCREEN = 9.8, 10.4, -1.0        # how wide, how tall, and where its middle is up from the console's (phone_gadget.cpp)
SCREEN_USES = 482 / 512          # of the texture's width; all of its height (gadget_art.cpp)
HINGE = -9.55, .45, .80         # up, out, and its radius

tool.PAINTS.update({
    "shell": ((50, 53, 59), .07, .55, .35, (128, 131, 136)), "trim": ((132, 135, 140), .06, .70, .5, (196, 198, 202)),
    "panel": ((19, 20, 23), .05, .75, .15, (84, 86, 90)), "frame": ((74, 77, 83), .06, .8, .6, (168, 171, 176)),
    "rubber": ((29, 30, 33), .16, .16, .1, (60, 60, 62)), "cap": ((38, 40, 45), .08, .45, .3, (104, 106, 110)),
})


def loop(w, y0, y1, r, z, x=0., n=14):
    """A rectangle's edge with round corners, from the middle of its foot to the right and round, in the tools' axes."""
    p = [(0, y0)]
    for cx, cy, a in ((w - r, y0 + r, -90), (w - r, y1 - r, 0), (-w + r, y1 - r, 90), (-w + r, y0 + r, 180)):
        for t in np.radians(np.linspace(a, a + 90, n)):
            p.append((cx + r * np.cos(t), cy + r * np.sin(t)))
    p = np.array(p)
    return np.c_[np.full(len(p), z), p[:, 1], -(p[:, 0] + x)]


def lid(s, ring, mat, back=False, **kw):
    """Closes a loop with a flat face."""
    c, n = ring.mean(0), len(ring)
    low, size = ring.min(0), np.ptp(ring, axis=0)
    tris = []
    for k in range(n):
        a, b = ring[k], ring[(k + 1) % n]
        tris.append((c, b, a) if back else (c, a, b))
    p = np.array(tris)
    uv = np.stack([1 - (p[..., 2] - low[2]) / size[2], 1 - (p[..., 1] - low[1]) / size[1]], -1)
    return s.add(p, uv, mat, (size[2], size[1]), **kw)


def plate(s, outer, inner, mat, **kw):
    """The flat between two loops, its picture as it lies."""
    n = len(outer)
    low, size = outer.min(0), np.ptp(outer, axis=0)
    tris = []
    for k in range(n):
        j = (k + 1) % n
        tris += [(outer[k], outer[j], inner[j]), (outer[k], inner[j], inner[k])]
    p = np.array(tris)
    p = p[np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-7]
    uv = np.stack([1 - (p[..., 2] - low[2]) / size[2], 1 - (p[..., 1] - low[1]) / size[1]], -1)
    return s.add(p, uv, mat, (size[2], size[1]), **kw)


def pad(s, x, y, w, h, r, z0, z1, mat, bevel=.07, share=None, **kw):
    """A key: a low block with round corners and edges."""
    s.loft([loop(w, y - h, y + h, r, z0, x, 6), loop(w, y - h, y + h, r, z1 - bevel, x, 6),
            loop(w - bevel * .3, y - h + bevel * .3, y + h - bevel * .3, r, z1 - bevel * .3, x, 6),
            loop(w - bevel, y - h + bevel, y + h - bevel, max(r - bevel, .02), z1, x, 6)], mat, fold=False, crease=60, detail=.8)
    return lid(s, loop(w - bevel, y - h + bevel, y + h - bevel, max(r - bevel, .02), z1, x, 6), mat, share=share, **kw)


def right(c):
    return -c.z


def slots(c, x, y, wide, tall, count, step):
    """A row of short upright slots, as before a loudspeaker."""
    k = np.clip(np.round((right(c) - x) / step), -(count - 1) / 2, (count - 1) / 2) if count % 2 else \
        np.clip(np.floor((right(c) - x) / step) + .5, -(count - 1) / 2, (count - 1) / 2)
    a, b = np.abs(right(c) - x - k * step) - wide / 2, np.abs(c.y - y) - tall / 2 + wide / 2
    d = np.hypot(np.maximum(a + wide / 2, 0), np.maximum(b, 0)) - wide / 2
    c.sunk(d, .06, .03, .75)


def rounded_box(c, x, y, w, h, r):
    a, b = np.abs(right(c) - x) - w + r, np.abs(c.y - y) - h + r
    return np.hypot(np.maximum(a, 0), np.maximum(b, 0)) + np.minimum(np.maximum(a, b), 0) - r


FONT = "C:/Windows/Fonts/bahnschrift.ttf"


def words(c, text, x, y, tall, colour, k=.8):
    """Printed letters."""
    scale = 40
    font = ImageFont.truetype(FONT, int(tall * scale * 1.38))
    box = font.getbbox(text)
    im = Image.new("L", (box[2] - box[0] + 8, box[3] - box[1] + 8), 0)
    ImageDraw.Draw(im).text((4 - box[0], 4 - box[1]), text, 255, font)
    a = np.asarray(im, float) / 255
    i = ((right(c) - x) * scale + im.width / 2).astype(int)
    j = ((y - c.y) * scale + im.height / 2).astype(int)
    on = (i >= 0) & (i < im.width) & (j >= 0) & (j < im.height)
    c.tint(np.where(on, a[j.clip(0, im.height - 1), i.clip(0, im.width - 1)], 0) * k, colour)


def paint_face(c):
    """The gloss about the screen: the earpiece, a lamp, the makers' line."""
    slots(c, 0, 6.35, .16, .52, 13, .30)
    d = rounded_box(c, 0, 6.35, 2.25, .48, .44)
    c.groove(d, .035, .03)
    r = np.hypot(right(c) - 4.3, c.y - 6.35)
    c.groove(r - .24, .04, .04)
    c.tint(soft(r - .17, .05), (92, 196, 104))
    r = np.hypot(right(c) + 4.3, c.y - 6.35)  # and an eye
    c.groove(r - .30, .04, .04)
    c.tint(soft(r - .25, .05), (10, 12, 22))
    c.tint(np.exp(-(((right(c) + 4.37) / .07) ** 2 + ((c.y - 6.43) / .05) ** 2)), (150, 165, 205))
    c.dark *= 1 + .22 * np.clip((c.y + 9) / 16, 0, 1) * soft((right(c) * .5 + 3.0 - c.y) * .7, 1.2)
    gloss(c, 5.53, -9.05, 7.6, .9)
    words(c, "Q-LINK", 0, -7.35, .34, (150, 154, 160))
    c.groove(np.where(np.abs(right(c)) > 1.1, c.y + 7.35, 9), .03, .02)


def gloss(c, w, y0, y1, r):
    """What use leaves on a dark gloss: light from above, fine scratches, and its rim rubbed bright."""
    d = rounded_box(c, 0, (y0 + y1) / 2, w, (y1 - y0) / 2, r)
    c.wear = np.maximum(c.wear, .55 * np.exp(-((d + .03) / .05) ** 2))
    c.dark *= 1 + .5 * np.exp(-((d + .12) / .10) ** 2)
    rng = np.random.default_rng(7)
    for _ in range(26):
        x, y, a, n = rng.uniform(-w, w), rng.uniform(y0, y1), rng.normal(.5, .5), rng.uniform(.3, 1.3)
        u, v = (right(c) - x) * np.cos(a) + (c.y - y) * np.sin(a), -(right(c) - x) * np.sin(a) + (c.y - y) * np.cos(a)
        c.dark *= 1 + .7 * np.exp(-(v / .018) ** 2) * soft(np.abs(u) - n, .2)


def paint_frame(c):
    # milled fine lines round it
    c.dark *= 1 + .03 * np.sin((np.abs(c.z) + np.abs(c.y)) * 70)


def paint_side(c):
    side = np.abs(c.n[..., 2]) > .7
    for k in range(9):  # grooves to hold it by
        c.groove(np.where(side & (np.abs(c.x + .85) < .62), c.y + 5.6 - k * .42, 9), .06, .05)
    c.groove(c.x + .30, .035, .03)


def paint_back(c):
    d = rounded_box(c, 0, -2.2, 4.3, 5.6, .7)
    c.groove(d, .05, .05)
    slots(c, 0, 5.4, .18, .6, 7, .42)
    for x in -4.75, 4.75:
        c.screw(right(c) - x, c.y - 6.6, .22, (90, 92, 96), .6)
    for k in range(7):
        c.groove(np.where(np.abs(right(c)) < 1.6, c.y + 5.4 - k * .3, 9), .05, .04)


def paint_hinge(c):
    for x in 3.9, 5.15:
        c.groove(np.abs(c.z) - x, .045, .05)
    m = soft(np.abs(c.z) - 3.6, .05)
    a = np.arctan2(c.y - HINGE[0], c.x - HINGE[1])
    c.dark *= 1 - .22 * m * (np.cos(a * 36) < -.2)
    c.h += .012 * m * np.cos(a * 36)


def paint_antenna(c):
    y = c.y - 7.9
    for k in range(9):
        c.groove(np.where((y > .9) & (y < 3.9), y - 1.15 - k * .32, 9), .05, .05)


def base():
    s = Shape()
    w, y0, y1, r = 5.83, -9.35, 7.9, 1.15
    o = lambda inset, z, k=1.: loop(w - inset, y0 + inset, y1 - inset, max(r - inset * k, .3), z)
    s.loft([o(.75, -1.75), o(.38, -1.62), o(.12, -1.36), o(.0, -1.0), o(0, -.32)], "shell", fold=False, crease=50, paint=paint_side)
    lid(s, o(.75, -1.75), "shell", back=True, paint=paint_back, detail=.55)
    # a metal band about the front, then the gloss, sunk a little in it
    s.loft([o(0, -.32), o(-.05, -.26), o(-.05, .06), o(.02, .17), o(.12, .22), o(.24, .20), o(.30, .10)], "trim", fold=False, crease=50)
    sw, sh, sy = SCREEN[0] / 2, SCREEN[1] / 2, SCREEN[2]
    f = lambda out, z, k=.45: loop(sw + out, sy - sh - out, sy + sh + out, max(k + out, .06), z)
    plate(s, o(.30, .10), f(.52, .10), "panel", paint=paint_face, detail=1.6)
    # the screen's frame: a round lip, a flat ledge, and a slope down to the glass
    s.loft([f(.52, .10), f(.51, .22), f(.44, .30), f(.32, .31), f(.24, .25), f(.20, .16)], "frame", fold=False, crease=50, paint=paint_frame)
    s.loft([f(.20, .16), f(.17, .13), f(-.06, -.03, .10)], "panel", fold=False, crease=50)
    # the hinge, a cheek at each end of it
    y, z, hr = HINGE
    s.lathe([(-5.95, .52), (-5.85, hr - .05), (-5.75, hr + .03), (-5.2, hr + .03), (-5.15, hr - .06), (-3.95, hr - .06), (-3.9, hr), (3.9, hr), (3.95, hr - .06), (5.15, hr - .06),
             (5.2, hr + .03), (5.75, hr + .03), (5.85, hr - .05), (5.95, .52)], "trim", (z, y, 0), (0, 0, 1), 28, fold=False, crease=34, paint=paint_hinge)
    for side in 1, -1:
        s.face(.52, "frame", (z, y, 5.95 * side), (0, 0, side), 28, detail=.8)
    # keys for the loudness on its left, and one for the lamp on its right
    for x, y_ in ((-5.83, 4.1), (-5.83, 2.5), (5.83, 3.6)):
        s.box((-.98, y_ - .62, -x - .16), (-.42, y_ + .62, -x + .16), "frame", .09, detail=.7)
    # the antenna: a third of the console's
    at = (-.62, 7.9, -3.7)
    s.lathe([(-.3, .82), (.18, .82), (.30, .74), (.36, .60)], "trim", at, (0, 1, 0), 24, crease=34, fold=False)
    s.lathe([(.30, .56), (.75, .50), (3.9, .40), (4.25, .38), (4.5, .28), (4.6, .10), (4.6, 0)], "rubber", at, (0, 1, 0), 22, crease=50, fold=False, paint=paint_antenna)
    return s


ROWS = "123", "456", "789", "*0#"
LETTERS = {"2": "ABC", "3": "DEF", "4": "GHI", "5": "JKL", "6": "MNO", "7": "PQRS", "8": "TUV", "9": "WXYZ", "0": "+"}
KEY_W, KEY_H, KEY_Z = 1.42, 1.08, 1.42      # half of one, and how far out its top is
KEY_AT = [(x, .12 - 2.78 * row) for row in range(4) for x in (-3.12, 0, 3.12)]
CALLS = (-3.5, 2.72), (3.5, 2.72)
CALL_W, CALL_H = 1.25, .72
FACE = 1.20     # how far out what the keys stand on is


def paint_keypad(c):
    gloss(c, 4.94, -10.69, 6.54, .5)
    for x, y in KEY_AT:  # each key sits in a well
        c.sunk(rounded_box(c, x, y, KEY_W + .07, KEY_H + .07, .36), .04, .04, .4)
    for x in -1.56, 1.56:
        c.groove(np.where(c.y < 1.2, right(c) - x, 9), .03, .03)
    c.groove(np.where(np.abs(right(c)) < 4.7, c.y - 1.52, 9), .03, .03)
    slots(c, 0, -10.15, .14, .30, 5, .30)
    words(c, "MIC", 1.35, -10.15, .22, (120, 124, 130), .7)


def paint_ring(c):
    y, x = c.y - 3.05, right(c)
    for a in range(4):
        t = a * np.pi / 2
        u, v = x * np.cos(t) + y * np.sin(t), -x * np.sin(t) + y * np.cos(t)
        c.dark *= 1 - .75 * soft(np.maximum(np.abs(v) - (1.13 - u) * .9, np.maximum(.90 - u, u - 1.13)), .04)


def keys():
    """The other half as it lies open, its keys to the eyes."""
    s = Shape()
    w, y0, y1, r = 5.62, -11.7, 7.3, 1.0
    o = lambda inset, z, k=1.: loop(w - inset, y0 + inset, y1 - inset, max(r - inset * k, .3), z)
    s.loft([o(.8, -.55), o(.40, -.45), o(.12, -.2), o(0, .1), o(0, .72)], "shell", fold=False, crease=50)
    lid(s, o(.8, -.55), "shell", back=True, detail=.4)
    s.loft([o(0, .72), o(-.05, .78), o(-.05, 1.08), o(.02, 1.20), o(.12, 1.26), o(.24, 1.24), o(.32, 1.10)], "trim", fold=False, crease=50)
    rim = loop(5.0, -10.75, 6.6, .55, 1.10)
    plate(s, o(.32, 1.10), rim, "shell")
    s.loft([rim, loop(4.94, -10.69, 6.54, .5, FACE)], "shell", fold=False, crease=30)
    lid(s, loop(4.94, -10.69, 6.54, .5, FACE), "panel", paint=paint_keypad)
    share = None
    for x, y in KEY_AT:
        share = pad(s, x, y, KEY_W, KEY_H, .34, FACE, KEY_Z, "cap", share=share, detail=.7)
    share = None
    for x, y in CALLS:
        share = pad(s, x, y, CALL_W, CALL_H, .32, FACE, KEY_Z, "cap", share=share, detail=.7)
    for x in -3.5, 3.5:  # the two flat ones over them
        pad(s, x, 4.25, 1.25, .30, .27, FACE, KEY_Z, "trim")
    # the wheel in the middle: a ring to press four ways about a round button
    at = (FACE, 3.05, 0)
    s.lathe([(0, 1.42), (.12, 1.42), (.22, 1.36), (.27, 1.26), (.27, .80), (.20, .72), (0, .70)], "trim", at, (1, 0, 0), 40, crease=34, fold=False, paint=paint_ring, detail=1.4)
    s.lathe([(0, .62), (.24, .62), (.34, .52), (.38, .30), (.39, 0)], "frame", at, (1, 0, 0), 32, crease=50, fold=False)
    return s


# ---- the keys that shine ----
SIDE = 512
AMBER, PALE = (255, 176, 70), (255, 226, 170)


def shining():
    """Twelve keys and the two that take and end a call, four by four, as each lies on its cap."""
    k, cell = 4, SIDE // 4
    out = Image.new("RGB", (SIDE, SIDE), (0, 0, 0))
    big, small = (ImageFont.truetype(FONT, int(size * k)) for size in (60, 25))
    for i, name in enumerate("".join(ROWS) + "gr"):
        im = Image.new("RGB", (cell * k, cell * k), (17, 17, 19))
        d = ImageDraw.Draw(im)
        c = cell * k / 2
        if name in "gr":
            colour = (110, 236, 96) if name == "g" else (255, 74, 48)
            hand = Image.new("L", im.size, 0)  # a handset
            h = ImageDraw.Draw(hand)
            u = cell * k / 150
            h.arc((c - 33 * u, c - 16 * u, c + 33 * u, c + 50 * u), 200, 340, 255, int(12 * u))
            for side in 1, -1:
                h.rounded_rectangle((c + side * 27 * u - 10 * u, c - 6 * u, c + side * 27 * u + 10 * u, c + 15 * u), 4 * u, 255)
            hand = hand.rotate(45 if name == "g" else 0, Image.BICUBIC)
            im.paste(colour, (0, 0), hand)
        else:
            under = LETTERS.get(name, "")
            glyph = {"*": "*"}.get(name, name)
            y = c + (10 * k if name == "*" else 0) - (12 * k if under else 0)
            d.text((c, y), glyph, PALE, big, "mm")
            if under:
                d.text((c, c + 27 * k), under, AMBER, small, "mm")
        # its own light about what is on it
        from PIL import ImageFilter, ImageChops
        halo = im.filter(ImageFilter.GaussianBlur(9 * k)).point(lambda v: int(v * .55))
        im = ImageChops.add(im, ImageChops.subtract(halo, Image.new("RGB", im.size, (9, 9, 10))))
        out.paste(im.resize((cell, cell), Image.LANCZOS), (i % 4 * cell, i // 4 * cell))
    return out


def quads(places, uvs):
    """Flat faces to the eyes: x, y, half the width and height, how far out; and u0 v0 u1 v1 of each."""
    points, out = [], []
    for (x, y, w, h, z), (u0, v0, u1, v1) in zip(places, uvs):
        p = [(z, y - h, -(x - w)), (z, y - h, -(x + w)), (z, y + h, -(x + w)), (z, y + h, -(x - w))]
        t = [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]
        points += [[p[i] for i in f] for f in ((0, 1, 2), (0, 2, 3))]
        out += [[t[i] for i in f] for f in ((0, 1, 2), (0, 2, 3))]
    points = np.array(points, float)
    return points, np.tile([1., 0, 0], (len(points), 3, 1)), np.array(out, float)


def axes(turned):
    a = ACROSS / np.linalg.norm(ACROSS)
    u = UPWARD - a * (UPWARD @ a)
    u /= np.linalg.norm(u)
    out = np.cross(a, u)
    return np.array([out, u, -a]) * (1 if not turned else 1) if not turned else np.array([-out, -u, -a])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data", "phone.pcg"))
    ap.add_argument("--dump", help="also the parts as they lie, for a look at them: a .npz")
    args = ap.parse_args()
    parts, dump = [], {}

    def add(name, points, normals, uvs, image, turned):
        f = axes(turned)
        placed = MIDDLE + points @ f / 100
        data, _ = tool.record(placed, normals @ f, uvs, np.zeros(len(points), int), image)
        parts.append(data)
        dump.update({name + "_p": points, name + "_uv": uvs, name + "_im": np.asarray(image)})
        print(f"{name}: {len(points)} triangles")

    for name, make, wide in (("base", base, 2048), ("keys", keys, 2048)):
        tool.WIDE, tool.HIGH = wide, 1024
        shape = make()
        points, normals, _ = shape.all()
        image, uvs = shape.picture()
        add(name, points, normals, uvs, image, name == "keys")
        if name == "base":
            w, h, y = SCREEN
            add("screen", *quads([(0, y, w / 2, h / 2, .01)], [(0, 0, SCREEN_USES, 1)]), Image.new("RGB", (4, 4), (60, 34, 10)), False)
    u = 1 / 4
    e = .012
    at = lambda i: (i % 4 * u + e, i // 4 * u + e, (i % 4 + 1) * u - e, (i // 4 + 1) * u - e)
    places = [(x, y, KEY_W - .10, KEY_H - .10, KEY_Z + .012) for x, y in KEY_AT] + [(x, y, CALL_W - .10, CALL_H - .10, KEY_Z + .012) for x, y in CALLS]
    # a cell is square and a key is not: as much of its height as keeps the letters' shape
    uvs = []
    for i, (_, _, w, h, _) in enumerate(places):
        u0, v0, u1, v1 = at(i)
        mid, half = (v0 + v1) / 2, (u1 - u0) / 2 * h / w
        uvs.append((u0, mid - half, u1, mid + half))
    add("shining", *quads(places, uvs), shining(), True)
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(b"PHN1" + b"".join(parts))
    print(os.path.getsize(args.out), "bytes:", args.out)
    if args.dump:
        np.savez(args.dump, **dump)


if __name__ == "__main__":
    main()
