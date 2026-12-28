"""Makes Night Shift's two hologram tables: models of our own in the places of the level's, in the manner of Phoenix Base's
chart table (tools/chart_table), whose controls and tools they take over.

    python tools/holo_table/make_table.py [--out FILE] [--dump FOLDER]

It writes src/data/holo_tables.pcg, which the build copies beside the exe as models/holo_tables.pcg (src/game/holo_table.cpp
reads it): each table's body with its controls, then its glass, in the place the level has its own.

"square" is the lobby's guard room's (levels 07000009 and 07000013, in the mesh of the room), "round" the office's (0700000A
and 07000012, the mesh office-N-ob6hologram_generator). Metres. A table is made round its own middle on the floor: x to the
right as one stands at the controls, y up, z towards oneself. The outside is the game's own table's to a few millimetres."""
import argparse
import importlib.util
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.dont_write_bytecode = True
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "chart_table")]
import plan  # noqa: E402

spec = importlib.util.spec_from_file_location("chart_make", os.path.join(REPO, "tools", "chart_table", "make_table.py"))
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)
cell, rounded = ct.cell, ct.rounded

SIZE, PER_M = 2048, 620  # the body's picture and its texels a metre over the top
STRIP = (752, 1300, 640)  # the tiers' sides: the picture's column of a side's middle, its top row, texels a metre
SEG, PLAIN = cell(80, 4, 1), cell(84)
ct.W = ct.H = SIZE
ct.PANEL = ((4, 1690), (4, 1850), 1200)
ct.SWITCH_WORDS = ("GRID", "FLOOR", "TRACK", "ALARM", "LINK", "LAMP")


class Table:
    def __init__(self, **k):
        self.__dict__.update(k)
        self.x, self.z = self.size[0] / 2, self.size[1] / 2
        self.main, self.trim = np.array(self.main, float), np.array(self.trim, float)  # the screen's light, the panels'


# heights from the floor, and how far in from the outside
SQUARE = Table(name="square", size=(2.030, 1.414), corner=.014, steps=3, main=(20, 228, 190), trim=(20, 228, 190), middle=(-22.228, -369.43, 30.935), turn=0,
               glass=(1.441, .966), glass_y=1.106, top=1.100, bezel=1.122, stand=(.5, .414),
               kick=(.235, .060), plinth=(.215, .400), belly=.457, groove=(.792, .817), shelf=.992, panel=((.006, .994), (.050, 1.044)),
               rim=(0, 1.044, 1.084), flat=.040, up=(37, 41, 38), side=(9, 11, 11), seg=.312, line=.22, green=True)
ROUND = Table(name="round", size=(2.342, 1.933), corner=.190, steps=9, main=(42, 212, 234), trim=(38, 218, 178), middle=(-.3155, 0, 3.0005), turn=180,
              glass=(1.587, 1.252), glass_y=.838, top=.841, bezel=.853, stand=(.484, .564),
              kick=(.150, .050), plinth=(.105, .175), belly=.188, groove=(.522, .548), shelf=.721, panel=((.005, .724), (.082, .784)),
              rim=(.056, .784, .824), flat=.112, up=(76, 97, 93), side=(15, 18, 20), seg=.352, line=.34, green=False)
T = SQUARE  # the table being made
SPOT = (0.0, 0.0, 0)  # x, z and quarter turns: a module is made at its own middle, then set in place


# ---- where a part stands, and the light there

def swung(v):
    c, s = ((1, 0), (0, 1), (-1, 0), (0, -1))[SPOT[2]]
    v = np.asarray(v, float)
    return np.stack([v[..., 0] * c + v[..., 2] * s, v[..., 1], -v[..., 0] * s + v[..., 2] * c], -1)


def placed(p):
    return swung(p) + [SPOT[0], 0, SPOT[1]]


def light(p, n):
    """The room's light, the screen's on what is near it, and the light panels' down the sides."""
    p, n = placed(p), swung(n)
    up, side = np.array(T.up, float), np.array(T.side, float)
    share = max(n[1], 0) ** 1.4
    tall = np.clip(.40 + .75 * p[1] / T.shelf, .35, 1.1)
    out = side * tall * (1 + .55 * max(n[2], 0) + .20 * max(-n[0], 0)) * (1 - share) + up * share
    if n[1] < 0:
        out = out * (1 + .75 * n[1])
    if p[1] < T.shelf - .001:
        out = out + T.trim * .17 * math.exp(-(T.shelf - p[1]) / .15) * (1 - share)
    if p[1] > T.top - .03:
        x, z = np.clip(p[0], -T.glass[0] / 2, T.glass[0] / 2), np.clip(p[2], -T.glass[1] / 2, T.glass[1] / 2)
        to = np.array([x - p[0], 0, z - p[2]])
        d = np.linalg.norm(to)
        facing = max(float(n @ to) / d, 0) if d > 1e-6 else 0
        out = out + T.main * (math.exp(-d / .07) * (.17 * max(n[1], 0) + .40 * facing) + .035 * math.exp(-d / .3))
    return out


