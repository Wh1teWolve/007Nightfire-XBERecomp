"""Makes the chart table of Phoenix Base's control room: a model of our own in the place of the level's (its mesh "table").

    python tools/chart_table/make_table.py [--out FILE] [--dump FILE.npz]

It writes src/data/chart_table.pcg, which the build copies beside the exe as models/chart_table.pcg (src/game/chart_table.cpp
reads it): the body with its controls, then the glass with the chart (chart.py), and both again, longer, for the one in
Countdown's control room (its body wears the first one's picture). Metres, in the level's own space: x to the
right as one stands at the controls, y up, z towards oneself. The outside is the game's own table's to a few millimetres, as
what stops players and shots stays the level's. The light is in the corners' colours, as the level's is: what the room gives
the game's table, and the glow of the screen."""
import argparse
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.dont_write_bytecode = True
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "gadgets"), os.path.join(REPO, "tools", "famas")]
import chart  # noqa: E402
import fine_dxt1  # noqa: E402
from make_famas import pack_normals, strip_of  # noqa: E402

LEFT, RIGHT, FAR, NEAR = 15.507, 18.122, -20.113, -18.321  # the table's outside
MID = np.array([(LEFT + RIGHT) / 2, (FAR + NEAR) / 2])
TOP, UNDER, FOOT = 0.895, 0.441, -0.03  # the rim, the overhang's underside, below the floor
CORNER = 0.168  # cut off each corner
GLASS = (15.9245, -19.8045, 17.695, -18.621)  # as the game's
HOLE = (GLASS[0] - 0.083, GLASS[1] - 0.100, GLASS[2] + 0.100, GLASS[3] + 0.109)  # as the game's slope to it begins
BEVEL, UNDER_EDGE = 0.022, 0.003  # our glass goes out to the bezel's foot, and so far under it
SHEET = (HOLE[0] + BEVEL, HOLE[1] + BEVEL, HOLE[2] - BEVEL, HOLE[3] - BEVEL)
SHEET_Y = 0.884

W, H = 2048, 1024  # the body's picture
PER_M = 568  # its texels a metre over the top, which lies in it as seen from above
SIDE = (262, 200, 420)  # the outside's strip: its corner in the picture and texels a metre
BASE = (262, 398, 250)
PANEL = ((262, 544), (262, 686), 1200)  # the control panel's two halves
CELLS, CELL = (1524, 4), 64  # small pictures, 8 across


# ---- the body's shape

class Body:
    def __init__(self):
        self.p, self.n, self.uv, self.c = [], [], [], []

    def face(self, points, uv=None, colour=None, tint=1.0, normals=None):
        """A flat face, its corners going round to the left as one looks at it. colour: one, or one a corner, as shown on
        the screen; none for the room's light, times tint."""
        p = np.array(points, float)
        n = np.cross(p[1] - p[0], p[2] - p[0]) + (np.cross(p[2] - p[0], p[3] - p[0]) if len(p) > 3 else 0)
        if np.linalg.norm(n) < 1e-12:
            return
        n = np.tile(n / np.linalg.norm(n), (len(p), 1)) if normals is None else np.array(normals, float)
        uv = over(p) if uv is None else np.array(uv, float)
        if colour is None:
            c = np.array([room(a, b) for a, b in zip(p, n)]) * tint
        else:
            c = np.broadcast_to(np.array(colour, float), (len(p), 3))
        for k in range(1, len(p) - 1):
            i = [0, k, k + 1]
            if np.linalg.norm(np.cross(p[k] - p[0], p[k + 1] - p[0])) > 1e-12:
                self.p.append(p[i]), self.n.append(n[i]), self.uv.append(uv[i]), self.c.append(c[i])

    def between(self, a, b, colours=None, tint=1.0, uv=None):
        """The band between two loops, a the outer or lower one. colours: of a's corners and of b's."""
        k = len(a)
        for i in range(k):
            j = (i + 1) % k
            colour = None if colours is None else [colours[0][i], colours[0][j], colours[1][j], colours[1][i]]
            self.face([a[i], a[j], b[j], b[i]], None if uv is None else uv(i, a, b), colour, tint)


def over(p):
    """A place in the picture as seen from above."""
    p = np.atleast_2d(p)
    return np.c_[(p[:, 0] - LEFT) * PER_M + 2, (p[:, 2] - FAR) * PER_M + 2]


def room(p, n):
    """The light the room gives the game's own table there, a little less violet, and the screen's on what is near it."""
    far = np.clip((p[2] - FAR) / (NEAR - FAR), 0, 1)
    up = np.array([34, 40, 77.0]) * (1 - far) + np.array([42, 50, 95.0]) * far
    side = np.array([12, 14, 27.0]) + np.array([9, 11, 20.0]) * max(-n[2], 0) + np.array([3, 4, 8.0]) * max(n[2], 0)
    side = side * np.clip(0.35 + (p[1] - 0.0) / 0.55, 0.35, 1.15)
    share = max(n[1], 0) ** 1.4
    light = side * (1 - share) + up * share
    if n[1] < 0:
        light = side * (1 + 0.8 * n[1])
    if p[1] > 0.84:
        x, z = np.clip(p[0], SHEET[0], SHEET[2]), np.clip(p[2], SHEET[1], SHEET[3])
        to = np.array([x - p[0], 0, z - p[2]])
        d = np.linalg.norm(to)
        facing = max(float(n @ to) / d, 0) if d > 1e-6 else 0
        light = light + np.array([18, 46, 62.0]) * math.exp(-d / 0.07) * (0.45 * max(n[1], 0) + 1.5 * facing)
    return light


def eight(inset, y):
    x0, x1, z0, z1 = LEFT + inset, RIGHT - inset, FAR + inset, NEAR - inset
    c = CORNER - inset * 0.586
    return np.array([(x1 - c, y, z1), (x1, y, z1 - c), (x1, y, z0 + c), (x1 - c, y, z0), (x0 + c, y, z0), (x0, y, z0 + c), (x0, y, z1 - c), (x0 + c, y, z1)])


