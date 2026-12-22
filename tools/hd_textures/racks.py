"""The control units in Atlantis' racks of screens drawn again at the pack's size. Their switches, windows and sockets are
a few texels each in the game's 128x64 picture, and the upscaler makes blots of them. They are drawn as shapes where the
game has them, in the colours of the game's own picture."""
import numpy as np
from PIL import Image, ImageFilter

from keyboards import Board, tone

UNIT = "128x64_4d6637c021e02f59_DXT1"
DRAWN = {UNIT}
SCALE = 8  # of the game's texels
WIDE = 1.5  # a texel's width on the unit, of its height: what is round there is drawn narrower by this
INK, BLACK, WHITE = np.array([70, 84, 80]), np.array([10, 13, 13]), np.array([238, 247, 241])


def unit(small):
    b = Board(small, None, SCALE)
    k = b.k

    def oval(x, y, tall, colour):
        b.draw.ellipse((x * k - tall / WIDE * k, (y - tall) * k, x * k + tall / WIDE * k, (y + tall) * k), fill=tone(colour))

    def shape(points, colour):
        b.draw.polygon([(x * k, y * k) for x, y in points], fill=tone(colour))

    def screw(x, y, tall=1.0):
        oval(x, y + 0.2, tall * 1.25, np.array([84, 104, 80]))
        oval(x, y, tall, np.array([150, 160, 142]))
        shape([(x - 0.45, y + 0.35), (x + 0.3, y - 0.6), (x + 0.45, y - 0.35), (x - 0.3, y + 0.6)], np.array([62, 72, 58]))

    def words(x, y, text, tall=1.25, colour=INK):
        b.text(x, y, text, tall, colour, 1 / WIDE)

    def sunk(box, colour, radius=0.4):
        """a window in the plate: a dark edge above, a light one below"""
        x0, y0, x1, y1 = box
        b.box((x0 - 0.35, y0 - 0.5, x1 + 0.35, y1 + 0.5), np.array([252, 255, 253]), radius)
        b.box((x0 - 0.35, y0 - 0.5, x1 + 0.35, y1 + 0.1), np.array([120, 134, 128]), radius)
        b.box(box, colour, radius)

    def plate(x0, x1, colour):
        b.box((x0, 8, x1, 46.4), np.asarray(colour) * 0.55, 0.3)
        b.box((x0 + 0.12, 8.1, x1 - 0.3, 45.9), np.minimum(np.asarray(colour) * 1.08, 255), 0.3)
        top, bottom = np.asarray(colour) * 1.0, np.asarray(colour) * 0.95
        for i in range(24):
            y = 8.5 + 37 * i / 24
            b.box((x0 + 0.4, y, x1 - 0.5, y + 37 / 24 + 0.05), top + (bottom - top) * i / 23)

    # the housing: a light sheet with a flange at each side, and the front with a dark edge, set into it
    b.box((0, 0, 128, 64), np.array([188, 208, 180]))
    b.box((0, 0, 4.3, 64), np.array([148, 170, 138]))
    b.box((123.6, 0, 128, 64), np.array([180, 194, 192]))
    b.box((4.3, 0, 4.7, 64), np.array([92, 122, 86]))
    b.box((123.2, 0, 123.6, 64), np.array([104, 134, 102]))
    for x in (2.2, 125.9):
        for y in (13.5, 49.5):
            b.box((x - 1.2, y - 1.5, x + 1.2, y + 1.5), np.array([78, 88, 72]), 1)
            screw(x, y, 1.1)
    b.box((5.8, 2.9, 121.6, 62.4), np.array([70, 98, 66]), 0.5)
    b.box((6.6, 3.9, 120.6, 61.2), np.array([152, 178, 144]), 0.4)
    b.box((6.6, 3.9, 120.6, 4.3), np.array([112, 142, 106]))
    b.box((7.4, 57.6, 119.8, 60.8), np.array([188, 214, 184]))
    for x in (12.9, 114.2):
        screw(x, 5.9, 0.95)
        screw(x, 59.3, 0.95)
    words(56.2, 5.9, "TV 40", 1.5, np.array([58, 92, 62]))
    b.box((60.6, 4.4, 64.9, 7.2), np.array([122, 112, 178]), 0.3)
    words(62.75, 5.8, "VX", 1.5, np.array([232, 230, 250]))
    words(72.4, 5.9, "CONTROL UNIT", 1.4, np.array([70, 104, 76]))

    # its plug-in units
    b.box((8, 7.7, 119.8, 46.8), np.array([92, 118, 100]))
    for i, (x0, x1) in enumerate(((8, 14.2), (14.2, 20.6), (20.6, 27.7))):
        plate(x0, x1, (WHITE, WHITE * 0.99, WHITE * 0.97)[i])
        m = (x0 + x1) / 2 - 0.1
        words(m, 10.3, ("CAM 1", "CAM 2", "CAM 3")[i])
        for y in (12.3, 14):
            b.box((m - 1.9, y, m + 1.9 - (y > 13) * 0.9, y + 0.7), INK * 1.7)
        switch(b, sunk, (m - 1.55, 25.2, m + 1.55, 31.4), i != 1)
        words(m, 37.2, ("A-B", "C-D", "E-F")[i], 1.15)
        oval(m, 41.7, 1.75, np.array([112, 126, 112]))
        oval(m, 41.6, 1.35, np.array([44, 60, 44]))
        oval(m - 0.2, 41.2, 0.45, np.array([150, 176, 140]))
    plate(27.7, 51.8, WHITE)
    words(39, 10.4, "MONITOR SELECT", 1.4)
    shape([(30.2, 15.8), (32.6, 13.6), (33.8, 13.6), (33.4, 14.8), (31.4, 16.2)], INK * 0.7)
    knob(b, oval, shape, 32.3, 29.2)
    words(32.4, 37.4, "CHANNEL", 1.2)
    for i in range(6):
        b.box((38.1 + i * 2.1, 22.6, 38.9 + i * 2.1, 23.6), INK * 1.5)
    sunk((37, 25.1, 50, 31.4), BLACK, 0.5)
    for i, sign in enumerate("041972"):  # wheels with a number each
        x = 38.1 + i * 2.1
        b.box((x - 0.85, 25.7, x + 0.85, 30.8), np.array([30, 34, 34]), 0.3)
        b.box((x - 0.85, 25.7, x + 0.85, 26.4), np.array([62, 68, 68]), 0.2)
        words(x, 28.4, sign, 2.4, np.array([206, 214, 208]))
    for i, (x0, x1) in enumerate(((51.8, 58.3), (58.3, 65.4))):
        plate(x0, x1, WHITE * (0.98 - 0.02 * i))
        m = (x0 + x1) / 2 - 0.1
        words(m, 10.3, ("SYNC", "GAIN")[i])
        b.box((m - 1.9, 14.8 + i * 1.6, m + 1.9, 15.6 + i * 1.6), INK * 1.9)
        b.box((m - 0.9, 22.4, m + 0.9, 23.5), INK * 1.5)
        switch(b, sunk, (m - 1.55, 25.2, m + 1.55, 31.4), i == 0)
    green = np.array([190, 224, 206])
    plate(65.4, 77.9, green)
    words(71.4, 10.2, "VOLTAGE", 1.35)
    shape([(69, 15.3), (69, 14.1), (71.8, 13.9), (72.2, 13), (74, 13), (74, 14.6), (72, 15.1)], INK * 0.55)
    knob(b, oval, shape, 71.6, 29.2)
    words(71.5, 37.4, "0-10", 1.2)
    plate(77.9, 97.5, WHITE)
    words(87.8, 9.35, "OUTPUT", 1.1)
    sunk((81.3, 11, 94.8, 18), np.array([84, 10, 22]), 0.5)
    b.box((82.3, 11.9, 93.8, 17.2), np.array([134, 26, 44]), 0.3)
    b.box((82.3, 11.9, 93.8, 13.1), np.array([152, 44, 62]), 0.3)
    for i, sign in enumerate("0507"):
        seven(b, 83.9 + i * 2.4, 12.8, 1.5, 3.6, sign, np.array([255, 116, 112]), np.array([112, 20, 36]))
    words(87.8, 21.9, "LEVEL", 1.15)
    sunk((81.3, 25.1, 94.8, 31.4), BLACK, 0.5)
    for i, sign in enumerate("28015"):
        x = 83.4 + i * 2.35
        b.box((x - 0.95, 25.7, x + 0.95, 30.8), np.array([28, 32, 34]), 0.3)
        b.box((x - 0.95, 25.7, x + 0.95, 26.4), np.array([60, 66, 68]), 0.2)
        words(x, 28.4, sign, 2.4, np.array([206, 214, 208]))
    words(92.2, 37, "240 V", 1.25)
    words(87.2, 42.6, "TYPE 7 / 2A", 1.5, INK * 0.85)

    # the mains: a cover with its warning, two fuses and a tag
    plate(97.5, 119.8, green * 1.02)
    words(109, 9.3, "MAINS", 1.4)
    b.box((100.5, 10.7, 118.1, 34.2), np.array([112, 142, 126]), 1.6)
    b.box((100.8, 10.7, 117.9, 33.7), np.array([34, 42, 46]), 1.6)
    b.box((101.4, 11.7, 117.3, 32.8), np.array([8, 11, 18]), 1.3)
    b.box((102.6, 13.3, 116.1, 31.2), np.array([22, 28, 38]), 0.9)
    b.box((102.9, 13.9, 115.8, 31.2), np.array([11, 14, 23]), 0.9)
    shape([(110.35, 17.8), (114.3, 27.2), (106.4, 27.2)], np.array([70, 62, 22]))
    shape([(110.35, 18.6), (113.75, 26.7), (106.95, 26.7)], np.array([226, 210, 78]))
    shape([(110.35, 20.1), (112.95, 26.1), (107.75, 26.1)], np.array([34, 30, 14]))
    shape([(110.35, 20.9), (112.5, 25.8), (108.2, 25.8)], np.array([226, 210, 78]))
    shape([(110.75, 21.7), (109.6, 23.9), (110.3, 23.9), (109.9, 25.5), (111.1, 23.3), (110.4, 23.3), (111.1, 21.7)], np.array([26, 24, 14]))
    for x in (103.1, 109.1):
        oval(x, 40.9, 3.1, np.array([104, 128, 118]))
        oval(x, 40.8, 2.7, np.array([12, 14, 14]))
        oval(x, 40.6, 1.7, np.array([44, 50, 50]))
        oval(x, 40.7, 1.4, np.array([20, 23, 23]))
        shape([(x - 0.95, 40.3), (x + 0.95, 40.3), (x + 0.95, 41), (x - 0.95, 41)], np.array([3, 4, 4]))
    words(106.1, 36.4, "FUSES", 1.1)
    b.box((112.2, 36.5, 118.4, 43.8), np.array([120, 134, 58]), 0.4)
    b.box((112.2, 36.4, 118.2, 43.4), np.array([208, 218, 96]), 0.4)
    words(115.2, 38.3, "TEST", 1.5, np.array([54, 74, 30]))
    for y, right in ((40.1, 117.4), (41.3, 116.6), (42.4, 117.4)):
        b.box((113, y, right, y + 0.5), np.array([104, 126, 54]))

    # the grille: fins, each lit along its left, with a slot between
    b.box((8.6, 46.8, 118.6, 57.4), np.array([68, 86, 74]))
    b.box((9, 47.6, 118.2, 56.6), np.array([36, 44, 38]))
    n = 52
    for i in range(n):
        x = 9 + 109.2 * i / n
        w = 109.2 / n
        b.box((x + w * 0.22, 47.9, x + w, 56.4), np.array([98, 112, 101]))
        b.box((x + w * 0.22, 47.9, x + w * 0.42, 56.4), np.array([146, 160, 146]))
        b.box((x + w * 0.22, 47.9, x + w, 48.5), np.array([66, 78, 68]))
    b.box((8.6, 56.6, 118.6, 57.4), np.array([122, 146, 120]))
    return worn(b.done(), small)


