"""Draws Bomb Defusal's bomb as the Dossier's pictures show a gadget, for the achievement Right on Time.

    python tools/mode_icon/make_bomb_badge.py [--preview FILE.png]

Writes src/game/bomb_badge.h: the fork's own bomb (bomb.png) and the green light round it on clear. The dial behind it is the game's, which sets this in its own empty ring (src/game/menu_images.cpp).
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageChops, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
SIDE, WIDE = 128, 92  # the picture's, as the menus' are, and the bomb's within it
GREEN = np.array([60.0, 235.0, 60.0])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview")
    args = ap.parse_args()
    side = SIDE
    bomb = Image.open(os.path.join(HERE, "bomb.png")).convert("RGBa")
    bomb = bomb.crop(bomb.getbbox())
    bomb = bomb.resize((WIDE, round(WIDE * bomb.height / bomb.width)), Image.LANCZOS).convert("RGBA")
    whole = Image.new("RGBA", (side, side))
    whole.paste(bomb, ((side - bomb.width) // 2, (side - bomb.height) // 2))
    gun, mask = np.asarray(whole)[..., :3].astype(float), np.asarray(whole)[..., 3] / 255.0
    # the light of tools/dossier/make_pictures.py's on_dial
    big = Image.fromarray((mask * 255).astype("u1")).resize((side * 4, side * 4), Image.BILINEAR)
    near = big.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(3.2))
    wide = big.filter(ImageFilter.MaxFilter(13)).filter(ImageFilter.GaussianBlur(10)).point(lambda v: v * 0.45)
    glow = (np.asarray(ImageChops.lighter(near, wide).resize((side, side), Image.BOX)) / 255.0)[..., None]
    m = mask[..., None]
    alpha = 1 - (1 - glow) * (1 - m)
    colour = (GREEN * glow * (1 - m) + gun * m) / np.maximum(alpha, 1e-3)
    out = np.clip(np.concatenate([colour, alpha * 255], -1) + 0.5, 0, 255).astype(np.uint8)
    if args.preview:
        back = Image.new("RGBA", (side, side), (10, 60, 14, 255))
        back.alpha_composite(Image.fromarray(out))
        back.resize((512, 512), Image.BICUBIC).save(args.preview)
    px = out.astype(np.int64).reshape(-1, 4)
    words = px[:, 3] << 24 | px[:, 0] << 16 | px[:, 1] << 8 | px[:, 2]
    words[px[:, 3] == 0] = 0
    lines = ["// Made by tools/mode_icon/make_bomb_badge.py: do not edit", "#pragma once", "#include <cstdint>", "",
             "namespace bomb_badge {", "", f"constexpr uint32_t kSide = {side};",
             "inline constexpr uint32_t kColours[] = {  // alpha, red, green, blue, rows top down"]
    lines += ["    " + " ".join(f"0x{w:08X}," for w in words[k:k + 10]) for k in range(0, len(words), 10)]
    lines += ["};", "", "}  // namespace bomb_badge", ""]
    with open(os.path.join(REPO, "src", "game", "bomb_badge.h"), "w", newline="\r\n", encoding="utf-8") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    main()
