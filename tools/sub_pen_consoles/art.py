"""The one picture all of the submarines' consoles share: Phoenix Base's painted metal (tools/control_room/kit.py), caps with
Russian letters, faces of gauges and as many engraved plates as the consoles ask for. Own drawing; letters are Bahnschrift's."""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "control_room"))
import far  # noqa: E402,F401
import kit  # noqa: E402

K = kit.FINE
RED, YELLOW, ENAMEL, BRASS, LAMPR, LAMPG, BAKELITE, CREAM, BRIGHT, PRIMER, LAMPA2 = range(101, 112)
FLAT = {RED: (150, 34, 26), YELLOW: (196, 150, 36), ENAMEL: (196, 200, 192), BRASS: (168, 136, 76), LAMPR: (250, 62, 40), LAMPG: (96, 232, 120),
        BAKELITE: (27, 26, 25), CREAM: (206, 200, 176), BRIGHT: (172, 180, 184), PRIMER: (78, 92, 84), LAMPA2: (252, 176, 70)}
LETTERS = "1234567890-=ЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮ.789456123+*0"
# lit caps, then dark ones with the same marks
LIT = kit.LIT
GREEN, WHITE, AMBER, REDCAP, BLUE = range(5)
WORDS = 1040, 538, 2040, 2044      # where the plates are: eleven narrow ones across, or fewer wide ones
WIDE, HIGH = 90, 22
ACROSS = 11
FACE = 255


def face_box(i):
    x, y = i % 4 * FACE + 2, 1030 + i // 4 * (FACE - 1)
    return x, y, x + FACE - 3, y + FACE - 3


INK, PALE, ORANGE = (22, 23, 24), (224, 228, 214), (232, 120, 44)
# name: least, most, how far apart the figures are, small marks between, words, a band in colour, how it is turned
FACES = {
    "depth": (0, 400, 50, 5, ("ГЛУБИНА", "м"), (.75, 1), "dark"), "course": None,
    "pressure": (0, 25, 5, 5, ("ДАВЛЕНИЕ", "МПа"), (.8, 1), "dark"), "volts": (0, 400, 100, 5, ("V",), None, "square"),
    "amps": (0, 60, 20, 4, ("A",), (.8, 1), "square"), "turns": (0, 300, 50, 5, ("ОБ/МИН",), None, "dark"),
    "trim": (-15, 15, 5, 5, ("ДИФФЕРЕНТ",), None, "both"), "heel": (-45, 45, 15, 3, ("КРЕН",), None, "both"),
    "rudder": (-30, 30, 10, 5, ("РУЛЬ",), None, "both"), "heat": (0, 120, 20, 4, ("ТЕМП", "°C"), (.8, 1), "dark"), "clock": None,
    "telegraph": None, "speed": (0, 30, 5, 5, ("УЗЛЫ",), None, "dark"), "air": (0, 400, 100, 5, ("ВВД", "кгс/см²"), (0, .2), "pale"),
    "scale": None, "bearing": None}
ORDER = list(FACES)


def turn_of(name, value):
    """Where a face's needle stands, in radians from the right: value is its share of the scale."""
    f = FACES[name]
    if f is None:
        return math.pi / 2 - value * 2 * math.pi
    if f[6] == "both":
        return math.radians(90 - 120 * (value * 2 - 1))
    if f[6] == "square":
        return math.radians(135 - 90 * value)
    return math.radians(225 - 270 * value)


