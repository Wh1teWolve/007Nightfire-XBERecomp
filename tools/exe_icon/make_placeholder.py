"""Draws the placeholder icon, src/common/placeholder.ico: the letters N and F cut from bars, on a night blue tile.

    python tools/exe_icon/make_placeholder.py [out.ico]

Needs pillow. The shapes are the project's own; nothing comes from the game.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
TOP, BOTTOM = (30, 42, 68), (9, 13, 24)
LETTER_TOP, LETTER_BOTTOM = (255, 214, 120), (240, 112, 32)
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

    letters = Image.new("L", (n, n), 0)
    pen = ImageDraw.Draw(letters)
    for part in (
        shape((4, 8), (7.5, 8), (7.5, 24), (4, 24)),  # N
        shape((4, 8), (8, 8), (16, 24), (12, 24)),
        shape((12.5, 8), (16, 8), (16, 24), (12.5, 24)),
        shape((19, 8), (22.5, 8), (22.5, 24), (19, 24)),  # F
        shape((19, 8), (29, 8), (27.6, 11.5), (19, 11.5)),
        shape((19, 14.5), (27, 14.5), (25.6, 18), (19, 18)),
    ):
        pen.polygon(part, fill=255)

    image = Image.composite(gradient(n, LETTER_TOP, LETTER_BOTTOM), gradient(n, TOP, BOTTOM), letters)
    image.putalpha(tile)
    return image.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parents[2] / "src/common/placeholder.ico"
    images = [draw(size) for size in SIZES]
    images[-1].save(out, format="ICO", sizes=[(s, s) for s in SIZES], append_images=images[:-1])
    print(out)
