"""The pages on the control room's screens, one each: what stands still on them. What moves is light drawn over it by the game
(src/game/control_room_art.cpp), in the same places: both count 512 across and 430 down."""
import math
import os
import re

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
SKY, ICE, WHITE, INK, AMBER = np.array([70, 170, 238]), np.array([164, 224, 255]), np.array([236, 248, 255]), np.array([8, 34, 62]), np.array([236, 158, 66])
W, H = 512, 430
FONTS = {}


def land():
    """The dots of our world map, as the terminals' own has them."""
    with open(os.path.join(HERE, "..", "..", "src", "game", "terminal_art.cpp"), encoding="utf8") as f:
        return np.array([[c == "#" for c in row] for row in re.findall(r'"([ #]{64})"', f.read())], float)


class Page:
    """A picture drawn three times as fine as its own measure."""
    k = 3

    def __init__(s, lit=(256, 150)):
        y, x = np.mgrid[0:H * s.k, 0:W * s.k] / s.k
        r = np.clip(np.hypot((x - lit[0]) / W, (y - lit[1]) / H) * 1.5, 0, 1)[..., None]
        net = ((x % 32 < 1.2 / s.k) | (y % 32 < 1.2 / s.k))[..., None]
        s.set(np.array([11, 74, 138]) * (1 - r) + np.array([3, 15, 33]) * r + net * SKY * .055)

    def set(s, a):
        s.im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
        s.d = ImageDraw.Draw(s.im, "RGBA")

    @staticmethod
    def c(c, a): return tuple(int(v) for v in np.clip(c, 0, 255)) + (int(255 * a),)
    def line(s, p, c=SKY, w=1.0, a=.8): s.d.line([(x * s.k, y * s.k) for x, y in p], fill=s.c(c, a), width=max(1, round(w * s.k)), joint="curve")
    def dashes(s, p, q, n, c=SKY, w=1.0, a=.8):
        at = lambda t: (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t)
        for i in range(n): s.line([at(i / n), at((i + .55) / n)], c, w, a)
    def box(s, x0, y0, x1, y1, c=SKY, a=1.0, r=0): s.d.rounded_rectangle((x0 * s.k, y0 * s.k, x1 * s.k, y1 * s.k), radius=r * s.k, fill=s.c(c, a))
    def rect(s, x0, y0, x1, y1, c=SKY, w=1.0, a=.8): s.d.rectangle((x0 * s.k, y0 * s.k, x1 * s.k, y1 * s.k), outline=s.c(c, a), width=max(1, round(w * s.k)))
    def ring(s, x, y, r, c=ICE, w=1.0, a=.8, turn=(0, 360)): s.d.arc(((x - r) * s.k, (y - r) * s.k, (x + r) * s.k, (y + r) * s.k), *turn, fill=s.c(c, a), width=max(1, round(w * s.k)))
    def disc(s, x, y, r, c=ICE, a=1.0): s.d.ellipse(((x - r) * s.k, (y - r) * s.k, (x + r) * s.k, (y + r) * s.k), fill=s.c(c, a))
    def shape(s, p, c=SKY, a=.2, edge=None, w=1.0):
        s.d.polygon([(x * s.k, y * s.k) for x, y in p], fill=s.c(c, a))
        if edge is not None: s.line([*p, p[0]], edge, w, .95)

    def text(s, x, y, t, size, c=ICE, anchor="lm", a=.95, bold=False, gap=0.0):
        key = round(size * s.k), bold
        if key not in FONTS:
            FONTS[key] = ImageFont.truetype("bahnschrift.ttf", key[0])
            FONTS[key].set_variation_by_axes([600 if bold else 400, 100])
        f = FONTS[key]
        if not gap: return s.d.text((x * s.k, y * s.k), t, font=f, fill=s.c(c, a), anchor=anchor)
        x *= s.k
        for ch in t:
            s.d.text((x, y * s.k), ch, font=f, fill=s.c(c, a), anchor="lm")
            x += f.getlength(ch) + gap * s.k

    def head(s, title, right=""):
        """A page's bar with its name."""
        s.box(16, 12, 496, 44, (106, 200, 240), .92, 2)
        s.text(28, 29, title, 23, INK, bold=True, a=1, gap=2.4)
        if right: s.text(486, 29, right, 16, INK, "rm", 1, True)

    def figures(s, x0, y0, x1, y1, each, seed, a=.9):
        """Rows of small figures."""
        rng, y = np.random.default_rng(seed), y0 + each / 2
        while y < y1:
            row = " ".join("%0*X" % (int(n), int(rng.integers(16 ** int(n)))) for n in rng.choice([2, 4, 4, 6], 8))
            s.text(x0, y, row[:max(3, int((x1 - x0) / (each * .56) * rng.uniform(.55, 1)))], each * .82, SKY, a=a)
            y += each

    def out(s, side):
        a = np.asarray(s.im.resize((side, side), Image.LANCZOS)).astype(float)
        v, u = np.mgrid[0:side, 0:side] / side * 2 - 1
        return Image.fromarray((a * (1 - .16 * (u ** 4 + v ** 4))[..., None]).clip(0, 255).astype(np.uint8))


