"""Draws the dossier's pictures of the weapons this version adds, from your own copy of the game.

    python tools/dossier/make_pictures.py [--assets DIR] [--xray DIR]

Each goes on the green dial of the game's own pictures, which is found by what those have in common: the guns of the
.pcg files in the xray folder (tools/xray, tools/famas) from their models, the Glock 18 Auto from the game's Glock with
its own parts, the second Desert Eagle from the first one's picture. Writes dossier_*.xrp beside them, in resources/xray, where
nightfire.exe looks for them (src/game/dossier.cpp). They are the games' art: they stay out of git, and only your own
build has them.
"""
import argparse
import io
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageChops, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [os.path.join(REPO, "tools", "wheel_icons", "game"), os.path.join(REPO, "tools", "xray"),
                os.path.join(REPO, "tools", "famas")]
import game_icons  # noqa: E402
import glock18  # noqa: E402
import make_famas  # noqa: E402
import make_xray  # noqa: E402

MENUS = ("filesys.d03", 0x10B0000)  # the menus' file
MESH, TEXTURE = 0x0645584B, 0x0654584B
PICTURES = [0x30000E6 + i for i in range(0x1F)] + [0x3000191]  # of gadgets and weapons
EAGLE = 0x30000F0
SIDE, FINE = 256, 4  # what they are drawn at, and how many times finer the guns are
SHOWN = 128  # the size of the game's, which the page takes theirs to be

# how each gun lies: turned to show its back, its muzzle up, and its length on a dial 2 wide
GUNS = {"p90": (32, 24, 1.42), "mp9s": (32, 24, 1.54), "minigun": (34, 20, 1.56), "famas": (30, 26, 1.6)}
GLOCK, GLOCK_LIES = ("Glock_3rd_LOD0", 508), (32, 24, 1.3)
GLOCK_PICTURES = {0: "Metal_Darkx", 1: "GLOCK_ALL", 2: "Metal_Stripes"}  # by their number on the mesh
CUT = 100  # its own finish
PLAIN = (0.5, 0.05)  # where the second is plain metal


def menu_pictures(assets):
    exe = game_icons.build_unpacker()
    out = os.path.join(game_icons.CACHE, "menus.bin")
    if not os.path.exists(out):
        listing = os.path.join(game_icons.CACHE, "menus.txt")
        open(listing, "w").write(f"{os.path.join(assets, 'eurocom', MENUS[0])} {MENUS[1]} {out}\n")
        subprocess.run([exe, game_icons.CACHE, listing], check=True, capture_output=True)
    b = open(out, "rb").read()
    found = {}
    for number in PICTURES:
        o = b.find(struct.pack("<II", TEXTURE, number))
        if o < 0 or struct.unpack_from("<3I", b, o + 12) != (128, 128, 8):
            continue
        y, x = np.mgrid[:128, :128]
        at = sum((x >> i & 1) << 2 * i | (y >> i & 1) << 2 * i + 1 for i in range(7))  # the console's order
        texels = np.frombuffer(b, "u1", 128 * 128 * 4, o + 88).reshape(-1, 4)[at]
        found[number] = Image.fromarray(texels[..., 2::-1].copy()).resize((SIDE, SIDE), Image.LANCZOS)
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
    bare = Image.fromarray(((inside & (plain.sum(0) < 3)) * 255).astype("u1")).filter(ImageFilter.MaxFilter(5))
    image = Image.fromarray(out.astype("u1"))
    soft = image.filter(ImageFilter.MedianFilter(9)).filter(ImageFilter.GaussianBlur(3))
    return Image.composite(soft, image, bare.filter(ImageFilter.GaussianBlur(2)))


