"""The chart on the glowing table of Phoenix Base's control room: a picture of our own, drawn from SEED, the same each time.
The place is invented. The table's screen is 1.77 m by 1.18 m; the picture's foot is the side towards the room's doors, so
it reads with the monitors ahead. make_table.py puts it into the table's file."""
import math

import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H = 2048, 1369  # 1.769 : 1.183
FINE = 3  # the drawn shapes' pixels to each of the picture's
SEED = 20
DEEP, SHOAL = np.array([5, 16, 33.0]), np.array([17, 88, 152.0])
LAND, LAND_HIGH = np.array([22, 62, 90.0]), np.array([36, 90, 120.0])
SKY, ICE, WHITE = np.array([62, 168, 240.0]), np.array([158, 222, 255.0]), np.array([236, 249, 255.0])
SHEET, EDGE, RIM = np.array([11, 39, 73.0]), np.array([48, 118, 168.0]), np.array([136, 196, 230.0])  # the lit glass round the map, to its edge
CHART = (74, 74, 1500, 1295)  # the map inside its frame
PANEL = (1546, 46, 2002, 1323)
LEVELS = (10, 20, 50, 100, 200)


# ---- helpers

def blurred(a, sigma, axes=(0, 1)):
    n = int(3.5 * sigma) + 1
    k = np.exp(-0.5 * (np.arange(-n, n + 1) / sigma) ** 2)
    k /= k.sum()
    for axis in axes:
        pad = [(0, 0)] * a.ndim
        pad[axis] = (n, n)
        p = np.moveaxis(np.pad(a, pad, mode="edge"), axis, 0)
        out = np.zeros((a.shape[axis],) + p.shape[1:])
        for i, w in enumerate(k):
            out += w * p[i:i + a.shape[axis]]
        a = np.moveaxis(out, 0, axis)
    return a


def sampled(a, line):
    """A field's values along a line."""
    x, y = np.clip(line[:, 0], 0, W - 1.001), np.clip(line[:, 1], 0, H - 1.001)
    i, j = y.astype(int), x.astype(int)
    u, v = x - j, y - i
    return (a[i, j] * (1 - u) + a[i, j + 1] * u) * (1 - v) + (a[i + 1, j] * (1 - u) + a[i + 1, j + 1] * u) * v


# ---- the sea floor

def noise(rng, cells, power):
    """Smooth noise over the picture, with cells of about so many pixels, each finer one fainter."""
    out, total = np.zeros((H, W)), 0
    for k in range(6):
        c = cells / 2 ** k
        grid = Image.fromarray(rng.standard_normal((int(H / c) + 5, int(W / c) + 5)).astype(np.float32))
        a = power ** k
        out += a * np.asarray(grid.resize((W, H), Image.BICUBIC, (1.5, 1.5, 1.5 + W / c, 1.5 + H / c)))
        total += a * a
    return out / math.sqrt(total)


def way(points, steps=60):
    """A smooth line through points."""
    p = np.array(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    t = np.linspace(0, 1, steps, endpoint=False)[:, None]
    out = [0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3)
           for a, b, c, d in zip(p, p[1:], p[2:], p[3:])]
    return np.vstack(out + [p[-2][None]])