# ---- the target's page, as the level has it: what is chosen, the time left and the ring round its place are the game's

def target():
    p = Page((470, 60))
    p.line([(16, 0), (16, H)], a=.7)
    for y in (40, 108, 214): p.line([(0, y), (W, y)], a=.7)
    p.line([(279, 108), (279, 214)], a=.7)
    p.box(16, 0, 104, 22, SKY, .85)
    p.text(60, 11.5, "SAFE", 14, INK, "mm", 1, True)
    for i in range(24): p.box(124 + 15 * i, 12, 134 + 15 * i, 24, SKY, .15)
    p.box(34, 60, 414, 95, (106, 200, 240), .92, 2)
    p.text(48, 78.5, "CONFIRM TARGET", 27, INK, bold=True, a=1, gap=3)
    p.disc(66, 146, 30, SKY, .22)
    p.ring(66, 146, 30.5, ICE, 1.2, .9)
    for i in range(12):
        c, s = math.cos(i * math.pi / 6), math.sin(i * math.pi / 6)
        p.line([(66 + 33 * c, 146 + 33 * s), (66 + 36 * c, 146 + 36 * s)], ICE)
    for i in range(3):
        p.text(126, 130.5 + 31 * i, "XYZ"[i] + ":  TRAG " + "ABC"[i], 20.5, ICE, a=.75, gap=1)
        p.disc(258, 130 + 31 * i, 3, SKY, .5)
    p.figures(296, 114, 500, 210, 10.4, 300)
    # the world on two circles
    R, l, r, cy = 100, 138, 290, 324
    half = lambda y: math.sqrt(max(R * R - (y - cy) ** 2, 0))
    across = lambda u, y: l - half(y) + (r - l + 2 * half(y)) * u
    away = lambda x, y: min(math.hypot(x - l, y - cy), math.hypot(x - r, y - cy)) - R
    for c in (l, r): p.disc(c, cy, R, (5, 36, 68), 1)
    cross = math.degrees(math.acos((r - l) / 2 / R))
    p.ring(l, cy, R, ICE, 1.6, .85, (cross, 360 - cross))
    p.ring(r, cy, R, ICE, 1.6, .85, (180 + cross, 540 - cross))
    for i in range(1, 6): p.line([(across(0, cy - R + R * i / 3), cy - R + R * i / 3), (across(1, cy - R + R * i / 3), cy - R + R * i / 3)], w=.8, a=.3)
    for i in range(1, 12):
        q = [(across(i / 12, y), y) for y in np.linspace(cy - R + 1, cy + R - 1, 60)]
        for a, b in zip(q, q[1:]):
            if away(*a) < 0 and away(*b) < 0: p.line([a, b], w=.8, a=.3)
    n, rng = 2, np.random.default_rng(2)
    big = Image.fromarray((np.pad(land(), 1, mode="edge") * 255).astype(np.uint8)).resize((66 * n, 26 * n), Image.BICUBIC).filter(ImageFilter.GaussianBlur(.75))
    rough = np.asarray(Image.fromarray(rng.standard_normal((26, 66)).astype(np.float32)).resize((64 * n, 24 * n), Image.BICUBIC))
    grid = np.asarray(big)[n:-n, n:-n] / 255 + .05 * rough > .47
    for j, row in enumerate(grid):
        y = cy - R * .86 + 1.72 * R * (j + .5) / len(grid)
        for i in np.nonzero(row)[0]:
            x = across((i + .5) / len(row), y)
            if away(x, y) < -3: p.disc(x, y, 1.25, ICE, .62)
    for u, v in ((.275, .28), (.497, .20), (.835, .31)):
        y = cy - R + 2 * R * v
        p.disc(across(u, y), y, 3, WHITE, .6)
        p.ring(across(u, y), y, 7, ICE, .8)
    p.line([(410, 308), (410, 342)])
    p.line([(410, 324), (W, 324)])
    for i in range(1, 9): p.line([(410 + 12 * i, 324), (410 + 12 * i, 329 if i % 4 else 334)], w=.8)
    return p.out(1024)