def rounded(box, grow, y, r, steps=4):
    """A box's outline with round corners, going round as eight does."""
    x0, z0, x1, z1 = box[0] - grow, box[1] - grow, box[2] + grow, box[3] + grow
    out = []
    for cx, cz, a in ((x1 - r, z1 - r, 90), (x1 - r, z0 + r, 0), (x0 + r, z0 + r, -90), (x0 + r, z1 - r, -180)):
        for k in range(steps + 1):
            t = math.radians(a - 90 * k / steps)
            out.append((cx + r * math.cos(t), y, cz + r * math.sin(t)))
    return np.array(out)


def filled(body, loop, tint=1.0, uv=None, colour=None):
    """A flat top, by its outline."""
    mid = loop.mean(0)
    for a, b in zip(loop, np.roll(loop, -1, 0)):
        t = [mid, a, b]
        body.face(t, None if uv is None else uv(np.array(t)), colour, tint)


def ring(body, outer, inner, tint=1.0):
    """The flat between two outlines, one round the other, of any number of corners."""
    way = lambda loop: np.unwrap(-np.arctan2(loop[:, 2] - MID[1], loop[:, 0] - MID[0]))
    a, b = way(outer), way(inner)
    k = int(np.argmin(np.abs((b - a[0] + math.pi) % (2 * math.pi) - math.pi)))
    inner = np.roll(inner, -k, 0)
    b = way(inner)
    b += round((a[0] - b[0]) / (2 * math.pi)) * 2 * math.pi
    a, b = np.r_[a, a[0] + 2 * math.pi], np.r_[b, b[0] + 2 * math.pi]
    outer, inner = np.vstack([outer, outer[:1]]), np.vstack([inner, inner[:1]])
    i = j = 0
    while i < len(outer) - 1 or j < len(inner) - 1:
        if j == len(inner) - 1 or (i < len(outer) - 1 and a[i + 1] <= b[j + 1]):
            body.face([outer[i], outer[i + 1], inner[j]], tint=tint)
            i += 1
        else:
            body.face([outer[i], inner[j + 1], inner[j]], tint=tint)
            j += 1


def plate(body, box, h, tint=1.0, r=0.008, cut=0.0025, y=TOP):
    """A thin plate laid on the rim, its edge bevelled."""
    low, edge, top = rounded(box, 0, y - 0.001, r, 3), rounded(box, 0, y + h - cut, r, 3), rounded(box, -cut, y + h, max(r - cut, 0.001), 3)
    body.between(low, edge, tint=tint)
    body.between(edge, top, tint=tint)
    filled(body, top, tint)


def cell(i, wide=1, tall=1):
    """A small picture's corners: left, top, right, foot."""
    x, y = CELLS[0] + i % 8 * CELL, CELLS[1] + i // 8 * CELL
    return x + 2, y + 2, x + wide * CELL - 2, y + tall * CELL - 2


def turned(body, x, z, profile, steps, picture, tint=1.0, colour=None, start=0.0):
    """What a lathe makes: radius and height from the outside in. picture: where it is seen from above in the texture."""
    x0, y0, x1, y1 = picture
    most = max(r for r, _ in profile)
    loop = lambda r, y: np.array([(x + r * math.cos(start - 2 * math.pi * k / steps), y, z + r * math.sin(start - 2 * math.pi * k / steps)) for k in range(steps)])
    where = lambda p: np.c_[(x0 + x1) / 2 + (p[:, 0] - x) / most * (x1 - x0) / 2, (y0 + y1) / 2 + (p[:, 2] - z) / most * (y1 - y0) / 2]
    for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
        a, b = loop(r0, h0), loop(r1, h1)
        for i in range(steps):
            j = (i + 1) % steps
            p = np.array([a[i], a[j], b[j], b[i]]) if r1 > 0 else np.array([a[i], a[j], b[i]])
            body.face(p, where(p), colour, tint)
    r, h = profile[-1]
    if r > 0:
        filled(body, loop(r, h), tint, where, colour)


def key(body, x, z, wide, deep, h, picture, y, tint=1.0, colour=None):
    """A key's cap: a flat top with sides that lean in."""
    x0, y0, x1, y1 = picture
    lean = min(0.0022, h / 2)
    low = [(x - wide / 2, y, z + deep / 2), (x + wide / 2, y, z + deep / 2), (x + wide / 2, y, z - deep / 2), (x - wide / 2, y, z - deep / 2)]
    top = [(a + lean * s, y + h, b + lean * t) for (a, _, b), (s, t) in zip(low, ((1, -1), (-1, -1), (-1, 1), (1, 1)))]
    where = [(x0, y1), (x1, y1), (x1, y0), (x0, y0)]
    inner = [(x0 + 5, y1 - 5), (x1 - 5, y1 - 5), (x1 - 5, y0 + 5), (x0 + 5, y0 + 5)]
    body.face(top, inner, colour, tint)
    dull = None if colour is None else np.array(colour, float) * 0.55
    for i in range(4):
        j = (i + 1) % 4
        body.face([low[i], low[j], top[j], top[i]], [where[i], where[j], inner[j], inner[i]], dull, tint * 0.8)


