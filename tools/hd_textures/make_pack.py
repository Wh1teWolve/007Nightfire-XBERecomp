"""Makes a pack of sharper textures from your own copy of the game.

    python tools/hd_textures/make_pack.py --esrgan DIR [--out resources/textures/hd]

It reads the textures of the world and all in it from the game's files (assets/ by default), on foot and driving, and
from the PC maps when --maps names their folder. It leaves out the pictures of the menus
and the loading screens, but for the frame round the pause menu, text, HUD, blood and effects, lens flares and glows,
and writes the words of some small signs again (signs.py) and draws the keys of Bond's phone (phone.py) and the
electrical cabinets of Atlantis (cabinets.py), and gives a face the colour of its body (skins.py). It enlarges each four times with Real-ESRGAN (https://github.com/xinntao/Real-ESRGAN/releases, the
ncnn-vulkan download for Windows, unpacked into DIR), and saves it compressed under the name the game's HD Textures
setting looks for. Run again it makes only what is missing, and takes out what it no longer makes. The pack is the
game's art: it stays on your PC and out of git. Needs numpy and Pillow, and outside a release Visual Studio's C++ tools
for the unpacker.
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
import cabinets
import keyboards
import phone
import racks
import safety
import signs
import skins
import textures

MODEL = "realesrgan-x4plus"
SCALE = 4
MAX_SIDE = 2048
SMALLEST = 16  # a side below this has nothing to bring out
BATCH = 400  # pictures the upscaler is given at once
GRAIN = 0.7
MISREAD = 24.0  # how far off, out of 255, means it did not see what the picture is
FRAME = 0xd96d1a591120da72  # the pause menu's frame on foot
MARGIN = 16  # texels of the picture's other side around it, so that tiles still meet
# The faces of the box or dome that is the sky. Each is laid once beside a different one, so with its own other side
# around it the upscaler draws a line along its edges, and the sky shows where its faces meet.
SKY = re.compile(r"(newsky\d{4}|jsky$|sky\d$|[Mm]oon(_|$))")
SAME = 4.0  # the most, out of 255, by which the two sides of a picture that goes round differ
# The driving missions lay their ground and walls in tiles of different pictures side by side (the snow of Enemies
# Vanquished): such a picture does not go on at its other side, and wrapped it would meet its neighbour with other colours.
# Its two sides differ by many times more than two texels next to each other do; in a picture that goes round, by about as
# much.
TILES = 3.0
RIM = 3  # texels at such an edge over which the picture becomes the game's own, the same on both faces
RIM_MARK = b"RIM1"  # in the file, so that skies made before this are made again
CABINET_MARK = b"CAB1"  # the same, for cabinets made before they were drawn
KEYS_MARK = b"KEY1"  # and for keyboards
RACK_MARK = b"RCK1"  # and for the control units in racks
SIGN_MARK = b"SGN1"  # and for escape signs and fire blankets
SKIN_MARK = b"SKN1"  # and for faces toned to their bodies
RIM_AT = 32  # where: the first of the header's unused bytes

# blood, flashes, explosions, smoke, sparks and bullet holes: soft shapes seen for a moment, which look wrong sharpened
EFFECTS = re.compile(r"(Blood|Ruger_Muzz|Laser_muz|muz_quad|n2muz|flash_1|Flash1|burst|Smoke_grenade|Smoke_fire|"
                     r"Single_frame|Explosion_|\w+_[Dd]ebris|Particle_|partical|Glitter|Laser_|LASER_TR|uv[Ll]|"
                     r"After_glow|Vert_smoke|AlphaSmoke|[Cc]orona|bubble|BUB2|impact_|glassbullethole|white spark|"
                     r"brick3|wood_chip|RF_Tracer|tracer|fx_|hit_floor|[Ss]parkler|Foot$|IR_Foot|Taser_|Tesla_|"
                     r"Snowflake|Snow_hit|t?[Ff]lare|lens flare|Rocket_trail|[Ss]park|Metal_spark|Water_drip|"
                     r"Water_Splash|steam$|Broken_glass|FIRE|spotlight_beam|Blast_Scorch|GENERIC_Flame|CANDLE_flick|"
                     r"lightglow|windowglow|Bpitlight)")
DRIVING_EFFECTS = re.compile(r"(btrc|otrc|wtrc|ytrc|emp\w|fd0\d|fl[23]d|fl[GPT]\w|fla\w|flb\d|fuz\d|glo\w|glw\d|sprk|sunf|"
                             r"trai|ult\d|las\d|beam|spot)$")
# the driving game's HUD, font, menus and sheets of effects
DRIVING_2D = re.compile(r"chop|MAIN|NFLG")
HUD = re.compile(r"HUD$|Bond_icon")  # on foot
DRAWN_ANEW = {"nightfire_logo"}  # a player may have a sharp one of their own in the folder: it is left there
# the glows of lamps and of the sun, soft light into which enlarging draws hard outlines. Whole names; their keys are in
# soft_pictures.inc too, so that the game leaves them out of a pack made before this.
GLOWS = re.compile(r"(Sun|SharpHighlight|lamplight2|thinspot|light3 copy|spotlight|Floorlight1|White1_generic_|"
                   r"ICE_Red1|WOODTHICK_MEF8E9~1|light_roundhalo|radiolightmap1|STONE_lightmap|"
                   r"(GENERIC_)?LIGHTMAP_(1|circular)|"
                   r"lightmap(-circle|-photo|-simple|12|2tnew|3A|7-desat|_pololightmap|_stripey2?|desaturated)?)$")
DRIVING_GLOWS = re.compile(r"carS$")  # a car's glow


# soft shadows, glows and lens flares, by their keys; the game leaves them out too. The release zip
# has this one file of src/ (tools/make_release.py); without it they are made all the same, and the game still does not
# show them. Run again, the pack loses those it has: it takes out what it no longer makes.
SOFT_LIST = os.path.join(textures.REPO, "src", "gpu", "soft_pictures.inc")
if os.path.exists(SOFT_LIST):
    with open(SOFT_LIST) as soft:
        SOFT = {int(k, 16) for k in re.findall(r"0x[0-9a-f]{16}", soft.read())}
else:
    print(f"warning: {SOFT_LIST} is missing, so the soft shadows and glows are made too (the game does not use them)", flush=True)
    SOFT = set()


def wanted(t):
    """The world, the people and the things in it. Text and HUD are SHARP TEXT AND HUD's."""
    if t.flat:  # the menus and the loading screens stay the game's own, always: the game leaves these out too
        return False
    if min(t.width, t.height) < SMALLEST or t.key in SOFT:
        return False
    if any(names.match(t.name) for names in ((DRIVING_2D, DRIVING_EFFECTS, DRIVING_GLOWS) if t.driving
                                             else (HUD, EFFECTS, GLOWS))):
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


