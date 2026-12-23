"""Draws Sharpshooter's picture with two rifles crossed over the scope's cross, from the guns' own models.

    python tools/mode_icon/make_sharpshooter.py --xray DIR [--assets DIR] [--cache DIR] [--preview FILE]

It reads your copy of the game for the SG 552, and the xray folder for the other: RetroWars' AK-47 (rw_ak47.pcg) where it
was imported, else the FAMAS (famas.pcg). It writes sharpshooter.xrp there, which the game shows in place of its plain
picture. That is the games' art: it stays out of git, and only your own copy has it.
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
GAP = 9  # kept clear round a gun, where it is over the other and over the cross


# which model of each is the one in others' hands: the FAMAS's moving part comes after its own
OTHERS = {"rw_ak47.pcg": -1, "famas.pcg": 2}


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
    ap.add_argument("--xray", required=True, help="the folder of the .pcg files, where the picture goes too")
    ap.add_argument("--assets", default=os.path.join(gg.REPO, "assets"))
    ap.add_argument("--cache", default=os.path.join(gg.REPO, ".local", "game_icons"))
    ap.add_argument("--preview")
    args = ap.parse_args()
    sg552, _ = game_guns.model(game_guns.unpacked(args.assets, args.cache), "Rifle_3rd_LOD0")
    im = icons.sharpshooter()
    others = [p for p in (os.path.join(args.xray, n) for n in ("rw_ak47.pcg", "famas.pcg")) if os.path.exists(p)]
    if not others:
        sys.exit(f"neither rw_ak47.pcg nor famas.pcg is in {args.xray}")
    lay(im, gun(game_guns.pc_model(others[0], OTHERS[os.path.basename(others[0])]), True))
    lay(im, gun(sg552, False))
    small = im.convert("RGB").resize((gg.SIDE,) * 2, Image.LANCZOS)
    make_pictures.write(os.path.join(args.xray, "sharpshooter.xrp"), small)
    if args.preview:
        small.resize((gg.SHOWN,) * 2, Image.BILINEAR).save(args.preview)


if __name__ == "__main__":
    main()
