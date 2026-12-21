"""The electrical cabinets of Atlantis drawn again at the pack's size. Their three pictures are 128x128, and the upscaler
makes blots of the dials, lamps and switches on them. Here the panels, their seams and all that is on them are drawn as
shapes with sharp edges, where they are in the game's own picture and in its colours, which are read from it each time.

    python tools/hd_textures/cabinets.py --out DIR [--pack "<the game's folder>/textures/hd"]

draws them beside the game's own and, with --pack, the pack's of now, to look at."""
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FONT = "arialbd.ttf"
TALL = 1.065  # a texel's width on the cabinet, of its height: what is round there is drawn narrower by this
PLAIN, CONTROLS, SWITCH = "128x128_2e223ccb2b6e0a70_DXT1", "128x128_f3e36b3bd9995a19_DXT1", "128x128_678917ca37762f99_DXT1"
SCALE = 8  # of the game's texels
FINER = 4  # letters are drawn so much larger first


# --- the game's own colours -------------------------------------------------------------------------------------------

def bell(sigma):
    r = int(sigma * 3) + 1
    k = np.exp(-(np.arange(-r, r + 1) / sigma) ** 2 / 2)
    return k / k.sum()


def smooth(a, sigma, axis):
    k = bell(sigma)
    r = len(k) // 2
    pad = [(0, 0)] * a.ndim
    pad[axis] = (r, r)
    return np.apply_along_axis(np.convolve, axis, np.pad(a, pad), k, "valid")


def wide(rgb, seen, sigma, axes=(0, 1)):
    """Each texel's colour from those round it that are seen."""
    seen = seen.astype(np.float32)[..., None]
    total, count = rgb * seen, seen
    for axis in axes:
        total, count = smooth(total, sigma, axis), smooth(count, sigma, axis)
    return total / np.maximum(count, 1e-6)


def larger(a, w, h):
    return np.stack([np.array(Image.fromarray(a[..., c].astype(np.float32), "F").resize((w, h), Image.BICUBIC))
                     for c in range(a.shape[2])], -1)


# --- shapes: how far each pixel is outside one, in texels ---------------------------------------------------------------