def over(p):
    p = placed(np.atleast_2d(p))
    return np.c_[(p[:, 0] + T.x) * PER_M + 2, (p[:, 2] + T.z) * PER_M + 2]


ct.room, ct.over, ct.MID = light, over, np.zeros(2)


class Body(ct.Body):
    def face(self, points, *a, **k):
        first = len(self.p)
        super().face(points, *a, **k)
        for i in range(first, len(self.p)):
            self.p[i], self.n[i] = placed(self.p[i]), swung(self.n[i])


def flat(picture, share=.5):
    """One spot of a small picture, for all of a face's corners."""
    x, y = (picture[0] + picture[2]) / 2, picture[1] + (picture[3] - picture[1]) * share
    return [[x, y]] * 4


# ---- the outside, by its outline

class Outline:
    """The table's outline, going round as ct.rounded does: for every place on it the way out, the side it is on and how far
    along. The light panels begin and end at places of it."""

    def __init__(self):
        r, k = T.corner, T.steps
        half = np.array([T.x, T.z])
        at, out, lit = [], [], {}
        ends = ((1, 1), (1, -1), (-1, -1), (-1, 1), (1, 1))
        for s in range(4):
            a, b = np.array(ends[s]) * (half - r), np.array(ends[s + 1]) * (half - r)
            for i in range(k + 1):
                t = math.radians(90 - 90 * s - 90 * i / k)
                if i < k and r > .05:
                    lit[len(at)] = (i / k, (i + 1) / k)
                at.append(a), out.append((math.cos(t), math.sin(t)))
            long = np.linalg.norm(b - a)
            end, gap = (.022, .036) if r > .05 else (.050, .036)
            n = round((long - 2 * end + gap) / (T.seg + gap))
            wide = (long - 2 * end + gap) / n - gap
            for i in range(n):
                for j in range(7):
                    if j < 6:
                        lit[len(at)] = (j / 6, (j + 1) / 6)
                    at.append(a + (b - a) * (end + i * (wide + gap) + wide * j / 6) / long), out.append(out[-1] if j or i else (math.cos(math.radians(-90 * s)), math.sin(math.radians(-90 * s))))
        self.at, self.out, self.lit, self.n = np.array(at), np.array(out), lit, len(at)
        # how far along its side a place is, from the side's middle
        p = self.at + self.out * r
        step = np.r_[0, np.cumsum(np.hypot(*(np.roll(p, -1, 0) - p).T))]
        self.round = step[-1]
        near = next(i for i in range(self.n) if self.out[i][1] > .999)
        turn = 4 * (T.x + T.z) - 8 * r + 2 * math.pi * r
        self.s = (step[:-1] - step[near] + T.x - r) % self.round
        self.mids = np.array([0, turn / 4, turn / 2, turn * 3 / 4, turn])
        self.long = np.array([T.x, T.z, T.x, T.z, T.x]) * 2

    def loop(self, inset, y):
        r = T.corner
        if inset < r - .006:
            q = self.at + self.out * (r - inset)
        else:  # past its own radius the outline goes in with small corners
            half = np.array([T.x, T.z])
            q = self.at * (half - inset - .006) / (half - r) + self.out * .006
        return np.c_[q[:, 0], np.full(self.n, y), q[:, 1]]

    def pairs(self):
        for i in range(self.n):
            yield i, (i + 1) % self.n


