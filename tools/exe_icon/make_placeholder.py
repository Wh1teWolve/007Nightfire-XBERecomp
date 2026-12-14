"""Draws the placeholder icon, src/common/placeholder.ico: the number 007 in plain digits, gold to orange on black.

    python tools/exe_icon/make_placeholder.py [out.ico]

Needs pillow. The shapes are the project's own; nothing comes from the game.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
TOP, BOTTOM = (8, 6, 6), (44, 17, 4)
DIGIT_TOP, DIGIT_BOTTOM = (255, 218, 112), (238, 88, 14)
SCALE = 8


def blend(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def gradient(n, a, b):
    strip = Image.new("RGB", (1, n))
    for y in range(n):
        strip.putpixel((0, y), blend(a, b, y / (n - 1)))
    return strip.resize((n, n))


def draw(size):
    n = size * SCALE
    unit = n / 32

    def shape(*points):
        return [(x * unit, y * unit) for x, y in points]

    tile = Image.new("L", (n, n), 0)
    ImageDraw.Draw(tile).rounded_rectangle((0, 0, n - 1, n - 1), radius=6 * unit, fill=255)

    digits = Image.new("L", (n, n), 0)
    pen = ImageDraw.Draw(digits)
    for x in (2.2, 11.7):  # 0
        pen.rounded_rectangle(shape((x, 7.5), (x + 8.3, 24.5)), radius=4.1 * unit, fill=255)
        pen.rounded_rectangle(shape((x + 2.8, 10.4), (x + 5.5, 21.6)), radius=1.35 * unit, fill=0)
    pen.polygon(shape((21.2, 7.5), (30, 7.5), (30, 10.2), (25.9, 24.5), (22.8, 24.5), (26.8, 10.6), (21.2, 10.6)), fill=255)  # 7

    image = Image.composite(gradient(n, DIGIT_TOP, DIGIT_BOTTOM), gradient(n, TOP, BOTTOM), digits)
    image.putalpha(tile)
    return image.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parents[2] / "src/common/placeholder.ico"
    images = [draw(size) for size in SIZES]
    images[-1].save(out, format="ICO", sizes=[(s, s) for s in SIZES], append_images=images[:-1])
    print(out)