class Sheet:
    def __init__(self, small, seed):
        self.small = small[..., :3].astype(np.float32)
        h, w = small.shape[:2]
        self.w, self.h = w * SCALE, h * SCALE
        self.y, self.x = (np.mgrid[0:self.h, 0:self.w].astype(np.float32) + 0.5) / SCALE
        self.out = larger(self.small, self.w, self.h)
        self.random = np.random.default_rng(seed)

    def own(self, left, top, right, bottom, shade=50):
        """The colour of the game's own picture there: of its darkest texel at 0, of its lightest at 100."""
        px = self.small[int(top):int(np.ceil(bottom)), int(left):int(np.ceil(right))].reshape(-1, 3)
        order = np.argsort(px.sum(1))
        at = int((len(px) - 1) * shade / 100)
        near = max(len(px) // 12, 0)
        return px[order[max(at - near, 0):at + near + 1]].mean(0)

    def most(self, left, top, right, bottom, channel, texels=1):
        """The reddest (channel 0) or the greenest (1) texels there."""
        px = self.small[top:bottom, left:right].reshape(-1, 3)
        return px[np.argsort(px[:, channel] - px[:, 1 - channel])][-texels:].mean(0)

    def box(self, left, top, right, bottom, r=0.0):
        dx = np.abs(self.x - (left + right) / 2) - (right - left) / 2 + r
        dy = np.abs(self.y - (top + bottom) / 2) - (bottom - top) / 2 + r
        return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) - r

    def disc(self, cx, cy, r):
        """round on the cabinet"""
        return np.hypot((self.x - cx) * TALL, self.y - cy) - r

    def oval(self, cx, cy, rx, ry):
        n = np.hypot((self.x - cx) / rx, (self.y - cy) / ry)
        slope = np.hypot((self.x - cx) / rx ** 2, (self.y - cy) / ry ** 2) / np.maximum(n, 1e-4)
        return (n - 1) / np.maximum(slope, 1e-4)

    def line(self, x0, y0, x1, y1, thick):
        dx, dy = x1 - x0, y1 - y0
        t = np.clip(((self.x - x0) * dx + (self.y - y0) * dy) / (dx * dx + dy * dy), 0, 1)
        return np.hypot(self.x - x0 - t * dx, self.y - y0 - t * dy) - thick / 2

    def facet(self, points):
        """a shape with straight sides that bulge outwards, its corners clockwise"""
        d = np.full_like(self.x, -1e9)
        for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]):
            n = np.hypot(x1 - x0, y1 - y0)
            d = np.maximum(d, ((self.x - x0) * (y1 - y0) - (self.y - y0) * (x1 - x0)) / n)
        return d

    def cover(self, d, soft=0.0):
        return np.clip(0.5 - d / (1 / SCALE + soft), 0, 1)

    def fill(self, d, colour, much=1.0, soft=0.0):
        self.out += (np.asarray(colour, np.float32) - self.out) * (self.cover(d, soft) * much)[..., None]

    def shade(self, d, reach, much):
        """a soft shadow round a shape"""
        self.out *= (1 - much * np.clip(1 - np.maximum(d, 0) / reach, 0, 1) ** 2)[..., None]

    def sunk(self, d, reach, much):
        """a soft shadow inside a shape, along its edges"""
        self.out *= (1 - much * self.cover(d) * np.clip(1 + d / reach, 0, 1) ** 2)[..., None]

    def rim(self, d, thick, light, dark):
        """an edge lit from above and the left"""
        down = np.gradient(d, axis=0) * SCALE + np.gradient(d, axis=1) * SCALE * 0.5
        ring = self.cover(d) * (1 - self.cover(d + thick))
        toward = np.clip(-down, -1, 1)
        self.out += ((255 - self.out) * (light * np.maximum(toward, 0) * ring)[..., None])
        self.out *= (1 - dark * np.maximum(-toward, 0) * ring)[..., None]

    def text(self, left, top, right, bottom, word, colour, much=1.0):
        font = ImageFont.truetype(FONT, 200)
        box = font.getbbox(word)
        letters = Image.new("L", (box[2] - box[0], box[3] - box[1]))
        ImageDraw.Draw(letters).text((-box[0], -box[1]), word, 255, font)
        letters = letters.crop(letters.getbbox())
        s = SCALE * FINER
        x0, y0 = int(left) - 1, int(top) - 1
        x1, y1 = int(np.ceil(right)) + 1, int(np.ceil(bottom)) + 1
        sheet = Image.new("L", ((x1 - x0) * s, (y1 - y0) * s))
        sheet.paste(letters.resize((round((right - left) * s), round((bottom - top) * s)), Image.LANCZOS),
                    (round((left - x0) * s), round((top - y0) * s)))
        a = np.array(sheet.resize(((x1 - x0) * SCALE, (y1 - y0) * SCALE), Image.BOX), np.float32)[..., None] / 255 * much
        part = self.out[y0 * SCALE:y1 * SCALE, x0 * SCALE:x1 * SCALE]
        part += (np.asarray(colour, np.float32) - part) * a

    # --- what the cabinets are made of --------------------------------------------------------------------------------

    def frame(self, left, top, right, bottom, but=None):
        """The rails round the panel: the game's rows and columns of colour with clear steps between them."""
        seen = np.ones(self.small.shape[:2])
        if but:
            seen[but[1]:but[3], but[0]:but[2]] = 0
        level, upright = wide(self.small, seen, 9, (1,)), wide(self.small, seen, 9, (0,))

        def stepped(at, n):  # which two texels a pixel lies between, the step between them a third of a texel wide
            t = at - 0.5
            low = np.floor(t)
            f = np.clip((t - low - 0.5) * 3 + 0.5, 0, 1)
            return np.clip(low, 0, n - 1).astype(int), np.clip(low + 1, 0, n - 1).astype(int), f

        h, w = self.small.shape[:2]
        rows, columns = (np.arange(self.h) + 0.5) / SCALE, (np.arange(self.w) + 0.5) / SCALE
        a, b, f = stepped(rows, h)
        level = larger(level, self.w, h)
        level = level[a] * (1 - f)[:, None, None] + level[b] * f[:, None, None]
        a, b, f = stepped(columns, w)
        upright = larger(upright, w, self.h)
        upright = upright[:, a] * (1 - f)[None, :, None] + upright[:, b] * f[None, :, None]
        across = (self.y < top) | (self.y > bottom)
        self.out = np.where(across[..., None], level, upright).astype(np.float32)

    def panel(self, left, top, right, bottom, things=(), edge=0.5):
        """A sheet of painted metal in the game's own broad light and dark, without the things that lie on it."""
        seen = np.zeros(self.small.shape[:2])
        seen[int(np.ceil(top + 1)):int(bottom - 1), int(np.ceil(left + 1)):int(right - 1)] = 1
        for x0, y0, x1, y1 in things:
            seen[int(y0):int(np.ceil(y1)), int(x0):int(np.ceil(x1))] = 0
        paint = larger(wide(self.small, seen, 7), self.w, self.h)
        d = self.box(left, top, right, bottom, 0.4)
        self.fill(d, 0.42 * self.own(left + 2, top + 2, right - 2, bottom - 2), much=0.9, soft=0.9)  # the gap round it
        inner = d + 0.45
        a = self.cover(inner)[..., None]
        self.out += (paint - self.out) * a
        self.rim(inner, edge, 0.3, 0.3)
        self.out *= (1 - 0.10 * np.clip(1 + inner / 3.5, 0, 1) ** 2 * a[..., 0])[..., None]  # dirt gathers at the edges
        return a[..., 0]

    def wear(self, a, scratches, box):
        """Fine grain, faint runs of dirt and a few scratches over a panel."""
        h, w = self.h, self.w
        grain = self.random.normal(0, 1, (h, w)).astype(np.float32)
        mottle = larger(self.random.normal(0, 1, (48, 48, 1)), w, h)[..., 0]
        runs = larger(self.random.normal(0, 1, (5, 150, 1)), w, h)[..., 0]
        self.out += (a * (grain * 1.3 + mottle * 1.3 + runs * 0.7))[..., None]
        left, top, right, bottom = box
        for _ in range(scratches):
            x, y = self.random.uniform(left + 4, right - 8), self.random.uniform(top + 4, bottom - 4)
            long, turn = self.random.uniform(1.5, 6), self.random.uniform(-0.5, 0.5)
            d = self.line(x, y, x + long * np.cos(turn), y + long * np.sin(turn), 0.05)
            self.fill(d, self.out[int(y * SCALE), int(x * SCALE)] * 1.25, 0.3 * a.max())

    def screw(self, cx, cy, r, colour, turn=0.6):
        d = self.disc(cx, cy, r)
        self.shade(d, r * 0.9, 0.35)
        self.fill(d, colour)
        self.rim(d, r * 0.4, 0.45, 0.45)
        c, s = np.cos(turn) * r * 0.62, np.sin(turn) * r * 0.62
        self.fill(self.line(cx - c, cy - s, cx + c, cy + s, r * 0.28), colour * 0.35)

    def lamp(self, cx, cy, r, dark, bright):
        """a round glass lamp in a metal ring"""
        ring = self.disc(cx, cy, r * 1.42)
        self.shade(self.disc(cx, cy + r * 0.3, r * 1.42), r * 1.0, 0.4)
        self.fill(ring, self.metal)
        self.rim(ring, r * 0.3, 0.6, 0.55)
        self.fill(self.disc(cx, cy, r * 1.1), dark * 0.35)
        glass = self.disc(cx, cy, r)
        near = np.clip(1 - np.hypot((self.x - cx) * TALL + r * 0.1, self.y - cy - r * 0.15) / r, 0, 1)[..., None] ** 0.8
        self.fill(glass, dark + (bright - dark) * np.clip(near * 1.6, 0, 1))
        self.fill(self.oval(cx - r * 0.28, cy - r * 0.45, r * 0.36, r * 0.2), (255, 255, 255), 0.75, 0.12)

    def plate(self, cx, cy, wide_, high, words=1):
        """a small engraved label, too small for words: lines stand for them"""
        d = self.box(cx - wide_ / 2, cy - high / 2, cx + wide_ / 2, cy + high / 2, 0.15)
        self.shade(d, 0.4, 0.3)
        self.fill(d, self.metal * 0.72)
        self.rim(d, 0.14, 0.4, 0.4)
        step = wide_ * 0.8 / words
        for i in range(words):
            x = cx - wide_ * 0.4 + step * i
            self.fill(self.line(x + 0.15, cy, x + step - 0.25, cy, high * 0.26), self.metal * 0.22, 0.85)