def band(body, o, low, high, tint=1.0, colour=None, uv=None, bend=None, only=None, sunk=0.0):
    """Between two loops: (how far in, height) of each. bend: the two loops' own ways up, for a round profile. colour(i, which,
    way): a corner's own. sunk: so far inside."""
    a, b = o.loop(*low), o.loop(*high)
    d = np.array([high[1] - low[1], high[0] - low[0]], float)  # out, up
    d /= np.linalg.norm(d)
    ways = [d, d] if bend is None else [np.array(w, float) for w in bend]
    push = np.c_[o.out[:, 0] * d[0], np.full(o.n, d[1]), o.out[:, 1] * d[0]] * sunk
    a, b = a - push, b - push
    for i, j in o.pairs():
        if only is not None and not only(i):
            continue
        n = [np.array([o.out[k][0] * w[0], w[1], o.out[k][1] * w[0]]) for k, w in ((i, ways[0]), (j, ways[0]), (j, ways[1]), (i, ways[1]))]
        c = None if colour is None else [colour(i, 0), colour(j, 0), colour(j, 1), colour(i, 1)]
        body.face([a[i], a[j], b[j], b[i]], strip(o, i, j, low[1], high[1]) if uv is None else uv(i), c, tint, n)


def strip(o, i, j, y0, y1):
    u0, u1 = o.s[i], o.s[j]
    if u1 < u0 - 1e-6:
        u1 += o.round
    m = o.mids[np.argmin(np.abs(o.mids - (u0 + u1) / 2))]
    x, y, per = STRIP
    return [(x + (u0 - m) * per, y + (T.shelf - y0) * per), (x + (u1 - m) * per, y + (T.shelf - y0) * per), (x + (u1 - m) * per, y + (T.shelf - y1) * per), (x + (u0 - m) * per, y + (T.shelf - y1) * per)]


