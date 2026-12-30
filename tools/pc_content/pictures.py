"""The menus' pictures from the PC version's own: the maps' for the dial, and Q's and Zoe's portraits, which go on the
console portraits' background. As .xrp: "XRP1", width, height, size, then DXT1 levels down to 4 pixels;
the portraits "XRP2", their colours as they are, as DXT1 leaves faces of this size blocky."""
import collections
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

from sources import FRONTEND, REPO, make_xray

PORTRAITS = (0x3000154, 0x300016B, 0x3000158, 0x3000155)  # some of the console's, 128x64
PEOPLE = {"q": (57, 14, 98, None), "zoe": (46, 11, 77, 92)}  # the middle, top and bottom of what shows, and where to fade it


def write(path, picture):
    data, size = b"", picture.size
    while True:
        data += make_xray.dxt1(np.asarray(picture))
        if min(picture.size) <= 4:
            break
        picture = picture.resize((picture.width // 2, picture.height // 2), Image.BOX)
    with open(path, "wb") as f:
        f.write(b"XRP1" + struct.pack("<III", *size, len(data)) + data)


def write_plain(path, picture):
    rgb = np.asarray(picture.convert("RGB")).astype("<u4")
    data = (0xFF000000 | rgb[..., 0] << 16 | rgb[..., 1] << 8 | rgb[..., 2]).astype("<u4").tobytes()
    with open(path, "wb") as f:
        f.write(b"XRP2" + struct.pack("<III", *picture.size, len(data)) + data)


def on(picture, colour):
    out = Image.new("RGB", picture.size, colour)
    out.paste(picture, (0, 0), picture)
    return out


def make_map(disc, level, path):
    write(path, on(disc.picture(f"gui/frontend/i_{level}.png").convert("RGBA"), (0, 0, 0)))


def console_portrait(package, number):
    """A 128x64 picture, its pixels in the Xbox's order: the bits of x and y in turn."""
    at = package.data.index(b"KXT\x06" + struct.pack("<I", number)) + 0x58
    x, y = np.meshgrid(np.arange(128), np.arange(64))
    order = sum((x >> k & 1) << 2 * k | (y >> k & 1) << 2 * k + 1 for k in range(6)) | (x >> 6) << 12
    return np.frombuffer(package.data, "u1", 128 * 64 * 4, at).reshape(-1, 4)[order][..., [2, 1, 0]].astype(float)


def background(portraits):
    """What is behind the people: the bluest of the portraits at each place, the rest filled in from beside it."""
    a = np.stack(portraits)
    bluest = (a[..., 2] - a[..., 0]).argmax(0)
    out = np.take_along_axis(a, bluest[None, ..., None].repeat(3, -1), 0)[0]
    border = a.max((0, 3)) < 10
    border[8:56, 8:120] = False
    person = ~((out[..., 2] > out[..., 0] * 2.2 + 6) & (out[..., 2] > 14)) & ~border
    person[:, :30] = person[:, 98:] = False
    for _ in range(3):
        person[:, 1:-1] |= (person[:, :-2] | person[:, 2:]) & ~border[:, 1:-1]
    for y in range(len(out)):
        known = np.where(~person[y] & ~border[y])[0]
        if len(known) > 2:
            for c in range(3):
                out[y, person[y], c] = np.interp(np.where(person[y])[0], known, out[y, known, c])
    smooth = Image.fromarray(out.clip(0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2.2))
    out[person] = np.asarray(smooth).astype(float)[person]
    return out, border


def person_of(picture):
    """Where the person is: all but the blue that reaches the picture's edge."""
    r, g, b, a = np.moveaxis(np.asarray(picture).astype(float), -1, 0)
    blue = (r / (b + 1) < 0.74) & (b > g * 0.98) | (a < 128) | (r < 70) & (b > r + 8) & (b < 110) & (g > r)
    h, w = blue.shape
    behind = np.zeros((h, w), bool)
    todo = collections.deque((y, x) for y in range(h) for x in range(w) if blue[y, x] and (y in (0, h - 1) or x in (0, w - 1)))
    while todo:
        y, x = todo.popleft()
        if not (0 <= y < h and 0 <= x < w) or behind[y, x] or not blue[y, x]:
            continue
        behind[y, x] = True
        todo += ((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1))
    return Image.fromarray((~behind * 255).astype(np.uint8)).filter(ImageFilter.MedianFilter(3))


def make_portraits(disc, xbox, out):
    print("portraits", flush=True)
    behind, border = background([console_portrait(xbox.level(FRONTEND), n) for n in PORTRAITS])
    for name, (middle, top, bottom, fade) in PEOPLE.items():
        picture = disc.picture(f"gui/frontend/i_dm_mi6_{name}.png").convert("RGBA")
        scale = 64 / (bottom - top)
        left = middle - 64 / scale
        box = left, top, middle + 64 / scale, bottom
        colours = np.asarray(picture.convert("RGB").transform((128, 64), Image.EXTENT, box, Image.BICUBIC))
        share = np.asarray(person_of(picture).transform((128, 64), Image.EXTENT, box, Image.BILINEAR)).astype(float) / 255
        if fade:
            share = share * np.clip((fade - left - np.arange(128) / scale) / 5, 0, 1)
        mixed = (colours * share[..., None] + behind * (1 - share[..., None])) * ~border[..., None]
        write_plain(os.path.join(out, f"mp_{name}.xrp"), Image.fromarray(mixed.clip(0, 255).astype(np.uint8)))
        write_plain(os.path.join(out, f"mp_{name}_round.xrp"), on(picture, (8, 24, 40)))


def make_snow_portrait(disc, xbox, out):
    """Zoe in her snowsuit: the PC version has no picture of her in it, so she is drawn from her model as the mission
    characters are (tools/mission_skins)."""
    import characters
    import models
    sys.path.insert(0, os.path.join(REPO, "tools", "mission_skins"))
    import mission_pictures as drawn
    name, model, _ = characters.SNOW
    print("portrait", name, flush=True)
    pc, menus = models.PcModel(disc.model(model)), xbox.level(FRONTEND).data
    parts = [(t, tris) for t, tris in pc.pick(characters.SNOW_BODY) if len(tris)]
    triangles = np.concatenate([tris for _, tris in parts])
    slots = np.concatenate([np.full(len(tris), t) for t, tris in parts])
    # inches, Z up and -Y forward, to metres with Y up and Z forward; her arms are held out level, and hang at her sides
    places = np.stack([pc.places[:, 0], pc.places[:, 2], -pc.places[:, 1]], 1) * .0254
    places = drawn.arms_down(places, drawn.KIKO)
    mesh = drawn.Mesh(triangles, pc.uvs[triangles], slots, pc.textures)
    card_behind = drawn.rp.behind(menus, drawn.rp.CARDS, (128, 64))[..., None] * drawn.BLUE
    scope_behind = drawn.rp.behind(menus, drawn.rp.SCOPES, (128, 128))[..., None] * drawn.BLUE
    card, scope = drawn.portraits(places, mesh, disc.texture, card_behind, scope_behind, drawn.BLUE, .64, .47)
    drawn.rp.save(card, Path(out) / (name + ".xrp"))
    drawn.rp.save(scope, Path(out) / (name + "_round.xrp"))
