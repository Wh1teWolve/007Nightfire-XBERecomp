"""Draws the dossier's pictures of the weapons, from your own copy of the game.

    python tools/dossier/make_pictures.py [--assets DIR] [--xray DIR] [--preview FILE]

Every gun on the dossier's weapons page is drawn the same way, from its model: side on, its muzzle a little up, on the
green dial of the game's own pictures (found by what those have in common), at the size the page shows them and many
times finer inside, without the console's compression. The game's guns come from its own models with their pictures,
the Glock 17 with its parts from src/game/glock.cpp, the guns of the .pcg files in the xray folder (tools/xray,
tools/famas) from theirs, and gold PPK and P99 for the pistol upgrades. Grenades, gadgets and the car's weapons keep the game's own pictures. Writes dossier_*.xrp
beside the .pcg files, in resources/xray, where nightfire.exe looks for them (src/game/dossier.cpp). They are the game's art: they stay
out of git, and only your own build has them. Make them again after installing pictures from anywhere else: an older
copy of any of them (XRP1, DXT1) is blocky. They stay 128: the page shows the top left 128 texels of a larger one.
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageChops, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [os.path.join(REPO, "tools", "wheel_icons", "game"), os.path.join(REPO, "tools", "xray"),
                os.path.join(REPO, "tools", "famas")]
import game_guns  # noqa: E402
import game_icons  # noqa: E402
import glock  # noqa: E402
import make_famas  # noqa: E402
import render  # noqa: E402

MENUS = ("filesys.d03", 0x10B0000)  # the menus' file
TEXTURE = 0x0654584B
PICTURES = [0x30000E6 + i for i in range(0x1F)] + [0x3000191]  # of gadgets and weapons
SIDE = 128  # the size of the game's, which the page takes theirs to be: of a larger one it shows the top left corner
FINE = 8  # how many times finer the guns are drawn inside it

# the game's pictures of guns, by their number, and the model each is drawn from
GAME_GUNS = {
    0x30000F3: "Ppk_3rd_LOD0",  # Walther PPK
    0x30000F2: "Handgun_3rd_LOD0",  # Walther P99
    0x30000ED: "Goldengun_3rd_LOD0",
    0x30000F0: "Deagle_silver_3rd_LOD0",  # Desert Eagle .357
    0x30000E9: "Mp5k_3rd_LOD0",
    0x30000F8: "Smg_3rd_LOD0",  # MAC-11
    0x30000F6: "Rifle_3rd_LOD0",  # SG 552 with its sight
    0x30000E8: "Hkoicw_3rd_LOD0",  # AIMS-20
    0x30000EC: "Spas12_3rd_LOD0",
    0x30000FE: "L96a1_white_3rd_LOD0",  # the covert sniper rifle
    0x30000FA: "Sniper_3rd_LOD0",
    0x30000F1: "Grenade_launcher_3rd_LOD0",
    0x30000F5: "Launcher",  # AT-420 Sentinel
    0x3000191: "Rlaunch_3rd_LOD0",  # AT-600 Scorpion
    0x30000EF: "Beamlaser_3rd_LOD0",  # Samurai laser
}
EAGLE = 0x30000F0
HANDGUNS = {"Ppk_3rd_LOD0", "Handgun_3rd_LOD0", "Goldengun_3rd_LOD0", "Deagle_silver_3rd_LOD0", "Deagle_3rd_LOD0",
            "glock"}
# how all lie: turned to show a little of their back, the muzzle up, and the corner-to-corner length of a handgun and
# of the others, of the dial's width
BACK, UP = 30, 20
HANDGUN, LONG_GUN = 0.7, 0.86
# the PC's guns: which model of the .pcg is the one in others' hands (the FAMAS's cocking handle comes after it), and
# which of its groups are the gun, None for all
PC_GUNS = {"p90": (-1, None), "mp9s": (-1, None), "minigun": (-1, None), "famas": (2, None)}
# of RetroWars's, those whose model in others' hands is not the last: the one fitted on the game's own rifle has its
# bolt and its cap after it (tools/retrowars/retro_guns.py make_fitting)
RETRO_GUNS = {"aiaw": 2}
SHINE = 0.7  # of their metal

GLOCK, GLOCK_PICTURES = ("Glock_3rd_LOD0", 508), {0: "Metal_Darkx", 1: "GLOCK_ALL", 2: "Metal_Stripes"}
CUT = 100  # its own finish
PLAIN = (0.5, 0.05)  # where the second is plain metal


def menu_pictures(assets):
    out = os.path.join(game_icons.CACHE, "menus.bin")
    if not os.path.exists(out):
        game_icons.unpack(os.path.join(assets, "eurocom", MENUS[0]), [(MENUS[1], out)])
    b = open(out, "rb").read()
    found = {}
    for number in PICTURES:
        o = b.find(struct.pack("<II", TEXTURE, number))
        if o < 0 or struct.unpack_from("<3I", b, o + 12) != (128, 128, 8):
            continue
        y, x = np.mgrid[:128, :128]
        at = sum((x >> i & 1) << 2 * i | (y >> i & 1) << 2 * i + 1 for i in range(7))  # the console's order
        texels = np.frombuffer(b, "u1", 128 * 128 * 4, o + 88).reshape(-1, 4)[at]
        found[number] = Image.fromarray(texels[..., 2::-1].copy())
    if EAGLE not in found:
        sys.exit("the menus' pictures were not found")
    return found


def empty_dial(pictures):
    """What lies behind the guns: at each place the middle of the pictures that show the plain dark green there."""
    p = np.stack([np.asarray(image).astype(float) for image in pictures])
    middle = np.median(p, 0)
    red, green, blue = p[..., 0], p[..., 1], p[..., 2]
    y, x = np.mgrid[:SIDE, :SIDE]
    inside = np.hypot(x - SIDE / 2, y - SIDE / 2) < SIDE * 0.33
    plain = (np.abs(red / np.maximum(green, 1) - 0.33) < 0.14) & (blue < green * 0.6) & (green > 25) & (green < 120)
    shown = np.where(plain[..., None], p, np.nan)
    some = plain.sum(0) > 0
    out = middle.copy()
    out[inside & some] = np.nanmedian(shown[:, inside & some], 0)
    # the few places no picture shows take after their neighbours
    bare = Image.fromarray(((inside & (plain.sum(0) < 3)) * 255).astype("u1")).filter(ImageFilter.MaxFilter(3))
    image = Image.fromarray(out.astype("u1"))
    soft = image.filter(ImageFilter.MedianFilter(5)).filter(ImageFilter.GaussianBlur(1.5))
    return Image.composite(soft, image, bare.filter(ImageFilter.GaussianBlur(1)))


class Glock:
    """The game's Glock with the parts src/game/glock.cpp gives it, as render.Model."""

    def __init__(self, found):
        path, at = found["Glock_3rd_LOD0"][0]
        b = open(path, "rb").read()
        mesh = make_famas.Mesh(b, at)
        blocks, looks, low, by = glock.shape()
        places = mesh.places.copy()
        places[places[:, 1] < low] += by
        places = np.concatenate([places, blocks.reshape(-1, 3)])
        uvs = np.concatenate([mesh.uvs, np.tile(PLAIN, (blocks.size // 3, 1))])
        tris = np.array([*mesh.tris, *(np.arange(blocks.size // 3).reshape(-1, 3) + len(mesh.places))])
        material = np.array([*mesh.material, *[(1, CUT)[look] for look in looks]])
        pictures = {n: make_famas_picture(b, name) for n, name in GLOCK_PICTURES.items()}
        pictures[CUT] = np.full((1, 32, 3), 34.0)
        pictures[CUT][:, 4:17], pictures[CUT][:, 17:21] = 4, 120
        # slanted cuts in the front of the side, as gold_hlsl.h draws them
        corners = blocks[np.array(looks) == 1].reshape(-1, 3)
        cut = len(mesh.places) + np.flatnonzero(np.repeat(np.array(looks) == 1, 3))
        lo, hi = corners.min(0), corners.max(0)
        slanted = ((corners[:, 2] - lo[2]) + (hi[1] - corners[:, 1]) * 0.45) / (hi[1] - lo[1]) * 2.9
        uvs[cut] = np.c_[slanted, np.zeros(len(cut))]
        self.model = render.Model(np.c_[-places[:, 2], places[:, 1], places[:, 0]], None, uvs, tris, material,
                                  pictures)


def make_famas_picture(b, name):
    w, h, data = make_famas.picture([b], name)
    return game_guns.texels_of_dxt(w, h, data)


def drawn(model, handgun):
    """A gun on a square of the dial's size, as (colours, mask)."""
    camera = render.Camera(turned=render.side_on(BACK, UP), away=None, diagonal=True,
                           fill=HANDGUN if handgun else LONG_GUN)
    model.shine = {m: SHINE for m in model.pictures}
    return render.draw(model, camera, SIDE, FINE)


def on_dial(dial, gun, mask):
    """With the bright green rim the game's own pictures have round theirs."""
    big = Image.fromarray((mask * 255).astype("u1")).resize((SIDE * 4, SIDE * 4), Image.BILINEAR)
    near = big.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(3.2))
    wide = big.filter(ImageFilter.MaxFilter(13)).filter(ImageFilter.GaussianBlur(10)).point(lambda v: v * 0.45)
    glow = np.asarray(ImageChops.lighter(near, wide).resize((SIDE, SIDE), Image.BOX)) / 255.0
    d = np.asarray(dial).astype(float)
    out = d + (np.array([60, 235, 60]) - d) * glow[..., None]
    out = out * (1 - mask[..., None]) + gun * mask[..., None]
    return Image.fromarray(np.clip(out + 0.5, 0, 255).astype("u1"))


# the pistol upgrades of the end-of-mission Rewards page (src/game/dossier.cpp): its first a gold PPK, its third a gold
# P99, drawn as the others and their metal turned to gold
GOLD_PISTOLS = {"gold_ppk": "Ppk_3rd_LOD0", "gold_p99": "Handgun_3rd_LOD0"}
GOLD = [(0.0, (34, 20, 4)), (0.3, (128, 84, 22)), (0.62, (214, 166, 66)), (0.85, (246, 216, 130)), (1.0, (255, 246, 205))]


def gilded(gun, mask):
    """The gun's colours as gold: their lightness along a ramp of gold, a little brighter."""
    light = np.clip((gun @ [0.3, 0.59, 0.11]) / 255.0 * 1.35 + 0.05, 0, 1)
    at, colours = [g[0] for g in GOLD], np.array([g[1] for g in GOLD], float)
    out = np.stack([np.interp(light, at, colours[:, k]) for k in range(3)], -1)
    return out, mask


def write(path, image):
    """XRP2: the picture's size and then its texels, A8R8G8B8 row by row (src/game/xray.cpp)."""
    rgb = np.asarray(image.convert("RGB")).astype(np.uint32)
    texels = 0xFF000000 | rgb[..., 0] << 16 | rgb[..., 1] << 8 | rgb[..., 2]
    data = texels.astype("<u4").tobytes()
    with open(path, "wb") as f:
        f.write(struct.pack("<4s3I", b"XRP2", image.width, image.height, len(data)) + data)


def write_retro(assets, xray, handguns):
    """The pictures of RetroWars's guns, from their .pcg files in xray (tools/retrowars), those of handguns drawn smaller."""
    dial = empty_dial(menu_pictures(assets).values())
    for name in sorted(f[3:-4] for f in os.listdir(xray) if f.startswith("rw_") and f.endswith(".pcg")):
        model = game_guns.pc_model(os.path.join(xray, f"rw_{name}.pcg"), RETRO_GUNS.get(name, -1))
        image = on_dial(dial, *drawn(model, name in handguns))
        write(os.path.join(xray, f"dossier_rw_{name}.xrp"), image)
        yield name, image


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--xray", default=os.path.join(REPO, "resources", "xray"))
    ap.add_argument("--preview", help="a picture of them all, the game's before ours")
    ap.add_argument("--cache", default=os.path.join(REPO, ".local", "dossier"), help="where the game's files are unpacked")
    ap.add_argument("--retro", metavar="HANDGUNS", help="only RetroWars's guns; which of them are small, by commas")
    args = ap.parse_args()
    game_icons.CACHE = args.cache
    os.makedirs(game_icons.CACHE, exist_ok=True)
    game_icons.make_blob(os.path.join(args.assets, "default.xbe"))
    if args.retro is not None:
        for _ in write_retro(args.assets, args.xray, args.retro.split(",")):
            pass
        return
    own = menu_pictures(args.assets)
    dial = empty_dial(own.values())
    found = game_guns.unpacked(args.assets, game_icons.CACHE)
    made, before = {}, {}
    for number, name in GAME_GUNS.items():
        model, _ = game_guns.model(found, name)
        made[f"{number:x}"] = on_dial(dial, *drawn(model, name in HANDGUNS))
        before[f"{number:x}"] = own[number]
    eagle, _ = game_guns.model(found, "Deagle_3rd_LOD0")
    made["eagle50"] = on_dial(dial, *drawn(eagle, True))
    for name, model_name in GOLD_PISTOLS.items():
        model, _ = game_guns.model(found, model_name)
        made[name] = on_dial(dial, *gilded(*drawn(model, True)))
    made["glock"] = on_dial(dial, *drawn(Glock(found).model, True))
    before["glock"] = own[0x30000EE]
    for name in PC_GUNS:
        path = os.path.join(args.xray, name + ".pcg")
        if os.path.exists(path):
            made[name] = on_dial(dial, *drawn(game_guns.pc_model(path, *PC_GUNS[name]), False))
        else:
            print("not there, so no picture:", path)
    os.makedirs(args.xray, exist_ok=True)
    for name, image in made.items():
        write(os.path.join(args.xray, f"dossier_{name}.xrp"), image)
        print("written:", f"dossier_{name}.xrp")
    if args.preview:
        shown = 192
        sheet = Image.new("RGB", (shown * 8, shown * 2 * ((len(made) + 7) // 8)))
        for i, name in enumerate(made):
            x, y = i % 8 * shown, i // 8 * shown * 2
            if name in before:
                sheet.paste(before[name].resize((shown, shown), Image.NEAREST), (x, y))
            sheet.paste(made[name].resize((shown, shown), Image.NEAREST), (x, y + shown))
        sheet.save(args.preview)


if __name__ == "__main__":
    main()
