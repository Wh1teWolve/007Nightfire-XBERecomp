"""What the screens of Night Shift's two hologram tables show: a site plan of the tower whose hologram stands over them, on a
glowing grid, with a panel at each side. A picture of our own, drawn from SEED, the same each time; the place is invented.
The drawing tools are the chart table's (tools/chart_table/chart.py)."""
import math
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "chart_table"))
import chart  # noqa: E402

SEED = 11
W = 2048
SIDE = 372  # a side panel's width, with the space at the sheet's edge
EDGE = 44


class Shades:
    """One ramp in the light of the table's room. main: its colour, about as bright as the lines are."""

    def __init__(self, main):
        m = np.array(main, float)
        self.deep, self.sheet, self.edge = m * 0.12 + [0, 4, 6], m * 0.32 + [0, 4, 6], m * 0.70
        self.line, self.pale, self.white = m, m * 0.45 + 140, m * 0.10 + 228


def clipped(poly, x0, y0, x1, y1):
    """A polygon's part inside a box."""
    for axis, limit, keep in ((0, x0, 1), (0, x1, -1), (1, y0, 1), (1, y1, -1)):
        out = []
        for a, b in zip(poly, poly[1:] + poly[:1]):
            u, v = (a[axis] - limit) * keep, (b[axis] - limit) * keep
            if u >= 0:
                out.append(a)
            if u * v < 0:
                t = u / (u - v)
                out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
        poly = out
        if not poly:
            break
    return poly


def city(layer, s, box, mid):
    """Blocks between streets a little askew, with their buildings."""
    rng = np.random.default_rng(SEED)
    x0, y0, x1, y1 = box
    turn = math.radians(-9)
    c, q = math.cos(turn), math.sin(turn)
    at = lambda u, v: (mid[0] + u * c - v * q, mid[1] + u * q + v * c)
    cuts = lambda sizes: np.cumsum(np.r_[0, sizes])
    us = cuts(rng.uniform(120, 215, 14))
    vs = cuts(rng.uniform(105, 190, 16))
    # the tower's own plot is the block in the middle
    us = us - (us[6] + us[7]) / 2
    vs = vs - (vs[7] + vs[8]) / 2
    for cut, k in ((us, 6), (vs, 7)):
        grow = 205 - (cut[k + 1] - cut[k]) / 2
        cut[:k + 1] -= grow
        cut[k + 1:] += grow

    def draw(poly, fill, a, width=0, la=1.0, colour=None):
        p = clipped([at(*w) for w in poly], x0 + 4, y0 + 4, x1 - 4, y1 - 4)
        if len(p) > 2:
            if a:
                layer.shape(p, fill, a)
            if width:
                layer.line(p + p[:1], s.line if colour is None else colour, width, la)
    river = lambda v: -470 + 46 * math.sin(v / 210) + v * 0.10
    for i in range(len(us) - 1):
        for j in range(len(vs) - 1):
            a, b, c0, d = us[i] + 11, us[i + 1] - 11, vs[j] + 11, vs[j + 1] - 11
            if (i, j) == (6, 7) or a < river(c0) + 62 and b > river(c0) - 62:
                continue
            draw([(a, c0), (b, c0), (b, d), (a, d)], s.line, 0.07, 1.3, 0.34)
            # its buildings: the block cut in two or four, some with a court
            cu = [a + 9, a + (b - a) * rng.uniform(.38, .62), b - 9]
            cv = [c0 + 9, c0 + (d - c0) * rng.uniform(.38, .62), d - 9]
            for m in range(2):
                for n in range(2):
                    if rng.random() < .16:
                        continue
                    p = (cu[m] + 4 * m, cv[n] + 4 * n, cu[m + 1] - 4 * (1 - m), cv[n + 1] - 4 * (1 - n))
                    high = rng.random() ** 2
                    w, h = p[2] - p[0], p[3] - p[1]
                    k = rng.random()
                    if k < .28:
                        shape = [(p[0], p[1]), (p[2], p[1]), (p[2], p[3]), (p[0] + w * .45, p[3]), (p[0] + w * .45, p[1] + h * .5), (p[0], p[1] + h * .5)]
                    elif k < .40:
                        shape = [(p[0] + w * .25, p[1]), (p[2] - w * .25, p[1]), (p[2], p[1] + h * .25), (p[2], p[3] - h * .25), (p[2] - w * .25, p[3]), (p[0] + w * .25, p[3]), (p[0], p[3] - h * .25), (p[0], p[1] + h * .25)]
                    else:
                        shape = [(p[0], p[1]), (p[2], p[1]), (p[2], p[3]), (p[0], p[3])]
                    draw(shape, s.line, .10 + .30 * high, 1.8, .55 + .4 * high)
                    if k > .72 and min(w, h) > 40:
                        draw([(p[0] + w * .3, p[1] + h * .3), (p[2] - w * .3, p[1] + h * .3), (p[2] - w * .3, p[3] - h * .3), (p[0] + w * .3, p[3] - h * .3)], s.deep, .5, 1.3, .6)
    # the river: its banks and the current's lines
    v = np.linspace(vs[0], vs[-1], 120)
    bank = lambda off: [(river(t) + off, t) for t in v]
    draw(bank(-44) + bank(44)[::-1], s.deep, .55)
    inside = lambda p: x0 + 4 < p[0] < x1 - 4 and y0 + 4 < p[1] < y1 - 4
    for off, w, a in ((-44, 2.6, .9), (44, 2.6, .9), (-22, 1.2, .35), (0, 1.2, .35), (22, 1.2, .35)):
        line = [p for p in (at(*q) for q in bank(off)) if inside(p)]
        if len(line) > 1:
            layer.line(line, s.pale if abs(off) == 44 else s.line, w, a)
    # the railway
    line = [p for p in (at(us[9] + 0 + 30 * math.sin(t / 260), t) for t in v) if inside(p)]
    if len(line) > 1:
        layer.line(line, s.pale, 1.6, .7)
        layer.dashes(line, s.pale, 7, 3, 13, .7)
    return at