# ---- the radar: small on the page with the code, alone on the middle one; its beam is the game's

RADAR = dict(small=((56, 14, 356, 306), 62, 158, 1.0), large=((14, 12, 498, 418), 26, 215, 1.66))


def radar(p, box, X, Y, z):
    k = p.k
    y, x = np.mgrid[0:H * k, 0:W * k] / k
    r = np.clip(np.hypot(x - X, y - Y) / (330 * z), 0, 1)[..., None]
    a, m = np.asarray(p.im).astype(float), (x >= box[0]) & (x < box[2]) & (y >= box[1]) & (y < box[3])
    old = a.copy()
    a[m] = (np.array([24, 116, 198]) * (1 - r) + np.array([6, 30, 62]) * r)[m]
    p.set(a)
    for i in range(1, 25):
        p.line([(box[0] + 20 * z * i, box[1]), (box[0] + 20 * z * i, box[3])], w=.5, a=.16)
        p.line([(box[0], box[1] + 20 * z * i), (box[2], box[1] + 20 * z * i)], w=.5, a=.16)
    for q in (54, 112, 172, 236, 256): p.ring(X, Y, q * z, ICE, 1.6 if q > 200 else 1.1, .75, (-90, 90))
    for i in range(-24, 25):
        t = i * math.pi / 48
        c, s, b = math.cos(t), math.sin(t), (236 if i % 8 == 0 else 250 if i % 2 else 246) * z
        p.line([(X + c * b, Y + s * b), (X + c * 256 * z, Y + s * 256 * z)], ICE, .8, .75)
        if i % 8 == 0 and abs(i) < 20: p.text(X + c * 222 * z, Y + s * 222 * z, "%03d" % (90 + i * 3.75), 9.5 * z ** .6, ICE, "mm", .85)
    gx, gy, sx, sy = X + 152 * z, Y - 42 * z, X + 78 * z, Y - 22 * z
    p.disc(X, Y, 4 * z ** .5, WHITE)
    p.line([(X, Y), (sx, sy)], ICE, .9, .6)
    p.box(sx - 4 * z, sy - 5 * z, sx + 4 * z, sy + 5 * z, WHITE)
    for s in (-11, 11): p.box(sx + (s - 5) * z, sy - 3 * z, sx + (s + 5) * z, sy + 3 * z, ICE, .85)
    for i, (u, v) in enumerate(GROUP):
        p.disc(gx + u * z, gy + v * z, 2.6 * z ** .6, ICE, .75)
        p.text(gx + u * z, gy + (v + (9 if i % 2 else -9)) * z, "M%d" % (i + 1), 7.5 * z ** .8, ICE, "mm")
    for u in (-1, 1):
        for v in (-1, 1):
            q = gx + (18 + u * 46) * z, gy + v * 36 * z
            p.line([(q[0] - u * 10 * z, q[1]), q, (q[0], q[1] - v * 10 * z)], WHITE, 1.6, .9)
    a = np.asarray(p.im).copy()     # the circles are cut to its frame
    a[~m] = old[~m]
    p.set(a)
    p.rect(*box, ICE, 1.4)


GROUP = ((-8, -5), (-8, 11), (10, -13), (10, 10), (26, -10), (27, 7), (42, -3), (43, 13))


def code():
    p = Page((60, 150))
    radar(p, *RADAR["small"])
    p.line([(416, 0), (416, 334)], a=.7)
    for y in (72, 150): p.line([(416, y), (W, y)], a=.6)
    p.line([(38, 334), (W, 334)], a=.7)
    p.line([(38, 0), (38, 350)], a=.7)
    p.box(38, 328, 184, 350, SKY, .55, 2)
    p.text(74, 392, "D0732:CODE", 47, bold=True, gap=3)
    p.figures(428, 12, 504, 66, 11, 40)
    p.figures(428, 160, 504, 324, 11, 90)
    p.text(70, 318, "RANGE 400 KM     SWEEP 4 S     8 TRACKS", 9.5, a=.85)
    return p.out(1024)


