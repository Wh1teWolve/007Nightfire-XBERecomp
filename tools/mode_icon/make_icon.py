"""Draws Gun Game's picture for the mode menu: a gold dial like the game's own, weapons around a golden gun.

    python tools/mode_icon/make_icon.py [--preview FILE.png]

Writes src/game/gun_game_picture.h with the weapons of the wheel's icons (game-icons.net, CC BY 3.0) and a golden gun of
its own, in the game's small size.
"""
import argparse
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "wheel_icons"))
import make_icons  # noqa: E402

FINE, SIDE = 1024, 128  # what it is drawn at, and its size
SHOWN = 512  # the preview's
MIDDLE = FINE / 2
DIAL, AROUND = 0.82, 0.585  # radii, of half the picture
GLOW = (255, 190, 50)
WEAPONS = ("skoll/walther-ppk", "delapouite/uzi", "delapouite/sawed-off-shotgun", "skoll/ak47", "skoll/lee-enfield",
           "lorc/grenade")
TURNED = {"skoll/ak47": 45, "skoll/lee-enfield": 45}


def between(a, b, t):
    return np.array(a) * (1 - t[..., None]) + np.array(b) * t[..., None]


def dial():
    y, x = np.mgrid[:FINE, :FINE]
    r = np.hypot(x - MIDDLE, y - MIDDLE) / MIDDLE
    inside = np.clip((DIAL - r) * 60, 0, 1)[..., None]
    img = between((28, 18, 2), (6, 4, 0), np.clip(r / 1.4, 0, 1)) * (1 - inside)
    img += between((150, 98, 16), (74, 42, 4), np.clip(r / DIAL, 0, 1) ** 0.9) * inside
    glow = np.exp(-((r - DIAL) / 0.07) ** 2) * 0.8 + np.exp(-((r - DIAL) / 0.018) ** 2)
    img += glow[..., None] * np.array(GLOW) * 0.8
    line = np.exp(-((r - DIAL) / 0.012) ** 2)[..., None]
    img = img * (1 - line) + np.array((255, 246, 200)) * line
    im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).convert("RGBA")
    rings = Image.new("RGBA", im.size)
    d = ImageDraw.Draw(rings)
    for part in (0.70, 0.52, 0.36):
        s = part * MIDDLE
        d.ellipse((MIDDLE - s, MIDDLE - s, MIDDLE + s, MIDDLE + s), outline=(255, 240, 170, 70), width=4)
        for dx, dy in ((s, 0), (-s, 0), (0, s), (0, -s)):
            d.ellipse((MIDDLE + dx - 5, MIDDLE + dy - 5, MIDDLE + dx + 5, MIDDLE + dy + 5), fill=(255, 240, 170, 120))
    im.alpha_composite(rings)
    return im


def golden_gun():
    im = Image.new("RGBA", (1000, 580))
    d = ImageDraw.Draw(im)
    for box, shade in (((330, 45, 990, 105), 225), ((0, 25, 350, 160), 250), ((350, 105, 575, 160), 215),
                       ((50, 160, 285, 570), 235), ((330, 160, 520, 200), 200)):
        d.rectangle(box, fill=(shade, shade, shade, 255))
    for x in range(95, 285, 47):
        d.rectangle((x, 175, x + 8, 555), fill=(170, 170, 170, 255))
    d.arc((300, 130, 440, 330), 20, 110, fill=(205, 205, 205, 255), width=20)
    return im


def drawn_shape(name):
    mask = make_icons.raster(make_icons.load(name), 256, TURNED.get(name, 0))
    grey = np.full(mask.shape + (3,), 190, np.uint8)
    return Image.fromarray(np.dstack([grey, (mask * 255).astype(np.uint8)]), "RGBA")


def sized(m, wide, high):
    m = m.crop(m.getchannel("A").getbbox())
    k = min(wide / m.width, high / m.height)
    return m.resize((round(m.width * k), round(m.height * k)), Image.LANCZOS)


def toned(m, low, high):
    """In two colours by its shade, lighter to the top."""
    grey = np.asarray(m.convert("L")).astype(float)
    t = np.clip((grey - 120) / 132, 0, 1) ** 1.6 * 0.75 + 0.25 * np.linspace(1, 0, m.height)[:, None]
    return Image.fromarray(np.dstack([between(low, high, t), np.asarray(m.getchannel("A"))]).astype(np.uint8), "RGBA")


def put(im, m, x, y, colour, blur, strength):
    at = round(x - m.width / 2), round(y - m.height / 2)
    shape = Image.new("L", im.size)
    shape.paste(m.getchannel("A"), at)
    glow = Image.new("RGBA", im.size, colour)
    glow.putalpha(shape.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(blur))
                  .point(lambda v: min(255, int(v * strength))))
    im.alpha_composite(glow)
    im.alpha_composite(m, at)


def draw():
    im = dial()
    for i, name in enumerate(WEAPONS):
        a = 2 * math.pi * i / len(WEAPONS) - math.pi / 2
        m = toned(sized(drawn_shape(name), 215, 150), (10, 6, 0), (70, 46, 10))
        put(im, m, MIDDLE * (1 + AROUND * math.cos(a)), MIDDLE * (1 + AROUND * math.sin(a)), (255, 205, 80), 6, 1.2)
    gun = toned(sized(golden_gun(), 400, 280), (214, 128, 0), (255, 232, 120))
    put(im, gun, MIDDLE + 8, MIDDLE + 4, (255, 214, 90), 26, 0.8)
    return im.convert("RGB")


def write(im):
    """Plain colours: in DXT1, at this size, the ring would be ragged."""
    px = np.asarray(im.resize((SIDE, SIDE), Image.LANCZOS)).astype(int).reshape(-1, 3)
    words = px[:, 0] << 16 | px[:, 1] << 8 | px[:, 2]
    lines = ["// Made by tools/mode_icon/make_icon.py: do not edit", "#pragma once", "#include <cstdint>", "",
             "namespace gun_game_picture {", "", f"constexpr uint32_t kSide = {SIDE};",
             "inline constexpr uint32_t kColours[] = {  // red, green, blue, rows top down"]
    lines += ["    " + " ".join(f"0x{w:06X}," for w in words[k:k + 12]) for k in range(0, len(words), 12)]
    lines += ["};", "", "}  // namespace gun_game_picture", ""]
    with open(os.path.join(REPO, "src", "game", "gun_game_picture.h"), "w", newline="\r\n", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", help="a picture of what was made, as the menu enlarges it")
    args = ap.parse_args()
    picture = draw()
    write(picture)
    if args.preview:
        small = picture.resize((SIDE, SIDE), Image.LANCZOS)
        small.resize((SHOWN, SHOWN), Image.BILINEAR).save(args.preview)


if __name__ == "__main__":
    main()
