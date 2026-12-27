"""The pages on Countdown's screens, one each: what stands still on them, as a tube shows it. What moves is light drawn over
it by the game (src/game/countdown_screens_art.cpp), in the same places: SIZES has what both count across and down."""
import importlib.util
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
# Phoenix Base's pages have the pen, the colours and the map of the world
_spec = importlib.util.spec_from_file_location("room_pages", os.path.join(HERE, "..", "control_room", "pages.py"))
room = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(room)
SKY, ICE, WHITE, INK, AMBER, GROUP = room.SKY, room.ICE, room.WHITE, room.INK, room.AMBER, room.GROUP
BAR, HOT = (106, 200, 240), AMBER + 18
RED, PINK, DARK = np.array([255, 86, 66]), np.array([255, 186, 170]), np.array([44, 6, 8])
SIZES = {"launch": (640, 473), "radar": (512, 465), "locks": (512, 379), "camera": (512, 379), "sky": (512, 379), "power": (512, 379), "power_off": (512, 379),
         "target": (512, 410), "plan": (512, 410), "silo": (512, 410), "signal": (512, 379)}
PICTURE = 7, 7, 498, 258    # where the level's own camera picture goes on its page: across, down, wide, high


class Page(room.Page):
    def __init__(s, name, lit=None, net=32, tint=((10, 64, 122), (3, 15, 33))):
        s.w, s.h = SIZES[name]
        lit = lit or (s.w / 2, s.h * .35)
        y, x = np.mgrid[0:s.h * s.k, 0:s.w * s.k] / s.k
        s.x, s.y = x, y
        r = np.clip(np.hypot((x - lit[0]) / s.w, (y - lit[1]) / s.h) * 1.5, 0, 1)[..., None]
        lines = ((x % net < 1.2 / s.k) | (y % net < 1.2 / s.k))[..., None] if net else 0
        s.set(np.array(tint[0]) * (1 - r) + np.array(tint[1]) * r + lines * SKY * .05)

    def now(s): return np.asarray(s.im).astype(float)

    def head(s, title, right="", bar=BAR, ink=INK):
        s.box(16, 12, s.w - 16, 46, bar, .92, 2)
        s.text(28, 30, title, 25, ink, bold=True, a=1, gap=2.4)
        if right: s.text(s.w - 26, 30, right, 18, ink, "rm", 1, True)

    def frame(s, x, y, w, h, c=SKY, a=.6, width=1.0, r=4):
        s.d.rounded_rectangle([v * s.k for v in (x, y, x + w, y + h)], r * s.k, outline=s.c(c, a), width=round(width * s.k))

    def paste(s, im, x, y, w, h, r=4):
        im = im.resize((round(w * s.k), round(h * s.k)), Image.LANCZOS)
        mask = Image.new("L", im.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, im.width - 1, im.height - 1), r * s.k, fill=255)
        s.im.paste(im, (round(x * s.k), round(y * s.k)), mask)
        s.d = ImageDraw.Draw(s.im, "RGBA")

    def tag(s, x, y, t, size, c=ICE, back=(2, 12, 26), a=.78, ends=False):
        """A name on a plate of its own."""
        s.text(-999, -999, "0", size, bold=True)
        wide = room.FONTS[round(size * s.k), True].getlength(t) / s.k + size * .6
        if ends: x -= wide
        s.box(x, y - size * .62, x + wide, y + size * .62, back, a, 1.5)
        s.text(x + size * .3, y + .5, t, size, c, bold=True, a=1)

    def brackets(s, x, y, w, h, leg, c=WHITE, width=2.4):
        for u in (-1, 1):
            for v in (-1, 1): s.line([(x + u * (w - leg), y + v * h), (x + u * w, y + v * h), (x + u * w, y + v * (h - leg))], c, width, 1)


def arc(x, y, r, a, b, n=60):
    return [(x + r * math.cos(t), y + r * math.sin(t)) for t in np.radians(np.linspace(a, b, n + 1))]