def ends(t, px):
    """For the rows and the columns: whether the picture ends at its edges there, or goes on at its other side."""
    sky = SKY.match(t.name)
    if not sky and not t.driving:
        return False, False
    px = px.astype(np.float32)

    def ended(axis):
        jump = np.abs(np.take(px, 0, axis) - np.take(px, -1, axis)).mean()
        return jump > SAME and (sky or jump > TILES * max(np.abs(np.diff(px, axis=axis)).mean(), 0.5))
    return ended(0), ended(1)


def padded(a, ended):
    for axis, end in enumerate(ended):
        around = [(0, 0)] * 3
        around[axis] = MARGIN, MARGIN
        a = np.pad(a, around, "edge" if end else "wrap")
    return a


def rimmed(big, small, ended):
    """The enlarged picture with the game's own colours along the edges it ends at, fading into it."""
    h, w = big.shape[:2]
    edge = MARGIN * SCALE
    own = resized(padded(small, ended), w + 2 * edge, h + 2 * edge, Image.BILINEAR)[edge:edge + h, edge:edge + w]
    share = np.zeros((h, w, 1), np.float32)
    for axis, side in enumerate((h, w)):
        if ended[axis]:
            at = np.arange(side)
            fade = np.clip(1 - np.minimum(at, side - 1 - at) / (RIM * SCALE), 0, 1)
            share = np.maximum(share, fade.reshape((-1, 1, 1) if axis == 0 else (1, -1, 1)))
    return big + (own - big) * share