def louvre(body, at, right, out, wide, high, slats):
    """A vent in a side: a frame with leaning slats, dark behind them."""
    at, right, out, up = np.array(at, float), np.array(right, float), np.array(out, float), np.array([0, 1.0, 0])
    place = lambda u, v, d: at + right * u + up * v + out * d
    dark = [cell(68)[0] + 8, cell(68)[1] + 8]
    body.face([place(-wide / 2, -high / 2, 0.001), place(wide / 2, -high / 2, 0.001), place(wide / 2, high / 2, 0.001), place(-wide / 2, high / 2, 0.001)], [dark] * 4, tint=0.6)
    steel = np.array([cell(69)[0] + 20, cell(69)[1] + 20])
    e, d = 0.011, 0.005
    o = [(-wide / 2 - e, -high / 2 - e), (wide / 2 + e, -high / 2 - e), (wide / 2 + e, high / 2 + e), (-wide / 2 - e, high / 2 + e)]
    i = [(-wide / 2, -high / 2), (wide / 2, -high / 2), (wide / 2, high / 2), (-wide / 2, high / 2)]
    for k in range(4):
        m = (k + 1) % 4
        a, b, c, f = o[k], o[m], i[m], i[k]
        s = lambda q, by: (q[0] * (1 - by / wide), q[1] * (1 - by / high))
        body.face([place(*a, 0), place(*b, 0), place(*s(b, .006), d), place(*s(a, .006), d)], [steel] * 4)
        body.face([place(*s(a, .006), d), place(*s(b, .006), d), place(*c, d), place(*f, d)], [steel] * 4, tint=1.15)
        body.face([place(*f, d), place(*c, d), place(*c, 0.001), place(*f, 0.001)], [steel] * 4, tint=0.5)
    step = high / slats
    for k in range(slats):
        v = -high / 2 + step * k
        body.face([place(-wide / 2, v + step * .10, 0.0045), place(wide / 2, v + step * .10, 0.0045), place(wide / 2, v + step * .72, 0.0015), place(-wide / 2, v + step * .72, 0.0015)], [steel] * 4, tint=1.5)
        body.face([place(-wide / 2, v, 0.001), place(wide / 2, v, 0.001), place(wide / 2, v + step * .10, 0.0045), place(-wide / 2, v + step * .10, 0.0045)], [steel] * 4, tint=0.4)


def outside(body):
    """The block with the screen, its foot, and what is on their sides."""
    def strip(at):
        def uv(i, a, b):
            q = np.array([a[i], a[(i + 1) % 8], b[(i + 1) % 8], b[i]])
            along = np.linalg.norm(q[1] - q[0])
            shift = 0 if along > 1 else 2.0  # the cut corners have a piece of their own
            u = np.array([0, along, along, 0]) + shift
            if 1 < along < 2:
                u += 0.412
            return np.c_[at[0] + u * at[2], at[1] + (TOP - q[:, 1] if at is SIDE else UNDER - q[:, 1]) * at[2]]
        return uv
    side, base = strip(SIDE), strip(BASE)
    for (d0, y0), (d1, y1), tint in (((0.016, UNDER), (0, UNDER + 0.018), 0.8), ((0, UNDER + 0.018), (0, 0.806), 1), ((0, 0.806), (0.007, 0.810), 0.35),
                                     ((0.007, 0.810), (0.007, 0.817), 0.2), ((0.007, 0.817), (0, 0.821), 0.7), ((0, 0.821), (0, 0.879), 1)):
        body.between(eight(d0, y0), eight(d1, y1), tint=tint, uv=side)
    body.between(eight(0, 0.879), eight(0.005, 0.890))
    body.between(eight(0.005, 0.890), eight(0.017, TOP))
    body.between(eight(0.117, UNDER), eight(0.016, UNDER), tint=0.5)
    body.between(eight(0.150, FOOT), eight(0.150, 0.085), tint=0.45, uv=base)
    body.between(eight(0.150, 0.085), eight(0.117, 0.100), tint=0.5, uv=base)
    body.between(eight(0.117, 0.100), eight(0.117, UNDER), tint=0.75, uv=base)

    for x in (MID[0] - 0.72, MID[0] + 0.72):
        louvre(body, (x, 0.655, NEAR), (1, 0, 0), (0, 0, 1), 0.36, 0.13, 7)
        louvre(body, (x, 0.655, FAR), (-1, 0, 0), (0, 0, -1), 0.36, 0.13, 7)
    louvre(body, (RIGHT, 0.655, MID[1]), (0, 0, -1), (1, 0, 0), 0.36, 0.13, 7)
    louvre(body, (LEFT, 0.655, MID[1]), (0, 0, 1), (-1, 0, 0), 0.36, 0.13, 7)
    # the cables' box under the overhang at one end, and two of them into the floor
    x, dark = LEFT + 0.117, [cell(68)[0] + 30, cell(68)[1] + 30]
    for z in (MID[1] - 0.36, MID[1] - 0.29):
        way = [(x - 0.030, 0.30), (x - 0.034, 0.22), (x - 0.036, 0.12), (x - 0.030, 0.03), (x - 0.022, FOOT)]
        loops = [np.array([(a + 0.013 * math.cos(-t), y, z + 0.013 * math.sin(-t)) for t in np.arange(8) * math.pi / 4]) for a, y in reversed(way)]
        for a, b in zip(loops, loops[1:]):
            body.between(a, b, tint=0.9, uv=lambda *_: [dark] * 4)
    z0, z1, y0, y1, d = MID[1] - 0.42, MID[1] - 0.23, 0.27, 0.40, 0.062
    steel = [[cell(69)[0] + 20, cell(69)[1] + 20]] * 4
    a = [(x - d, y0, z0), (x - d, y0, z1), (x - d, y1, z1), (x - d, y1, z0)]
    b = [(x, y0 - .008, z0 - .008), (x, y0 - .008, z1 + .008), (x, y1 + .008, z1 + .008), (x, y1 + .008, z0 - .008)]
    body.face(a, steel, tint=1.2)
    for k in range(4):
        body.face([b[k], b[(k + 1) % 4], a[(k + 1) % 4], a[k]], steel)


def glow(t):
    """The screen's light on the slope round it, from the glass (0) to its top (1)."""
    t = min(max(t, 0), 1)
    fall = (1 - t) ** 1.5
    return np.array([26, 46, 74.0]) + np.array([26, 62, 74.0]) * fall