def switch(b, sunk, box, on):
    x0, y0, x1, y1 = box
    sunk(box, BLACK, 0.35)
    half = (y0 + y1) / 2
    up, down = (46, 22) if on else (20, 52)
    b.box((x0 + 0.4, y0 + 0.6, x1 - 0.4, half), np.array([up, up + 4, up + 4]), 0.25)
    b.box((x0 + 0.4, half, x1 - 0.4, y1 - 0.6), np.array([down, down + 4, down + 4]), 0.25)
    b.box((x0 + 1.25, y0 + 1.3, x1 - 1.25, half - 0.7), np.array([214, 222, 216]) * (1 if on else 0.6))


def knob(b, oval, shape, x, y):
    """a turning switch, marks round it"""
    for turn in np.radians(np.arange(-130, 131, 32.5)):
        dx, dy = np.sin(turn), -np.cos(turn)
        side = 0.16
        shape([(x + dx * r / WIDE + s * -dy * side, y + dy * r + s * dx * side * WIDE) for r, s in ((4.2, 1), (5.2, 1), (5.2, -1), (4.2, -1))], INK)
    oval(x, y + 0.5, 3.6, np.array([134, 150, 142]))
    oval(x, y, 3.4, np.array([44, 50, 48]))
    oval(x, y - 0.15, 3.0, np.array([186, 196, 188]))
    oval(x, y, 2.5, np.array([16, 19, 19]))
    shape([(x - 0.35, y + 0.6), (x + 0.75, y - 2.3), (x + 1.25, y - 1.9), (x + 0.3, y + 1)], np.array([228, 234, 228]))