# ---- the monitor room

def launch():
    """The clock, the launch's own steps and its way round the earth to the station."""
    p = Page("launch", (420, 330), 40)
    x, y, r, rng = 404, 520, 262, np.random.default_rng(11)
    for _ in range(150): p.disc(rng.uniform(0, p.w), rng.uniform(60, 330), rng.uniform(.4, 1.2), ICE, rng.uniform(.2, .7))
    away = np.hypot(p.x - x, p.y - y)
    a = p.now() + np.array([60, 165, 235]) * (np.exp(-np.clip(away - r, 0, None) / 13) * (away >= r))[..., None] * .75
    q = np.clip(away / r, 0, 1)[..., None] ** 5
    p.set(np.where((away < r)[..., None], np.array([4, 30, 62]) * (1 - q) + np.array([26, 112, 178]) * q, a))
    p.ring(x, y, r, WHITE, 1.8, .95)
    middle, tilt, rows = math.radians(150), math.radians(4), room.land()
    land = Image.fromarray((np.pad(rows, 1, mode="edge") * 255).astype(np.uint8)).resize((66 * 8, 26 * 8), Image.BICUBIC).filter(ImageFilter.GaussianBlur(3))
    land = np.asarray(land)[8:-8, 8:-8] / 255

    def ball(lon, lat):
        turn = lon - middle
        return (x + r * math.cos(lat) * math.sin(turn), y - r * (math.cos(tilt) * math.sin(lat) - math.sin(tilt) * math.cos(lat) * math.cos(turn)),
                math.sin(tilt) * math.sin(lat) + math.cos(tilt) * math.cos(lat) * math.cos(turn))
    for lat in np.arange(-10, 86, 2.6):
        n, v = max(1, int(360 / 2.6 * math.cos(math.radians(lat)))), (84 - lat) / 142
        for lon in -180 + 360 * np.arange(n) / n:
            if not 0 <= v < 1 or land[int(v * land.shape[0]), int((lon + 180) / 360 * land.shape[1]) % land.shape[1]] < .5: continue
            u, w, z = ball(math.radians(lon), math.radians(lat))
            if z > .06 and w < p.h: p.disc(u, w, 2.1, ICE, .35 + .5 * z)
    for lat in (20, 40, 60):
        q = [ball(math.radians(a), math.radians(lat)) for a in range(0, 360, 3)]
        for a, b in zip(q, q[1:]):
            if a[2] > 0 and b[2] > 0: p.line([a[:2], b[:2]], SKY, .8, .35)
    o = arc(x, y, r + 92, -172, -8, 90)
    p.line(o, SKY, 1.6, .75)
    for i in range(0, 89, 6): p.line(o[i:i + 3], ICE, 2.6, .9)
    way = []
    for t in np.linspace(0, 1, 80):
        a, up = math.radians(-133 + 71 * t), r + 92 * (1 - (1 - t) ** 2.3)
        way.append((x + up * math.cos(a), y + up * math.sin(a)))
    for i in range(0, 79, 3): p.line(way[i:i + 2], WHITE, 3, 1)
    site, end = way[0], way[-1]
    p.disc(*site, 6, WHITE)
    p.ring(*site, 12, AMBER, 2.6, 1)
    for at, n in ((24, "1"), (49, "2")):
        p.disc(*way[at], 9.5, (5, 36, 68), 1)
        p.ring(*way[at], 9.5, WHITE, 2, 1)
        p.text(way[at][0], way[at][1] + .4, n, 14, WHITE, "mm", 1, True)
    p.brackets(*end, 26, 26, 10)
    p.box(end[0] - 6, end[1] - 7, end[0] + 6, end[1] + 7, WHITE, 1, 1)
    for u in (-13, 13): p.box(end[0] + u - 6, end[1] - 5, end[0] + u + 6, end[1] + 5, ICE, .95)
    p.text(end[0], end[1] - 40, "STATION", 19, WHITE, "mm", 1, True)
    p.text(site[0] + 26, site[1] + 16, "SITE", 19, WHITE, "lm", 1, True)
    p.head("LAUNCH SEQUENCE", "PAD 1")
    p.text(28, 72, "TIME TO LAUNCH", 18, ICE, a=.95)
    p.rect(28, 170, 254, 186, SKY, 1.4, .9)
    for i in range(20): p.box(31 + 11.05 * i, 173, 39.5 + 11.05 * i, 183, ICE if i < 14 else SKY, 1 if i < 14 else .15)
    for i, t in enumerate(("FUEL", "GUIDANCE", "POWER", "DOORS")):
        y, done = 212 + 27 * i, i < 3
        p.rect(28, y - 9, 46, y + 9, ICE if done else AMBER, 1.8, 1)
        if done: p.line([(32, y), (36, y + 5), (43, y - 5)], WHITE, 2.8, 1)
        p.text(56, y + .5, t, 20, WHITE if done else HOT, a=1)
    return p