def outside(body, o):
    g0, g1 = T.groove
    steps = lambda a, b, n: [a + (b - a) * k / n for k in range(n + 1)]
    shut = lambda i: flat(cell(68))
    band(body, o, (T.kick[0], -.02), (T.kick[0], T.kick[1]), .35, uv=shut)
    band(body, o, (T.kick[0], T.kick[1]), (T.plinth[0], T.kick[1] + .004), .4, uv=shut)
    band(body, o, (T.plinth[0], T.kick[1] + .004), (T.plinth[0], T.plinth[1]), .62)
    band(body, o, (T.plinth[0], T.plinth[1]), (T.plinth[0] + .001, T.belly), .3)
    band(body, o, (T.plinth[0], T.belly), (.014, T.belly), .5, uv=shut)
    band(body, o, (.014, T.belly), (0, T.belly + .014), .8)
    for a, b in zip(steps(T.belly + .014, g0 - .004, 3), steps(T.belly + .014, g0 - .004, 3)[1:]):
        band(body, o, (0, a), (0, b))
    band(body, o, (0, g0 - .004), (.004, g0), 1.5)
    # the groove between the tiers, a thin light at its back
    dark = lambda i: flat(cell(68))
    lit = lambda k: lambda i, w: T.trim * k * (.65 + .35 * abs(math.cos(o.s[i] * 2.2)))
    plain = lambda i: flat(PLAIN)
    band(body, o, (.004, g0), (.015, g0 + .001), .8, uv=dark)
    mid = (g0 + g1) / 2
    band(body, o, (.015, g0), (.015, mid - .005), .4, uv=dark)
    band(body, o, (.015, mid - .005), (.015, mid + .005), colour=lit(T.line * 2.1), uv=plain)
    band(body, o, (.015, mid + .005), (.015, g1), .4, uv=dark)
    band(body, o, (.015, g1), (.004, g1), .4, uv=dark)
    band(body, o, (.004, g1), (0, g1 + .004), .9)
    for a, b in zip(steps(g1 + .004, T.shelf - .006, 4), steps(g1 + .004, T.shelf - .006, 4)[1:]):
        band(body, o, (0, a), (0, b))
    (i0, y0), (i1, y1) = T.panel
    band(body, o, (0, T.shelf - .006), (i0, y0), 1.0, colour=lambda i, w: np.array(T.up) * .9 + T.trim * .30)
    # the light panels: lit glass a little sunk in a frame
    at = lambda t: (i0 + (i1 - i0) * t, y0 + (y1 - y0) * t)
    frame = lambda i, w: np.array(T.up) * .75 + T.trim * .26
    steel = lambda i: flat(cell(69), .3)
    a, b = .13, .87
    band(body, o, at(0), at(a), colour=frame, uv=steel)
    band(body, o, at(b), at(1), colour=lambda i, w: np.array(T.up) * .4 + T.trim * .16, uv=steel)
    band(body, o, at(a), at(b), colour=frame, uv=steel, only=lambda i: i not in o.lit)
    x0, v0, x1, v1 = SEG
    where = lambda i: [(x0 + (x1 - x0) * o.lit[i][0], v1), (x0 + (x1 - x0) * o.lit[i][1], v1), (x0 + (x1 - x0) * o.lit[i][1], v0), (x0 + (x1 - x0) * o.lit[i][0], v0)]
    band(body, o, at(a), at(b), colour=lambda i, w: (128, 128, 128), uv=where, only=lambda i: i in o.lit, sunk=.0025)
    # the glossy rim: black, with the light lying in it, most at the middle of each side
    r0, y0, y1 = T.rim
    band(body, o, (i1, y0), (r0 + .010, y0), .25, uv=dark)
    high = y1 - y0
    profile = [(r0 + .010, 0, (.35, -.94)), (r0 + .003, .16, (.85, -.53)), (r0, .40, (1, 0)), (r0 + .002, .62, (.94, .34)), (r0 + .007, .82, (.77, .64)), (r0 + .014, .94, (.45, .89)), (r0 + .022, 1, (.12, .99))]
    shine = {0: 0, 1: .06, 2: .30, 3: .85, 4: .62, 5: .16, 6: .03}

    def gloss(k):
        def colour(i, which):
            m = int(np.argmin(np.abs(o.mids - o.s[i])))
            u = (o.s[i] - o.mids[m]) / o.long[m]
            t = math.exp(-(u / .30) ** 2)
            v = shine[k + which] * (.10 + t)
            return np.array([7, 10, 10.0]) + T.trim * v + np.array([120, 120, 120.0]) * max(v - .45, 0)
        return colour
    for k, (p, q) in enumerate(zip(profile, profile[1:])):
        band(body, o, (p[0], y0 + high * p[1]), (q[0], y0 + high * q[1]), colour=gloss(k), uv=plain, bend=(p[2], q[2]))
    # the top's bevel, and its flat to the frame round the glass
    s0 = r0 + .022
    top = lambda i: None
    a, b = o.loop(s0, y1), o.loop(T.flat, T.top)
    body.between(a, b, tint=.86)
    gx, gz = T.glass[0] / 2, T.glass[1] / 2
    hole = (-gx - .016, -gz - .016, gx + .016, gz + .016)
    mid = split(rounded(hole, .050, T.top, .050))
    foot = split(rounded(hole, .018, T.top, .024))
    outer = np.array([b[0]] + [b[i] for i in range(1, o.n)])
    ct.ring(body, outer, mid)
    body.between(mid, foot)
    y = T.bezel
    loops = [split(rounded(hole, g, h, r)) for g, h, r in ((.018, T.top - .001, .024), (.0175, y - .005, .0235), (.0135, y - .001, .019), (.010, y, .016), (.003, y, .010), (-.001, y - .002, .007), (-.003, y - .005, .006))]
    for (a, b), tint in zip(zip(loops, loops[1:]), (.9, 1.1, 1.2, 1.1, 1.2, 1.1)):
        body.between(a, b, tint=tint)
    edge = split(rounded((-gx, -gz, gx, gz), 0, T.glass_y, .003))
    glow = lambda t: np.array(T.up) * .35 + T.main * (.26 + .42 * t ** 1.5)
    for s, t in ((0, .5), (.5, 1)):
        body.between(loops[-1] * (1 - s) + edge * s, loops[-1] * (1 - t) + edge * t, [[glow(s)] * len(edge), [glow(t)] * len(edge)])


def split(loop, n=6):
    """A loop's four long lines in pieces, so that light can change along them."""
    out = []
    for a, b in zip(loop, np.roll(loop, -1, 0)):
        k = n if np.linalg.norm(b - a) > .3 else 1
        out += [a + (b - a) * i / k for i in range(k)]
    return np.array(out)