# --- the three pictures -----------------------------------------------------------------------------------------------

def plain(small):
    """the upper panel with the maker's badge and the green plate"""
    s = Sheet(small, 1)
    s.frame(3, 8, 125.5, 126, but=(110, 0, 124, 8))
    s.metal = s.own(6, 10, 27, 34, 97)
    a = s.panel(2.6, 7.6, 125.6, 126, [(5, 9, 29, 36), (48, 7, 77, 26), (113, 31, 119, 37), (112, 97, 121, 104), (76, 99, 83, 105)])
    s.wear(a, 9, (3, 8, 125, 126))

    # the light over the top rail
    d = s.facet([(112.6, 1.2), (121.4, 1.2), (119.8, 5.6), (114.2, 5.6)])
    s.fill(d, s.own(113, 1, 121, 6, 5))
    s.rim(d, 0.4, 0.3, 0.3)
    glow = s.own(116, 1, 119, 5, 95)
    s.fill(s.box(116, 1.3, 119, 4.7, 0.8), glow)
    s.fill(s.box(116.7, 1.7, 118.3, 3.8, 0.7), np.minimum(glow * 1.15, 255), soft=0.3)

    # the maker's badge: a dark square with a silver globe, its name under it
    d = s.box(7.7, 11.6, 25.2, 33.2, 0.5)
    s.shade(d, 0.9, 0.35)
    s.fill(d, s.metal)
    s.rim(d, 0.25, 0.5, 0.4)
    black = s.own(9, 13, 24, 25, 4)
    s.fill(s.box(8.9, 12.8, 24, 25.6, 0.2), black + 6)
    cx, cy, r = 16.45, 19.2, 5.5
    silver, grey = s.own(11, 15, 22, 23, 97), s.own(11, 15, 22, 23, 55)
    globe = s.disc(cx, cy, r)
    s.fill(globe, silver * 0.92)
    s.fill(globe + 0.55, black + 10)
    bands = np.maximum(globe + 0.95, 0.32 - np.abs(s.y - cy + 0.9 * np.sin((s.x - cx) * TALL / r * 2.6)))  # an S of dark
    s.fill(bands, grey + (silver - grey) * np.clip(0.75 - (s.y - cy) / r * 0.45 - (s.x - cx) / r * 0.3, 0, 1)[..., None])
    s.fill(np.maximum(globe + 0.95, np.abs(np.hypot((s.x - cx) * TALL + 3.4, s.y - cy - 7.2) - 6.3) - 0.2), black + 10)
    s.fill(np.maximum(globe + 0.95, np.abs(np.hypot((s.x - cx) * TALL - 3.4, s.y - cy + 7.2) - 6.3) - 0.2), black + 10)
    for i, x in enumerate(np.arange(9.6, 19.4, 1.42)):
        s.fill(s.box(x, 27.3, x + (1.05 if i % 3 else 0.8), 28.7, 0.1), s.own(9, 28, 19, 29, 20))
    s.fill(s.box(8.9, 29.8, 24, 32, 0.15), s.own(10, 30, 22, 32, 10) + 4)
    for x in np.arange(10.1, 22, 1.8):
        s.fill(s.line(x, 30.9, x + 1.2, 30.9, 0.5), s.metal * 0.75, 0.7)

    # the green plate and the slot under it
    d = s.box(50.6, 8.7, 73.6, 18.9, 0.3)
    s.shade(d, 0.8, 0.4)
    green, pale = s.own(52, 9, 73, 18, 35), s.own(52, 9, 73, 18, 98)
    s.fill(d, green)
    s.rim(d, 0.3, 0.3, 0.5)
    s.fill(np.abs(s.box(51.6, 9.7, 72.6, 17.9, 0.2)) - 0.11, pale)
    pale = np.minimum(pale * 1.25, 255)
    s.text(53, 10.9, 63.4, 12.7, "SWITCHGEAR", pale)
    for y, ends in ((14.1, ((53, 56.4), (57, 59.8), (60.4, 63.2))), (15.35, ((53, 55), (55.7, 60.9))), (16.6, ((53, 57.6), (58.3, 62)))):
        for x0, x1 in ends:
            s.fill(s.line(x0 + 0.2, y, x1 - 0.2, y, 0.42), pale, 0.75)
    s.fill(np.abs(s.disc(68, 13.8, 3.2)) - 0.14, pale)
    for points in ([(68.9, 11.4), (67.9, 14.1), (66.6, 14.1)], [(67.1, 16.3), (68.1, 13.5), (69.4, 13.5)]):
        s.fill(s.facet(points), pale)
    for x in (52.4, 71.8):
        for y in (10.5, 17.1):
            s.fill(s.disc(x, y, 0.3), black)
    d = s.box(56.9, 20.2, 68, 22.9, 0.6)
    s.fill(d - 0.35, s.metal * 0.95)
    s.rim(d - 0.35, 0.35, 0.4, 0.45)
    s.fill(d, s.own(58, 20, 67, 23, 5) + 4)
    s.fill(s.line(58.4, 22.4, 66.6, 22.4, 0.2), s.metal * 0.5, 0.5)

    # its fixings, one of them rusty, and a chip in the paint
    s.screw(116.2, 34.4, 1.15, s.own(114, 32, 118, 36, 10))
    rust = s.own(115, 98, 120, 102, 95)
    s.fill(s.oval(116.6, 101.2, 2.4, 1.6), rust * 0.75, 0.35, 1.6)
    s.screw(117.2, 100.4, 1.15, rust * 0.95, -0.4)
    chip = np.minimum(s.oval(78.9, 101.7, 1.0, 0.5), np.minimum(s.oval(79.8, 102, 0.8, 0.42), s.disc(77.5, 102.6, 0.18)))
    s.shade(chip, 0.4, 0.3)
    s.fill(chip, s.own(77, 100, 81, 103, 97))
    return s.out