def tower(layer, s, mid, at):
    """The tower's plot: its foot under the hologram, rings of distance round it."""
    x, y = mid
    plot = [at(u, v) for u, v in ((-190, -190), (190, -190), (190, 190), (-190, 190))]
    layer.shape(plot, s.deep, .45)
    layer.line(plot + plot[:1], s.pale, 2.6, .9)
    for r, w, a in ((168, 1.5, .55), (152, 6, .20), (134, 2.4, .95), (92, 1.4, .55)):
        layer.ring(x, y, r, s.pale, w, a)
    for deg in range(0, 360, 5):
        t = math.radians(deg)
        long = 16 if deg % 45 == 0 else 10 if deg % 15 == 0 else 5
        layer.line([(x + math.sin(t) * 134, y - math.cos(t) * 134), (x + math.sin(t) * (134 + long), y - math.cos(t) * (134 + long))], s.pale, 1.8, .9)
    for a, b in ((-72, -18), (18, 72), (108, 162), (198, 252)):
        layer.ring(x, y, 114, s.white, 5, .9, (a, b))
    # its outline: a square with cut corners, its core and pillars
    for q, w, a in ((66, 3.4, 1), (54, 1.6, .7)):
        c = q * .36
        p = [at(u, v) for u, v in ((-q + c, -q), (q - c, -q), (q, -q + c), (q, q - c), (q - c, q), (-q + c, q), (-q, q - c), (-q, -q + c))]
        if q == 66:
            layer.shape(p, s.line, .30)
        layer.line(p + p[:1], s.white, w, a)
    core = [at(u, v) for u, v in ((-22, -22), (22, -22), (22, 22), (-22, 22))]
    layer.shape(core, s.white, .85)
    for u in (-42, 42):
        for v in (-42, -14, 14, 42):
            layer.ring(*at(u, v), 3.4, s.white)