def away(line):
    """How far each pixel is from a line."""
    by = 4
    y, x = np.mgrid[0:H // by + 2, 0:W // by + 2] * float(by)
    d = np.full(x.shape, np.inf)
    for (ax, ay), (bx, by_) in zip(line, line[1:]):
        ux, uy = bx - ax, by_ - ay
        t = np.clip(((x - ax) * ux + (y - ay) * uy) / max(ux * ux + uy * uy, 1e-9), 0, 1)
        d = np.minimum(d, np.hypot(x - ax - t * ux, y - ay - t * uy))
    return np.asarray(Image.fromarray(d.astype(np.float32)).resize((W, H), Image.BICUBIC, (0.5, 0.5, 0.5 + W / by, 0.5 + H / by))).astype(float)


FJORD = [(250, 210), (330, 300), (440, 350), (530, 440), (640, 560), (760, 680)]
COURSE = [(268, 232), (345, 305), (450, 362), (548, 470), (650, 640), (800, 850), (1000, 965), (1215, 930), (1370, 790)]


def depths():
    """Metres above the sea, below 0 under it."""
    rng = np.random.default_rng(SEED)
    y, x = np.mgrid[0:H, 0:W].astype(float)
    big, rough = noise(rng, 330, 0.5), noise(rng, 120, 0.58)
    bent = noise(rng, 260, 0.5) * 38
    # the coast runs down from the top right to the left, with the sea at the foot
    coast = (560 - 0.50 * (x - 74) - (y - 74)) / 1.12 + bent
    coast = np.maximum(coast, -np.hypot((x - 1500) / 1.25, y - 30) + 235 + bent)
    h = 0.42 * coast + 24 * big + 13 * rough
    h = np.where(h < 0, h * 1.25, h)
    # the island, a small one beside it and a shoal
    for cx, cy, a, b, turn, high in ((1075, 640, 178, 92, -0.5, 88), (1262, 505, 58, 36, 0.7, 40), (515, 1010, 92, 54, 0.3, 25),
                                     (655, 1120, 40, 26, -0.4, 13)):
        u = (x - cx) * math.cos(turn) + (y - cy) * math.sin(turn)
        v = -(x - cx) * math.sin(turn) + (y - cy) * math.cos(turn)
        r = np.hypot(u / a, v / b)
        top = high * (1.12 - r) + 11 * rough + 7 * big
        soft = 26.0
        h = soft * np.logaddexp(h / soft, np.maximum(top, -260) / soft)
    # the inlet the boat comes out of, and deep water along its course
    d = away(way(FJORD))
    wide = 27 + 0.055 * np.clip(x - 250, 0, None) + 8 * rough
    h = np.minimum(h, 1.05 * (d - wide) + 3 * rough)
    d = away(way(COURSE))
    h = np.minimum(h, 1.0 * (d - 20) - 7 + 2 * rough)
    h = blurred(h, 2.2)
    return h


def contour(h, level, width):
    """Where a line of one height goes, so many pixels wide."""
    gy, gx = np.gradient(h)
    d = np.abs(h - level) / np.maximum(np.hypot(gx, gy), 0.02)
    return np.clip(width / 2 + 0.5 - d, 0, 1)


# ---- shapes

class Layer:
    """Shapes in one colour each, drawn fine and made smaller: smooth edges."""

    def __init__(self):
        self.im = Image.new("RGBA", (W * FINE, H * FINE), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)

    @staticmethod
    def tone(colour, a=1.0):
        return tuple(int(c) for c in np.clip(colour, 0, 255)) + (int(255 * a),)

    def line(self, points, colour, width, a=1.0):
        k = FINE
        p = [(x * k, y * k) for x, y in points]
        self.d.line(p, fill=self.tone(colour, a), width=max(1, round(width * k)), joint="curve")

    def dashes(self, points, colour, width, on, off, a=1.0):
        p = np.array(points, float)
        s = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
        at = lambda q: (np.interp(q, s, p[:, 0]), np.interp(q, s, p[:, 1]))
        q = 0
        while q < s[-1]:
            end = min(q + on, s[-1])
            self.line([at(v) for v in np.linspace(q, end, 6)], colour, width, a)
            q += on + off

    def shape(self, points, colour, a=1.0):
        self.d.polygon([(x * FINE, y * FINE) for x, y in points], fill=self.tone(colour, a))

    def box(self, x0, y0, x1, y1, colour, a=1.0):
        self.d.rectangle((x0 * FINE, y0 * FINE, x1 * FINE - 1, y1 * FINE - 1), fill=self.tone(colour, a))

    def frame(self, x0, y0, x1, y1, colour, width, a=1.0):
        self.d.rectangle((x0 * FINE, y0 * FINE, x1 * FINE, y1 * FINE), outline=self.tone(colour, a), width=round(width * FINE))

    def ring(self, x, y, r, colour, width=0, a=1.0, turn=None):
        b = ((x - r) * FINE, (y - r) * FINE, (x + r) * FINE, (y + r) * FINE)
        if turn:
            self.d.arc(b, *turn, fill=self.tone(colour, a), width=round(width * FINE))
        elif width:
            self.d.ellipse(b, outline=self.tone(colour, a), width=round(width * FINE))
        else:
            self.d.ellipse(b, fill=self.tone(colour, a))

    def text(self, x, y, words, size, colour, anchor="lm", a=1.0, bold=False, gap=0):
        f = font(size, bold)
        if not gap:
            self.d.text((x * FINE, y * FINE), words, font=f, fill=self.tone(colour, a), anchor=anchor)
            return
        x *= FINE
        for c in words:
            self.d.text((x, y * FINE), c, font=f, fill=self.tone(colour, a), anchor=anchor)
            x += f.getlength(c) + gap * FINE

    def over(self, rgb):
        a = np.asarray(self.im.convert("RGBa").resize((W, H), Image.BOX)).astype(float)
        return rgb * (1 - a[..., 3:] / 255) + a[..., :3]


FONTS = {}


def font(size, bold=False):
    if (size, bold) not in FONTS:
        f = ImageFont.truetype("bahnschrift.ttf", round(size * FINE))
        f.set_variation_by_axes([600 if bold else 400, 100])
        FONTS[size, bold] = f
    return FONTS[size, bold]


def turned(points, x, y, angle):
    c, s = math.cos(angle), math.sin(angle)
    return [(x + u * c - v * s, y + u * s + v * c) for u, v in points]


# ---- the parts of the chart

SPACING = 204  # of the thick lines: 2 miles
MILE = SPACING / 2


def ground(h):
    sea = np.clip(-h / 240, 0, 1)[..., None]
    y, x = np.mgrid[0:H, 0:W]
    lamp = np.exp(-((x - 760) / 760.0) ** 2 - ((y - 690) / 560.0) ** 2)[..., None]  # lit from under its middle
    deep = DEEP + np.array([4, 26, 52.0]) * lamp
    rgb = SHOAL + (deep - SHOAL) * sea ** 0.42
    # a small step at each depth, as charts tint them
    for level in LEVELS:
        rgb = rgb * np.where(h[..., None] < -level, 0.93, 1.0)
    high = np.clip(h / 110, 0, 1)[..., None]
    gy, gx = np.gradient(blurred(h, 2.5))
    lit = np.tanh(-(gx + gy) * 0.55)[..., None] * 0.42
    land = (LAND + (LAND_HIGH - LAND) * high) * (0.72 + lit * 0.55)
    on_land = np.clip(h / 1.0 + 0.5, 0, 1)[..., None]
    rgb = rgb * (1 - on_land) + land * on_land
    for level, a in ((30, 0.30), (60, 0.30), (90, 0.30)):
        rgb += contour(h, level, 1.3)[..., None] * SKY * a
    for level, w, a in ((10, 2.2, 0.72), (20, 1.9, 0.60), (50, 2.3, 0.70), (100, 2.0, 0.58), (200, 2.0, 0.55)):
        rgb += contour(h, -level, w)[..., None] * SKY * a
    # the shore: a bright line with a soft edge to the sea
    near = np.clip(1 + h / 7, 0, 1) * (h < 0)
    rgb += near[..., None] ** 2 * SKY * 0.25
    edge = contour(h, 0, 3.4)[..., None]
    return rgb * (1 - edge) + ICE * 0.95 * edge


def soundings(layer, h, taken):
    """Depths in figures where nothing else is, none over a line."""
    rng = np.random.default_rng(5)
    gy, gx = np.gradient(h)
    steep = np.hypot(gx, gy)
    spots = []
    for _ in range(9000):
        x, y = rng.uniform(CHART[0] + 40, CHART[2] - 40), rng.uniform(CHART[1] + 34, CHART[3] - 34)
        i, j = int(y), int(x)
        if h[i, j] > -4 or taken[i - 17:i + 18, j - 31:j + 32].any():
            continue
        if (x - CHART[0] - 97 + 28) % SPACING < 56 or (y - CHART[1] - 101 + 17) % SPACING < 34:  # on a thick line
            continue
        if any(abs(x - u) < 108 and abs(y - v) < 84 for u, v in spots):
            continue
        part = h[i - 13:i + 14, j - 22:j + 23]
        if any(part.min() < -v < part.max() for v in (0,) + LEVELS):
            continue
        spots.append((x, y))
        layer.text(x, y, str(int(round(-h[i, j]))), 25, SKY * 1.08, "mm", 0.95)
    return spots


def grid(layer, h):
    x0, y0, x1, y1 = CHART
    names, i = [], 0
    for x in np.arange(x0 + 97, x1, SPACING / 4):
        major = i % 4 == 0
        layer.line([(x, y0), (x, y1)], SKY, 2.2 if major else 1, 0.36 if major else 0.13)
        if major:
            names.append((x, i // 4))
        i += 1
    rows, i = [], 0
    for y in np.arange(y0 + 101, y1, SPACING / 4):
        major = i % 4 == 0
        layer.line([(x0, y), (x1, y)], SKY, 2.2 if major else 1, 0.36 if major else 0.13)
        if major:
            rows.append((y, i // 4))
        i += 1
    # small crosses where the thick lines meet
    for x, _ in names:
        for y, _ in rows:
            layer.line([(x - 8, y), (x + 8, y)], ICE, 2.2, 0.7)
            layer.line([(x, y - 8), (x, y + 8)], ICE, 2.2, 0.7)
    return names, rows


def border(layer, names, rows):
    """The chart's frame: a scale of light and dark tenths, minutes at the thick lines."""
    x0, y0, x1, y1 = CHART
    t = 9
    step = SPACING / 4
    for lines, low, high, across in ((names, x0, x1, True), (rows, y0, y1, False)):
        k0 = math.floor((low - lines[0][0]) / step)
        k = k0
        while lines[0][0] + k * step < high:
            a, b = max(low, lines[0][0] + k * step), min(high, lines[0][0] + (k + 1) * step)
            if k % 2 == 0:
                for side in (0, 1):
                    if across:
                        y = y0 - t if side == 0 else y1
                        layer.box(a, y, b, y + t, SKY, 0.75)
                    else:
                        x = x0 - t if side == 0 else x1
                        layer.box(x, a, x + t, b, SKY, 0.75)
            k += 1
    layer.frame(x0 - t, y0 - t, x1 + t, y1 + t, ICE, 2, 0.8)
    layer.frame(x0, y0, x1, y1, ICE, 2, 0.8)
    for x, k in names:
        layer.text(x, y0 - 29, f"{14 + 2 * k:02d}'", 24, ICE, "mm", 0.95)
        layer.text(x, y1 + 30, f"{14 + 2 * k:02d}'", 24, ICE, "mm", 0.95)
    for y, k in rows:
        # up the side, as the space there is narrow
        f = font(24)
        tile = Image.new("RGBA", (56 * FINE, 30 * FINE), (0, 0, 0, 0))
        ImageDraw.Draw(tile).text((28 * FINE, 15 * FINE), f"{48 - 2 * k:02d}'", font=f, fill=Layer.tone(ICE, 0.95), anchor="mm")
        tile = tile.rotate(90, expand=True)
        layer.im.alpha_composite(tile, (int((x0 - 29 - 15) * FINE), int((y - 28) * FINE)))


def rose(layer, x, y, r):
    layer.ring(x, y, r, DEEP, 0, 0.55)
    for q, w, a in ((r, 2.4, 0.95), (r - 17, 1.4, 0.6), (r * 0.52, 1.4, 0.5)):
        layer.ring(x, y, q, ICE, w, a)
    for deg in range(0, 360, 5):
        t = math.radians(deg)
        long = 17 if deg % 30 == 0 else 11 if deg % 10 == 0 else 6
        layer.line([(x + math.sin(t) * (r - long), y - math.cos(t) * (r - long)), (x + math.sin(t) * r, y - math.cos(t) * r)], ICE, 1.8, 0.9)
    for deg in range(0, 360, 30):
        if deg % 90:
            t = math.radians(deg)
            layer.text(x + math.sin(t) * (r - 33), y - math.cos(t) * (r - 33), f"{deg:03d}", 18, SKY, "mm", 0.95)
    for k in range(8):  # points, half light and half dark
        long, side = (r - 24, 14) if k % 2 == 0 else (r * 0.50, 9)
        t = k * math.pi / 4
        for s, colour, a in ((-1, WHITE, 0.95), (1, SKY, 0.55)):
            layer.shape(turned([(0, 0), (s * side, -side), (0, -long)], x, y, t), colour if k % 2 == 0 else colour * 0.8, a)
    layer.ring(x, y, 5, DEEP)
    layer.text(x, y - r - 21, "N", 34, WHITE, "mm", 1, True)


def scale_bar(layer, x, y):
    for k in range(4):
        a, b = x + k * MILE / 2, x + (k + 1) * MILE / 2
        layer.box(a, y, b, y + 9, ICE if k % 2 == 0 else DEEP, 0.95)
    for a, b, on in ((2, 3, False), (3, 4, True)):
        layer.box(x + a * MILE, y, x + b * MILE, y + 9, DEEP if not on else ICE, 0.95)
    layer.frame(x, y, x + 4 * MILE, y + 9, ICE, 1.8, 0.95)
    for k in (0, 1, 2, 3, 4):
        layer.line([(x + k * MILE, y - 6), (x + k * MILE, y)], ICE, 1.8, 0.95)
        layer.text(x + k * MILE, y - 20, str(k), 23, ICE, "mm")
    layer.text(x + 4 * MILE + 22, y + 3, "NM", 23, ICE, "lm")


def brackets(layer, x, y, r, colour, width=2.6, a=1.0, arm=0.45):
    for sx in (-1, 1):
        for sy in (-1, 1):
            layer.line([(x + sx * r * (1 - arm), y + sy * r), (x + sx * r, y + sy * r), (x + sx * r, y + sy * r * (1 - arm))], colour, width, a)


def heading(line, i):
    d = line[min(i + 4, len(line) - 1)] - line[max(i - 4, 0)]
    return math.atan2(d[0], -d[1])


HULL = [(0, -40), (5.5, -35), (8.5, -26), (9, -12), (9, 12), (7, 25), (3.5, 36), (0, 41), (-3.5, 36), (-7, 25), (-9, 12), (-9, -12), (-8.5, -26), (-5.5, -35)]


def boat(layer, x, y, angle, k, colour):
    layer.shape(turned([(u * k, v * k) for u, v in HULL], x, y, angle), colour)
    layer.shape(turned([(u * k, v * k) for u, v in ((-17, 28), (17, 28), (17, 33), (-17, 33))], x, y, angle), colour)  # its planes
    layer.shape(turned([(u * k, v * k) for u, v in ((-15, -17), (15, -17), (13, -12), (-13, -12))], x, y, angle), colour)
    layer.shape(turned([(u * k, v * k) for u, v in ((0, -17), (3.2, -12), (3.2, -1), (0, 4), (-3.2, -1), (-3.2, -12))], x, y, angle), DEEP)


NOW = 0.43  # of the way, where the boat is
CONTACTS = ((1318, 1085, "C1", "7.4 KN", 300), (838, 1168, "C2", "11.2 KN", 342))
ROSE = (238, 1120, 122)
BAR = (985, 1246)


def keep_clear():
    """What the depths in figures leave free."""
    m = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(m)
    d.line([tuple(p) for p in way(COURSE)], fill=255, width=58)
    d.ellipse((430, 480, 494, 544), fill=255)
    x, y, r = ROSE
    d.ellipse((x - r - 22, y - r - 48, x + r + 22, y + r + 22), fill=255)
    d.rectangle((BAR[0] - 30, BAR[1] - 48, BAR[0] + 4 * MILE + 78, BAR[1] + 26), fill=255)
    for x, y, *_ in CONTACTS:
        d.rectangle((x - 76, y - 48, x + 182, y + 50), fill=255)
    for box in LABELS:
        d.rectangle(box, fill=255)
    return np.asarray(m) > 0


LABELS = [(290, 180, 480, 262), (700, 700, 900, 790), (590, 585, 760, 700), (800, 805, 905, 930), (930, 975, 1130, 1050), (1170, 940, 1290, 1010),
          (1290, 700, 1420, 780), (560, 700, 860, 850), (540, 420, 660, 480)]


def draw_chart(layer, h):
    names, rows = grid(layer, h)
    soundings(layer, h, keep_clear())
    line = way(COURSE)
    s = np.r_[0, np.cumsum(np.hypot(*np.diff(line, axis=0).T))]
    here = int(np.searchsorted(s, s[-1] * NOW))
    # range rings round the boat
    bx, by = line[here]
    for miles in (1, 2):
        layer.ring(bx, by, miles * MILE, ICE, 1.6, 0.42)
    a = heading(line, here)
    # run and still to run
    layer.line(line[:here], ICE, 3.6, 0.95)
    layer.dashes(line[here:], WHITE, 4, 19, 12, 1.0)
    # waypoints
    marks = {3: (18, -24, "lm"), 5: (24, -20, "lm"), 6: (0, 36, "mm"), 7: (14, 34, "mm"), 8: (0, -34, "mm")}
    for n, (k, (dx, dy, anchor)) in enumerate(marks.items(), 1):
        x, y = COURSE[k]
        passed = k <= 3
        layer.ring(x, y, 13, DEEP)
        layer.ring(x, y, 13, WHITE, 3)
        layer.ring(x, y, 4.5 if not passed else 7, WHITE)
        layer.text(x + dx, y + dy, f"WP{n}", 26, WHITE, anchor, 1, True)
    # the pens, cut into the rock at the inlet's head
    px, py = COURSE[0]
    for k in range(3):
        for q in (turned([(-23 + 17 * k, -42), (-13 + 17 * k, -42), (-13 + 17 * k, -4), (-23 + 17 * k, -4)], px - 4, py - 4, math.radians(-43)),):
            layer.shape(q, DEEP)
            layer.line(q + q[:1], WHITE, 2.4)
    layer.line([(px + 24, py - 26), (px + 48, py - 47), (px + 74, py - 47)], ICE, 2, 0.9)
    layer.text(px + 82, py - 47, "PENS", 27, WHITE, "lm", 1, True)
    # the boat
    boat(layer, bx, by, a, 0.98, WHITE)
    brackets(layer, bx, by, 56, WHITE, 3)
    # contacts
    for x, y, name, speed, course in CONTACTS:
        t = math.radians(course)
        layer.line([(x + math.sin(t) * 13, y - math.cos(t) * 13), (x + math.sin(t) * 60, y - math.cos(t) * 60)], ICE, 2.4)
        layer.shape([(x, y - 13), (x + 13, y), (x, y + 13), (x - 13, y)], WHITE)
        layer.shape([(x, y - 6), (x + 6, y), (x, y + 6), (x - 6, y)], DEEP)
        brackets(layer, x, y, 30, ICE, 2.6)
        layer.text(x + 46, y - 12, name, 26, WHITE, "lm", 1, True)
        layer.text(x + 46, y + 14, speed, 21, ICE, "lm", 0.95)
    # a light on the island and one at the inlet's mouth
    for x, y in ((1165, 575), (462, 512)):
        layer.shape([(x + math.sin(k * math.pi / 5) * (11 if k % 2 == 0 else 4.5), y - math.cos(k * math.pi / 5) * (11 if k % 2 == 0 else 4.5)) for k in range(10)], WHITE)
    rose(layer, *ROSE)
    scale_bar(layer, *BAR)
    border(layer, names, rows)
    return line, s, here


def draw_panel(layer, h, line, s, here):
    x0, y0, x1, y1 = PANEL
    layer.box(x0, y0, x1, y1, np.array([8, 32, 62.0]), 1)
    layer.frame(x0, y0, x1, y1, SKY, 2, 0.75)
    left, right = x0 + 28, x1 - 28

    def head(y, words):
        layer.box(x0 + 2, y - 23, x1, y + 23, SKY, 0.2)
        layer.box(x0 + 2, y - 23, x0 + 10, y + 23, ICE, 0.95)
        layer.text(left, y + 1, words, 27, WHITE, "lm", 1, True, 1.5)

    # the boat's own figures
    a = math.degrees(heading(line, here)) % 360
    under = -h[int(line[here][1]), int(line[here][0])]
    head(y0 + 25, "OWN BOAT")
    keel = 18
    for k, (name, value, unit) in enumerate((("COURSE", f"{a:03.0f}", "°"), ("SPEED", "6.5", "KN"), ("DEPTH", f"{keel}", "M"), ("UNDER KEEL", f"{under - keel:.0f}", "M"))):
        y = y0 + 88 + 56 * k
        layer.text(left, y, name, 25, SKY, "lm")
        layer.text(right - 50, y, value, 42, WHITE, "rm")
        layer.text(right - 40, y - 4 if unit == "°" else y + 5, unit, 34 if unit == "°" else 24, ICE, "lm")
        layer.line([(left, y + 28), (right, y + 28)], SKY, 1.2, 0.35)

    # the sea floor under the whole course
    y = y0 + 340
    head(y, "DEPTH ON COURSE")
    top, foot = y + 48, y + 268
    d = -sampled(h, line)
    d = blurred(np.maximum(d, 4), 3, (0,))
    most = math.ceil(d.max() / 40) * 40
    gx = lambda q: left + 44 + (right - left - 44) * q / s[-1]
    gy = lambda v: top + (foot - top) * v / most
    for v in range(0, most + 1, most // 4):
        layer.line([(left + 44, gy(v)), (right, gy(v))], SKY, 1.2, 0.35)
        layer.text(left + 34, gy(v), str(v), 20, SKY, "rm")
    floor = [(gx(q), gy(v)) for q, v in zip(s, d)]
    layer.shape(floor + [(right, foot), (left + 44, foot)], SKY, 0.30)
    layer.line(floor, ICE, 3)
    layer.line([(gx(0), gy(keel)), (gx(s[here]), gy(keel))], ICE, 2.6)
    layer.dashes([(gx(s[here]), gy(keel)), (right, gy(keel))], WHITE, 2.6, 9, 7)
    layer.line([(gx(s[here]), top), (gx(s[here]), foot)], WHITE, 1.8, 0.8)
    q = gx(s[here])
    layer.shape([(q - 9, top - 12), (q + 9, top - 12), (q, top + 2)], WHITE)

    # the waypoints: how far and which way
    y = foot + 62
    head(y, "WAYPOINTS")
    knots = [np.argmin(np.hypot(*(line - np.array(COURSE[k])).T)) for k in (3, 5, 6, 7, 8)]
    for n, k in enumerate(knots):
        row = y + 54 + 42 * n
        gone = k <= here
        colour = SKY if gone else WHITE
        layer.ring(left + 9, row, 8, colour, 2.4) if not gone else layer.ring(left + 9, row, 8, colour)
        layer.text(left + 32, row, f"WP{n + 1}", 25, colour, "lm")
        ahead = line[k] - line[here]
        layer.text(left + 250, row, "--" if gone else f"{math.degrees(math.atan2(ahead[0], -ahead[1])) % 360:03.0f}°", 25, colour, "rm")
        layer.text(right, row, "--" if gone else f"{(s[k] - s[here]) / MILE:.1f} NM", 25, colour, "rm")

    # what the signs mean
    y = y + 54 + 42 * 5 + 22
    head(y, "LEGEND")
    rows = [y + 54 + 41 * k for k in range(6)]
    mid = left + 34
    boat(layer, mid, rows[0], math.pi / 2, 0.72, WHITE)
    layer.line([(left, rows[1]), (left + 68, rows[1])], ICE, 3.6)
    layer.dashes([(left, rows[2]), (left + 68, rows[2])], WHITE, 4, 14, 9)
    layer.shape([(mid, rows[3] - 11), (mid + 11, rows[3]), (mid, rows[3] + 11), (mid - 11, rows[3])], WHITE)
    layer.shape([(mid, rows[3] - 5), (mid + 5, rows[3]), (mid, rows[3] + 5), (mid - 5, rows[3])], DEEP)
    brackets(layer, mid, rows[3], 17, ICE, 2)
    layer.line([(left + 68 * t, rows[4] + 6 * math.sin(t * 6.5)) for t in np.linspace(0, 1, 40)], SKY, 2.2)
    layer.shape([(mid + math.sin(k * math.pi / 5) * (12 if k % 2 == 0 else 5), rows[5] - math.cos(k * math.pi / 5) * (12 if k % 2 == 0 else 5)) for k in range(10)], WHITE)
    for row, words in zip(rows, ("Own boat", "Track run", "Track planned", "Contact", "Depth, metres", "Light")):
        layer.text(left + 96, row, words, 25, ICE, "lm")


def sheet(margins, hidden):
    """The lit glass the map lies on: the sea's colour and the map's fine grid, paler towards the edge, and a thin line there."""
    left, top, right, foot = margins
    high, wide = H + top + foot, W + left + right
    y, x = np.mgrid[0:high, 0:wide].astype(float)
    d = np.minimum(np.minimum(x, wide - 1 - x), np.minimum(y, high - 1 - y)) - hidden
    near = np.clip(d, 0, None)
    rgb = SHEET + (EDGE - SHEET) * (0.50 * np.exp(-near / 70) + 0.34 * np.exp(-near / 14))[..., None]
    lines = np.zeros((high, wide))
    for at, first, size in ((x, left + CHART[0] + 97, wide), (y, top + CHART[1] + 101, high)):
        for c in np.arange(first % (SPACING / 4), size, SPACING / 4):
            lines = np.maximum(lines, np.clip(1.1 - np.abs(at - c), 0, 1))
    rgb += lines[..., None] * (SKY - rgb) * 0.17
    line = np.clip(2.1 - np.abs(d - 1.6), 0, 1)[..., None]
    return rgb * (1 - line) + RIM * line, near


def picture(margins, hidden=0):
    """The chart, W by H, on a sheet with so many pixels more at its left, top, right and foot, the last ones under the frame."""
    h = depths()
    rgb = ground(h)
    layer = Layer()
    line, s, here = draw_chart(layer, h)
    draw_panel(layer, h, line, s, here)
    whole, near = sheet(margins, hidden)
    part = whole[margins[1]:margins[1] + H, margins[0]:margins[0] + W]
    x0, y0, x1, y1 = CHART
    inside = np.zeros((H, W, 1))
    inside[y0:y1, x0:x1] = 1
    x0, y0, x1, y1 = PANEL
    part[y0:y1, x0:x1] = DEEP + (SHEET - DEEP) * 0.3  # under the figures, darker
    part[:] = layer.over(part * (1 - inside) + (rgb + (EDGE - rgb) * 0.13) * inside)  # lit a little all over, as the sheet is
    rgb = whole
    # a little light round what is bright, as the monitors' pictures have
    bright = np.clip(rgb - 95, 0, None)
    rgb = rgb + 0.38 * np.stack([blurred(bright[..., k], 5) for k in range(3)], -1) + 0.24 * np.stack([blurred(bright[..., k], 18) for k in range(3)], -1)
    return Image.fromarray(np.clip(np.rint(rgb), 0, 255).astype(np.uint8))