def rim(body):
    """The flat top, the bezel round the glass, and the slope in it."""
    hole = HOLE
    ring(body, eight(0.017, TOP), rounded(hole, 0.034, TOP, 0.040))
    y = TOP + 0.011
    loops = [rounded(hole, 0.034, TOP - 0.001, 0.040), rounded(hole, 0.0335, y - 0.005, 0.0395), rounded(hole, 0.029, y - 0.001, 0.035), rounded(hole, 0.025, y, 0.031)]
    for a, b in zip(loops, loops[1:]):
        body.between(a, b, tint=0.95)
    inner = [rounded(hole, 0.003, y, 0.012), rounded(hole, -0.001, y - 0.002, 0.009), rounded(hole, -0.003, TOP - 0.004, 0.008)]
    body.between(loops[-1], inner[0], tint=1.05)
    body.between(inner[0], inner[1])
    body.between(inner[1], inner[2])
    # the slope: from the bezel's top to the lit glass
    outer, foot = inner[2], rounded(SHEET, 0, SHEET_Y, 0.004)
    shares = (0, .4, .75, 1)
    steps = [outer * (1 - s) + foot * s for s in shares]
    for (a, s), (b, t) in zip(zip(steps, shares), zip(steps[1:], shares[1:])):
        body.between(a, b, [[glow(1 - s)] * len(a), [glow(1 - t)] * len(b)])


def bolt(body, x, z, r, y=TOP):
    """A socket screw, a large one in a washer."""
    steel, dark, k = cell(70), cell(68), 14 if r > .01 else 8
    if r > .01:
        turned(body, x, z, [(r * 1.55, y - .0005), (r * 1.5, y + r * .10), (r * 1.12, y + r * .12)], k, steel, 0.8)
    turned(body, x, z, [(r, y - .0003), (r * .88, y + r * .5)], k, steel, 1.12)
    turned(body, x, z, [(r * .5, y + r * .5 + .0003)], 6, dark, 0.45)


# the control panel: its box on the rim, and its parts by their place on it, metres from its far left corner
DESK = (MID[0] - 0.725, -18.466, MID[0] + 0.725, -18.353)
DEEP = DESK[3] - DESK[1]
DESK_Y = TOP + 0.0012
SCREENS = (0.024, 1.276)  # their left sides
SCREEN = (0.150, 0.077)
KEYS = (0.206, 0.0195, 0.0198, 10, 4)  # the first one's middle, how far apart, columns and rows
PADS = ((0.436, 4), (0.927, 4))  # the lit buttons' first middle, and columns
PAD_STEP, PAD = 0.0292, 0.0245
DIALS = (0.613, 0.837)
BALL = 0.725
SWITCHES = (1.075, 0.0335, 6)


def desk(body):
    x0, z0 = DESK[0], DESK[1]
    at = lambda s, t: (x0 + s, z0 + t)
    lip = 0.007
    loops = [rounded(DESK, 0, TOP - .001, .010, 3), rounded(DESK, 0, TOP + .0035, .010, 3), rounded(DESK, -.002, TOP + .0055, .008, 3),
             rounded(DESK, -lip + .001, TOP + .0055, .005, 3), rounded(DESK, -lip, DESK_Y, .004, 3)]
    for a, b, tint in zip(loops, loops[1:], (.9, 1.1, 1.1, .4)):
        body.between(a, b, tint=tint)
    half = (DESK[0] + DESK[2]) / 2

    def on_panel(p):
        k = int(np.mean(p[:, 0]) > half)
        (u, v), per = PANEL[k], PANEL[2]
        return np.c_[u + (p[:, 0] - (half if k else x0)) * per, v + (p[:, 2] - z0) * per]
    a, b, c, d = x0 + lip, DESK[2] - lip, z0 + lip, DESK[3] - lip
    for l, r in ((a, half), (half, b)):
        for m, n in ((c, (c + d) / 2), ((c + d) / 2, d)):
            p = np.array([(l, DESK_Y, n), (r, DESK_Y, n), (r, DESK_Y, m), (l, DESK_Y, m)])
            body.face(p, on_panel(p), tint=0.92)

    # two slim screens in frames
    for k, s in enumerate(SCREENS):
        box = (*at(s, 0.018), *at(s + SCREEN[0], 0.018 + SCREEN[1]))
        u0, v0, u1, v1 = cell(48 + 4 * k, 4, 2)
        steel = lambda i, a, b: [[cell(69)[0] + 20, cell(69)[1] + 20]] * 4
        o, i, g = rounded(box, .003, DESK_Y, .004, 2), rounded(box, .001, DESK_Y + .004, .003, 2), rounded(box, -.003, DESK_Y + .002, .002, 2)
        body.between(o, i, uv=steel, tint=.9)
        body.between(i, g, uv=steel, tint=.45)
        p = np.array([(box[0], DESK_Y + .0018, box[3]), (box[2], DESK_Y + .0018, box[3]), (box[2], DESK_Y + .0018, box[1]), (box[0], DESK_Y + .0018, box[1])])
        body.face(p, [(u0, v1), (u1, v1), (u1, v0), (u0, v0)], colour=(118, 118, 118))
    # small keys, a few of them lit
    s, t, step, across, down = KEYS
    for r in range(down):
        for c in range(across):
            if r == down - 1 and 3 <= c <= 6:
                continue
            key(body, *at(s + c * step, t + r * step), 0.0162, 0.0162, 0.0048, cell(r * 10 + c), DESK_Y, 1.15)
    key(body, *at(s + 4.5 * step, t + (down - 1) * step), 0.0162 + 3 * step, 0.0162, 0.0048, cell(33), DESK_Y, 1.15)
    # square buttons: most are dark, some shine
    for k, (s, across) in enumerate(PADS):
        for r in range(3):
            for c in range(across):
                i = r * across + c
                on = {0: {0: 40, 1: 40, 5: 41, 6: 43, 10: 40}, 1: {2: 40, 3: 40, 4: 42, 9: 41, 11: 43}}[k].get(i)
                spot = at(s + c * PAD_STEP, 0.0275 + r * PAD_STEP)
                key(body, *spot, PAD, PAD, 0.0050, cell(on if on else 44 + (i + k) % 4), DESK_Y, 1.1, (112, 112, 112) if on in (40, 43) else (88, 88, 88) if on else None)
    # two dials and the ball between them
    for s in DIALS:
        x, z = at(s, 0.053)
        turned(body, x, z, [(.0335, DESK_Y), (.0325, DESK_Y + .0025), (.0275, DESK_Y + .003)], 24, cell(69), .85)
        turned(body, x, z, [(.0245, DESK_Y + .002), (.0238, DESK_Y + .0125), (.0215, DESK_Y + .0150), (.0085, DESK_Y + .0142)], 24, cell(64, 2, 2), 1.2)
    x, z = at(BALL, 0.053)
    turned(body, x, z, [(.0370, DESK_Y), (.0355, DESK_Y + .0035), (.0290, DESK_Y + .0035), (.0262, DESK_Y + .0010)], 24, cell(69), .9)
    dome = [(.0262 * math.cos(q), DESK_Y - .006 + .0230 * math.sin(q)) for q in np.radians([12, 32, 52, 72])]
    turned(body, x, z, dome, 20, cell(66, 2, 2), 1.15)
    for side in (-1, 1):
        key(body, x + side * .0185, z + .0475, .030, .0085, .004, cell(45), DESK_Y, 1.1)
    # switches with a lamp over each
    s, step, count = SWITCHES
    for k in range(count):
        x, z = at(s + k * step, 0.066)
        turned(body, x, z, [(.0092, DESK_Y), (.0088, DESK_Y + .003), (.0050, DESK_Y + .003)], 12, cell(69), .9)
        lean = .0050 if k in (1, 4) else -.0050
        y, r = DESK_Y + .003, .0029
        foot = np.array([(x + r * math.cos(-q), y, z + r * math.sin(-q)) for q in np.arange(8) * math.pi / 4])
        head = np.array([(x + 1.15 * r * math.cos(-q), y + .0125, z + lean + 1.15 * r * math.sin(-q)) for q in np.arange(8) * math.pi / 4])
        spot = [cell(70)[0] + 30, cell(70)[1] + 30]
        body.between(foot, head, tint=1.1, uv=lambda *_: [spot] * 4)
        filled(body, head, 1.25, lambda p: np.array([spot] * 3))
        lamp = 71 if k in (0, 2, 3) else 76 if k == 5 else 77
        turned(body, x, at(0, 0.0275)[1], [(.0052, DESK_Y), (.0042, DESK_Y + .0025), (.0020, DESK_Y + .0034)], 8, cell(lamp), 1, (110, 110, 110) if lamp != 77 else None)