def alone():
    p = Page((26, 215))
    radar(p, *RADAR["large"])
    return p.out(1024)


# ---- the sonar: what the boats hear all round, and what the sea's layers do to it

SONAR = 172, 236, 158
HEARD = ((-62, .56, "S1"), (24, .74, "S2"), (139, .43, "S3"), (203, .82, "S4"))


def sonar():
    p, (X, Y, R) = Page(SONAR[:2]), SONAR
    p.head("PASSIVE SONAR", "ARRAY 2")
    p.disc(X, Y, R, (4, 34, 66), .8)
    for i in range(1, 5): p.ring(X, Y, R * i / 4, ICE, 1.5 if i == 4 else .9, .85 if i == 4 else .45)
    for i in range(72):
        c, s, b = math.cos(i * math.pi / 36), math.sin(i * math.pi / 36), R - (11 if i % 9 == 0 else 7 if i % 3 == 0 else 4)
        p.line([(X + c * b, Y + s * b), (X + c * R, Y + s * R)], ICE, .8, .8)
    for i in range(4):
        c, s = math.cos(i * math.pi / 4), math.sin(i * math.pi / 4)
        p.line([(X - c * R, Y - s * R), (X + c * R, Y + s * R)], w=.7, a=.35)
    for i, t in enumerate(("N", "E", "S", "W")):
        p.text(X + (R - 20) * math.sin(i * math.pi / 2), Y - (R - 20) * math.cos(i * math.pi / 2), t, 13, ICE, "mm")
    p.shape([(X, Y - 11), (X + 4, Y - 3), (X + 4, Y + 9), (X - 4, Y + 9), (X - 4, Y - 3)], WHITE, .9)
    # the coast it lies behind
    p.line([(X + R * .93 * math.cos(math.radians(a)), Y + R * .93 * math.sin(math.radians(a))) if i in (0, 9) else (X + R * q * math.cos(math.radians(a)), Y + R * q * math.sin(math.radians(a)))
            for i, (a, q) in enumerate(((84, 1), (88, .82), (93, .78), (97, .70), (104, .73), (109, .66), (115, .72), (121, .70), (126, .80), (131, 1)))], SKY, 1.4, .8)
    for a, q, name in HEARD:
        x, y = X + R * q * math.cos(math.radians(a)), Y + R * q * math.sin(math.radians(a))
        p.ring(x, y, 5, ICE, .9, .6)
        p.text(x + 9, y - 8, name, 11, ICE)
    p.line([(352, 60), (352, 414)], a=.7)
    p.text(364, 70, "CONTACT", 11, SKY)
    p.text(494, 70, "BEARING", 11, SKY, "rm")
    for i, (a, q, name) in enumerate(HEARD):
        y = 92 + 22 * i
        p.line([(364, y + 11), (494, y + 11)], w=.6, a=.35)
        p.text(364, y, name, 15)
        p.text(494, y, "%03d" % ((a + 90) % 360), 15, ICE, "rm")
        p.text(428, y, "%.1f KM" % (q * 12), 11, SKY, "mm")
    p.text(364, 194, "SOUND SPEED", 11, SKY)
    p.rect(364, 206, 494, 312, a=.6)
    for i in range(1, 5): p.line([(364, 206 + 21.2 * i), (494, 206 + 21.2 * i)], w=.6, a=.3)
    q = [(470, 206), (468, 222), (450, 232), (412, 244), (396, 262), (402, 284), (412, 312)]
    p.line(q, WHITE, 1.6, .9)
    p.text(488, 237, "LAYER 32 M", 9.5, SKY, "rm")
    p.text(364, 330, "NOISE", 11, SKY)
    p.line([(364, 412), (494, 412)], a=.8)
    return p.out(1024)


# ---- the missile bay: one of them in its lift, its tanks, and what is checked before it goes