class Gun:
    """The last model of a .pcg, the one for others' hands: whole, with its pictures."""

    def __init__(self, path):
        b = open(path, "rb").read()
        o = b.rfind(struct.pack("<I", MESH))
        size = struct.unpack_from("<I", b, o - 4)[0]
        nv, ni, groups = struct.unpack_from("<3I", b, o + 8)
        raw = np.frombuffer(b, "<u4", nv * 7, o + 0x60).reshape(-1, 7)
        self.places = raw[:, :3].copy().view("<f4").astype(float)
        self.uvs = raw[:, 5:].copy().view("<f4").astype(float)
        strip = np.frombuffer(b, "<u2", ni, o + 0x60 + nv * 28 + 1).astype(int)
        table, p = o + size - 12 * groups, 0
        self.tris, self.material = [], []
        for g in range(groups):
            count = struct.unpack_from("<I", b, table + 12 * g + 4)[0]
            s = strip[p:p + count + 2]
            p += count + 2
            for k in range(count):
                if len({*s[k:k + 3]}) == 3:
                    self.tris.append(s[k:k + 3])
                    self.material.append(g)  # each group has its own picture
        at = o + size + 4
        self.pictures = []
        for _ in range(struct.unpack_from("<I", b, o + size)[0]):
            w, h, n = struct.unpack_from("<3I", b, at)
            self.pictures.append(picture_of(w, h, b[at + 12:at + 12 + n]))
            at += 12 + n

    def drawn(self, back, up, length):
        """Its left side, as (colours, where it is), on a square of the dial's size."""
        side = SIDE * FINE
        a, r = np.radians(back), np.radians(up)
        across, high, away = -self.places[:, 2], self.places[:, 1], self.places[:, 0]
        across, away = across * np.cos(a) + away * np.sin(a), away * np.cos(a) - across * np.sin(a)
        tip = np.radians(12)  # a little from above
        high, away = high * np.cos(tip) + away * np.sin(tip), away * np.cos(tip) - high * np.sin(tip)
        across, high = across * np.cos(r) + high * np.sin(r), high * np.cos(r) - across * np.sin(r)
        p = np.c_[across, high, away]
        low, most = p.min(0), p.max(0)
        scale = length / np.hypot(*(most - low)[:2])
        p = (p - (low + most) / 2) * scale
        x, y, z = (p[:, 0] + 1) * side / 2, (1 - p[:, 1]) * side / 2, p[:, 2]
        colours, depth = np.zeros((side, side, 3)), np.full((side, side), np.inf)
        light = np.array([-0.35, 0.75, -0.55])
        light /= np.linalg.norm(light)
        for t, m in zip(self.tris, self.material):
            q = p[t]
            n = np.cross(q[1] - q[0], q[2] - q[0])
            size = np.linalg.norm(n)
            if size < 1e-12:
                continue
            n = n / size * (-1 if n[2] > 0 else 1)  # towards the eye
            x0, x1 = max(int(x[t].min()), 0), min(int(x[t].max()) + 2, side)
            y0, y1 = max(int(y[t].min()), 0), min(int(y[t].max()) + 2, side)
            gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            area = (x[t[1]] - x[t[0]]) * (y[t[2]] - y[t[0]]) - (x[t[2]] - x[t[0]]) * (y[t[1]] - y[t[0]])
            if abs(area) < 1e-6:
                continue
            w1 = ((gx - x[t[0]]) * (y[t[2]] - y[t[0]]) - (x[t[2]] - x[t[0]]) * (gy - y[t[0]])) / area
            w2 = ((x[t[1]] - x[t[0]]) * (gy - y[t[0]]) - (gx - x[t[0]]) * (y[t[1]] - y[t[0]])) / area
            w = np.stack([1 - w1 - w2, w1, w2], -1)
            far = w @ z[t]
            on = (w.min(-1) >= -1e-6) & (far < depth[y0:y1, x0:x1])
            if not on.any():
                continue
            image = self.pictures[m]
            uv = (w[on] @ self.uvs[t]) % 1
            texel = image[(uv[:, 1] * image.shape[0]).astype(int) % image.shape[0],
                          (uv[:, 0] * image.shape[1]).astype(int) % image.shape[1]]
            shade = 0.75 + 0.9 * max(n @ light, 0)
            colours[y0:y1, x0:x1][on] = (texel * 1.15 + 14) * shade
            depth[y0:y1, x0:x1][on] = far[on]
        mask = Image.fromarray(((depth < np.inf) * 255).astype("u1")).resize((SIDE, SIDE), Image.BOX)
        solid = Image.fromarray(np.clip(colours, 0, 255).astype("u1")).resize((SIDE, SIDE), Image.BOX)
        cover = np.maximum(np.asarray(mask)[..., None] / 255.0, 1e-3)
        return Image.fromarray(np.clip(np.asarray(solid) / cover, 0, 255).astype("u1")), mask


