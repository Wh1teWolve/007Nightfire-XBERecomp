"""The menu pictures of the mission characters that are fighters of their own in a match (src/game/pc_fighters.cpp):
each one's head and shoulders, drawn from the mission's own mesh the way tools/retrowars draws RetroWars's fighters, as
xray\\<name>.xrp for the character list and xray\\<name>_round.xrp for the bot page.

    python tools/mission_skins/mission_pictures.py [--assets DIR] [--out DIR]
    python tools/mission_skins/mission_pictures.py LEVELS OUT [--png]

The first reads the levels from the game's archives in the assets folder, as the first start's setup runs it
(tools/setup/setup.py); the second from a folder of level files already unpacked (0700000c.bin and so on, and the menus'
07000048.bin). OUT is the game's xray folder, resources/xray by default. The pictures are the game's art: they stay out
of git, and only your own copy has them."""

import argparse
import os

import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / "retrowars"), str(HERE.parent / "pc_maps")]
import retro_pictures as rp  # noqa: E402

MADE_AS = 3  # goes up when the pictures are drawn otherwise, so the setup makes them again

# the colours behind the console's portraits, the red team's and the blue's (Bond's), for each pixel's brightness in the
# red ones: their pictures' own shares
RED, BLUE = np.array((1.0, .04, .04)), np.array((0.0, .38, .84))
# the picture's name, the level file, the character's item in it (as kSkins in src/game/mission_bodies.cpp) its colour, and whether its arms are turned down for it
# a shoulder: from the middle, from the top of the head, how big the arm is to Kiko's, how far it is turned down
KIKO = (.125, -.31, 1, 1.2)
SPACESUIT = (.235, -.375, 1.5, 1.1)
SKINS = (
    ("ms_red_beret", "0700000c", "010001c7", RED, False),
    ("ms_phoenix_rifleman", "0700000c", "010001b0", RED, False),
    ("ms_yakuza_coat", "07000001", "0100007a", RED, False),
    ("ms_yakuza_red_coat", "07000001", "01000096", RED, False),
    ("ms_kiko_suit", "07000001", "010000c9", RED, KIKO),
    ("ms_aof_bond", "07000007", "0100010e", BLUE, False),
    ("ms_drake_space", "0700001b", "010001c2", RED, SPACESUIT),
)
CARD_WIDE = {"ms_aof_bond": .64, "ms_kiko_suit": .50}  # metres across the card at least, for a head that fills it too much
SCOPE_WIDE = {"ms_kiko_suit": .47}  # and across the bot page's, for a small face
SHINE = re.compile("refmap|reflect|spec|sunny_rim|glass", re.I)  # layers of shine over a part, not the part

KXT, KXE, SHARED, SHARED_HEAD = 0x0654584B, 0x0645584B, 0x4454, 0x1800005C
FORMATS = {0: 1, 1: 1, 4: 3}  # a texture's kind: DXT1 or DXT5, as Pillow's "bcn" decoder numbers them


def items(b):
    """A level file's items by name: their place and size."""
    listed, count = struct.unpack_from("<II", b, 0)
    at, out = 0x20 + listed, {}
    for i in range(count):
        e = 0x20 + i * 14
        size = struct.unpack_from("<I", b, e)[0]
        out[b[e + 5:e + 13].decode("latin1")] = (at, size)
        at += size
    return out


def name_at(b, at):
    return b[at + 0x34:at + 0x54].split(b"\0")[0].decode("latin1")