STEPS = "BAY DOORS", "LIFT LOCKED", "GUIDANCE", "GYROS", "FUEL LINES", "TANK PRESSURE", "UMBILICALS", "RANGE CLEAR"
TANKS = (208, 262), (270, 314), (322, 352)      # down the missile: tops and feet


def bay():
    p = Page((140, 230))
    p.head("LAUNCH BAY 1", "HOLD")
    p.line([(236, 56), (236, 418)], a=.7)
    X = 120
    # the tower beside it
    for x in (30, 56): p.line([(x, 74), (x, 404)], SKY, 1.4)
    for i in range(12):
        y = 74 + 27.5 * i
        p.line([(30, y), (56, y)], w=.9, a=.7)
        p.line([(30, y), (56, y + 27.5)] if i % 2 else [(56, y), (30, y + 27.5)], w=.8, a=.5)
    for y in (150, 236, 330):
        p.line([(56, y), (X - 25, y)], ICE, 1.6, .8)
        p.line([(56, y + 9), (X - 25, y + 9)], ICE, .9, .6)
    # the missile
    p.shape([(X, 70), (X + 9, 92), (X + 15, 118), (X + 17, 146), (X + 23, 160), (X + 23, 372), (X - 23, 372), (X - 23, 160), (X - 17, 146), (X - 15, 118), (X - 9, 92)], (6, 40, 76), .9, ICE, 1.5)
    for s in (-1, 1): p.shape([(X + s * 23, 326), (X + s * 42, 362), (X + s * 42, 378), (X + s * 23, 368)], SKY, .3, ICE, 1.2)
    p.shape([(X - 12, 372), (X + 12, 372), (X + 17, 392), (X - 17, 392)], SKY, .3, ICE, 1.2)
    for y, h in ((118, 15), (146, 17), (160, 23), (200, 23), (360, 23)): p.line([(X - h, y), (X + h, y)], ICE, .9, .7)
    p.rect(X - 12, 168, X + 12, 192, ICE, .9, .7)
    for y0, y1 in TANKS: p.rect(X - 16, y0, X + 16, y1, SKY, .9)
    for y, t in ((104, "SEEKER"), (180, "GUIDANCE"), (235, "FUEL"), (292, "OXIDISER"), (337, "STAGE 1")):
        p.line([(X + 25, y), (160, y)], SKY, .8, .7)
        p.text(164, y, t, 11, ICE, a=.85)
    p.line([(18, 404), (224, 404)], ICE, 1.4, .8)
    for i in range(17): p.line([(20 + 12 * i, 412), (28 + 12 * i, 404)], w=.8, a=.5)
    # the count, the steps
    p.text(250, 68, "TIME TO LAUNCH", 11, SKY)
    p.line([(250, 122), (496, 122)], a=.7)
    for i, t in enumerate(STEPS):
        y = 142 + 24 * i
        p.rect(250, y - 7, 264, y + 7, SKY, 1, .8)
        p.text(274, y, t, 15, ICE, a=.8)
    p.line([(250, 334), (496, 334)], a=.7)
    p.text(250, 350, "TANKS", 11, SKY)
    for i, t in enumerate(("F", "O", "N")):
        p.text(250, 369 + 17 * i, t, 12, ICE)
        p.box(266, 364 + 17 * i, 496, 374 + 17 * i, SKY, .16, 1)
    return p.out(1024)


# ---- the three over the windows, seen from below: few and large

def power():
    p = Page((256, 200))
    p.head("BASE POWER", "GRID A")
    for i, t in enumerate(("TURBINE 1", "TURBINE 2")):
        x, y = 116 + 280 * i, 160
        p.ring(x, y, 84, ICE, 1.6, .9, (150, 390))
        p.ring(x, y, 62, SKY, .9, .6, (150, 390))
        for n in range(11):
            a = math.radians(150 + 24 * n)
            p.line([(x + math.cos(a) * 74, y + math.sin(a) * 74), (x + math.cos(a) * 84, y + math.sin(a) * 84)], ICE, 1.6)
        p.ring(x, y, 79, AMBER, 5, .8, (354, 390))
        p.text(x, y + 74, t, 18, ICE, "mm")
    p.line([(200, 160), (312, 160)], ICE, 1.6, .8)
    p.box(236, 140, 276, 180, (5, 36, 68), 1, 3)
    p.rect(236, 140, 276, 180, ICE, 1.6)
    p.line([(256, 180), (256, 262)], ICE, 1.6, .8)
    p.line([(30, 262), (482, 262)], ICE, 2.2, .9)
    for i, t in enumerate(("PUMPS", "LIFTS", "CRANES", "LIGHTS", "HEAT", "RADAR")):
        x = 62 + 78 * i
        p.line([(x, 262), (x, 276)], ICE, 1.4, .8)
        p.box(x - 20, 276, x + 20, 388, SKY, .13)
        p.rect(x - 20, 276, x + 20, 388, SKY, 1.1)
        p.text(x, 404, t, 14.5, ICE, "mm")
    return p.out(512)


