"""Draws Sharpshooter's picture with an AK-47 and an SG 552 crossed over the scope's cross, from the guns' own models.

    python tools/mode_icon/make_sharpshooter.py --ak rw_ak47.pcg [--assets DIR] [--cache DIR] [--preview FILE]

It reads your copy of the game and the AK-47 the RetroWars importer made (xray/rw_ak47.pcg), and writes
src/game/sharpshooter_picture_game.h, which the game uses in place of sharpshooter_picture.h. That is the games' art: it
is kept out of git, and only your own build has it.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(HERE, "..", "dossier"))
import make_pictures  # noqa: E402  (first: it finds the modules the next two need)
import game_guns  # noqa: E402
import render  # noqa: E402

import make_icon as gg  # noqa: E402
import make_round_icons as icons  # noqa: E402

MIDDLE = int(gg.MIDDLE)
UP, LONG = 38, 600  # degrees the muzzles rise, and the longer side of a gun
GAP = 17  # kept clear round a gun, where it is over the other and over the cross


def gun(model, mirrored):
    camera = render.Camera(turned=render.side_on(6, UP, 4), away=None, fill=1.0)
    model.shine = {m: make_pictures.SHINE for m in model.pictures}
    colours, mask = render.draw(model, camera, gg.FINE, 2)
    colours = np.clip(colours * 1.9 + 34, 0, 255)  # their own, lighter: they are dark on a dark dial
    im = Image.fromarray(np.dstack([colours, mask * 255]).astype("u1"), "RGBA")
    return gg.sized(im.transpose(Image.FLIP_LEFT_RIGHT) if mirrored else im, LONG, LONG)


def lay(im, g):
    at = MIDDLE - g.width // 2, MIDDLE - g.height // 2
    shape = Image.new("L", im.size)
    shape.paste(g.getchannel("A"), at)
    clear = Image.new("RGBA", im.size, (7, 28, 60, 255))
    clear.putalpha(shape.filter(ImageFilter.MaxFilter(GAP * 2 + 1)).filter(ImageFilter.GaussianBlur(3)))
    im.alpha_composite(clear)
    im.alpha_composite(g, at)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ak", required=True)
    ap.add_argument("--assets", default=os.path.join(gg.REPO, "assets"))
    ap.add_argument("--cache", default=os.path.join(gg.REPO, ".local", "game_icons"))
    ap.add_argument("--preview")
    args = ap.parse_args()
    sg552, _ = game_guns.model(game_guns.unpacked(args.assets, args.cache), "Rifle_3rd_LOD0")
    im = icons.sharpshooter()
    lay(im, gun(game_guns.pc_model(args.ak, -1), True))
    lay(im, gun(sg552, False))
    icons.write(im.convert("RGB"), "sharpshooter", "sharpshooter_picture_game", "make_sharpshooter.py from the games' models, kept out of git")
    if args.preview:
        im.convert("RGB").resize((gg.SIDE,) * 2, Image.LANCZOS).resize((gg.SHOWN,) * 2, Image.BILINEAR).save(args.preview)


if __name__ == "__main__":
    main()