def meter(s, left, top, right, bottom, reading):
    """a white meter: a scale and its hand over a black cover"""
    white, black = s.own(left, top, right, bottom, 92), s.own(left, top, right, bottom, 3)
    d = s.box(left - 0.5, top - 0.5, right + 0.5, bottom + 0.5, 1.4)
    s.shade(s.box(left - 0.3, top, right + 0.9, bottom + 1.1, 1.4), 1.2, 0.4)
    s.fill(d, s.metal * 0.55)
    s.rim(d, 0.4, 0.5, 0.4)
    face = s.box(left, top, right, bottom, 1.0)
    s.fill(face, white * (1.0 - 0.08 * np.clip((s.y - top) / (bottom - top), 0, 1))[..., None])
    cx, cy, r = (left + right) / 2, bottom - 2.2, (bottom - top) * 0.62
    way = np.degrees(np.arctan2((s.x - cx) * TALL, cy - s.y))
    far = np.hypot((s.x - cx) * TALL, s.y - cy)
    s.fill(np.maximum(np.abs(far - r) - 0.07, (np.abs(way) - 52) * 0.1), black + 20)
    s.fill(np.maximum(np.abs(far - r - 0.35) - 0.2, np.maximum(28 - way, way - 52) * 0.1), s.red)
    for i in range(9):
        t = np.radians(-52 + 13 * i)
        long = 1.0 if i % 2 == 0 else 0.6
        s.fill(s.line(cx + np.sin(t) * r / TALL, cy - np.cos(t) * r, cx + np.sin(t) * (r + long) / TALL, cy - np.cos(t) * (r + long),
                      0.16), black + 20)
    t = np.radians(reading)
    s.fill(s.line(cx, cy, cx + np.sin(t) * (r + 0.4) / TALL, cy - np.cos(t) * (r + 0.4), 0.22), black + 8)
    hood = s.facet([(cx - 3.3, bottom - 4.3), (cx + 3.3, bottom - 4.3), (cx + 4.4, bottom - 1), (cx - 4.4, bottom - 1)])
    s.fill(hood - 0.15, black + 6)
    s.rim(hood - 0.15, 0.3, 0.25, 0)
    s.fill(s.disc(cx, bottom - 2.5, 0.65), s.metal * 0.6)
    s.fill(s.line(cx - 0.4, bottom - 2.5, cx + 0.4, bottom - 2.5, 0.16), black)
    s.fill(s.oval(left + 3, top + 1.4, 2.4, 0.35), (255, 255, 255), 0.5, 0.3)