def grid(layer, s, box, mid, step):
    """The glowing grid, its middle at the tower: marks where the thick lines meet, letters and figures at the edge."""
    x0, y0, x1, y1 = box
    for axis, low, high in ((0, x0, x1), (1, y0, y1)):
        k = math.ceil((low - mid[axis]) / step)
        while mid[axis] + k * step < high:
            v = mid[axis] + k * step
            thick = k % 4 == 0
            layer.line([(v, y0), (v, y1)] if axis == 0 else [(x0, v), (x1, v)], s.line, 2.6 if thick else 1.1, .60 if thick else .26)
            if thick and low + 40 < v < high - 40:
                n = k // 4
                if axis == 0:
                    for y in (y0 - 21, y1 + 22):
                        layer.text(v, y, "ABCDEFGHJKL"[n + 5], 24, s.pale, "mm", .95, True)
                else:
                    for x in (x0 - 20, x1 + 20):
                        layer.text(x, v, str(n + 5), 24, s.pale, "mm", .95, True)
            k += 1
    for i in range(-4, 5):
        for j in range(-4, 5):
            x, y = mid[0] + i * step * 4, mid[1] + j * step * 4
            if x0 + 10 < x < x1 - 10 and y0 + 10 < y < y1 - 10 and (i or j):
                layer.line([(x - 10, y), (x + 10, y)], s.white, 2.6, .9)
                layer.line([(x, y - 10), (x, y + 10)], s.white, 2.6, .9)


def tag(layer, s, x, y, to, words, small):
    """A place's name in a small box, a line to it."""
    dx = 1 if to[0] > x else -1
    knee = (to[0] - dx * 16, to[1])
    layer.line([(x, y), (x + dx * abs(knee[1] - y), knee[1]), to] if abs(knee[0] - x) > abs(knee[1] - y) else [(x, y), knee, to], s.white, 2.2, .95)
    layer.ring(x, y, 6, s.white)
    wide = max(chart.font(23, True).getlength(words), chart.font(18).getlength(small)) / chart.FINE + 24
    a, b = (to[0], to[0] + wide) if dx > 0 else (to[0] - wide, to[0])
    layer.box(a, to[1] - 27, b, to[1] + 27, s.deep, .85)
    layer.frame(a, to[1] - 27, b, to[1] + 27, s.pale, 1.8, .9)
    layer.text(a + 12, to[1] - 11, words, 23, s.white, "lm", 1, True)
    layer.text(a + 12, to[1] + 13, small, 18, s.pale, "lm", .95)


def head(layer, s, x0, x1, y, words):
    layer.box(x0 + 2, y - 23, x1, y + 23, s.line, .24)
    layer.box(x0 + 2, y - 23, x0 + 10, y + 23, s.white, .95)
    layer.text(x0 + 26, y + 1, words, 26, s.white, "lm", 1, True, 1.5)


def levels(layer, s, box):
    """The left panel: the tower from the side, its floors, and names at some."""
    x0, y0, x1, y1 = box
    head(layer, s, x0, x1, y0 + 25, "LEVELS")
    foot, top, n = y1 - 62, y0 + 128, 44
    mid, rows = x0 + 82, []
    wide = lambda k: 42 if k < 5 else 34 if k < 38 else 34 - (k - 37) * 3.6
    step = (foot - top) / n
    for k in range(n):
        y, w = foot - (k + 1) * step, wide(k)
        lit = k in (11, 12, 27, 33)
        layer.box(mid - w, y + 2, mid + w, y + step - 1, s.white if lit else s.line, .92 if lit else .22 + .16 * (k % 2))
        rows.append(y + step / 2)
    out = [(mid - 42, foot)] + [(mid - wide(k) - 5, foot - (k + e) * step) for k in range(n) for e in (0, 1)] + [(mid + wide(k) + 5, foot - (k + e) * step) for k in range(n)[::-1] for e in (1, 0)]
    layer.line(out + [(mid - 47, foot)], s.pale, 2.4, .95)
    layer.line([(mid, top), (mid, top - 40)], s.pale, 3, .95)
    layer.line([(x0 + 16, foot), (x1 - 16, foot)], s.pale, 2.2, .9)
    for k, words, small in ((41, "ROOF", "PAD 1"), (33, "L 34", "EXECUTIVE"), (27, "L 28", "SERVERS"), (11, "L 12", "OFFICES"), (1, "LOBBY", "DOORS 4")):
        y = rows[k]
        layer.line([(mid + wide(k) + 9, y), (x0 + 164, y)], s.pale, 1.8, .8)
        layer.text(x0 + 172, y - 11, words, 25, s.white, "lm", 1, True)
        layer.text(x0 + 172, y + 14, small, 19, s.pale, "lm", .95)
    layer.text(x0 + 20, foot + 30, "HEIGHT", 21, s.line, "lm")
    layer.text(x1 - 20, foot + 30, "188 M", 25, s.white, "rm", 1, True)


