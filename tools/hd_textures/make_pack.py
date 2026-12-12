"""Makes a pack of sharper textures from your own copy of the game.

    python tools/hd_textures/make_pack.py --esrgan DIR --out "<the game's folder>/textures/replacement"

It reads every texture in the game's files (assets/ by default), on foot and driving, enlarges each four times with
Real-ESRGAN (https://github.com/xinntao/Real-ESRGAN/releases, the ncnn-vulkan download for Windows, unpacked into DIR),
and saves it compressed under the name the game's HD Textures setting looks for. Run again it makes only what is
missing. The pack is the game's art: it stays on your PC and out of git. Needs numpy and Pillow, and Visual Studio's
C++ tools for the unpacker.
"""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

import bc7
import textures

MODEL = "realesrgan-x4plus"
SCALE = 4
MAX_SIDE = 2048
SMALLEST = 16  # a side below this has nothing to bring out
BATCH = 400  # pictures the upscaler is given at once
GRAIN = 0.7
MISREAD = 24.0  # how far off, out of 255, means it did not see what the picture is
MARGIN = 16  # texels of the picture's other side around it, so that tiles still meet

# pictures that are read as data, or that the game already has in sharp versions: fonts, glyphs, bars, the crosshair
PLAIN = re.compile(r"NFont|Medium|SerpLight|AmmoTypes|FLA_ANIM|__final_controls|Scope|Sight_|bars|Axis_bar|Lines|"
                   r"Square|LaserSpot|Static_|SpaceMap|Hud2Gfx|MPhealth|MParmor|SP_|HitDirection|"
                   r"MP_|MPradar|640_wallhug|Crouch|T800R|bz$|REC$|ON_light|Corner$|scanlines|Cam_viewfinder|Frame$|"
                   r"Height_scroll|v20$|ronin_s|thing2|Bottom_Strip|Main_centre|Main_sides|scope2")
# the driving menus' backgrounds: cut into small squares, which would no longer meet
CUT_UP = re.compile(r"chop")

# the button pictures, which the game draws its own over (button_art.cpp): shape, and FNV-1a of the texels
BUTTONS = {(256, 128): 0xF0D6752BB8C56E3B, (256, 256): 0x96C6096C3CB2BF53}