def seven(b, x, y, w, h, sign, lit, dark):
    """a number of seven bars"""
    t, u = 0.42, 0.55  # how thick: upright bars, level ones
    m = y + h / 2
    bars = {"a": (x, y, x + w, y + u), "g": (x, m - u / 2, x + w, m + u / 2), "d": (x, y + h - u, x + w, y + h),
            "f": (x, y, x + t, m), "b": (x + w - t, y, x + w, m), "e": (x, m, x + t, y + h), "c": (x + w - t, m, x + w, y + h)}
    on = {"0": "abcdef", "5": "afgcd", "7": "abc"}[sign]
    for name in sorted(bars, key=lambda n: n in on):
        b.box(bars[name], lit if name in on else dark, 0.1)


def worn(out, small):
    """the uneven light and stains of the game's own picture, wide ones only, over the drawn one"""
    h, w = out.shape[:2]

    def soft(a, size):
        image = Image.fromarray(np.clip(a[..., :3], 0, 255).astype(np.uint8)).resize(size, Image.BOX if size[0] < a.shape[1] else Image.BICUBIC)
        return image

    sw, sh = small.shape[1], small.shape[0]
    mine = soft(out, (sw, sh)).filter(ImageFilter.GaussianBlur(5))
    own = soft(small, (sw, sh)).filter(ImageFilter.GaussianBlur(5))
    gain = (np.asarray(own, np.float32) + 24) / (np.asarray(mine, np.float32) + 24)
    gain = np.stack([np.asarray(Image.fromarray(gain[..., c]).resize((w, h), Image.BICUBIC)) for c in range(3)], -1)
    out[..., :3] *= np.clip(gain, 0.8, 1.2)
    return out


def redraw(stem, small, big):
    """big, drawn again if it is one of these; small is the game's own."""
    return unit(small) if stem == UNIT else big