def controls(small):
    """the upper panel with the meters, the clock and the lamps"""
    s = Sheet(small, 2)
    s.frame(2, 8, 124.6, 126)
    s.metal = s.own(26, 52, 42, 66, 70)
    a = s.panel(1.7, 7.4, 124.8, 126.2, [(31, 36, 109, 47), (23, 50, 45, 67), (58, 49, 82, 69), (95, 50, 118, 67), (24, 79, 46, 95),
                                         (57, 80, 113, 94)])
    s.wear(a, 8, (2, 8, 124, 126))

    lens = s.red = s.most(37, 40, 105, 43, 0, 12)
    for i in range(8):
        x = 39.2 + 9.04 * i
        s.lamp(x, 41.3, 1.75, lens * 0.62, np.minimum(lens * 1.12 + 12, 255))
        s.plate(x, 45.2, 5.2, 1.1, 2)

    meter(s, 27.8, 53, 40.2, 64.4, -20)
    meter(s, 99.8, 53, 112.2, 64.4, 14)

    # the clock: a white face in a black square
    cx, cy = 70.2, 58.2
    black, white = s.own(61, 52, 80, 65, 3), s.own(61, 52, 80, 65, 95)
    d = s.box(cx - 7.6, cy - 7.6, cx + 7.6, cy + 7.6, 1.5)
    s.shade(s.box(cx - 7.4, cy - 7, cx + 8.1, cy + 8.3, 1.5), 1.4, 0.4)
    s.fill(d, black + 10)
    s.rim(d, 0.5, 0.35, 0.3)
    s.fill(s.disc(cx, cy, 7.0), s.metal * 0.5)
    s.rim(s.disc(cx, cy, 7.0), 0.5, 0.55, 0.3)
    s.fill(s.disc(cx, cy, 6.55), white * (1 - 0.06 * np.clip(np.hypot(s.x - cx - 1, s.y - cy - 1) / 6.5, 0, 1) ** 2)[..., None])
    s.sunk(s.disc(cx, cy, 6.55), 0.9, 0.18)
    ink = black + 18
    way = np.degrees(np.arctan2((s.x - cx) * TALL, cy - s.y))
    far = np.hypot((s.x - cx) * TALL, s.y - cy)
    s.fill(np.maximum(np.abs(far - 5.6) - 0.06, (np.abs(way) - 135) * 0.1), ink)
    s.fill(np.maximum(np.abs(far - 5.95) - 0.22, np.maximum(90 - way, way - 135) * 0.1), s.red)
    for i in range(31):
        t = np.radians(-135 + 9 * i)
        long, thick = (1.2, 0.2) if i % 5 == 0 else (0.6, 0.1)
        s.fill(s.line(cx + np.sin(t) * 5.6 / TALL, cy - np.cos(t) * 5.6, cx + np.sin(t) * (5.6 - long) / TALL,
                      cy - np.cos(t) * (5.6 - long), thick), ink)
    s.text(cx - 1.0, cy + 2.4, cx + 1.0, cy + 4.0, "V", ink)
    t = np.radians(-112)
    ends = cx + np.sin(t) * 4.7 / TALL, cy - np.cos(t) * 4.7
    tail = cx - np.sin(t) * 1.2 / TALL, cy + np.cos(t) * 1.2
    s.fill(s.line(tail[0] + 0.2, tail[1] + 0.3, ends[0] + 0.2, ends[1] + 0.3, 0.3), ink, 0.25, 0.2)
    s.fill(s.line(*tail, *ends, 0.3), ink)
    s.fill(s.disc(cx, cy, 0.75), ink)
    s.fill(s.disc(cx - 0.1, cy - 0.1, 0.3), s.metal)

    # the turning switch: a knob in a black square
    d = s.box(28.8, 81.9, 39.6, 91.7, 0.6)
    black = s.own(30, 83, 38, 90, 5)
    s.fill(d - 0.7, s.metal * 0.95)
    s.rim(d - 0.7, 0.35, 0.5, 0.45)
    s.fill(d, black + 12)
    s.rim(d, 0.3, 0.0, 0.5)
    cx, cy = 34.2, 86.8
    for i in range(7):
        t = np.radians(-90 + 30 * i)
        s.fill(s.line(cx + np.sin(t) * 3.75 / TALL, cy - np.cos(t) * 3.75, cx + np.sin(t) * 4.25 / TALL, cy - np.cos(t) * 4.25, 0.18),
               s.metal, 0.85)
    knob = s.disc(cx, cy, 3.2)
    s.shade(s.disc(cx + 0.3, cy + 0.5, 3.2), 0.9, 0.6)
    s.fill(knob, s.own(31, 84, 37, 89, 97) * 0.75)
    s.rim(knob, 0.45, 0.4, 0.5)
    grip = np.radians(-30)
    gx, gy = np.sin(grip) * 2.5, -np.cos(grip) * 2.5
    bar = s.line(cx - gx, cy - gy, cx + gx, cy + gy, 1.5)
    s.fill(bar, s.own(31, 84, 37, 89, 97) * 1.2)
    s.rim(bar, 0.35, 0.4, 0.55)
    s.fill(s.line(cx + gx * 0.45, cy + gy * 0.45, cx + gx, cy + gy, 0.28), (235, 240, 240))

    s.lamp(64, 86.2, 1.9, lens * 0.62, np.minimum(lens * 1.12 + 12, 255))
    s.plate(64, 90.6, 7, 1.3, 2)
    green = s.most(73, 84, 79, 89, 1)
    s.lamp(76, 86.2, 1.9, green * 0.65, np.minimum(green * 1.9, 255))
    s.plate(76, 90.6, 7, 1.3, 3)
    s.lamp(90.9, 89.8, 1.3, s.own(89, 88, 93, 92, 60) * 0.75, np.minimum(s.own(89, 88, 93, 92, 100) * 1.1, 255))
    # the red push button
    red = s.most(102, 84, 109, 89, 0)
    d = s.disc(105.7, 86.2, 3.4)
    s.shade(s.disc(105.9, 86.8, 3.4), 0.9, 0.4)
    s.fill(d, s.metal)
    s.rim(d, 0.5, 0.6, 0.55)
    s.fill(s.disc(105.7, 86.2, 2.6), red * 0.35)
    cap = s.disc(105.7, 86.0, 2.3)
    s.fill(cap, red * (1.12 - 0.12 * (s.y - 86) / 2.3)[..., None])
    s.rim(cap, 0.4, 0.35, 0.4)
    s.plate(105.7, 91.2, 7, 1.3, 2)
    return s.out