def radar():
    p = Page("radar", (80, 170))
    box, x, y, z = (58, 14, 372, 330), 66, 168, 1.03
    r = np.clip(np.hypot(p.x - x, p.y - y) / 330, 0, 1)[..., None]
    within = (p.x >= box[0]) & (p.x < box[2]) & (p.y >= box[1]) & (p.y < box[3])
    outside, a = p.now(), p.now()
    a[within] = (np.array([26, 122, 204]) * (1 - r) + np.array([6, 30, 62]) * r)[within]
    p.set(a)
    for i in range(1, 17):
        p.line([(box[0] + 20 * i, box[1]), (box[0] + 20 * i, box[3])], w=.6, a=.16)
        p.line([(box[0], box[1] + 20 * i), (box[2], box[1] + 20 * i)], w=.6, a=.16)
    p.shape([(150, 262), (163, 247), (186, 243), (203, 250), (214, 266), (232, 272), (238, 288), (222, 300), (196, 303), (176, 296), (158, 284)], SKY, .30, ICE, 1.6)
    p.disc(196, 272, 3.4, WHITE)
    for q, w in ((56, 1.2), (112, 1.2), (176, 1.2), (240, 1.8), (262, 1.8)): p.line(arc(x, y, q * z, -90, 90), ICE, w, .85)
    for i in range(-24, 25):
        c, s = math.cos(i * math.pi / 48), math.sin(i * math.pi / 48)
        b = (242 if i % 8 == 0 else 254) * z
        p.line([(x + c * b, y + s * b), (x + c * 262 * z, y + s * 262 * z)], ICE, 1, .85)
        if i % 8 == 0 and abs(i) < 20: p.text(x + c * 220 * z, y + s * 220 * z, "%03d" % (90 + i * 3.75), 15.5, WHITE, "mm", .95)
    p.disc(x, y, 6, WHITE)
    # our own station on the way to them
    gx, gy, sx, sy = 250, 122, 170, 146
    p.dashes((x, y), (sx, sy), 7, ICE, 1.4, .9)
    p.dashes((sx + 18, sy - 5), (gx - 10, gy + 4), 6, ICE, 1.4, .9)
    p.box(sx - 5, sy - 6, sx + 5, sy + 6, WHITE)
    for s in (-13, 11): p.box(sx + s - 4, sy - 4, sx + s + 6, sy + 4, ICE, .95)
    p.brackets(gx + 22, gy, 50, 36, 12, width=2.2)
    p.text(292, 257, "X-1", 18, HOT, "mm", 1, True)
    a = np.asarray(p.im).copy()
    a[~within] = outside.clip(0, 255).astype(np.uint8)[~within]
    p.set(a)
    p.rect(*box, WHITE, 2, .95)
    for q in ([(40, 0), (40, 356)], [(40, 356), (p.w, 356)], [(396, 0), (396, 356)]): p.line(q, ICE, 1.4, .85)
    p.box(0, 40, 28, 150, SKY, .35)
    for i in range(7): p.box(6, 48 + 14 * i, 22, 57 + 14 * i, ICE if i < 5 else SKY, .9 if i < 5 else .3)
    for q in (64, 122, 238): p.line([(396, q), (p.w, q)], ICE, 1.2, .8)
    for at, name, value in ((22, "RANGE", "400"), (79, "TRACKS", "9")):
        p.text(408, at, name, 18, ICE)
        p.text(500, at + 22.5, value, 29, WHITE, "rm", 1, True)
    p.text(408, 138, "HEIGHT", 18, ICE)
    for i, v in enumerate((.82, .70, .76, .58, .64, .40, .46, .30)): p.box(408 + 11.8 * i, 228 - 74 * v, 416 + 11.8 * i, 228, ICE if i < 6 else SKY, .95)
    p.text(408, 254, "WATCH", 18, ICE)
    for i, t in enumerate(("NORTH", "EAST", "SOUTH")):
        if i < 2: p.disc(415, 278 + 25 * i, 5, WHITE, 1)
        p.text(428, 278.5 + 25 * i, t, 19, WHITE if i < 2 else HOT, a=1)
    p.box(40, 350, 176, 378, BAR, .95, 2)
    p.text(108, 365, "SAFE 3", 19, INK, "mm", 1, True)
    p.text(74, 421, "D0732:CODE", 58, WHITE, bold=True, a=1, gap=3.4)
    return p