PRESSURE = ((150, 170, ((26, 20), (52, 40), (84, 64), (120, 92)), "L", "984"), (392, 330, ((30, 22), (62, 46), (100, 74)), "H", "1026"))


def weather():
    p = Page((150, 170))
    p.head("WEATHER", "SEA 3")
    p.box(16, 54, 496, 414, (4, 30, 58), .75)
    # the coasts under it
    p.shape([(16, 300), (52, 292), (74, 312), (112, 318), (128, 344), (170, 352), (188, 380), (232, 392), (240, 414), (16, 414)], SKY, .16, SKY, 1.4)
    p.shape([(496, 54), (496, 176), (462, 168), (446, 146), (414, 142), (404, 112), (372, 104), (366, 78), (340, 54)], SKY, .16, SKY, 1.4)
    p.shape([(262, 118), (284, 106), (302, 120), (296, 146), (272, 150)], SKY, .16, SKY, 1.4)
    for x, y, rings, letter, value in PRESSURE:
        for n, (a, b) in enumerate(rings):
            q = [(x + (a + 7 * math.sin(3 * t + n)) * math.cos(t), y + (b + 5 * math.sin(2 * t + n)) * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 73)]
            for u, v in zip(q, q[1:]):
                if all(16 < c[0] < 496 and 54 < c[1] < 414 for c in (u, v)): p.line([u, v], ICE, 1.5, .75)
        p.text(x, y - 3, letter, 34, WHITE, "mm", 1, True)
        p.text(x, y + 20, value, 13, ICE, "mm")
    p.box(24, 62, 134, 96, (4, 26, 50), .8, 2)
    p.text(32, 79, "-14 C", 25, ICE, bold=True)
    p.rect(16, 54, 496, 414, SKY, 1.2)
    return p.out(512)


def tide(x): return 300 - 62 * math.sin((x - 30) / 452 * 4 * math.pi + .5) - 12 * math.sin((x - 30) / 452 * 8 * math.pi)


def sea():
    p = Page((256, 300))
    p.head("TIDE AND LOCK", "POOL")
    p.text(30, 76, "DEPTH AT GATE", 15, SKY)
    p.text(300, 76, "SEA GATE", 15, SKY)
    p.box(300, 90, 482, 150, (4, 30, 58), .8, 2)
    p.rect(300, 90, 482, 150, SKY, 1.2)
    for s in (0, 1):     # its two leaves, shut
        x = 306 + 86 * s
        p.shape([(x, 96), (x + 84, 96), (x + 84, 144), (x, 144)], SKY, .28, ICE, 1.4)
        for i in range(1, 4): p.line([(x + 21 * i, 96), (x + 21 * i, 144)], ICE, .9, .5)
    p.rect(30, 176, 482, 372, SKY, 1.2)
    for i in range(1, 6): p.line([(30 + 452 * i / 6, 176), (30 + 452 * i / 6, 372)], w=.8, a=.3)
    for i in range(1, 4): p.line([(30, 176 + 49 * i), (482, 176 + 49 * i)], w=.8, a=.3)
    curve = [(x, tide(x)) for x in np.linspace(30, 482, 160)]
    p.shape([(30, 372), *curve, (482, 372)], SKY, .22)
    p.line(curve, WHITE, 2.2, .95)
    for i in range(7): p.text(30 + 452 * i / 6, 390, "%02d" % (i * 4), 15, ICE, "mm")
    return p.out(512)


PAGES = dict(sonar=sonar, target=target, alone=alone, bay=bay, code=code, power=power, weather=weather, sea=sea)

if __name__ == "__main__":
    import sys
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, page in PAGES.items(): page().save(os.path.join(sys.argv[1], name + ".png"))