def sign(s):
    """DANGER in a red oval on black, HIGH VOLTAGE under it"""
    white, red = s.own(29, 48, 70, 62, 85), s.most(32, 38, 68, 46, 0, 60)
    black = np.full(3, s.own(30, 37, 69, 47, 0).min())
    d = s.box(28.1, 35.1, 71.5, 63.1, 1.4)
    s.shade(s.box(28.3, 35.6, 72, 63.9, 1.4), 1.1, 0.45)
    s.fill(d, white * (1.02 - 0.06 * np.clip((s.y - 35) / 28, 0, 1))[..., None])
    s.rim(d, 0.25, 0.4, 0.35)
    s.fill(np.abs(s.box(28.9, 35.9, 70.7, 62.3, 0.9)) - 0.12, black + 25)
    s.fill(s.box(29.7, 36.7, 69.9, 47.4, 0.5), black + 14)
    s.fill(s.oval(49.8, 42.05, 18.9, 4.95), white)
    s.fill(s.oval(49.8, 42.05, 18.2, 4.35), red)
    s.text(38.4, 39.7, 61.2, 44.4, "DANGER", np.minimum(white * 1.03, 255))
    ink = black + 22
    s.text(42.8, 49.4, 56.8, 53.9, "HIGH", ink)
    s.text(34.2, 55.5, 65.4, 60.0, "VOLTAGE", ink)
    for x in (30.9, 68.7):
        s.screw(x, 60.6, 0.65, s.metal * 0.8)


