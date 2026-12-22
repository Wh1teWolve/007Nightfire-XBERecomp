"""The keyboards of the offices' computers, the machines' keypads, the last terminal's and the Decryptor's keys drawn
again at the pack's size. A key is four texels wide in the game's pictures, and the upscaler makes pebbles of them. The
keys are drawn as shapes where the game has them, in the colours of the game's own picture, which are read from it.

    python tools/hd_textures/keyboards.py --out DIR

draws them beside the game's own, to look at."""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "arialbd.ttf"
SCALE = 8  # of the game's texels
FINE = 3   # drawn so much larger first
TERMINAL, OFFICE = "128x64_1dfc6d4b6293d252_DXT1", "128x32_aa14972ba6f7f078_DXT1"
KIOSK, MACHINE = "128x32_74205e989e9b69b5_DXT1", "64x64_9abafbf072490367_DXT1"
DECRYPTOR = "128x256_fa7d256e4cc8809d_DXT1"
DRAWN = {TERMINAL, OFFICE, KIOSK, MACHINE, DECRYPTOR}


class Board:
    """A picture drawn in the game's texels."""

    def __init__(self, small, base=None, scale=SCALE):
        self.small = small[..., :3].astype(np.float32)
        h, w = small.shape[:2]
        self.size = w * scale, h * scale
        self.k = scale * FINE
        big = (w * self.k, h * self.k)
        if base is None:
            base = Image.new("RGB", (1, 1))
        elif not isinstance(base, Image.Image):
            base = Image.fromarray(np.clip(np.rint(base[..., :3]), 0, 255).astype(np.uint8))
        self.image = base.resize(big, Image.BICUBIC)
        self.draw = ImageDraw.Draw(self.image)

    def own(self, box, share):
        """the game's colour in a box: at 0 its darkest texel, at 100 its lightest"""
        x0, y0, x1, y1 = (int(round(v)) for v in box)
        px = self.small[max(y0, 0):y1, max(x0, 0):x1].reshape(-1, 3)
        return px[np.argsort(px.sum(1))[int((len(px) - 1) * share / 100)]]

    def box(self, box, colour, radius=0.0):
        x0, y0, x1, y1 = (v * self.k for v in box)
        self.draw.rounded_rectangle((x0, y0, x1 - 1, y1 - 1), radius * self.k, fill=tone(colour))

    def key(self, box, face, radius=0.7, light=1.3, dark=0.5, bevel=0.45):
        """a key: its sides, light above and dark below, then its face, which falls off downwards"""
        x0, y0, x1, y1 = box
        face = np.asarray(face, np.float32)
        self.box((x0 - 0.25, y0 - 0.25, x1 + 0.25, y1 + 0.25), face * 0.12, radius)
        self.box(box, face * dark, radius)
        self.box((x0, y0, x1, y1 - bevel), face * light, radius)
        inner = (x0 + bevel, y0 + bevel * 0.6, x1 - bevel, y1 - bevel * 1.3)
        w, h = (int((inner[i + 2] - inner[i]) * self.k) for i in (0, 1))
        if w < 2 or h < 2:
            return
        fall = np.linspace(1.08, 0.86, h)[:, None, None] * face[None, None]
        mask = Image.new("L", (w, h))
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, w - 1, h - 1), radius * 0.7 * self.k, fill=255)
        plate = Image.fromarray(np.clip(np.repeat(fall, w, 1), 0, 255).astype(np.uint8))
        self.image.paste(plate, (int(inner[0] * self.k), int(inner[1] * self.k)), mask)

    def text(self, x, y, text, tall, colour, wide=1.0):
        """its middle at x, y; tall: a capital's height"""
        font = ImageFont.truetype(FONT, max(int(tall * self.k / 0.716), 4))
        x0, y0, x1, y1 = font.getbbox(text)
        mask = Image.new("L", (x1 + 4, y1 + 4))
        ImageDraw.Draw(mask).text((2, 2), text, fill=255, font=font)
        mask = mask.crop(mask.getbbox())
        mask = mask.resize((max(int(mask.width * wide), 1), mask.height), Image.BICUBIC)
        self.image.paste(tone(colour), (int(x * self.k - mask.width / 2), int(y * self.k - mask.height / 2)), mask)

    def done(self):
        out = np.array(self.image.resize(self.size, Image.BOX)).astype(np.float32)
        return np.dstack([out, np.full(out.shape[:2], 255, np.float32)])