def padlock(p, x, y, s, shut, c):
    p.box(x - s, y - .1 * s, x + s, y + 1.25 * s, c, 1, s / 6)
    b = -.5 * s if shut else -.75 * s
    p.line([(x - .62 * s, y), (x - .62 * s, y + b), *arc(x, y + b, .62 * s, 180, 360 if shut else 340, 24), *([(x + .62 * s, y)] if shut else [])], c, .36 * s, 1)
    p.disc(x, y + .42 * s, .24 * s, INK)
    p.box(x - .09 * s, y + .42 * s, x + .09 * s, y + .9 * s, INK)


def locks():
    p = Page("locks", (200, 200))
    p.head("BASE LOCKS", "LEVEL 3")
    at = dict(a=(74, 104), b=(74, 206), c=(74, 308), d=(200, 104), e=(200, 206), f=(200, 308), g=(322, 155), h=(322, 262))
    for way in ("ad", "be", "cf", "ab", "de", "ef", "dg", "eg", "eh", "fh", "bc"):
        (x0, y0), (x1, y1) = (at[n] for n in way)
        idle = way in ("ef", "eh")
        q = [(x0, y0), (x1, y1)] if x0 == x1 or y0 == y1 else [(x0, y0), ((x0 + x1) / 2, y0), ((x0 + x1) / 2, y1), (x1, y1)]
        p.line(q, SKY if idle else ICE, 2.2 if idle else 3.4, .4 if idle else .95)
    for n, (x, y) in at.items():
        shut, six = n != "h", arc(x, y, 33, 30, 330, 5)
        p.shape(six, (5, 34, 66), 1, ICE if shut else AMBER, 3)
        if not shut: p.shape(six, AMBER, .18)
        padlock(p, x, y - 2, 12.5, shut, WHITE if shut else HOT)
    p.line([(376, 62), (376, 362)], a=.8)
    for y, t, n, c in ((82, "SHUT", "7", ICE), (122, "OPEN", "1", HOT)):
        p.text(390, y, t, 21, c)
        p.text(498, y, n, 34, WHITE if c is ICE else HOT, "rm", 1, True)
    for y in (146, 218): p.line([(390, y), (498, y)], a=.6)
    p.text(390, 170, "SILO 2", 25, HOT, bold=True, a=1)
    p.text(390, 197, "DOOR OPEN", 19.5, HOT, a=1)
    p.text(390, 240, "NETWORK", 21, ICE)
    for i in range(5): p.box(390, 258 + 20 * i, 498, 270 + 20 * i, SKY, .18)
    return p