class Art:
    def __init__(s):
        s.words, s.at = {}, 0

    def word(s, text, style="plate", wide=1):
        """The box of a plate with this on it, one more in the picture when there is none yet."""
        key = text, style, wide
        if key not in s.words:
            if s.at % ACROSS + wide > ACROSS:
                s.at += ACROSS - s.at % ACROSS
            x, y = WORDS[0] + s.at % ACROSS * WIDE, WORDS[1] + s.at // ACROSS * HIGH
            if y + HIGH > WORDS[3]:
                raise SystemExit("no more room for plates")
            s.words[key] = x, y, x + wide * WIDE - 3, y + HIGH - 3
            s.at += wide
        return s.words[key]

    def picture(s):
        im = kit.atlas().resize((kit.A * K, kit.A * K), Image.BICUBIC)
        d = ImageDraw.Draw(im)
        d.rectangle((1032 * K, 0, kit.A * K, kit.A * K), fill=(66, 70, 72))
        d.rectangle((0, 1026 * K, 1032 * K, kit.A * K), fill=(66, 70, 72))
        s.caps(d)
        for i, name in enumerate(ORDER):
            s.face(im, d, name, [v * K for v in face_box(i)])
        for (text, style, wide), box in s.words.items():
            s.plate(d, text, style, [v * K for v in box])
        return im.resize((kit.A, kit.A), Image.LANCZOS)

    @staticmethod
    def caps(d):
        def cap(i, face, text="", ink=(222, 226, 220), size=26):
            x, y = (v * K for v in (kit.CX + i % 15 * 66, kit.CY + i // 15 * 66))
            q = 64 * K
            d.rectangle((x, y, x + q - 1, y + q - 1), fill=kit.tone(face, .62))
            d.rounded_rectangle((x + 6 * K, y + 5 * K, x + q - 6 * K, y + q - 8 * K), 6 * K, fill=face)
            d.rounded_rectangle((x + 9 * K, y + 7 * K, x + q - 9 * K, y + q - 13 * K), 5 * K, fill=kit.tone(face, 1.1))
            if text:
                d.text((x + q / 2, y + q / 2 - 3 * K), text, font=kit.letters(size, True), fill=ink, anchor="mm")
            return x, y, q
        for i, c in enumerate(LETTERS):
            cap(kit.CAPS + i, (58, 60, 60), c)
        lit = (74, 206, 104), (222, 222, 204), (240, 164, 52), (226, 58, 40), (92, 168, 226)
        for n in range(10):
            x, y, q = cap(LIT + n, lit[n] if n < 5 else (54, 56, 56))
            c, m = INK if n < 5 else (182, 186, 178), q / 2
            y -= 2 * K
            if n % 5 == 0:
                d.ellipse((x + m - 11 * K, y + m - 11 * K, x + m + 11 * K, y + m + 11 * K), outline=c, width=3 * K)
            if n % 5 == 1:
                d.line((x + m - 13 * K, y + m, x + m + 13 * K, y + m), fill=c, width=3 * K)
            if n % 5 == 2:
                d.polygon([(x + m, y + m - 12 * K), (x + m + 13 * K, y + m + 9 * K), (x + m - 13 * K, y + m + 9 * K)], outline=c, width=3 * K)
            if n % 5 == 3:
                d.rectangle((x + m - 9 * K, y + m - 9 * K, x + m + 9 * K, y + m + 9 * K), fill=c)
            if n % 5 == 4:
                d.line((x + m, y + m - 12 * K, x + m, y + m + 12 * K), fill=c, width=3 * K)
                d.line((x + m - 12 * K, y + m, x + m + 12 * K, y + m), fill=c, width=3 * K)
        cap(kit.DARKCAP, (54, 56, 56))
        cap(kit.DARKCAP + 1, (66, 68, 68))
        flat = {kit.STEEL: (118, 124, 126), kit.DARK: (50, 54, 56), kit.BLACK: (18, 19, 20), kit.LAMPB: (112, 190, 240), kit.LAMPW: (238, 234, 208),
                kit.LAMPA: (252, 176, 70), kit.LAMPOFF: (46, 44, 42), kit.RUBBER: (32, 33, 34), kit.GASKET: (24, 25, 26), **FLAT}
        for i, c in flat.items():
            x, y = (kit.CX + i % 15 * 66) * K, (kit.CY + i // 15 * 66) * K
            d.rectangle((x, y, x + 64 * K, y + 64 * K), fill=c)
        # a knob from above
        x, y = (kit.CX + kit.KNOB % 15 * 66) * K, (kit.CY + kit.KNOB // 15 * 66) * K
        q, m = 64 * K, 32 * K
        d.rectangle((x, y, x + q, y + q), fill=(36, 36, 36))
        for n in range(30):
            t = n * math.pi / 15
            d.line((x + m + math.cos(t) * m * .80, y + m + math.sin(t) * m * .80, x + m + math.cos(t) * m, y + m + math.sin(t) * m), fill=(14, 14, 14), width=2 * K)
        d.ellipse((x + m * .22, y + m * .22, x + m * 1.78, y + m * 1.78), fill=(52, 52, 51))
        d.line((x + m, y + m * .92, x + m, y + m * .16), fill=(236, 236, 224), width=5 * K)

    @staticmethod
    def face(im, d, name, box):
        x0, y0, x1, y1 = box
        cx, cy, r = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2
        f = FACES[name]
        at = lambda a, q, yy=None: (cx + math.cos(a) * r * q, (cy if yy is None else yy) - math.sin(a) * r * q)
        text = lambda p, t, size, c, bold=False: d.text(p, t, font=kit.letters(size, bold), fill=c, anchor="mm")
        if f and f[6] == "square":
            d.rectangle(box, fill=(212, 206, 184))
            low = cy + r * .52
            R = 1.12
            for i in range(int((f[1] - f[0]) / f[2]) * f[3] + 1):
                v = i / (int((f[1] - f[0]) / f[2]) * f[3])
                a = turn_of(name, v)
                big = i % f[3] == 0
                d.line((*at(a, R, low), *at(a, R - (.16 if big else .09), low)), fill=INK, width=round((4 if big else 2) * K))
                if big:
                    text(at(a, R + .14, low), str(round(f[0] + v * (f[1] - f[0]))), 25, INK)
            a0, a1 = (math.degrees(turn_of(name, v)) for v in (0, 1))
            q = r * R
            d.arc((cx - q, low - q, cx + q, low + q), 360 - a0, 360 - a1, fill=INK, width=2 * K)
            if f[5]:
                b0, b1 = (math.degrees(turn_of(name, v)) for v in f[5])
                q = r * (R - .03)
                d.arc((cx - q, low - q, cx + q, low + q), 360 - b0, 360 - b1, fill=(190, 40, 30), width=6 * K)
            text((cx, low - r * .38), f[4][0], 52, INK, True)
            d.rectangle((x0, low + r * .06, x1, y1), fill=(30, 30, 30))
            text((cx, low + r * .27), "ГОСТ 8711", 15, (150, 148, 136))
            return
        pale = f is not None and f[6] == "pale"
        ground, ink = ((210, 205, 184), INK) if pale else ((19, 21, 22), PALE)
        d.rectangle(box, fill=(12, 13, 14) if name != "scale" else (66, 70, 72))
        if name != "scale":
            d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=ground)
        if name == "scale":     # round a knob: ten marks
            for i in range(21):
                a = math.radians(225 - 13.5 * i)
                d.line((*at(a, .98), *at(a, .80 if i % 2 == 0 else .88)), fill=(214, 218, 208), width=(6 if i % 2 == 0 else 4) * K)
        elif name in ("course", "bearing"):
            for i in range(72):
                a = math.pi / 2 - i * math.pi / 36
                d.line((*at(a, .97), *at(a, .84 if i % 6 == 0 else .88 if i % 2 == 0 else .92)), fill=ink, width=(4 if i % 6 == 0 else 2) * K)
                if i % 6 == 0:
                    text(at(a, .70), str(i * 5), 21, ink)
            if name == "course":
                for i, c in enumerate("СВЮЗ"):
                    text(at(math.pi / 2 - i * math.pi / 2, .44), c, 34, ORANGE if i == 0 else ink, True)
                text((cx, cy + r * .20), "КУРС", 17, ink)
            else:
                d.ellipse((cx - r * .5, cy - r * .5, cx + r * .5, cy + r * .5), outline=ink, width=2 * K)
                text((cx, cy + r * .26), "ПЕЛЕНГ", 17, ink)
        elif name == "clock":
            for i in range(60):
                a = math.pi / 2 - i * math.pi / 30
                d.line((*at(a, .96), *at(a, .84 if i % 5 == 0 else .90)), fill=ink, width=(5 if i % 5 == 0 else 2) * K)
                if i % 5 == 0:
                    text(at(a, .69), str(i // 5 or 12), 28, ink, True)
            text((cx, cy + r * .34), "ВОСТОК", 15, ink)
        elif name == "telegraph":
            words = (("СТОП", 90), ("МАЛЫЙ", 45), ("СРЕДН", 5), ("ПОЛНЫЙ", -38), ("МАЛЫЙ", 135), ("СРЕДН", 175), ("ПОЛНЫЙ", 218))
            for t0, t1, c in ((-60, 68, (26, 62, 40)), (68, 112, (120, 30, 24)), (112, 240, (74, 60, 24))):
                d.pieslice((cx - r * .97, cy - r * .97, cx + r * .97, cy + r * .97), 360 - t1, 360 - t0, fill=c)
            for a in (68, 26, -17, -60, 112, 154, 197, 240):
                d.line((*at(math.radians(a), .97), *at(math.radians(a), .42)), fill=ink, width=3 * K)
            for w, a in words:
                text(at(math.radians(a), .69), w, 17 if w != "СТОП" else 25, ink, True)
            d.ellipse((cx - r * .97, cy - r * .97, cx + r * .97, cy + r * .97), outline=ink, width=4 * K)
            d.ellipse((cx - r * .42, cy - r * .42, cx + r * .42, cy + r * .42), fill=ground, outline=ink, width=3 * K)
            text(at(math.radians(-90), .74), "НАЗАД  ВПЕРЁД", 13, ink)
        else:
            n = round((f[1] - f[0]) / f[2]) * f[3]
            if f[5]:
                a0, a1 = (math.degrees(turn_of(name, v)) for v in f[5])
                q = r * .95
                d.arc((cx - q, cy - q, cx + q, cy + q), 360 - a0, 360 - a1, fill=(206, 50, 36), width=9 * K)
            for i in range(n + 1):
                a, big = turn_of(name, i / n), i % f[3] == 0
                d.line((*at(a, .96), *at(a, .80 if big else .87)), fill=ink, width=(5 if big else 2) * K)
                if big:
                    text(at(a, .63), str(abs(round(f[0] + i / n * (f[1] - f[0])))), 25 if n < 50 else 22, ink)
            if f[6] == "both":
                text((cx, cy + r * .45), f[4][0], 19 if len(f[4][0]) > 6 else 24, ink)
            else:
                text((cx, cy + r * .40), f[4][0], 16, ink)
                if len(f[4]) > 1:
                    text((cx, cy + r * .60), f[4][1], 20, ink)

    @staticmethod
    def plate(d, text, style, box):
        x0, y0, x1, y1 = box
        w, h, m = x1 - x0, y1 - y0, ((x0 + x1) / 2, (y0 + y1) / 2 + K * .5)
        ground, ink, edge = {
            "plate": ((24, 25, 26), (220, 222, 212), (92, 96, 96)), "head": ((30, 34, 36), (232, 233, 222), (120, 126, 126)), "red": ((132, 28, 22), (240, 234, 220), (170, 80, 70)),
            "green": ((62, 196, 92), (10, 26, 14), (24, 60, 32)), "amber": ((246, 172, 58), (36, 22, 4), (84, 54, 14)), "alarm": ((232, 62, 42), (255, 232, 220), (80, 20, 14)),
            "white": ((226, 222, 196), (26, 26, 24), (80, 78, 70)), "off": ((52, 53, 50), (112, 112, 104), (30, 31, 30)), "digits": ((20, 9, 4), (255, 146, 54), (8, 8, 8)),
            "bars": ((12, 14, 14), (110, 226, 128), (60, 64, 64)), "stripes": ((186, 144, 34), (22, 22, 22), (22, 22, 22))}[style]
        d.rectangle((x0 - K, y0 - K, x1 + K, y1 + K), fill=edge)
        d.rectangle((x0 + K, y0 + K, x1 - K, y1 - K), fill=ground)
        if style == "stripes":
            for i in range(-1, int(w / h * 2) + 2):
                a = x0 + i * h * .8
                p = [(a, y1 - K), (a + h * .4, y1 - K), (a + h * .8, y0 + K), (a + h * .4, y0 + K)]
                d.polygon([(min(max(x, x0 + K), x1 - K), y) for x, y in p], fill=ink)
            return
        if style == "bars":     # a level of so many tenths
            n = round(w / (h * .24))
            for i in range(n):
                a = x0 + K * 4 + i * (w - 8 * K) / n
                c = tuple(int(v * (1 if i < float(text) * n else .2)) for v in (ink if i < n * .8 else (236, 120, 50)))
                d.rectangle((a, y0 + h * .22, a + (w - 8 * K) / n * .62, y1 - h * .22), fill=c)
            return
        size = 17 if style == "digits" else 15
        while d.textlength(text, font=kit.letters(size, True)) > w - 7 * K:
            size -= 1
        if style == "digits":
            d.text(m, "".join("8" if c.isdigit() else c for c in text), font=kit.letters(size, True), fill=(44, 20, 8), anchor="mm")
        d.text(m, text, font=kit.letters(size, True), fill=ink, anchor="mm")