def tone(colour):
    return tuple(int(v) for v in np.clip(np.rint(colour), 0, 255))


def terminal(small):
    b = Board(small)
    b.box((0, 0, 128, 64), (255, 255, 255))
    b.box((7, 9, 111, 57), (96, 98, 97))
    b.box((7.7, 9.7, 110.3, 56.3), (15, 17, 16), 0.6)
    b.box((15.6, 16.6, 101, 50.4), (4, 4, 4), 1)
    columns = [(17, 22), (24, 29), (30, 35), (36.5, 41.5), (43, 48)]
    rows = [(18, 22), (23, 27), (28, 32), (33, 37), (38, 42), (45, 49)]
    signs = ["ESC F1 F2 F3 F4", "Q W E R T", "A S D F G", "Z X C ENTER", "< > ? SPACE", "1 2 3 4 5"]
    for (top, bottom), line in zip(rows, signs):
        keys = columns if len(line.split()) == 5 else [*columns[:3], (36.5, 48)]
        for (left, right), sign in zip(keys, line.split()):
            face = b.own((left, top, right, bottom), 80)
            b.key((left, top, right, bottom), face * 0.93)
            b.text((left + right) / 2, (top + bottom) / 2 - 0.2, sign, 1.0 if len(sign) > 1 else 1.7, (28, 26, 26))
    for n, left in enumerate((53, 60, 66.4, 73, 79)):
        box = (left, 45, left + 5, 49)
        b.key(box, b.own(box, 75))
        b.text(left + 2.5, 46.8, "+-*/="[n], 1.6 if n in (0, 2, 3) else 0.6, (20, 26, 34))
    for r, (top, bottom) in enumerate(((18, 24), (27, 33), (36, 43))):
        for c, (left, right) in enumerate(((50, 59), (64, 73), (77, 86))):
            box = (left, top, right, bottom)
            b.key(box, np.array([92, 142, 200]), 1.0, 1.15, 0.55, 0.6)
            b.key((left + 1.1, top + 1, right - 1.1, bottom - 1.3), np.array([10, 52, 130]), 0.7, 1.1, 0.8, 0.2)
            b.text((left + right) / 2, (top + bottom) / 2 - 0.1, str(7 - 3 * r + c), 2.9, (236, 226, 208))
        box = (89, top, 99, bottom)
        b.key(box, np.array([250, 62, 20]), 1.0, 1.35, 0.45, 0.7)
        b.text(94, (top + bottom) / 2 - 0.1, ("ARM", "HOLD", "FIRE")[r], 1.5, (62, 6, 2))
    return b.done()


def office(small, big):
    """its rows of keys as they are in the game's picture: a key wherever a run of a row's texels is light"""
    b = Board(small)
    b.box((0, 0, 128, 32), (3, 5, 4))
    light = small[..., :3].astype(np.float32).mean(-1)
    rows = [((-1.2, 3), (0, 3)), ((4, 7.6), (4, 7)), ((9, 13.4), (10, 13)), ((15, 19), (15, 18)), ((21, 24.8), (21, 24)), ((26.6, 31), (29, 31))]
    signs = ("", "1234567890-=", "QWERTYUIOP[]", "ASDFGHJKL;'", "ZXCVBNM,./", "")
    for r, ((top, bottom), (first, last)) in enumerate(rows):
        letters = iter(signs[r])
        for start, end in ((0, 97), (102.5, 128)):
            line = light[first:last, int(start):int(end)].mean(0) > 48
            edges = np.flatnonzero(np.diff(np.concatenate([[False], line, [False]]).astype(int)))
            for left, right in edges.reshape(-1, 2):
                left, right = left + int(start), right + int(start)
                if right - left < 3:
                    continue
                for k in range(cells := max(int(round((right - left) / 9)), 1) if start else 1):  # keys run together
                    x0, x1 = left + (right - left) * k / cells, left + (right - left) * (k + 1) / cells
                    b.key((x0 + 0.1, top, x1 - 0.1, bottom), b.own((left, first, right, last), 60) * 0.95, 0.7, 1.35, 0.45, 0.4)
                    if start == 0 and left > 10 - (r == 1) * 4 and right - left < 7:
                        if sign := next(letters, None):
                            b.text(x0 + 1.5, top + 1.35, sign, 1.2, (196, 204, 196))
    strip = Image.fromarray(np.clip(big[..., :3], 0, 255).astype(np.uint8)).resize(b.image.size, Image.BICUBIC)
    box = tuple(int(v * b.k) for v in (97, 0, 102, 32))
    b.image.paste(strip.crop(box), box)
    return b.done()