def textures(b):
    """Every texture of a level file by its name, the first of each: RGBA."""
    out = {}
    for m in re.finditer(rb"KXT\x06", b):
        at = m.start()
        width, height, kind = struct.unpack_from("<3I", b, at + 12)
        name = name_at(b, at)
        if name in out or kind not in (0, 1, 4, 8) or not (4 <= width <= 4096 and 4 <= height <= 4096):
            continue
        frames = max(struct.unpack_from("<I", b, at + 0x24)[0], 1)
        texels = at + 0x54 + frames * 4
        if kind == 8:  # A8R8G8B8, the console's order of texels
            picture = np.frombuffer(b, "u1", width * height * 4, texels).reshape(-1, 4)
            y, x = np.mgrid[:height, :width]
            order = np.zeros((height, width), np.int64)
            bit, place = 0, 1
            while (1 << bit) < max(width, height):
                if (1 << bit) < width:
                    order |= (x >> bit & 1) * place
                    place <<= 1
                if (1 << bit) < height:
                    order |= (y >> bit & 1) * place
                    place <<= 1
                bit += 1
            out[name] = Image.fromarray(picture[order][..., [2, 1, 0, 3]].copy(), "RGBA")
        else:
            size = max(width // 4, 1) * max(height // 4, 1) * (8 if FORMATS[kind] == 1 else 16)
            out[name] = Image.frombytes("RGBA", (width, height), b[texels:texels + size], "bcn", FORMATS[kind])
    return out


class Mesh:
    """What retro_pictures.person draws: triangles, each one's texture places and texture."""

    def __init__(self, indices, uv, material, names):
        self.indices, self.uv, self.material, self.textures = indices, uv, material, names


def character(b, at, size):
    """An item's skinned mesh in its rest pose: its places and a Mesh."""
    uses, end = [], at + size
    while at < end:
        word = struct.unpack_from("<I", b, at)[0]
        if word == SHARED_HEAD and struct.unpack_from("<I", b, at + 4)[0] >> 16 == SHARED:
            uses.append(name_at(b, at + 4))
            at += 4
        elif word == KXT:
            uses.append(name_at(b, at))
            frame, frames = struct.unpack_from("<I", b, at + 8)[0], max(struct.unpack_from("<I", b, at + 0x24)[0], 1)
            at += (0x54 + frames * 4 + frames * frame + 3) & ~3
        elif word == KXE and struct.unpack_from("<I", b, at + 0x1C)[0]:
            break
        else:
            at += 4
    else:
        raise ValueError("no skinned mesh")
    count, index_count, group_count = struct.unpack_from("<3I", b, at + 8)
    vertices = np.frombuffer(b, np.float32, count * 8, at + 0x60).reshape(count, 8)
    places, uv = vertices[:, :3].astype(float), vertices[:, 5:7].astype(float)
    after = at + 0x60 + count * 32
    strip = np.frombuffer(b, "<u2", index_count + 1, after + 1).astype(np.int64)
    table = after + 2 + index_count * 2 + 4
    triangles, material, p = [], [], 1
    for g in range(group_count):
        slot, length = struct.unpack_from("<2I", b, table + 12 * g)
        slot &= 0xFFFF
        part = strip[p:p + length + 2]
        p += length + 2
        if slot >= len(uses) or SHINE.search(uses[slot]):
            continue
        for k in range(len(part) - 2):
            a, c, d = (int(v) for v in part[k:k + 3])
            if a != c and c != d and a != d and max(a, c, d) < count:
                triangles.append((a, c, d) if k % 2 == 0 else (c, a, d))
                material.append(slot)
    triangles = np.array(triangles, np.int64)
    return places, Mesh(triangles, uv[triangles], np.array(material), uses)


def person(places, mesh, load, size, head_top, wide):
    """retro_pictures.person for one mesh whose textures may be cut out: a texel under half covered is not drawn."""
    masks = {}

    def opaque(name, uv):  # at the triangle's middle
        if name not in masks:
            masks[name] = np.asarray(load(name).convert("RGBA"))[..., 3] >= 128
        mask = masks[name]
        u, v = uv.mean(0) % 1
        return mask[min(int(v * mask.shape[0]), mask.shape[0] - 1), min(int(u * mask.shape[1]), mask.shape[1] - 1)]

    kept = [i for i, (uv, slot) in enumerate(zip(mesh.uv, mesh.material)) if opaque(mesh.textures[slot], uv)]
    part = Mesh(mesh.indices[kept], mesh.uv[kept], mesh.material[kept], mesh.textures)
    return rp.person([(part, places)], load, size, head_top, wide)


def arms_down(places, shoulder):
    """The rest pose's arms, held out level, hanging at the sides: turned about the shoulders, the coat over them bending
    with them."""
    pivot_x, pivot_y, size, angle = shoulder
    top = places[:, 1].max()
    x, y, side = np.abs(places[:, 0]), places[:, 1] - top, np.sign(places[:, 0])
    share = np.clip((x - pivot_x + .055 * size) / (.13 * size), 0, 1)
    share = share * share * (3 - 2 * share) * np.clip((y - pivot_y + .11 * size) / (.10 * size), 0, 1)
    share = np.where(x > pivot_x + .075 * size, 1, share) * (y > pivot_y - .29 * size) * (y < pivot_y + .095 * size)  # not the hips, nor the head
    turn = -angle * share
    dx, dy = x - pivot_x, y - pivot_y
    out = places.copy()
    moved = share > 0
    out[:, 0] = np.where(moved, (pivot_x + dx * np.cos(turn) - dy * np.sin(turn)) * side, out[:, 0])
    out[:, 1] = np.where(moved, pivot_y + dx * np.sin(turn) + dy * np.cos(turn) + top, out[:, 1])
    return out


def portraits(places, mesh, load, card_behind, scope_behind, colour, least=rp.WIDE, scope_wide=rp.WIDE):
    """As retro_pictures.Portraits.make: the character list's picture and the bot page's."""
    top = places[:, 1].max()
    head = places[(places[:, 1] > top - .2) & (np.abs(places[:, 0]) < .16)]  # not the arms held out level
    wide = max(least, np.ptp(head[:, 0]) / rp.HEAD)
    colours, share = person(places, mesh, load, (128, 64), .02, wide)
    edge = np.zeros((64, 128))
    edge[2:62, 2:126] = 1
    card = (colours * share[..., None] + card_behind * (1 - share[..., None])) * edge[..., None]
    colours, share = person(places, mesh, load, (128, 128), .10, scope_wide)
    away = rp.from_middle()
    low = np.clip((np.mgrid[:128, :128][0] - 52) / 8, 0, 1)
    share = share * (1 - low * (1 - np.clip(rp.RADIUS + 1.5 - away, 0, 1)))
    glow = low * np.exp(-np.maximum(rp.RADIUS - away, 0) / 3.0) * .4  # the circle's light, in the team's colour
    colours = colours + (255 * (.3 + .7 * colour) - colours) * glow[..., None]
    return rp.picture(card), rp.picture(colours * share[..., None] + scope_behind * (1 - share[..., None]))


def from_archives(assets):
    """The level files by name, read from the game's archives as tools/famas/make_hands.py reads them."""
    sys.path.insert(0, str(HERE.parent / "famas"))
    import make_hands  # noqa: E402
    game_icons = make_hands.game_icons
    game_icons.CACHE = str(HERE.parent.parent / ".local" / "mission_skins")
    os.makedirs(game_icons.CACHE, exist_ok=True)
    game_icons.make_blob(os.path.join(assets, "default.xbe"))
    archives = make_hands.Archives(assets)
    return lambda name: archives.read(name)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("levels", nargs="?", help="a folder of level files already unpacked")
    ap.add_argument("out_folder", nargs="?")
    ap.add_argument("--assets", default=str(HERE.parent.parent / "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=str(HERE.parent.parent / "resources" / "xray"))
    ap.add_argument("--png", action="store_true", help="a PNG of each picture beside it, to look at")
    args = ap.parse_args()
    if args.levels:
        read_file = lambda name: (Path(args.levels) / name).read_bytes()  # noqa: E731
    else:
        read_file = from_archives(args.assets)
    out = Path(args.out_folder or args.out)
    out.mkdir(parents=True, exist_ok=True)
    menus = read_file(rp.MENUS)
    card_behind = rp.behind(menus, rp.CARDS, (128, 64))[..., None]
    scope_behind = rp.behind(menus, rp.SCOPES, (128, 128))[..., None]
    read = {}
    for name, level, item, colour, arms in SKINS:
        if level not in read:
            b = read_file(f"{level}.bin")
            read[level] = b, items(b), textures(b)
        b, listed, pictures = read[level]
        places, mesh = character(b, *listed[item])
        if arms:
            places = arms_down(places, arms)
        grey = Image.new("RGBA", (4, 4), (128, 128, 128, 255))
        black = Image.new("RGBA", (4, 4), (8, 8, 8, 255))  # what the level has no texture for: the crown of Kiko's head
        card, scope = portraits(places, mesh, lambda n: pictures.get(n, black if "black" in n.lower() else grey), card_behind * colour,
                                 scope_behind * colour, colour,
                                 CARD_WIDE.get(name, rp.WIDE), SCOPE_WIDE.get(name, rp.WIDE))
        rp.save(card, out / f"{name}.xrp")
        rp.save(scope, out / f"{name}_round.xrp")
        if args.png:
            card.save(out / f"{name}.png")
            scope.save(out / f"{name}_round.png")
        print(f"{name}: {out / name}.xrp and _round.xrp")


if __name__ == "__main__":
    main()
