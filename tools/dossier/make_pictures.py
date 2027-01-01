"""Draws the dossier's pictures of the weapons, from your own copy of the game.

    python tools/dossier/make_pictures.py [--assets DIR] [--xray DIR] [--preview FILE]

Every gun on the dossier's weapons page is drawn the same way, from its model: side on, its muzzle a little up, on the
green dial of the game's own pictures (found by what those have in common), at the size the page shows them and many
times finer inside, without the console's compression. The game's guns come from its own models with their pictures,
the Glock 17 with its parts from src/game/glock.cpp, the guns of the .pcg files in the xray folder (tools/xray,
tools/famas) from theirs, and gold PPK and P99 for the pistol upgrades. What we have models of our own of (tools/gadgets,
the models folder) is drawn from those, the gadgets too, with some the game has no picture of. Other grenades,
gadgets and the car's weapons keep the game's own pictures. Writes dossier_*.xrp
beside the .pcg files, in resources/xray, where nightfire.exe looks for them (src/game/dossier.cpp). They are the game's art: they stay
out of git, and only your own build has them. Make them again after installing pictures from anywhere else: an older
copy of any of them (XRP1, DXT1) is blocky. They stay 128: the page shows the top left 128 texels of a larger one.
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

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
# our own models, by the game's picture they stand for or a name: the file in the models folder, which of its models, and how
# it lies, None for a gun: to show its back, its muzzle up, tipped towards the eye (degrees), and how much of the dial it takes
OUR_MODELS = {
    "30000f6": ("sg552", 4, None), "30000ec": ("spas12", 5, None), "30000f1": ("mgl", 4, None),
    "30000f8": ("mp9", 5, None), "30000e9": ("mp5k", 5, None), "30000e8": ("xm29", 5, None),
    "3000191": ("scorpion", 2, None), "30000f5": ("sentinel", 2, None),
    "sg552_arctic": ("sg552_arctic", 4, None), "delta_repeater": ("delta_repeater", 7, None),
    "30000e1": ("decryptor", 0, (0, 25, 12, 0.72)), "30000f4": ("timed_charge", 0, (80, 8, 40, 0.84)),
    "3000100": ("proximity_grenade", 3, (20, 35, 12, 0.85)), "phone": ("phone", 0, (20, -14, 8, 0.86)),
    "30000e2": ("grapple", 1, (BACK, UP, 12, 0.8)), "knife": ("knife", 0, (BACK, UP, 12, 0.8)),
    "exploding_arrow": ("delta_repeater_exp", 7, None),
}
# where the phone's two halves lie in their meshes, as in tools/gadgets/make_phone.py, which players don't have: the middle
# of the screen, the ways right and up, and the hinge (up and out from there, cm)
PHONE_MIDDLE = np.array([.0077, .0567, .0138])
PHONE_ACROSS, PHONE_UPWARD = np.array([-.0092, .0203, -.0786]), np.array([-.0046, .0750, .0199])
PHONE_HINGE = -9.55, .45
OPEN, CLOSER = 155, 1.3  # the phone's halves: degrees between them, and what the hand hides between them, cm
HEAD = 2  # how much larger than it is the head of the exploding arrow is drawn
LIGHTER = 0.72  # the guns' painted light is a dark one: this power of it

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


def joined(models):
    """Several models as one."""
    points, group = 0, 0
    tris, material, pictures = [], [], {}
    for m in models:
        tris.append(m.tris + points)
        material.append(m.material + group)
        pictures.update({k + group: p for k, p in m.pictures.items()})
        points += len(m.places)
        group += max(int(m.material.max()), *m.pictures) + 1
    return render.Model(*(np.concatenate([getattr(m, k) for m in models]) for k in ("places", "normals", "uvs")),
                        np.concatenate(tris), np.concatenate(material), pictures)


def phone_screen():
    """What the open phone shows: the radar of gadget_art.cpp, more simply."""
    image = Image.new("RGB", (1024, 1024), (22, 12, 3))
    d = ImageDraw.Draw(image)
    amber, dim = (255, 186, 74), (150, 98, 32)
    for i in range(4):
        d.rectangle((70 + i * 34, 110 - i * 16, 92 + i * 34, 120), fill=amber)
    d.rectangle((850, 62, 950, 118), outline=amber, width=8)
    d.rectangle((864, 76, 920, 104), fill=amber)
    d.line((60, 160, 964, 160), fill=dim, width=6)
    for radius, colour in ((300, amber), (200, dim), (100, dim)):
        d.ellipse((512 - radius, 500 - radius, 512 + radius, 500 + radius), outline=colour, width=12)
    d.line((512, 200, 512, 800), fill=dim, width=5)
    d.line((212, 500, 812, 500), fill=dim, width=5)
    d.polygon(((512, 430), (560, 560), (512, 530), (464, 560)), fill=amber)
    for i in range(3):
        d.rounded_rectangle((90 + i * 295, 852, 344 + i * 295, 970), 20, outline=amber if not i else dim, width=8)
    return np.asarray(image).astype(float)


def phone_axes(turned):
    a = PHONE_ACROSS / np.linalg.norm(PHONE_ACROSS)
    u = PHONE_UPWARD - a * (PHONE_UPWARD @ a)
    u /= np.linalg.norm(u)
    out = np.cross(a, u)
    return np.array([-out, -u, -a] if turned else [out, u, -a])


def open_phone(path):
    """The phone's two halves as they lie open: x right, y up and z to the eyes, in centimetres."""
    keypad = 180 - OPEN
    c, s = np.cos(np.radians(keypad)), np.sin(np.radians(keypad))
    tilt = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
    made = []
    for part, turned in ((0, False), (1, False), (2, True), (3, True)):
        m = game_guns.pc_model(path, part)
        # out of the renderer's axes, then of the mesh's
        own = lambda v: np.c_[-v[:, 2], v[:, 1], -v[:, 0]] @ phone_axes(turned).T
        m.places, m.normals = own(m.places - np.array([-PHONE_MIDDLE[2], PHONE_MIDDLE[1], -PHONE_MIDDLE[0]])) * 100, own(m.normals)
        m.places, m.normals = (np.c_[-v[:, 2], v[:, 1], v[:, 0]] for v in (m.places, m.normals))
        if turned:  # its hinge to the other's, and bent about it
            hinge = np.array([0, PHONE_HINGE[0], PHONE_HINGE[1]])
            m.places = (m.places - [0, -PHONE_HINGE[0] - CLOSER, PHONE_HINGE[1]]) @ tilt.T + hinge
            m.normals = m.normals @ tilt.T
        if part == 1:
            m.pictures = {k: phone_screen() for k in m.pictures}
        if part == 3:  # the shining letters, over the keys' own grey
            m.pictures = {k: np.maximum(p, (38, 40, 45)) for k, p in m.pictures.items()}
        made.append(m)
    return joined(made)