# ---- the security room

def camera():
    """Round the picture that the level has of its own, which the game draws in the hole left for it: names, and four more views."""
    import views
    p = Page("camera")
    p.set(np.zeros((p.h * p.k, p.w * p.k, 3)) + [3, 12, 26])
    p.frame(*PICTURE, ICE, .9, 1.6)
    for i, (view, t) in enumerate(((views.corridor, "HALL A"), (views.lift, "LIFT"), (views.servers, "SERVERS"), (views.gate, "GATE"))):
        x, im = 7 + 125.5 * i, views.toned(view(), 20 + i)
        cut = int(im.height * (1 - 100 / 121.5) / 2)
        p.paste(im.crop((0, cut, im.width, im.height - cut)), x, 272, 121.5, 100)
        p.frame(x, 272, 121.5, 100)
        p.tag(x + 5, 284, t, 15, WHITE, a=.75)
    return p


def sky():
    """The radar that looks up, a half circle."""
    x, y, r = 256, 336, 292
    p = Page("sky", (x, y))
    q, a = np.hypot(p.x - x, p.y - y) / r, p.now()
    within, q = (q < 1) & (p.y < y), np.clip(q, 0, 1)[..., None]
    a[within] = (np.array([26, 122, 204]) * (1 - q) + np.array([6, 34, 70]) * q)[within]
    p.set(a)
    for q, w in ((.25, 1.3), (.5, 1.3), (.75, 1.3), (.93, 1.4), (1, 2.4)): p.line(arc(x, y, r * q, 180, 360, 90), ICE, w, .9)
    for i in range(1, 37):
        c, s = math.cos(math.radians(180 + 5 * i)), math.sin(math.radians(180 + 5 * i))
        b = .88 if i % 6 else .93
        p.line([(x + r * b * c, y + r * b * s), (x + r * c, y + r * s)], ICE, 1.2, .85)
        if i % 6 or i == 36: continue
        p.line([(x, y), (x + r * .88 * c, y + r * .88 * s)], SKY, 1, .4)
        p.text(x + r * .82 * c, y + r * .82 * s, "%d" % abs(90 - 5 * i), 22, WHITE, "mm", 1, True)
    p.line([(8, y), (504, y)], ICE, 2.4, 1)
    p.disc(x, y, 8, WHITE)
    p.brackets(x + 44, y - 196, 56, 36, 13, width=2.6)
    p.text(111, y - 108, "X-1", 19, HOT, "rm", 1, True)
    p.tag(14, 28, "AIR RADAR", 25, INK, BAR, .95)
    p.tag(498, 28, "LIVE", 21, WHITE, a=.7, ends=True)
    p.text(16, 359, "RANGE 40 KM", 23, ICE, a=1)
    p.text(496, 359, "9 TRACKS", 23, WHITE, "rm", 1, True)
    return p