def fnv(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return value


def wanted(t):
    buttons = BUTTONS.get((t.width, t.height))
    if buttons and fnv(t.texels) == buttons:
        return False
    if min(t.width, t.height) < SMALLEST or (PLAIN if not t.tiles else CUT_UP).match(t.name):
        return False
    px = textures.picture(t)
    return bool((px.max((0, 1)) - px.min((0, 1))).max() > 8)  # more than one flat colour


def resized(a, w, h, how=Image.BICUBIC):
    """Floats, a channel at a time, so that nothing is rounded or weighed by alpha."""
    return np.stack([np.array(Image.fromarray(a[..., c].astype(np.float32), "F").resize((w, h), how))
                     for c in range(a.shape[2])], -1)


def spread(rgb, seen, steps):
    """Colours from the texels that are seen into the ones that are not, so no dark rim is made between them."""
    rgb, seen = rgb.astype(np.float32), seen.astype(np.float32)[..., None]
    for _ in range(steps):
        if seen.all():
            break
        total, count = np.zeros_like(rgb), np.zeros_like(seen)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            total += np.roll(rgb * seen, (dy, dx), (0, 1))
            count += np.roll(seen, (dy, dx), (0, 1))
        new = (seen == 0) & (count > 0)
        rgb = np.where(new, total / np.maximum(count, 1), rgb)
        seen = np.maximum(seen, new)
    return rgb


def padded(a, tiles):
    return np.pad(a, ((MARGIN, MARGIN), (MARGIN, MARGIN), (0, 0)), "wrap" if tiles else "edge")


def prepare(t, folder):
    """The pictures the upscaler reads: the colours, and alpha as a grey one when there is any."""
    px = textures.picture(t)
    rgb, alpha = px[..., :3], px[..., 3]
    if t.fmt == textures.DXT1 and alpha.min() == 0 and alpha.max():
        rgb = spread(rgb, alpha > 0, 8)
    Image.fromarray(padded(np.rint(rgb).astype(np.uint8), t.tiles)).save(os.path.join(folder, t.stem + ".png"))
    if alpha.min() < 255 and alpha.max() > alpha.min():
        grey = np.repeat(alpha[..., None], 3, -1)
        Image.fromarray(padded(grey, t.tiles)).save(os.path.join(folder, t.stem + "_a.png"))


def faithful(big, small):
    """The enlarged picture kept to the first one: colours shifted over wide areas are put back whole, and so is what
    the upscaler read as something else (rows of lights, say); of the fine grain it smoothed away, most."""
    h, w = small.shape[:2]
    off = small.astype(np.float32) - resized(big, w, h, Image.BOX)
    coarse = max(w // 4, 1), max(h // 4, 1)
    wide = resized(resized(off, *coarse, Image.BOX), w, h)
    fine = off - wide
    wrong = np.abs(fine).max(-1, keepdims=True)
    wrong = resized(resized(wrong, *coarse, Image.BOX), w, h, Image.BILINEAR)
    return big + resized(wide + fine * np.clip(wrong / MISREAD, GRAIN, 1), big.shape[1], big.shape[0])


def enlarged(t, folder):
    px = textures.picture(t)
    w, h = t.width * SCALE, t.height * SCALE
    edge = MARGIN * SCALE

    def read(suffix):
        with Image.open(os.path.join(folder, t.stem + suffix)) as image:
            return np.array(image.convert("RGB")).astype(np.float32)[edge:edge + h, edge:edge + w]

    rgb = px[..., :3]
    cut_out = t.fmt == textures.DXT1 and px[..., 3].min() == 0 and px[..., 3].max()
    if cut_out:
        rgb = spread(rgb, px[..., 3] > 0, 8)
    out = np.empty((h, w, 4), np.float32)
    out[..., :3] = faithful(read(".png"), rgb)
    if os.path.exists(os.path.join(folder, t.stem + "_a.png")):
        out[..., 3:] = faithful(read("_a.png")[..., :1], px[..., 3:])
    else:
        out[..., 3] = px[0, 0, 3]
    if max(w, h) > MAX_SIDE:
        small = MAX_SIDE / max(w, h)
        out = resized(out, int(w * small), int(h * small), Image.BOX)
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


def dds(rgba):
    """A BC7 file with every smaller size in it."""
    h, w = rgba.shape[:2]
    levels = []
    level = rgba.astype(np.float32)
    while True:
        levels.append(bc7.encode(np.clip(np.rint(level), 0, 255).astype(np.uint8)))
        lh, lw = level.shape[:2]
        if lh == 1 and lw == 1:
            break
        level = resized(level, max(lw // 2, 1), max(lh // 2, 1), Image.BOX)
    flags = 0x1007 | 0x20000 | 0x80000  # caps, sizes, pixel format; mipmap count; bytes in level 0
    head = struct.pack("<4s7I44x", b"DDS ", 124, flags, h, w, len(levels[0]), 0, len(levels))
    head += struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    head += struct.pack("<5I", 0x1000 | 0x400000 | 8, 0, 0, 0, 0)
    head += struct.pack("<5I", 98, 3, 0, 1, 0)  # BC7_UNORM, a 2D texture
    return head + b"".join(levels)


def finish(job):
    t, folder, path = job
    data = dds(enlarged(t, folder))
    with open(path + ".part", "wb") as f:  # the game never sees half a file
        f.write(data)
    os.replace(path + ".part", path)
    return len(data)


def upscale(esrgan, source, target):
    exe = os.path.join(esrgan, "realesrgan-ncnn-vulkan.exe")
    run = subprocess.run([exe, "-i", source, "-o", target, "-n", MODEL, "-s", str(SCALE), "-f", "png"],
                         cwd=esrgan, capture_output=True, text=True)
    if run.returncode:
        sys.exit("the upscaler failed:\n" + run.stderr[-2000:])


def make(todo, esrgan, out, pool):
    work = os.path.join(textures.CACHE, "work")
    size = 0
    for first in range(0, len(todo), BATCH):
        part = todo[first:first + BATCH]
        shutil.rmtree(work, ignore_errors=True)
        source, target = os.path.join(work, "in"), os.path.join(work, "out")
        os.makedirs(source)
        os.makedirs(target)
        list(pool.map(prepare, part, [source] * len(part), chunksize=8))
        upscale(esrgan, source, target)
        size += sum(pool.map(finish, [(t, target, os.path.join(out, t.stem + ".dds")) for t in part], chunksize=4))
        print(f"{first + len(part)} of {len(todo)} done, {size / 2 ** 20:.0f} MB", flush=True)
    shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(textures.REPO, "assets"))
    ap.add_argument("--maps", help="the folder with the PC maps, when you have them")
    ap.add_argument("--esrgan", required=True, help="the folder with realesrgan-ncnn-vulkan.exe")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    assets, maps = os.path.abspath(args.assets), args.maps and os.path.abspath(args.maps)
    found = [t for which in (textures.on_foot(assets, maps), textures.driving(assets)) for t in textures.once(which)]
    todo = [t for t in found if wanted(t) and not os.path.exists(os.path.join(out, t.stem + ".dds"))]
    print(f"{len(found)} textures, {len(todo)} to make")
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 4) - 4)) as pool:
        make(todo, os.path.abspath(args.esrgan), out, pool)


if __name__ == "__main__":
    main()