def marked(t):
    """What the header of this picture's file says of how it was made."""
    if t.stem in cabinets.DRAW:
        return CABINET_MARK
    if t.stem in keyboards.DRAWN:
        return KEYS_MARK
    if t.stem in racks.DRAWN:
        return RACK_MARK
    if t.stem in safety.DRAWN:
        return SIGN_MARK
    if t.stem in skins.DRAWN:
        return SKIN_MARK
    return RIM_MARK if any(ends(t, textures.picture(t))) else b""


def older(t, path):
    """Whether a file is from before its edges were kept (a sky, a driving tile) or before it was drawn (a cabinet, a
    keyboard, a sign) or toned (a face)."""
    mark = marked(t)
    if not mark:
        return False
    with open(path, "rb") as f:
        return f.read(RIM_AT + len(mark))[RIM_AT:] != mark


def prepare(t, folder):
    """The pictures the upscaler reads: the colours, and alpha as a grey one when there is any."""
    px = textures.picture(t)
    rgb, alpha = px[..., :3], px[..., 3]
    ended = ends(t, px)
    if t.fmt == textures.DXT1 and alpha.min() == 0 and alpha.max():
        rgb = spread(rgb, alpha > 0, 8)
    Image.fromarray(padded(np.rint(rgb).astype(np.uint8), ended)).save(os.path.join(folder, t.stem + ".png"))
    if alpha.min() < 255 and alpha.max() > alpha.min():
        grey = np.repeat(alpha[..., None], 3, -1)
        Image.fromarray(padded(grey, ended)).save(os.path.join(folder, t.stem + "_a.png"))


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
    ended = ends(t, px)
    if any(ended):
        out = rimmed(out, np.dstack([rgb, px[..., 3:]]), ended)
    out = signs.redraw(t.stem, px, out)
    out = phone.redraw(t.stem, px, out)
    out = cabinets.redraw(t.stem, px, out)
    out = keyboards.redraw(t.stem, px, out)
    out = safety.redraw(t.stem, px, out)
    out = racks.redraw(t.stem, px, out)
    out = skins.redraw(t.stem, px, out)
    h, w = out.shape[:2]
    if max(w, h) > MAX_SIDE:
        small = MAX_SIDE / max(w, h)
        out = resized(out, int(w * small), int(h * small), Image.BOX)
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


def dds(rgba, mark=b""):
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
    head = struct.pack("<4s7I44s", b"DDS ", 124, flags, h, w, len(levels[0]), 0, len(levels), mark)
    head += struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    head += struct.pack("<5I", 0x1000 | 0x400000 | 8, 0, 0, 0, 0)
    head += struct.pack("<5I", 98, 3, 0, 1, 0)  # BC7_UNORM, a 2D texture
    return head + b"".join(levels)


def finish(job):
    t, folder, path = job
    data = dds(enlarged(t, folder), marked(t))
    with open(path + ".part", "wb") as f:  # the game never sees half a file
        f.write(data)
    os.replace(path + ".part", path)
    return len(data)


# How Real-ESRGAN is run: as it likes, 2.5 GB of video memory, then for a PC with less of it free, 0.4 GB. The smaller its
# tiles, the less it sees of a picture at once, so the smallest come last.
TRIES = ([], ["-t", "64", "-j", "1:1:1"], ["-t", "32", "-j", "1:1:1"])
OUT_OF_MEMORY = "vkAllocateMemory failed"
known = 0  # the try that worked last: a PC that needs it needs it for every batch


def whole(path):
    try:
        with Image.open(path) as im:
            im.load()
        return True
    except (OSError, SyntaxError, ValueError):
        return False