def fixings(body):
    for x, z in ((LEFT + .125, FAR + .125), (RIGHT - .125, FAR + .125), (LEFT + .125, NEAR - .125), (RIGHT - .125, NEAR - .125)):
        bolt(body, x, z, .0150)
    # covers on the other three sides of the rim
    for box in ((LEFT + .060, MID[1] - .43, LEFT + .222, MID[1] + .43), (RIGHT - .222, MID[1] - .43, RIGHT - .060, MID[1] + .43), (MID[0] - .60, FAR + .038, MID[0] + .60, FAR + .148)):
        wide, deep = box[2] - box[0], box[3] - box[1]
        plate(body, box, .0035, .94)
        for x in (box[0] + .014, box[2] - .014):
            for z in (box[1] + .014, box[3] - .014):
                bolt(body, x, z, .0046, TOP + .0035)
    # on them: slots of a loudspeaker at the left, sockets at the right, a row of lamps on the far one
    dark = cell(68)
    y = TOP + .0040
    slot = lambda x0, z0, x1, z1: body.face([(x0, y, z1), (x1, y, z1), (x1, y, z0), (x0, y, z0)], [[dark[0] + 30, dark[1] + 30]] * 4, tint=.35)
    for k in range(9):
        z = MID[1] - .060 + k * .015
        slot(LEFT + .092, z, LEFT + .190, z + .006)
    for k in range(4):
        x, z = RIGHT - .141, MID[1] - .105 + k * .07
        turned(body, x, z, [(.0215, y - .0004), (.0205, y + .003), (.0150, y + .003)], 14, cell(69), 1)
        turned(body, x, z, [(.0150, y + .003), (.0140, y + .0004)], 14, dark, .4)
        for q in range(5):
            t = q * 2 * math.pi / 5
            turned(body, x + .0075 * math.cos(t), z + .0075 * math.sin(t), [(.0016, y + .0003), (.0013, y + .002)], 4, cell(70), 1.2)
    for k in range(8):
        turned(body, MID[0] - .0875 + k * .025, FAR + .093, [(.0052, y - .0003), (.0042, y + .0022), (.0020, y + .0030)], 8, cell(71 if k not in (2, 5, 6) else 77), 1, (96, 96, 96) if k not in (2, 5, 6) else None)


# ---- the body's picture

FINE = 2


def tone(c, k=1.0):
    return tuple(int(v) for v in np.clip(np.array(c, float) * k, 0, 255))


def letters(size, bold=False):
    f = ImageFont.truetype("bahnschrift.ttf", round(size * FINE))
    f.set_variation_by_axes([600 if bold else 400, 100])
    return f


def soft(rng, w, h, across, down):
    """Noise from -1 to 1, its spots so many texels wide and tall."""
    small = rng.standard_normal((max(int(h / down), 2) + 2, max(int(w / across), 2) + 2)).astype(np.float32)
    return np.clip(np.asarray(Image.fromarray(small).resize((w, h), Image.BICUBIC)), -2, 2) / 2