def kiosk(small):
    b = Board(small)
    frame = b.own((0, 0, 128, 2), 50)
    b.box((0, 0, 128, 32), frame)
    for left, top, right, bottom in ((3, 3, 100, 30), (102, 7, 125, 30)):
        b.box((left, top, right, bottom), frame * 0.45, 0.8)
        b.box((left + 0.4, top + 0.5, right, bottom), (20, 18, 19), 0.8)

    def row(widths, left, right, top, bottom, signs=""):
        unit, x, signs = (right - left) / sum(widths), left, iter(signs)
        for w in widths:
            end = x + w * unit
            near = b.own((x, top, max(end, x + 2), bottom + 1), 70)
            face = near * 0.45 + np.array([52, 56, 64]) * 0.6
            b.key((x + 0.3, top, end - 0.3, bottom), face, 0.6, 1.7, 0.4, 0.35)
            if w == 1 and (sign := next(signs, None)):
                b.text(x + 1.9, top + 1.35, sign, 1.15, (206, 212, 220))
            x = end
    row([1] * 16, 4, 99, 3.8, 6.4)
    row([1] * 13 + [2], 4, 84, 7.6, 11, "`1234567890-=")
    row([1.5] + [1] * 12 + [1.5], 4, 84, 11.6, 15, "QWERTYUIOP[]")
    row([1.8] + [1] * 11 + [2.2], 4, 84, 15.6, 19, "ASDFGHJKL;'")
    row([2.3] + [1] * 10 + [2.7], 4, 84, 19.6, 23, "ZXCVBNM,./")
    row([1.4, 1.2, 1.3], 4, 26, 23.6, 28.6)
    b.key((26.3, 23.6, 62, 28.6), (150, 158, 170), 0.8, 1.3, 0.5, 0.5)
    row([1.2, 1.2, 1.2], 62.5, 84, 23.6, 28.6)
    for top in (7.6, 11.6):
        row([1.01] * 3, 86, 99, top, top + 3.4)
    row([1.01] * 3, 86, 99, 23.6, 28.6)
    row([1.01], 90.3, 94.7, 19.6, 23)
    for r, signs in enumerate(("", "789", "456", "123")):
        row([1] * 4 if signs else [1.01] * 4, 103, 124, 8 + 4.2 * r, 11.6 + 4.2 * r, signs)
    row([2.01, 1.01, 1.01], 103, 124, 24.8, 29)
    return b.done()


def machine(small):
    b = Board(small)
    b.box((0, 0, 64, 64), b.own((14, 0, 20, 64), 50))
    columns, rows = ((3, 14.5), (20, 31), (33, 44), (46, 58)), ((7, 18), (21, 32), (34, 45), (47, 58))
    signs = (("MENU", "1", "2", "3"), ("CLEAR", "4", "5", "6"), ("STOP", "7", "8", "9"), ("OK", "*", "0", "#"))
    for (top, bottom), line in zip(rows, signs):
        for (left, right), sign in zip(columns, line):
            face = b.own((left, top, right, bottom), 35)
            b.key((left, top, right, bottom), face, 1.3, 1.45, 0.45, 0.6)
            b.text((left + right) / 2, (top + bottom) / 2, sign, 2.3 if len(sign) > 1 else 5.4 if sign != "*" else 3, (222, 224, 220), 0.95)
    return b.done()