def switch(small):
    """the lower half: the breaker in its window, the door with the sign, the narrow door with the buttons"""
    s = Sheet(small, 3)
    s.frame(3, 1, 126, 121)
    s.metal = s.own(98, 18, 122, 46, 92)
    window = (36.6, 0.8, 95, 22.4)
    a = s.panel(2.7, 0.9, 36.4, 22)
    a = np.maximum(a, s.panel(94.6, 1.3, 126, 121.4, [(98, 6, 104, 11), (99, 17, 121, 45), (98, 45, 118, 62), (96, 114, 104, 121)]))
    door = s.panel(2.7, 22, 93.6, 121.4, [(26, 31, 74, 66)])
    s.wear(np.maximum(a, door), 11, (3, 24, 124, 120))

    # the breaker's window
    black = s.own(40, 3, 92, 20, 12)
    d = s.box(*window, 0.3)
    s.fill(d, s.own(3, 3, 34, 20) * 0.5)
    s.rim(d, 0.5, 0.2, 0.45)
    hole = s.box(37.4, 1.6, 94.2, 21.6, 0.2)
    s.fill(hole, black * 0.9 + 8 * np.clip((s.y - 2) / 20, 0, 1)[..., None])
    s.sunk(hole, 1.6, 0.55)
    steel, light = s.own(56, 6, 74, 18, 85), s.own(64, 15, 89, 18, 97)
    for x in (40.6, 91):
        s.screw(x, 5.1, 0.95, s.own(39, 4, 42, 7, 97) + 25)
    # its housing
    d = s.box(57.6, 6.3, 74.6, 13.8, 0.5)
    s.fill(d, black + 26)
    s.rim(d, 0.35, 0.25, 0.5)
    for y in (8.2, 9.6, 11.0):
        s.fill(s.line(59.4, y, 67.4, y, 0.55), black * 0.4)
    d = s.box(69.8, 7.6, 72.8, 12.4, 0.35)
    s.fill(d, steel)
    s.rim(d, 0.35, 0.4, 0.4)
    s.fill(s.line(70.5, 10, 72.1, 10, 0.3), black)
    # the lever: a pivot, the bar, its end
    s.shade(s.box(58, 15.6, 89.6, 19.6, 1), 1.0, 0.6)
    d = s.disc(60.2, 16, 3.4)
    s.fill(d, steel * 0.75)
    s.rim(d, 0.5, 0.45, 0.55)
    s.fill(s.disc(60.2, 16, 1.7), steel * 0.4)
    s.fill(s.facet([(60.2 + 1.5 * np.sin(np.radians(60 * i)), 16 - 1.5 * np.cos(np.radians(60 * i))) for i in range(6)]), steel * 1.05)
    d = s.facet([(63, 14.9), (80, 15.4), (80, 18), (63, 18.4)])
    metal = s.own(64, 15, 89, 18, 55)
    t = np.clip((s.y - 15) / 3.2, 0, 1)[..., None]
    s.fill(d, metal * (1.12 - 0.6 * t) + 40 * np.exp(-((t - 0.25) / 0.12) ** 2))
    d = s.box(79.4, 14.7, 89.6, 18.7, 1.6)
    s.fill(d, light * (1.05 - 0.45 * t) + 25 * np.exp(-((t - 0.25) / 0.12) ** 2))
    s.rim(d, 0.3, 0.3, 0.5)
    for x in (81.2, 82.4, 83.6):
        s.fill(s.line(x, 15.4, x, 18, 0.2), light * 0.35, 0.8)
    # the catch at the window's foot
    d = s.box(59.4, 20.7, 72.2, 23.1, 0.4)
    s.shade(d, 0.7, 0.4)
    s.fill(d, black + 8)
    s.rim(d, 0.3, 0.3, 0)

    sign(s)

    # the narrow door: its glass, a lock, the buttons
    d = s.box(100.6, 18.4, 119.4, 43.9, 0.6)
    s.fill(d, s.metal * 0.93)
    s.shade(d, 0.6, 0.12)
    s.rim(d, 0.4, 0.5, 0.45)
    glass = s.own(105, 23, 114, 39, 60)
    d = s.box(102.8, 20.4, 117.2, 41.9, 0.3)
    s.fill(d, glass * 0.55)
    s.rim(d, 0.45, 0, 0.6)
    s.fill(d + 0.55, glass * 1.05)
    sheen = np.maximum(d + 0.55, np.abs((s.x - 103) + (s.y - 21) * 0.55 - 9) - 2.2)
    s.fill(sheen, glass + 26, 0.45, 0.25)
    s.fill(np.maximum(d + 0.55, np.abs((s.x - 103) + (s.y - 21) * 0.55 - 13) - 0.6), glass + 26, 0.35, 0.25)
    s.sunk(d + 0.55, 1.3, 0.4)
    s.screw(100.3, 8.5, 1.35, s.metal * 0.82)
    s.fill(s.disc(100.3, 8.5, 0.5), black)
    s.screw(100.2, 117.8, 1.15, s.own(98, 116, 102, 120, 30), -0.5)

    def button(cx, cy, r, colour):
        d = s.disc(cx, cy, r * 1.35)
        s.shade(s.disc(cx + 0.2, cy + 0.4, r * 1.35), 0.8, 0.4)
        s.fill(d, s.metal * 0.85)
        s.rim(d, 0.35, 0.5, 0.5)
        s.fill(s.disc(cx, cy, r), colour)
        s.rim(s.disc(cx, cy, r), 0.4, 0.35, 0.4)

    button(102.6, 51, 1.85, s.own(101, 50, 105, 53, 10) + 10)
    red = s.most(100, 55, 106, 59, 0)
    button(102.6, 57.4, 1.85, red * np.array([1.25, 0.45, 0.45], np.float32))
    for top, white in ((46.9, s.own(108, 47, 116, 53, 92)), (54.2, s.own(108, 54, 116, 60, 90))):
        d = s.box(107.9, top, 116.1, top + 6.7, 0.4)
        s.shade(s.box(108, top + 0.3, 116.5, top + 7.2, 0.4), 0.7, 0.35)
        s.fill(d, white)
        s.rim(d, 0.3, 0.4, 0.4)
        cx, cy = 112, top + 3.5
        for turn in (-40, 0, 40):
            t = np.radians(turn)
            s.fill(s.line(cx + np.sin(t) * 2.45, cy - np.cos(t) * 2.45, cx + np.sin(t) * 2.95, cy - np.cos(t) * 2.95, 0.18), black)
        s.fill(s.disc(cx, cy, 2.1), black + 8)
        s.rim(s.disc(cx, cy, 2.1), 0.35, 0.35, 0)
        t = np.radians(-40 if top < 50 else 40)
        s.fill(s.line(cx, cy, cx + np.sin(t) * 1.7, cy - np.cos(t) * 1.7, 0.34), (225, 230, 230))
    return s.out