def power(on=True):
    c, line, bright, bar, ink = (SKY, ICE, WHITE, BAR, INK) if on else (RED * .82, RED, PINK, (255, 96, 76), DARK)
    p = Page("power" if on else "power_off", (180, 210), tint=((12, 84, 146), (3, 15, 33)) if on else ((150, 16, 18), (38, 3, 6)))
    p.head("POWER ACTIVE" if on else "POWER FAILURE", "SAFE 3" if on else "ERROR", bar, ink)
    p.box(20, 62, 318, 362, c, .20)
    p.rect(20, 62, 318, 362, bright, 5, 1)
    x, y = 169, 206
    if on:
        corners = [(x, y - 116), (x + 128, y + 110), (x - 128, y + 110)]
        p.line([*corners, *corners[:2]], WHITE, 15, 1)
        for q in corners: p.disc(*q, 7.5, WHITE)
        p.shape([(x + 8, y - 58), (x - 32, y + 26), (x - 5, y + 22), (x - 20, y + 66), (x - 32, y + 62), (x - 14, y + 94), (x + 18, y + 74), (x + 5, y + 70), (x + 34, y + 4), (x + 4, y + 10), (x + 30, y - 50)], WHITE, 1)
    else:
        for s in (-1, 1):
            for tone, w, a in ((RED, 30, 1), (PINK, 3, .9)): p.line([(x - s * 104, y - 104), (x + s * 104, y + 116)], tone, w, a)
        p.rect(x - 120, y - 118, x + 120, y + 130, RED, 9, 1)
        p.box(x - 92, y - 19, x + 92, y + 31, DARK, 1, 3)
        p.rect(x - 92, y - 19, x + 92, y + 31, PINK, 2.4, 1)
        p.text(x, y + 7, "NO POWER", 33, WHITE, "mm", 1, True)
    p.line([(334, 62), (334, 362)], line, 1.2, .8)
    p.text(348, 78, "OUTPUT", 25, line, a=1)
    p.text(498, 116, "97 %" if on else "0 %", 45, bright, "rm", 1, True)
    for q in (144, 240): p.line([(348, q), (498, q)], line, 1, .6)
    for i in range(3):
        p.text(348, 166 + 27 * i, "G%d" % (i + 1), 22, line, a=1, bold=True)
        for j in range(9): p.box(384 + 12.8 * j, 157 + 27 * i, 393.5 + 12.8 * j, 174 + 27 * i, c, .28)
    p.text(349, 262, "GRID", 25, line, a=1)
    p.text(424, 314, "A", 98, (130, 232, 255) if on else bright, "mm", 1, True)
    if not on: p.line([(376, 352), (472, 264)], PINK, 6, 1)
    return p


def target():
    p = Page("target", (230, 190), 0)
    p.head("CONFIRM TARGET", "3 / 8")
    x0, y0, w, h = 16, 60, 480, 232
    p.rect(x0, y0, x0 + w, y0 + h, SKY, 1.4, .9)
    for i in range(1, 12): p.line([(x0 + w * i / 12, y0), (x0 + w * i / 12, y0 + h)], SKY, .8, .28)
    for i in range(1, 6): p.line([(x0, y0 + h * i / 6), (x0 + w, y0 + h * i / 6)], SKY, .8, .28)
    land = room.land()
    for r, c in np.argwhere(land > .5): p.disc(x0 + 8 + (w - 16) * (c + .5) / land.shape[1], y0 + 6 + (h - 12) * (r + .5) / land.shape[0], 2.5, ICE, .85)
    q = [(x0 + w * t, y0 + h * .44 + h * .30 * math.sin(2 * math.pi * (t - .12))) for t in np.linspace(0, 1, 80)]
    for i in range(0, 79, 2): p.line(q[i:i + 2], WHITE, 1.8, .75)
    x, y, b = x0 + w * .545, y0 + h * .27, 28
    p.ring(x, y, 9, AMBER, 2.6, 1)
    p.brackets(x, y, b, b, 10, width=2.6)
    for a, c in (((x0, y), (x - b, y)), ((x + b, y), (x0 + w, y)), ((x, y + b), (x, y0 + h))): p.line([a, c], AMBER, 1.2, .8)
    for i, (name, v) in enumerate((("X", "51.4"), ("Y", "-0.1"), ("Z", "35.0"))):
        p.text(28, 318 + 29 * i, name, 24, ICE, "lm", 1, True)
        p.text(140, 318 + 29 * i, v, 26, WHITE, "rm", 1, True)
    p.line([(162, 304), (162, 392)], a=.7)
    p.text(180, 316, "LOCK", 19, ICE)
    for i in range(16): p.box(180 + 11.4 * i, 334, 188.5 + 11.4 * i, 356, SKY, .16)
    p.text(180, 379, "SEARCHING", 22, HOT, a=1, bold=True)
    p.text(446, 350, "A", 84, (120, 238, 255), "mm", 1, True)
    return p