def metal():
    """Dark painted steel over all of it: neutral, as the colour is in the light. Faint wear, dust in the corners."""
    rng = np.random.default_rng(7)
    a = np.full((H, W), 126.0)
    a += 4.5 * soft(rng, W, H, 240, 190) + 3 * soft(rng, W, H, 60, 50) + 2.2 * soft(rng, W, H, 30, 1.4) + 1.6 * rng.standard_normal((H, W))
    im = Image.new("L", (W * FINE, H * FINE), 0)
    d = ImageDraw.Draw(im)
    for _ in range(95):  # fine scratches, most along the grain
        x, y, long, turn = rng.uniform(0, W), rng.uniform(0, H), rng.uniform(8, 60), rng.normal(0, .30)
        d.line((x * FINE, y * FINE, (x + long * math.cos(turn)) * FINE, (y + long * math.sin(turn)) * FINE), fill=int(rng.uniform(40, 130)), width=1)
    a += np.asarray(im.resize((W, H), Image.BOX)).astype(float) * 0.16
    return a[..., None] * np.array([.93, 1.0, 1.04])


def shade(rgb, box, spread, share):
    """Darker round a thing that stands on the rim (metres), as dust and shadow make it."""
    (x0, y0), (x1, y1) = over([(box[0], 0, box[1])])[0], over([(box[2], 0, box[3])])[0]
    y, x = np.mgrid[0:H, 0:W]
    out = np.hypot(np.maximum(np.maximum(x0 - x, x - x1), 0), np.maximum(np.maximum(y0 - y, y - y1), 0))
    rgb *= (1 - share * np.exp(-out / spread) * (out > 0))[..., None]


def body_picture():
    rgb = metal()
    hole = (HOLE[0] - .034, HOLE[1] - .034, HOLE[2] + .034, HOLE[3] + .034)
    shade(rgb, hole, 9, .34)
    shade(rgb, DESK, 6, .34)
    for x, z in ((LEFT + .125, FAR + .125), (RIGHT - .125, FAR + .125), (LEFT + .125, NEAR - .125), (RIGHT - .125, NEAR - .125)):
        shade(rgb, (x - .018, z - .018, x + .018, z + .018), 5, .3)
    im = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((W * FINE, H * FINE), Image.BICUBIC)
    d = ImageDraw.Draw(im)
    k = FINE

    def seam(x0, y0, x1, y1, wide=2.2):
        d.line((x0 * k, y0 * k, x1 * k, y1 * k), fill=(52, 57, 62), width=round(wide * k))
        across = (1, 0) if x0 == x1 else (0, 1)
        d.line(((x0 + across[0] * 1.6) * k, (y0 + across[1] * 1.6) * k, (x1 + across[0] * 1.6) * k, (y1 + across[1] * 1.6) * k), fill=(140, 150, 157), width=k)

    # the rim's own seams, where its corner pieces meet the sides
    u = lambda x: (x - LEFT) * PER_M + 2
    v = lambda z: (z - FAR) * PER_M + 2
    for x in (LEFT + .262, RIGHT - .262):
        seam(u(x), v(FAR), u(x), v(hole[1]) - 1)
        seam(u(x), v(hole[3]) + 1, u(x), v(NEAR))
    for z in (FAR + .262, NEAR - .262):
        seam(u(LEFT), v(z), u(hole[0]) - 1, v(z))
        seam(u(hole[2]) + 1, v(z), u(RIGHT), v(z))
    # the outside: panels with a screw at each corner
    x, y, per = SIDE
    for a in (.70, 1.58):
        seam(x + a * per, y + .088 * per, x + a * per, y + .44 * per, 1.6)
    for a in (.68, .72, 1.56, 1.60):
        for b in (.112, .415):
            q = .0085 * per
            d.ellipse(((x + a * per - q) * k, (y + b * per - q) * k, (x + a * per + q) * k, (y + b * per + q) * k), fill=(70, 77, 83))
            d.line(((x + a * per - q * .6) * k, (y + b * per) * k, (x + a * per + q * .6) * k, (y + b * per) * k), fill=(32, 35, 38), width=2)
    x, y, per = BASE
    for a in (.34, 1.02, 1.70):
        seam(x + a * per, y, x + a * per, y + .33 * per, 1.5)
    panel(d)
    small(im, d)
    return im.resize((W, H), Image.LANCZOS)


SWITCH_WORDS = ("GRID", "DEPTH", "TRACK", "SONAR", "LINK", "LAMP")


def panel(d):
    """The control panel's face: darker, with thin lines between its parts and short words over them."""
    k, per = FINE, PANEL[2]
    ink, line = (222, 234, 242), (140, 153, 162)
    for half, (x, y) in enumerate(PANEL[:2]):
        d.rectangle(((x - 3) * k, (y - 2) * k, (x + .725 * per + 3) * k, (y + DEEP * per + 2) * k), fill=(74, 81, 88))
        first = .725 * half
        at = lambda s, t: ((x + (s - first) * per) * k, (y + t * per) * k)
        inside = lambda s: -.01 < s - first < .735

        def rule(s):
            if inside(s):
                d.line((*at(s, .016), *at(s, DEEP - .016)), fill=(46, 50, 55), width=round(1.6 * k))
                d.line((*at(s + .0012, .016), *at(s + .0012, DEEP - .016)), fill=(98, 107, 115), width=k)

        def word(s, t, text, size=9.5):
            if inside(s):
                d.text(at(s, t), text, font=letters(size), fill=ink, anchor="mm")
        for s in (.186, .405, .553, .897, 1.047, 1.262):
            rule(s)
        for s in DIALS:
            if inside(s):
                for n in range(25):
                    a = math.radians(-225 + n * 270 / 24)
                    r = .0375 if n % 4 else .0360
                    d.line((*at(s + math.cos(a) * r, .053 + math.sin(a) * r), *at(s + math.cos(a) * .0405, .053 + math.sin(a) * .0405)), fill=ink if n % 4 == 0 else line, width=round((1.5 if n % 4 == 0 else 1) * k))
        word(DIALS[0], .0998, "SCALE", 9)
        word(DIALS[1], .0998, "RANGE", 9)
        s, step, count = SWITCHES
        for n, text in enumerate(SWITCH_WORDS):
            word(s + n * step, .0405, text, 8.5)
            if inside(s + n * step):
                d.line((*at(s + n * step - .006, .087), *at(s + n * step + .006, .087)), fill=line, width=k)