def decryptor(small, big):
    """the body stays the upscaler's: its keys, the rim of the display and the two small signs are drawn"""
    b = Board(small, big, 4)
    k = b.k
    # MI6, where the game's is
    b.box((90, 34, 105.5, 39.8), b.own((80, 34, 88, 40), 50))
    b.text(97.4, 37, "MI6", 3.7, (226, 230, 228), 1.15)
    # the silver rim round the display, whose inside is left
    rim = Image.new("L", b.image.size)
    d = ImageDraw.Draw(rim)
    d.rounded_rectangle(tuple(v * k for v in (29, 64.4, 98, 94.6)), 2 * k, fill=255)
    d.rectangle(tuple(v * k for v in (34.2, 68.4, 92.6, 91.4)), fill=0)
    ys, xs = np.mgrid[0:rim.height, 0:rim.width].astype(np.float32) / k
    out = np.minimum.reduce([xs - 29, 98 - xs, ys - 64.4, 94.6 - ys])
    shade = np.where(out < 0.9, 178 - 40 * np.clip(xs - 29, 0, 69) / 69, 104 - 34 * (ys - 64.4) / 30)
    b.image.paste(Image.fromarray(np.clip(np.stack([shade, shade * 1.01, shade * 1.03], -1), 0, 255).astype(np.uint8)), (0, 0), rim)
    b.text(63.4, 66.8, "DECRYPTOR", 2.0, (18, 20, 22), 1.1)
    # the keys: domes of steel, the sky in their upper half and the ground in the lower
    for r, cy in enumerate((110.4, 124.6, 138.6, 154.4)):
        for c, cx in enumerate((41, 63, 85)):
            rx, ry = 7.0, 5.0
            x0, y0, x1, y1 = (int(v * k) for v in (cx - rx - 2, cy - ry - 2, cx + rx + 2, cy + ry + 2))
            y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32) / k
            u, v = (x - cx) / rx, (y - cy) / ry
            away = np.hypot(u, v)
            up = np.sqrt(np.clip(1 - away ** 2, 0, 1))
            horizon = v + 0.10 * (1 - u ** 2) - 0.12
            sky = np.stack([212 + 43 * up, 222 + 33 * up, 240 + 15 * up], -1) - np.clip(u, 0, 1)[..., None] * np.array([70, 46, 14])
            ground = np.stack([92 + 62 * (v + 0.1), 84 + 60 * (v + 0.1), 86 + 58 * (v + 0.1)], -1)
            mix = np.clip(horizon * ry * 2.2 + 0.5, 0, 1)[..., None]
            face = sky * (1 - mix) + ground * mix
            face *= (0.55 + 0.45 * np.clip((1 - away) * 5, 0, 1))[..., None]
            under = np.asarray(b.image)[y0:y1, x0:x1].astype(np.float32)
            well = np.clip((1.28 - np.hypot(u, v - 0.06)) * 5, 0, 1)[..., None]
            under = under * (1 - well * 0.94)
            on = np.clip((1 - away) * ry * k + 0.5, 0, 1)[..., None]
            b.image.paste(Image.fromarray(np.clip(under * (1 - on) + face * on, 0, 255).astype(np.uint8)), (x0, y0))
            sign = "123456789*0#"[r * 3 + c]
            b.text(cx, cy + (0.1 if sign != "*" else 0.4), sign, 5.0 if sign != "*" else 3.6, (34, 38, 46), 1.15)
    return b.done()


def redraw(stem, small, big):
    """big, drawn again if it is one of these; small is the game's own."""
    if stem == TERMINAL:
        return terminal(small)
    if stem == OFFICE:
        return office(small, big)
    if stem == KIOSK:
        return kiosk(small)
    if stem == MACHINE:
        return machine(small)
    if stem == DECRYPTOR:
        return decryptor(small, big)
    return big


def main():
    import argparse
    import os

    import textures
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(textures.REPO, "assets"))
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    for t in textures.once(textures.on_foot(os.path.abspath(args.assets), None)):
        if t.stem not in DRAWN:
            continue
        small = textures.picture(t)
        big = np.array(Image.fromarray(small[..., :3]).resize((t.width * 4, t.height * 4), Image.BICUBIC)).astype(np.float32)
        drawn = np.clip(redraw(t.stem, small, big)[..., :3], 0, 255).astype(np.uint8)
        h, w = drawn.shape[:2]
        both = np.vstack([np.array(Image.fromarray(small[..., :3]).resize((w, h), Image.NEAREST)), drawn])
        Image.fromarray(both).save(os.path.join(args.out, t.name + ".png"))


if __name__ == "__main__":
    main()