def plan():
    p = Page("plan", (256, 240))
    p.head("LEVEL 2", "GUARDS 6")
    for x, y, w, h in ((24, 66, 130, 84), (162, 66, 190, 58), (360, 66, 128, 112), (24, 210, 92, 120), (124, 210, 118, 120), (302, 186, 186, 76), (302, 270, 88, 60), (398, 270, 90, 60)):
        p.box(x, y, x + w, y + h, SKY, .16)
        p.rect(x, y, x + w, y + h, ICE, 2.6, 1)
    doors = (62, 150, 98, 150), (236, 124, 276, 124), (60, 210, 84, 210), (170, 210, 200, 210), (302, 212, 302, 236), (330, 270, 356, 270), (360, 140, 360, 164)
    for x0, y0, x1, y1 in doors: p.line([(x0, y0), (x1, y1)], (8, 50, 92), 5, 1)
    way = [(48, 180), (262, 180), (262, 350), (120, 350)]
    for a, b in zip(way, way[1:]): p.dashes(a, b, max(3, int(math.dist(a, b) / 14)), ICE, 2, .9)
    for q in ((92, 108), (262, 96), (430, 116), (436, 224), (74, 274)):     # the sixth walks
        p.disc(*q, 13, ICE, .25)
        p.disc(*q, 7.5, WHITE)
    for x, y, r in ((184, 270, 14), (186, 378, 12)): p.shape([(x, y - r), (x + r, y), (x, y + r), (x - r, y)], AMBER, 1)
    p.disc(36, 378, 7.5, WHITE)
    p.text(52, 379, "GUARD", 22, WHITE, a=1)
    p.text(208, 379, "UNKNOWN", 22, HOT, a=1, bold=True)
    p.text(488, 379, "ROOM 5", 22, WHITE, "rm", 1, True)
    return p


def silo():
    p = Page("silo", (170, 230), 24)
    p.head("SILO 1", "MISSILE")
    x, top, foot = 170, 92, 384
    for s in (-1, 1):
        p.shape([(x + s * 74, top), (x + s * 92, top), (x + s * 92, foot), (x + s * 74, foot)], SKY, .30, ICE, 1.8)
        for y in range(128, 360, 46):
            p.line([(x + s * 74, y), (x + s * 42, y)], ICE, 2.2, .9)
            p.line([(x + s * 74, y + 12), (x + s * 56, y)], SKY, 1.4, .8)
        p.shape([(x + s * 8, 68), (x + s * 92, 68), (x + s * 92, 84), (x + s * 8, 84)], AMBER, .95)     # the doors
    p.line([(x - 92, foot), (x + 92, foot)], ICE, 3, 1)
    side = [(9, 118), (17, 142), (20, 166), (20, 344)]
    p.shape([(x, 104), *((x + u, v) for u, v in side), *((x - u, v) for u, v in side[::-1])], WHITE, .92)
    for y in (166, 228, 290): p.line([(x - 20, y), (x + 20, y)], INK, 2.2, 1)
    p.box(x - 20, 240, x + 20, 246, INK, 1)
    for s in (-1, 1): p.shape([(x + s * 20, 312), (x + s * 38, 344), (x + s * 38, 356), (x + s * 20, 346)], ICE, 1)
    p.shape([(x - 12, 346), (x + 12, 346), (x + 17, 362), (x - 17, 362)], SKY, 1)
    for y, n in ((132, "1"), (197, "2"), (318, "3")):
        p.line([(x + 22, y), (x + 116, y)], WHITE, 1.4, .9)
        p.disc(x + 126, y, 11, (5, 36, 68), 1)
        p.ring(x + 126, y, 11, WHITE, 2, 1)
        p.text(x + 126, y + .5, n, 16, WHITE, "mm", 1, True)
    x = 336
    p.line([(x - 16, 62), (x - 16, 394)], a=.8)
    p.text(x, 82, "STAGE", 19, ICE)
    for i in range(3):
        y = 112 + 36 * i
        p.text(x, y + .5, "%d" % (i + 1), 24, WHITE, "lm", 1, True)
        for j in range(10): p.box(x + 26 + 12.4 * j, y - 10, x + 35 + 12.4 * j, y + 10, ICE if i < 2 else SKY, 1 if i < 2 else .16)
    for y in (206, 284): p.line([(x, y), (494, y)], a=.6)
    p.text(x, 228, "DOORS", 19, ICE)
    p.text(494, 228, "62 %", 26, HOT, "rm", 1, True)
    p.rect(x, 246, 494, 262, SKY, 1.4, .9)
    p.box(x + 3, 249, x + 3 + 152 * .62, 259, AMBER, 1)
    p.text(x, 306, "HEIGHT", 19, ICE)
    p.text(494, 307, "31 M", 26, WHITE, "rm", 1, True)
    p.box(x, 336, 494, 384, SKY, .95, 3)
    p.text((x + 494) / 2, 361, "STAND BY", 26, INK, "mm", 1, True)
    return p