def lamp(body, at, right, out, picture, size=.021):
    """A small square lamp in a side, in a frame."""
    at, right, out, up = (np.array(v, float) for v in (at, right, out, (0, 1, 0)))
    q = lambda s, d: [at + right * u * s / 2 + up * v * s / 2 + out * d for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    a, b, c = q(size + .012, 0), q(size + .009, .0035), q(size, .0035)
    for k in range(4):
        m = (k + 1) % 4
        body.face([a[k], a[m], b[m], b[k]], flat(cell(69)))
        body.face([b[k], b[m], c[m], c[k]], flat(cell(69)), tint=1.2)
    body.face(q(size, .002), flat(picture), (128, 128, 128))


def sides(body):
    y = (T.belly + T.groove[0]) / 2
    for x in (-.64, .64):
        ct.louvre(body, (x, y, T.z), (1, 0, 0), (0, 0, 1), .36, .13, 7)
        ct.louvre(body, (x, y, -T.z), (-1, 0, 0), (0, 0, -1), .36, .13, 7)
    ct.louvre(body, (T.x, y, 0), (0, 0, -1), (1, 0, 0), .36, .13, 7)
    ct.louvre(body, (-T.x, y, 0), (0, 0, 1), (-1, 0, 0), .36, .13, 7)
    # the lamps at the corner, where the game's own has them
    y, z = (T.groove[1] + T.shelf) / 2 - .004, T.z - max(T.corner, .05) - .085
    for k, c in ((0, 76), (1, 71)):
        lamp(body, (-T.x, y, z + .045 * k), (0, 0, 1), (-1, 0, 0), cell(c))
    lamp(body, (-T.x + max(T.corner, .05) + .045, y, T.z), (1, 0, 0), (0, 0, 1), cell(76))


# ---- the controls: the chart table's desk on the near side, a smaller plate on each of the others

def fader(body, x, z, long, share, y):
    """A slot with a cap that slides in it."""
    a = [(x - .0022, y + .0003, z + long / 2), (x + .0022, y + .0003, z + long / 2), (x + .0022, y + .0003, z - long / 2), (x - .0022, y + .0003, z - long / 2)]
    body.face(a, flat(cell(68)), tint=.3)
    ct.key(body, x, z + long * (.5 - share) * .86, .0165, .0100, .0075, cell(45), y, 1.35)
    body.face([(x - .007, y + .0078, z + long * (.5 - share) * .86 + .0009), (x + .007, y + .0078, z + long * (.5 - share) * .86 + .0009), (x + .007, y + .0078, z + long * (.5 - share) * .86 - .0009), (x - .007, y + .0078, z + long * (.5 - share) * .86 - .0009)], flat(cell(71)), (110, 110, 110))


def screen(body, x, z, wide, deep, first, y):
    box = (x - wide / 2, z - deep / 2, x + wide / 2, z + deep / 2)
    steel = lambda i, a, b: flat(cell(69), .3)
    o, i, g = rounded(box, .003, y, .004, 2), rounded(box, .001, y + .004, .003, 2), rounded(box, -.003, y + .002, .002, 2)
    body.between(o, i, uv=steel, tint=.9)
    body.between(i, g, uv=steel, tint=.45)
    u0, v0, u1, v1 = cell(first, 4, 2)
    body.face([(box[0], y + .0018, box[3]), (box[2], y + .0018, box[3]), (box[2], y + .0018, box[1]), (box[0], y + .0018, box[1])], [(u0, v1), (u1, v1), (u1, v0), (u0, v0)], (122, 122, 122))


def plate(body, wide, deep):
    """A dark plate for controls, let into a frame; the height of its face."""
    box = (-wide / 2, -deep / 2, wide / 2, deep / 2)
    y = T.top
    loops = [rounded(box, 0, y - .001, .010, 3), rounded(box, 0, y + .0035, .010, 3), rounded(box, -.002, y + .0055, .008, 3), rounded(box, -.006, y + .0055, .005, 3), rounded(box, -.007, y + .0012, .004, 3)]
    for a, b, tint in zip(loops, loops[1:], (.9, 1.1, 1.1, .4)):
        body.between(a, b, tint=tint)
    face = lambda p: np.array(flat(cell(86))[:1] * len(p))
    ct.filled(body, loops[-1], .95, face)
    return y + .0012


def pads(body, x, z, across, down, on, y, step=.0292):
    for r in range(down):
        for c in range(across):
            k = on.get((r, c))
            ct.key(body, x + (c - (across - 1) / 2) * step, z + (r - (down - 1) / 2) * step, .0245, .0245, .0050, cell(k if k else 44 + (r * 3 + c) % 4), y, 1.1,
                   None if k is None else (112, 112, 112) if k in (40, 43) else (92, 92, 92))


def wing(body, lit, first):
    """On the table's short sides: a screen, buttons and faders."""
    y = plate(body, .62, .128)
    pads(body, -.205, 0, 5, 3, lit, y)
    screen(body, -.038, 0, .138, .071, first, y)
    for k, share in enumerate((.72, .40, .58, .25, .66)):
        fader(body, .066 + .026 * k, .004, .074, share, y)
    for k in range(5):
        ct.turned(body, .066 + .026 * k, -.046, [(.0050, y), (.0040, y + .0024), (.0019, y + .0032)], 8, cell(71 if k in (0, 2, 4) else 77), 1, (112, 112, 112) if k in (0, 2, 4) else None)
    x = .250
    ct.turned(body, x, 0, [(.0335, y), (.0325, y + .0025), (.0275, y + .003)], 24, cell(69), .85)
    ct.turned(body, x, 0, [(.0245, y + .002), (.0238, y + .0125), (.0215, y + .0150), (.0085, y + .0142)], 24, cell(64, 2, 2), 1.2)
    for s in range(-3, 4):  # marks round the dial
        t = math.radians(s * 42 - 90)
        ct.turned(body, x + math.cos(t) * .0405, math.sin(t) * .0405, [(.0021, y + .0002), (.0016, y + .0012)], 6, cell(71 if s < 1 else 77), 1, (108, 108, 108) if s < 1 else None)


def back(body):
    """On the far side: the loudspeaker's slots, a row of buttons, sockets."""
    y = plate(body, 1.02, .092)
    dark = cell(68)
    for k in range(11):
        x = -.44 + k * .0135
        body.face([(x, y + .0003, .026), (x + .006, y + .0003, .026), (x + .006, y + .0003, -.026), (x, y + .0003, -.026)], flat(dark), tint=.3)
    pads(body, -.075, 0, 10, 2, {(0, 0): 40, (0, 1): 40, (0, 4): 41, (0, 7): 43, (1, 2): 40, (1, 5): 42, (1, 8): 40, (1, 9): 43}, y)
    for k in range(5):
        x = .175 + k * .058
        ct.turned(body, x, 0, [(.0205, y), (.0195, y + .003), (.0145, y + .003)], 14, cell(69), 1)
        ct.turned(body, x, 0, [(.0145, y + .003), (.0135, y + .0004)], 14, dark, .4)
        for q in range(5):
            t = q * 2 * math.pi / 5
            ct.turned(body, x + .0073 * math.cos(t), .0073 * math.sin(t), [(.0016, y + .0003), (.0013, y + .002)], 4, cell(70), 1.2)


def middle_of(half, glass):
    """Of the flat between the frame round the glass and the bevel, from the table's middle."""
    return ((glass / 2 + .034) + (half - T.flat)) / 2


DESK = (.725, .113)


def controls(body):
    global SPOT
    x, z = middle_of(T.x, T.glass[0]), middle_of(T.z, T.glass[1])
    ct.TOP, ct.DESK_Y = T.top, T.top + .0012
    ct.DESK = (-DESK[0], z - DESK[1] / 2, DESK[0], z + DESK[1] / 2)
    ct.desk(body)
    lit = {(0, 0): 40, (0, 1): 40, (0, 3): 43, (1, 2): 41, (1, 4): 40, (2, 0): 42, (2, 3): 40}
    SPOT = (x, 0, 1)
    wing(body, lit, 52)
    SPOT = (-x, 0, 3)
    wing(body, {(0, 4): 40, (0, 2): 41, (1, 0): 40, (1, 1): 43, (2, 4): 42, (2, 2): 40}, 52)
    SPOT = (0, -z, 2)
    back(body)
    SPOT = (0, 0, 0)
    for a in (-1, 1):  # a screw in each corner of the top
        for b in (-1, 1):
            u = T.flat + (.040 if T.corner < .05 else .062)
            ct.bolt(body, a * (T.x - u), b * (T.z - u), .0120, T.top)


# ---- the body's picture

def body_picture():
    rgb = ct.metal()
    gx, gz = T.glass[0] / 2 + .034, T.glass[1] / 2 + .034
    ct.shade(rgb, (-gx, -gz, gx, gz), 9, .34)
    x, z = middle_of(T.x, T.glass[0]), middle_of(T.z, T.glass[1])
    for box in (ct.DESK, (-.51, -z - .046, .51, -z + .046), (x - .064, -.31, x + .064, .31), (-x - .064, -.31, -x + .064, .31)):
        ct.shade(rgb, box, 6, .34)
    k = ct.FINE
    im = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((SIZE * k, SIZE * k), Image.BICUBIC)
    d = ImageDraw.Draw(im)
    u, v = lambda x: (x + T.x) * PER_M + 2, lambda z: (z + T.z) * PER_M + 2

    def seam(x0, y0, x1, y1, wide=2.2):
        d.line((x0 * k, y0 * k, x1 * k, y1 * k), fill=(48, 53, 56), width=round(wide * k))
        a, b = (1.6, 0) if abs(x1 - x0) < abs(y1 - y0) else (0, 1.6)
        d.line(((x0 + a) * k, (y0 + b) * k, (x1 + a) * k, (y1 + b) * k), fill=(146, 156, 160), width=k)
    c = T.flat * .4 + T.corner * .29
    for a in (-1, 1):  # mitred corners, as the game's own top has
        for b in (-1, 1):
            seam(u(a * (gx - .004)), v(b * (gz - .004)), u(a * (T.x - c)), v(b * (T.z - c)))
    # the sides: panels with a screw at each corner, in both tiers
    x, y, per = STRIP
    tiers = ((T.shelf - .012, T.groove[1] + .008), (T.groove[0] - .008, T.belly + .018))
    row = lambda h: y + (T.shelf - h) * per
    for s in (-.40, .40, -.86, .86):
        for top, foot in tiers:
            seam(x + s * per, row(top), x + s * per, row(foot), 1.7)
            for side in (-.022, .022):
                for h in (top - .022, foot + .022):
                    q, a, b = .0075 * per, x + (s + side) * per, row(h)
                    d.ellipse(((a - q) * k, (b - q) * k, (a + q) * k, (b + q) * k), fill=(74, 82, 86))
                    d.line(((a - q * .6) * k, b * k, (a + q * .6) * k, b * k), fill=(32, 35, 38), width=2)
    d.text(((x + .43 * per) * k, row(tiers[0][0] - .080) * k), "HOLO PROJECTOR  02", font=ct.letters(13, True), fill=(176, 190, 192), anchor="lm")
    d.text(((x + .43 * per) * k, row(tiers[0][0] - .106) * k), "MAX 40 KG ON GLASS", font=ct.letters(9.5), fill=(146, 158, 160), anchor="lm")
    ct.panel(d)
    ct.small(im, d)
    own(im, d)
    out = np.asarray(im.resize((SIZE, SIZE), Image.LANCZOS)).astype(float)
    tinted(out)
    return Image.fromarray(np.clip(np.rint(out), 0, 255).astype(np.uint8))


def box_of(i, wide=1, tall=1):
    x, y = ct.CELLS[0] + i % 8 * ct.CELL, ct.CELLS[1] + i // 8 * ct.CELL
    return x, y, x + wide * ct.CELL, y + tall * ct.CELL


def own(im, d):
    """The small pictures of these tables alone: the light panels' glass, a plain one, a plate's face, the first screen."""
    k = ct.FINE
    x0, y0, x1, y1 = box_of(80, 4, 1)
    h, w = (y1 - y0) * k, (x1 - x0) * k
    v, u = np.mgrid[0:h, 0:w]
    u, v = np.abs(u / (w - 1) * 2 - 1), v / (h - 1)
    t = np.clip(1 - u ** 5, 0, 1) * np.clip(1 - np.abs(v * 2 - 1) ** 5, 0, 1)
    t = t * (.62 + .38 * np.exp(-((v - .58) / .30) ** 2)) * (.80 + .20 * np.exp(-(u / .55) ** 2))
    low, high = T.trim * .34 + 14, T.trim * .42 + 142
    im.paste(Image.fromarray(np.clip(low + (high - low) * t[..., None], 0, 255).astype(np.uint8)), (x0 * k, y0 * k))
    for i, c in ((84, (128, 128, 128)), (86, (70, 77, 83))):
        a, b, e, f = box_of(i)
        d.rectangle((a * k, b * k, e * k, f * k), fill=c)
    x, y, x1, y1 = (q * k for q in box_of(48, 4, 2))
    d.rectangle((x, y, x1 - 1, y1 - 1), fill=(6, 20, 38))
    ice, sky = (150, 222, 250), (62, 160, 222)
    for r, (a, b) in enumerate((("TOWER", "A-01"), ("LEVEL", "34"), ("BEAM", "72 %"))):
        yy = y + (24 + 30 * r) * k
        d.text((x + 16 * k, yy), a, font=ct.letters(20), fill=sky, anchor="lm")
        d.text((x1 - 16 * k, yy), b, font=ct.letters(23, True), fill=ice, anchor="rm")
    for c in range(18):
        d.rectangle((x + (16 + 12.6 * c) * k, y + 106 * k, x + (24.5 + 12.6 * c) * k, y + 115 * k), fill=ice if c < 13 else (16, 52, 82))


def tinted(rgb):
    """What is lit blue on the chart table shines here in the table's own light; the square one's first screen is green, dark
    on light, as the game's little display is."""
    pure = T.main / T.main.max()
    for i, wide, tall in ((40, 2, 1), (43, 1, 1), (71, 1, 1), (48, 4, 2), (52, 4, 2)):
        x0, y0, x1, y1 = box_of(i, wide, tall)
        part = rgb[y0:y1, x0:x1]
        low, high = part.min(-1, keepdims=True), part.max(-1, keepdims=True)
        part[:] = low + (high - low) * pure
        if i == 48 and T.green:
            t = np.clip((high - 38) / 175, 0, 1)
            part[:] = np.array([92, 226, 66.0]) * (1 - t) + np.array([6, 44, 22.0]) * t


# ---- the two tables

def model(table):
    """The two parts, places, normals, uvs and colours by triangle, and their pictures, round the table's middle."""
    global T
    T = table
    body, glass = Body(), Body()
    outside(body, Outline()), sides(body), controls(body)
    x, z = T.glass[0] / 2 + .003, T.glass[1] / 2 + .003
    glass.face([(-x, T.glass_y, z), (x, T.glass_y, z), (x, T.glass_y, -z), (-x, T.glass_y, -z)], [(0, 1), (1, 1), (1, 0), (0, 0)], (150, 150, 150))
    return [[np.array(b.p), np.array(b.n), np.array(b.uv) / size, np.array(b.c)] for b, size in ((body, SIZE), (glass, 1))]


def in_level(part):
    """Set where the level has its own."""
    p, n, uv, c = part
    s = -1 if T.turn else 1
    return [p * [s, 1, s] + np.array(T.middle), n * [s, 1, s], uv, c]


def strips(tris):
    """One strip of all the triangles, longer ones first joined: about three corners each, where separate ones have six."""
    tris = [tuple(int(v) for v in t) for t in tris]
    at = {}
    for i, t in enumerate(tris):
        for k in range(3):
            at.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used, out = [False] * len(tris), []
    for i, t in enumerate(tris):
        if used[i]:
            continue
        used[i] = True
        best = list(t)
        for k in range(3):  # begun with the corner whose far side has a neighbour
            run = [t[k], t[(k + 1) % 3], t[(k + 2) % 3]]
            if any(not used[j] for j in at.get((run[2], run[1]), ())):
                best = run
                break
        while True:
            a, b = best[-2:]
            side = (b, a) if len(best) % 2 else (a, b)
            j = next((j for j in at.get(side, ()) if not used[j]), None)
            if j is None:
                break
            used[j] = True
            best.append(next(v for v in tris[j] if v not in side))
        if out:
            out += [out[-1], best[0]]
            if len(out) % 2:
                out.append(best[0])
        out += best
    count = lambda ts: sorted(min((a, b, c), (b, c, a), (c, a, b)) for a, b, c in ts)
    made = [(out[k], out[k + 1], out[k + 2]) if k % 2 == 0 else (out[k + 1], out[k], out[k + 2]) for k in range(len(out) - 2)]
    if count(t for t in made if len(set(t)) == 3) != count(tris):
        sys.exit("the strip is not the triangles")
    return out


ct.strip_of = strips


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data", "holo_tables.pcg"))
    ap.add_argument("--dump", help="also a folder for the parts and pictures, for a drawing of them")
    args = ap.parse_args()
    data = b"HLT1"
    for table in (SQUARE, ROUND):
        parts = [in_level(part) for part in model(table)]
        pictures = [body_picture(), plan.picture(table.glass, table.main, table.stand)]
        if args.dump:
            np.savez(os.path.join(args.dump, table.name + ".npz"), **{f"{k}{i}": v for i, part in enumerate(parts) for k, v in zip("pnuc", part)})
            for name, picture in zip(("body", "glass"), pictures):
                picture.save(os.path.join(args.dump, f"{table.name}_{name}.png"))
        pictures[1] = pictures[1].resize((SIZE, SIZE), Image.LANCZOS)  # a side is a power of two
        for part, picture in zip(parts, pictures):
            made, count = ct.record(*part, picture)
            data += made
            print(table.name, len(part[0]), "triangles,", count, "vertices,", struct.unpack_from("<I", made, 16)[0], "in the strip,", picture.size)
    with open(args.out, "wb") as f:
        f.write(data)
    print(args.out, len(data), "bytes")


if __name__ == "__main__":
    main()