def state(layer, s, box):
    """The right panel: figures, bars and the night's power."""
    x0, y0, x1, y1 = box
    left, right = x0 + 22, x1 - 22
    head(layer, s, x0, x1, y0 + 25, "BUILDING")
    for k, (name, value) in enumerate((("LIFTS", "6 / 6"), ("DOORS", "212"), ("CAMERAS", "48"), ("GUARDS", "14"))):
        y = y0 + 88 + 54 * k
        layer.text(left, y, name, 23, s.line, "lm")
        layer.text(right, y, value, 34, s.white, "rm")
        layer.line([(left, y + 27), (right, y + 27)], s.line, 1.2, .4)
    y = y0 + 324
    head(layer, s, x0, x1, y, "SECTIONS")
    for k, share in enumerate((.92, .55, .74, .31, .83, .46)):
        v = y + 56 + 38 * k
        layer.text(left, v, "ABCDEF"[k], 23, s.pale, "lm", 1, True)
        for c in range(16):
            layer.box(left + 34 + c * 15.4, v - 9, left + 45 + c * 15.4, v + 9, s.pale if c < share * 16 else s.line, .92 if c < share * 16 else .20)
    y += 56 + 38 * 6 + 24
    head(layer, s, x0, x1, y, "POWER")
    top, foot = y + 46, min(y + 260, y1 - 130)
    rng = np.random.default_rng(4)
    for k in range(5):
        layer.line([(left, top + (foot - top) * k / 4), (right, top + (foot - top) * k / 4)], s.line, 1.2, .35)
    t = np.linspace(0, 1, 90)
    v = .42 + .26 * np.sin(t * 5.2 + .6) + .06 * np.sin(t * 31) + .03 * rng.standard_normal(90)
    p = [(left + (right - left) * a, foot - (foot - top) * b) for a, b in zip(t, np.clip(v, .05, .95))]
    layer.shape(p + [(right, foot), (left, foot)], s.line, .32)
    layer.line(p, s.white, 3)
    for k, hour in enumerate(("18", "21", "00", "03")):
        layer.text(left + (right - left) * k / 3, foot + 20, hour, 19, s.pale, ("lm", "mm", "mm", "rm")[k])
    y = foot + 46
    while y + 34 < y1 - 6:  # what is left: rows of small marks, as a log has
        w = rng.uniform(.35, .75)
        layer.box(left, y + 6, left + 8, y + 18, s.white, .9)
        layer.box(left + 20, y + 8, left + 20 + (right - left - 20) * w, y + 16, s.line, .55)
        y += 28