def own_model(folder, file, which, view):
    """One of our own models on a square of the dial's size, as (colours, mask)."""
    path = os.path.join(folder, file + ".pcg")
    if file == "phone":
        model = open_phone(path)
        back, up, tip, fill = view
        return render.draw(model, render.Camera(turned=render.side_on(back, up, tip), away=None, diagonal=True, fill=fill), SIDE, FINE)
    if file == "delta_repeater_exp":  # its head over the point of the bow's arrow, both as others hold them
        bow, head = os.path.join(folder, "delta_repeater.pcg"), game_guns.pc_model(path, 1)
        model = game_guns.pc_model(bow, which)
        model.pictures = {k: 255 * (p / 255) ** LIGHTER for k, p in game_guns.pc_model(bow, 0).pictures.items()}
        head.pictures = game_guns.pc_model(path, 0).pictures
        base = np.array([head.places[:, 0].max(), *(head.places.min(0) + head.places.max(0))[1:] / 2])
        head.places = base + (head.places - base) * HEAD  # to be told from the other's on so small a picture
        return drawn(joined([model, head]), False)
    model = game_guns.pc_model(path, which)
    if which and next(iter(model.pictures.values())).shape[0] < 8:  # the light ones share the held one's picture
        model.pictures = game_guns.pc_model(path, 0).pictures
    if view is None:
        model.pictures = {k: 255 * (p / 255) ** LIGHTER for k, p in model.pictures.items()}
        return drawn(model, False)
    back, up, tip, fill = view
    model.shine = {k: SHINE * 0.6 for k in model.pictures}
    camera = render.Camera(turned=render.side_on(back, up, tip), away=None, diagonal=True, fill=fill)
    return render.draw(model, camera, SIDE, FINE)


def write_own(models, xray, dial, only=None):
    """The pictures of what we have models of our own of, where those are there."""
    for name, (file, which, view) in OUR_MODELS.items():
        if (only and name not in only) or not os.path.exists(os.path.join(models, file + ".pcg")):
            continue
        image = on_dial(dial, *own_model(models, file, which, view))
        write(os.path.join(xray, f"dossier_{name}.xrp"), image)
        yield name, image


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
    ap.add_argument("--models", help="our own models, if not the release's or the source's")
    ap.add_argument("--own", metavar="NAMES", nargs="?", const="", help="only what is drawn from those; which, by commas")
    args = ap.parse_args()
    # a release has them in models, a build of the source beside its exe, the source itself all but the knife
    places = ("models",), ("out", "build", "release", "models"), ("src", "data")
    models = args.models or next(filter(os.path.isdir, (os.path.join(REPO, *p) for p in places)), "")
    game_icons.CACHE = args.cache
    os.makedirs(game_icons.CACHE, exist_ok=True)
    game_icons.make_blob(os.path.join(args.assets, "default.xbe"))
    if args.retro is not None:
        for _ in write_retro(args.assets, args.xray, args.retro.split(",")):
            pass
        return
    if args.own is not None:
        dial = empty_dial(menu_pictures(args.assets).values())
        for name, _ in write_own(models, args.xray, dial, args.own.split(",") if args.own else None):
            print("written:", f"dossier_{name}.xrp", flush=True)
        return
    own = menu_pictures(args.assets)
    dial = empty_dial(own.values())
    found = game_guns.unpacked(args.assets, game_icons.CACHE)
    made, before = {}, {}
    for number, name in GAME_GUNS.items():
        if f"{number:x}" in OUR_MODELS and os.path.exists(os.path.join(models, OUR_MODELS[f"{number:x}"][0] + ".pcg")):
            before[f"{number:x}"] = own[number]
            continue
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
    made.update(write_own(models, args.xray, dial))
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