def upscale(esrgan, source, target):
    """Real-ESRGAN, by the next of TRIES each time it fails, with what is left to make. If none works there is no pack: it
    says so and stops."""
    global known
    exe = os.path.join(esrgan, "realesrgan-ncnn-vulkan.exe")
    command = [exe, "-i", source, "-o", target, "-n", MODEL, "-s", str(SCALE), "-f", "png"]
    while True:
        run = subprocess.run(command + TRIES[known], cwd=esrgan, capture_output=True, text=True)
        if not run.returncode:
            return
        for name in os.listdir(source):
            if whole(os.path.join(target, name)):
                os.remove(os.path.join(source, name))
        if not os.listdir(source):
            return
        if known + 1 == len(TRIES):
            break
        known += 1
        print(f"warning: the upscaler failed (exit {run.returncode}), trying again with {' '.join(TRIES[known])}", flush=True)
    why = ("The graphics card has too little free memory: close other programs and games, give the graphics card more memory "
           "if this PC has a setting for it (handhelds do), and run setup.bat again. It goes on from where it stopped."
           if OUT_OF_MEMORY in run.stderr else "Real-ESRGAN does not run on this PC's graphics card or driver.")
    sys.exit(f"warning: the upscaler failed again (exit {run.returncode}), so the HD textures are skipped. {why}\n" + run.stderr[-2000:])


def make(todo, esrgan, path, pool):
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
        size += sum(pool.map(finish, [(t, target, path[t.stem]) for t in part], chunksize=4))
        print(f"{first + len(part)} of {len(todo)} done, {size / 2 ** 20:.0f} MB", flush=True)
    shutil.rmtree(work, ignore_errors=True)


def make_frame(found, esrgan, out):
    """The frame round the pause and failure menus, the one menu picture made: in a file of its own, which SHARP TEXT AND
    HUD draws on foot and, cut to their sheets, in the driving missions (src/d3d/menu_frame.cpp)."""
    path = os.path.join(out, "pause-frame.dds")
    frame = next((t for t in found if t.key == FRAME), None)
    if not frame or os.path.exists(path):
        return
    work = os.path.join(textures.CACHE, "work")
    shutil.rmtree(work, ignore_errors=True)
    source, target = os.path.join(work, "in"), os.path.join(work, "out")
    os.makedirs(source)
    os.makedirs(target)
    prepare(frame, source)
    upscale(esrgan, source, target)
    px = enlarged(frame, target)
    h, w = px.shape[:2]
    head = struct.pack("<4s7I44x", b"DDS ", 124, 0x100F, h, w, w * 4, 0, 0)
    head += struct.pack("<8I", 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    with open(path + ".part", "wb") as f:
        f.write(head + px[..., [2, 1, 0, 3]].tobytes())
    os.replace(path + ".part", path)
    shutil.rmtree(work, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(textures.REPO, "assets"))
    ap.add_argument("--maps", help="the folder with the PC maps, when you have them")
    ap.add_argument("--esrgan", required=True, help="the folder with realesrgan-ncnn-vulkan.exe")
    ap.add_argument("--out", default=os.path.join(textures.REPO, "resources", "textures", "hd"))
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 4), help="processes; fewer need less memory")
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    assets, maps = os.path.abspath(args.assets), args.maps and os.path.abspath(args.maps)
    found = [t for which in (textures.on_foot(assets, maps), textures.driving(assets)) for t in textures.once(which)]
    keep = {t.stem: t for t in found if wanted(t)}
    path = {t.stem: os.path.join(out, t.stem + ".dds") for t in found}
    own = {t.stem for t in found if t.name in DRAWN_ANEW}
    dropped = [p for stem, p in path.items() if stem not in keep and stem not in own and os.path.exists(p)]
    for p in dropped:
        os.remove(p)
    todo = [t for stem, t in keep.items() if not os.path.exists(path[stem]) or older(t, path[stem])]
    print(f"{len(found)} textures, {len(todo)} to make, {len(dropped)} taken out")
    with ProcessPoolExecutor(args.jobs) as pool:
        make(todo, os.path.abspath(args.esrgan), path, pool)
    make_frame(found, os.path.abspath(args.esrgan), out)


if __name__ == "__main__":
    main()