def picture_of(w, h, data):
    dds = b"DDS " + struct.pack("<7I44x", 124, 0x81007, h, w, w * h // 2, 0, 1)
    dds += struct.pack("<II4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    return np.asarray(Image.open(io.BytesIO(dds + data[:w * h // 2])).convert("RGB")).astype(float)


class Glock18(Gun):
    """The game's Glock with the parts src/game/glock18.cpp gives it."""

    def __init__(self, assets):
        game_icons.MODELS = {"glock18": (*GLOCK, 1, (), 0)}
        path, at = game_icons.find_models(assets)["glock18"][:2]
        b = open(path, "rb").read()
        mesh = make_famas.Mesh(b, at)
        blocks, looks, low, by = glock18.shape()
        places = mesh.places.copy()
        places[places[:, 1] < low] += by
        self.places = np.concatenate([places, blocks.reshape(-1, 3)])
        self.uvs = np.concatenate([mesh.uvs, np.tile(PLAIN, (blocks.size // 3, 1))])
        self.tris = [*mesh.tris, *(np.arange(blocks.size // 3).reshape(-1, 3) + len(places))]
        self.places[:, 0] *= -1  # its other side is the left one
        self.material = [*mesh.material, *[(1, CUT)[look] for look in looks]]
        self.pictures = {n: picture_of(*make_famas.picture([b], name)) for n, name in GLOCK_PICTURES.items()}
        self.pictures |= {CUT: np.full((1, 32, 3), 34.0)}
        self.pictures[CUT][:, 4:17], self.pictures[CUT][:, 17:21] = 4, 120
        # slanted cuts in the front of the side, as gold_hlsl.h draws them
        corners = blocks[np.array(looks) == 1].reshape(-1, 3)
        at = len(places) + np.flatnonzero(np.repeat(np.array(looks) == 1, 3))
        low, high = corners.min(0), corners.max(0)
        slanted = ((corners[:, 2] - low[2]) + (high[1] - corners[:, 1]) * 0.45) / (high[1] - low[1]) * 2.9
        self.uvs[at] = np.c_[slanted, np.zeros(len(at))]


def on_dial(dial, gun, mask):
    """With the bright green rim the game's own pictures have round theirs."""
    near = mask.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.6))
    wide = mask.filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.GaussianBlur(5)).point(lambda v: v * 0.45)
    glow = ImageChops.lighter(near, wide)
    out = Image.composite(Image.new("RGB", dial.size, (60, 235, 60)), dial, glow)
    out.paste(gun, (0, 0), mask)
    return out


def blackened(picture, dial):
    """The gun of a picture in a dark finish: what is not green and not the dial's."""
    a, d = np.asarray(picture).astype(float), np.asarray(dial).astype(float)
    grey = np.clip(1 - (a[..., 1] - np.maximum(a[..., 0], a[..., 2])) / 45, 0, 1)
    own = grey * np.clip((np.abs(a - d).max(-1) - 6) / 14, 0, 1)
    own = np.asarray(Image.fromarray((own * 255).astype("u1")).filter(ImageFilter.GaussianBlur(0.8))) / 255.0
    finish = 0.08 + 42 / (70 + a.mean(-1))  # the bright steel loses the most
    return Image.fromarray((a * (1 - own * (1 - finish))[..., None]).astype("u1"))


def write(path, image):
    image, data = image.resize((SHOWN, SHOWN), Image.LANCZOS), b""
    while image.width >= 4:
        data += make_xray.dxt1(np.asarray(image).astype(float))
        image = image.resize((image.width // 2, image.height // 2), Image.BOX)
    with open(path, "wb") as f:
        f.write(struct.pack("<4s3I", b"XRP1", SHOWN, SHOWN, len(data)) + data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--xray", default=os.path.join(REPO, "resources", "xray"))
    ap.add_argument("--preview", help="a picture of them all")
    args = ap.parse_args()
    game_icons.CACHE = os.path.join(REPO, "out", "dossier")
    game_icons.make_blob(os.path.join(args.assets, "default.xbe"))
    own = menu_pictures(args.assets)
    dial = empty_dial(own.values())
    made = {"eagle50": blackened(own[EAGLE], dial), "glock18": on_dial(dial, *Glock18(args.assets).drawn(*GLOCK_LIES))}
    for name, lies in GUNS.items():
        path = os.path.join(args.xray, name + ".pcg")
        if os.path.exists(path):
            made[name] = on_dial(dial, *Gun(path).drawn(*lies))
        else:
            print("not there, so no picture:", path)
    os.makedirs(args.xray, exist_ok=True)
    for name, image in made.items():
        write(os.path.join(args.xray, f"dossier_{name}.xrp"), image)
        print("written:", f"dossier_{name}.xrp")
    if args.preview:
        sheet = Image.new("RGB", (SIDE * (len(made) + 2), SIDE))
        for i, image in enumerate([own[EAGLE], dial, *made.values()]):
            sheet.paste(image, (i * SIDE, 0))
        sheet.save(args.preview)


if __name__ == "__main__":
    main()