def signal():
    p = Page("signal", (200, 150))
    p.head("SIGNAL", "CH 7")
    p.box(20, 62, 372, 164, (3, 24, 48), .8)
    for i in range(1, 8): p.line([(20 + 44 * i, 62), (20 + 44 * i, 164)], w=.8, a=.28)
    p.line([(20, 113), (372, 113)], w=1, a=.5)
    p.box(20, 176, 372, 360, (4, 22, 46), 1)
    for y0, y1 in ((62, 164), (176, 360)): p.rect(20, y0, 372, y1, SKY, 1.4, .9)
    p.line([(388, 62), (388, 362)], a=.8)
    p.text(400, 80, "STRENGTH", 17, ICE)
    for i in range(9): p.box(400 + 11 * i, 150 - 6.6 * i, 408 + 11 * i, 160, ICE if i < 6 else SKY, 1 if i < 6 else .2)
    for y in (176, 308): p.line([(400, y), (498, y)], a=.6)
    for i, t in enumerate(("PAD 1", "DISH 1", "SHIP", "SILO 2")):
        if i < 3: p.disc(407, 200 + 29 * i, 5.5, WHITE, 1)
        p.text(421, 200.5 + 29 * i, t, 20.5, WHITE if i < 3 else HOT, a=1)
    p.box(400, 322, 498, 354, BAR, .95, 2)
    p.text(449, 339, "LOCKED", 20, INK, "mm", 1, True)
    return p


DRAWN = {"launch": launch, "radar": radar, "locks": locks, "camera": camera, "sky": sky, "power": power, "power_off": lambda: power(False),
         "target": target, "plan": plan, "silo": silo, "signal": signal}


def tube(im, red):
    """A page as the game's own screens look: soft, with a glow round what is bright, lit glass, lines and darker corners. The
    static and the band that wanders over it move, so the game draws them."""
    w, h = im.size
    fine, tint = w / 780, np.array([1., .28, .22]) if red else np.array([.35, .75, 1.])
    soft = lambda s: np.asarray(im.filter(ImageFilter.GaussianBlur(s * fine))).astype(float)
    y, x = np.mgrid[0:h, 0:w]
    u, v = x / w, y / h
    a = soft(.55) + .38 * soft(5) + .42 * soft(26)
    a += np.exp(-(((u - .55) / .5) ** 2 + ((v - .3) / .45) ** 2))[..., None] * tint * 20
    a *= (1 - .27 * (.5 + .5 * np.cos(2 * np.pi * y / (4 * fine))))[..., None]
    a *= (1 - .15 * ((2 * u - 1) ** 4 + (2 * v - 1) ** 4))[..., None]
    return Image.fromarray(a.clip(0, 255).astype(np.uint8))


def picture(name, side=1024):
    return tube(DRAWN[name]().im.convert("RGB"), name == "power_off").resize((side, side), Image.LANCZOS)