DRAW = {PLAIN: plain, CONTROLS: controls, SWITCH: switch}


def redraw(stem, small, big):
    """big, drawn again if it is one of the cabinets'; small is the game's own."""
    if stem not in DRAW:
        return big
    try:
        out = DRAW[stem](small)
    except OSError:  # no such font here
        return big
    return np.dstack([np.clip(out, 0, 255), np.full(out.shape[:2] + (1,), 255, np.float32)])


def main():
    import argparse
    import os

    import textures
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(textures.REPO, "assets"))
    ap.add_argument("--pack", help="a pack to show too")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    left = dict(DRAW)
    for t in textures.once(textures.on_foot(os.path.abspath(args.assets), None)):
        if left.pop(t.stem, None):
            show(t.stem, textures.picture(t), args.pack, args.out)
        if not left:
            break


def show(stem, small, pack, out):
    import os
    size = small.shape[1] * SCALE, small.shape[0] * SCALE
    views = [Image.fromarray(small[..., :3]).resize(size, Image.NEAREST)]
    if pack:
        views.append(Image.open(os.path.join(pack, stem + ".dds")).convert("RGB").resize(size, Image.BICUBIC))
    views.append(Image.fromarray(np.rint(redraw(stem, small, small)[..., :3]).astype(np.uint8)))
    sheet = Image.new("RGB", (len(views) * (size[0] + 16) - 16, size[1]))
    for i, view in enumerate(views):
        sheet.paste(view, (i * (size[0] + 16), 0))
    sheet.save(os.path.join(out, stem + ".png"))


if __name__ == "__main__":
    main()