def small(im, d):
    """The small pictures: caps, buttons, screens."""
    k = FINE
    X, Y = CELLS
    d.rectangle(((X - 6) * k, 0, W * k, H * k), fill=(60, 66, 72))
    spot = lambda i: ((X + i % 8 * CELL) * k, (Y + i // 8 * CELL) * k)
    q = CELL * k

    def cap(i, face, text="", colour=(226, 236, 242), size=28, bold=False):
        x, y = spot(i)
        d.rectangle((x, y, x + q - 1, y + q - 1), fill=tone(face, .62))
        d.rounded_rectangle((x + 6 * k, y + 6 * k, x + q - 6 * k, y + q - 6 * k), 5 * k, fill=tone(face))
        d.rounded_rectangle((x + 9 * k, y + 8 * k, x + q - 9 * k, y + q - 12 * k), 5 * k, fill=tone(face, 1.10))
        if text:
            d.text((x + q / 2, y + q / 2 - k), text, font=letters(size, bold), fill=colour, anchor="mm")
    for i, c in enumerate("1234567890QWERTYUIOPASDFGHJKL+ZXC    VBN"):
        cap(i, (72, 78, 84), c.strip())
    cap(33, (72, 78, 84))
    # lit: cyan, pale, amber, cyan with a sign; and dark ones
    for i, face, mark in ((40, (62, 168, 214), 0), (41, (132, 196, 220), 1), (42, (214, 142, 54), 2), (43, (44, 132, 186), 3), (44, (60, 66, 72), 0), (45, (60, 66, 72), None), (46, (60, 66, 72), 2), (47, (60, 66, 72), 3)):
        cap(i, face)
        x, y = spot(i)
        m, ink = q / 2, tone((14, 34, 46) if i < 44 else (176, 189, 198))
        if mark == 0:
            d.ellipse((x + m - 11 * k, y + m - 12 * k, x + m + 11 * k, y + m + 10 * k), outline=ink, width=3 * k)
        elif mark == 1:
            for t in (-9, 0, 9):
                d.line((x + m - 13 * k, y + m + t * k, x + m + 13 * k, y + m + t * k), fill=ink, width=3 * k)
        elif mark == 2:
            d.polygon([(x + m, y + m - 14 * k), (x + m + 14 * k, y + m + 10 * k), (x + m - 14 * k, y + m + 10 * k)], outline=ink, width=3 * k)
        elif mark == 3:
            d.line((x + m - 14 * k, y + m, x + m + 14 * k, y + m), fill=ink, width=3 * k)
            d.line((x + m, y + m - 14 * k, x + m, y + m + 13 * k), fill=ink, width=3 * k)
    # the two small screens, 4 by 2 cells each: rows 6 and 7 hold them
    for n, first in enumerate((48, 52)):
        x, y = spot(first)
        w, h = 4 * q, 2 * q
        d.rectangle((x, y, x + w - 1, y + h - 1), fill=(6, 20, 38))
        ice, sky = (150, 222, 250), (62, 160, 222)
        if n == 0:
            for r, (a, b) in enumerate((("PLOT", "07-26"), ("SCALE", "1:75 000"), ("LAMP", "64 %"))):
                yy = y + (26 + 30 * r) * k
                d.text((x + 16 * k, yy), a, font=letters(20), fill=sky, anchor="lm")
                d.text((x + w - 16 * k, yy), b, font=letters(22), fill=ice, anchor="rm")
            for c in range(18):
                d.rectangle((x + (16 + 12.6 * c) * k, y + 108 * k, x + (24.5 + 12.6 * c) * k, y + 116 * k), fill=sky if c < 11 else (16, 52, 82))
        else:
            for g in range(1, 6):
                d.line((x + w * g / 6, y + 12 * k, x + w * g / 6, y + h - 12 * k), fill=(14, 48, 76), width=k)
            for g in range(1, 4):
                d.line((x + 10 * k, y + h * g / 4, x + w - 10 * k, y + h * g / 4), fill=(14, 48, 76), width=k)
            rng = np.random.default_rng(3)
            for row, colour, high in ((.36, ice, 15), (.70, sky, 9)):
                t = np.linspace(0, 1, 150)
                wave = np.sin(t * 31) * np.exp(-((t - .4) / .18) ** 2) + .25 * np.sin(t * 90 + 1) + .12 * rng.standard_normal(150)
                d.line([(x + (12 + (w / k - 24) * a) * k, y + h * row - high * b * k) for a, b in zip(t, wave)], fill=colour, width=round(2.2 * k), joint="curve")
            d.text((x + w - 12 * k, y + 16 * k), "CH 2", font=letters(15), fill=sky, anchor="rm")
    # plain ones: dark, steel, a screw's steel, lamps
    for i, face in ((68, (22, 25, 28)), (69, (104, 114, 122)), (70, (128, 138, 146)), (71, (86, 200, 244)), (76, (236, 164, 70)), (77, (44, 52, 60))):
        x, y = spot(i)
        d.rectangle((x, y, x + q - 1, y + q - 1), fill=face)
        if i in (71, 76):
            d.ellipse((x + q * .3, y + q * .3, x + q * .7, y + q * .7), fill=tone(face, 1.25))
    # a dial from above: ribs on its edge, a line to its figure
    x, y = spot(64)
    m = q
    d.rectangle((x, y, x + 2 * q - 1, y + 2 * q - 1), fill=(66, 73, 79))
    for n in range(48):
        a = n * math.pi / 24
        d.line((x + m + math.cos(a) * m * .87, y + m + math.sin(a) * m * .87, x + m + math.cos(a) * m * .99, y + m + math.sin(a) * m * .99), fill=(30, 33, 36), width=2 * k)
    d.ellipse((x + m * .16, y + m * .16, x + m * 1.84, y + m * 1.84), fill=(84, 92, 99))
    d.ellipse((x + m * .64, y + m * .64, x + m * 1.36, y + m * 1.36), fill=(74, 81, 88))
    d.line((x + m * .62, y + m * .62, x + m * .27, y + m * .27), fill=(206, 218, 226), width=5 * k)
    # the ball: dark and smooth, the lamps over it on its far side
    x, y = spot(66)
    d.rectangle((x, y, x + 2 * q - 1, y + 2 * q - 1), fill=(40, 45, 50))
    for n in range(26):
        t = 1 - n / 26
        cx, cy = x + m * (1 - .10 * (1 - t)), y + m * (1 - .42 * (1 - t))
        d.ellipse((cx - m * t, cy - m * t, cx + m * t, cy + m * t), fill=tone((40, 45, 50), 1 + 2.0 * (1 - t) ** 1.6))


# ---- the file

def record(p, n, uv, colour, image):
    """A mesh as the game draws its own, one group, then its picture (tools/gadgets/make_grapple_gun.py: record)."""
    key = np.c_[p.reshape(-1, 3).round(5), n.reshape(-1, 3).round(3), uv.reshape(-1, 2).round(5), np.clip(colour.reshape(-1, 3), 0, 255).round()]
    table, at = np.unique(key, axis=0, return_inverse=True)
    raw = np.zeros((len(table), 7), "<u4")
    raw[:, :3] = table[:, :3].astype("<f4").view("<u4")
    raw[:, 3] = pack_normals(-table[:, 3:6])  # the game's normals point into the mesh
    r, g, b = table[:, 8:].astype("<u4").T
    raw[:, 4] = 0xFF000000 | r << 16 | g << 8 | b
    raw[:, 5:] = table[:, 6:8].astype("<f4").view("<u4")
    strip = strip_of(at.reshape(-1, 3)[:, [0, 2, 1]])
    if len(table) > 0xFFFF or len(strip) > 0xFFFF:
        sys.exit("too many vertices")
    mesh = struct.pack("<8I", 0x0645584B, 0, len(table), len(strip), 1, 0, 0, 0).ljust(0x60, b"\0")
    mesh += raw.tobytes() + b"\0" + np.array(strip, "<u2").tobytes() + b"\0" * 3
    mesh += struct.pack("<HHII", 0, 0xFFFF, len(strip) - 2, 0x007B01E0)
    levels = fine_dxt1.levels(image)
    return struct.pack("<I", len(mesh)) + mesh + struct.pack("<I", 1) + struct.pack("<3I", *image.size, len(levels)) + levels, len(table)


# Countdown's control room has a longer one, as deep and as high and turned a quarter round: its middle, its floor
LONG_MID, LONG_FLOOR, LONGER = (-19.505, -94.555), 5.708, 3.108 - (RIGHT - LEFT)
TAKES = 0.915, 0.945  # from the middle: between them it is drawn out, where nothing stands
LONG_LIGHT = np.array([1.10, 1.25, 0.95])  # that room's to this one's


def longer(p):
    d = p[..., 0] - MID[0]
    share = np.clip((np.abs(d) - TAKES[0]) / (TAKES[1] - TAKES[0]), 0, 1)
    out = p.copy()
    out[..., 0] = p[..., 0] + np.sign(d) * share * LONGER / 2
    return out


def in_countdown(part, lit):
    """A part of the table, longer and in Countdown's place; lit: its light is its own."""
    p, n, uv, c = part
    q = longer(p) - [MID[0], 0, MID[1]]
    place = np.stack([q[..., 2] + LONG_MID[0], q[..., 1] + LONG_FLOOR, -q[..., 0] + LONG_MID[1]], -1)
    return [place, np.stack([n[..., 2], n[..., 1], -n[..., 0]], -1), uv, c if lit else np.clip(c * LONG_LIGHT, 0, 255)]


def model(long=False):
    """The two parts: places, normals, uvs and colours by triangle, and the pictures. long: Countdown's."""
    body = Body()
    outside(body), rim(body), desk(body), fixings(body)
    x0, z0, x1, z1 = SHEET[0] - UNDER_EDGE, SHEET[1] - UNDER_EDGE, SHEET[2] + UNDER_EDGE, SHEET[3] + UNDER_EDGE
    glass = Body()
    glass.face([(x0, SHEET_Y, z1), (x1, SHEET_Y, z1), (x1, SHEET_Y, z0), (x0, SHEET_Y, z0)], [(0, 1), (1, 1), (1, 0), (0, 0)], (132, 132, 132))
    parts = []
    for b, size in ((body, (W, H)), (glass, (1, 1))):
        parts.append([np.array(b.p), np.array(b.n), np.array(b.uv) / size, np.array(b.c)])
    # the chart keeps its place and size, over the game's own glass; the sheet goes on round it
    per = chart.W / (GLASS[2] - GLASS[0])
    margins = [round(m * per) for m in (GLASS[0] - x0, GLASS[1] - z0, x1 - GLASS[2], z1 - GLASS[3])]
    if long:
        margins[0] += round(LONGER / 2 * per)
        margins[2] += round(LONGER / 2 * per)
        parts = [in_countdown(part, i == 1) for i, part in enumerate(parts)]
    return parts, [Image.new("RGB", (4, 4)) if long else body_picture(), chart.picture(margins, UNDER_EDGE * per).convert("RGB")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data", "chart_table.pcg"))
    ap.add_argument("--dump", help="also the parts and pictures, for a drawing of it")
    args = ap.parse_args()
    data = b"CHT2"
    for long in (False, True):
        parts, pictures = model(long)
        if args.dump and not long:
            np.savez(args.dump, **{f"{k}{i}": v for i, part in enumerate(parts) for k, v in zip("pnuc", part)}, body=np.asarray(pictures[0]), glass=np.asarray(pictures[1]))
        pictures[1] = pictures[1].resize((2048, 2048), Image.LANCZOS)  # a side is a power of two
        for part, image in zip(parts, pictures):
            made, count = record(*part, image)
            data += made
            print(len(part[0]), "triangles,", count, "vertices,", image.size)
    with open(args.out, "wb") as f:
        f.write(data)
    print(args.out, len(data), "bytes")


if __name__ == "__main__":
    main()