def picture(size, main, stand):
    """size: the glass in metres; main: the light's colour; stand: where the hologram stands, shares of the glass."""
    h = round(W * size[1] / size[0])
    chart.W, chart.H = W, h
    s = Shades(main)
    box = (EDGE + SIDE + 48, EDGE + 40, W - EDGE - SIDE - 48, h - EDGE - 42)
    mid = (W * stand[0], h * stand[1])
    step = 51
    y, x = np.mgrid[0:h, 0:W].astype(float)
    d = np.minimum(np.minimum(x, W - 1 - x), np.minimum(y, h - 1 - y))
    # the lit glass: pale at its edge, and a lamp under the hologram
    far = np.hypot(x - mid[0], y - mid[1])
    lamp = .62 * np.exp(-(far / 250) ** 2) + .38 * np.exp(-(far / 620) ** 2)
    rgb = s.sheet + (s.edge - s.sheet) * (.62 * np.exp(-d / 60) + .36 * np.exp(-d / 13))[..., None]
    inside = ((x >= box[0]) & (x < box[2]) & (y >= box[1]) & (y < box[3]))[..., None]
    rgb = np.where(inside, s.deep + (s.edge * .92 - s.deep) * (.20 + .80 * lamp)[..., None], rgb)
    lines = np.zeros((h, W))
    for at, m in ((x, mid[0]), (y, mid[1])):
        lines = np.maximum(lines, np.clip(1.2 - np.abs((at - m + step / 2) % step - step / 2), 0, 1))
    rgb += lines[..., None] * (s.line - rgb) * .24 * ~inside
    line = np.clip(2.4 - np.abs(d - 1.6), 0, 1)[..., None]
    rgb = rgb * (1 - line) + s.pale * line

    layer = chart.Layer()
    at = city(layer, s, box, mid)
    grid(layer, s, box, mid, step)
    for r in (300, 460):  # how far it is round the tower, as far as the map goes
        if mid[0] + r < box[2] and mid[1] + r < box[3]:
            layer.ring(*mid, r, s.pale, 2, .55)
    tower(layer, s, mid, at)
    layer.frame(box[0] - 5, box[1] - 5, box[2] + 5, box[3] + 5, s.pale, 1.8, .8)
    layer.frame(*box, s.white, 2.4, .9)
    for sx, sy, u, v in ((1, 1, box[0], box[1]), (-1, 1, box[2], box[1]), (1, -1, box[0], box[3]), (-1, -1, box[2], box[3])):
        layer.line([(u - sx * 5, v + sy * 46), (u - sx * 5, v - sy * 5), (u + sx * 46, v - sy * 5)], s.white, 6, 1)
    tag(layer, s, mid[0] + 152, mid[1] - 168, (mid[0] + 322, mid[1] - 300), "NORTH GATE", "CLOSED")
    tag(layer, s, mid[0] - 140, mid[1] + 160, (mid[0] - 330, mid[1] + 300), "CAR PARK", "LEVEL B1")
    # a scale and the north
    u, v = box[0] + 34, box[3] - 34
    for k in range(4):
        layer.box(u + k * step, v, u + (k + 1) * step, v + 9, s.white if k % 2 == 0 else s.deep, .95)
    layer.frame(u, v, u + 4 * step, v + 9, s.white, 1.8)
    layer.text(u, v - 17, "0", 21, s.white, "mm")
    layer.text(u + 4 * step, v - 17, "50 M", 21, s.white, "mm")
    u, v = box[2] - 46, box[3] - 62
    layer.shape([(u, v - 34), (u + 15, v + 16), (u, v + 5), (u - 15, v + 16)], s.white, .95)
    layer.text(u, v + 34, "N", 24, s.white, "mm", 1, True)
    for k, a in enumerate((EDGE, W - EDGE - SIDE)):
        panel = (a, EDGE, a + SIDE, h - EDGE)
        layer.box(*panel, s.deep, .62)
        layer.frame(*panel, s.pale, 2, .75)
        (levels, state)[k](layer, s, panel)
    rgb = layer.over(rgb)
    bright = np.clip(rgb - 95, 0, None)
    rgb = rgb + sum(k * np.stack([chart.blurred(bright[..., c], r) for c in range(3)], -1) for k, r in ((.42, 5), (.30, 20)))
    return Image.fromarray(np.clip(np.rint(rgb), 0, 255).astype(np.uint8))


if __name__ == "__main__":
    picture((1.441, .966), (22, 226, 190), (.5, .47)).save(sys.argv[1])
    picture((1.587, 1.252), (52, 206, 236), (.5, .48)).save(sys.argv[2])
