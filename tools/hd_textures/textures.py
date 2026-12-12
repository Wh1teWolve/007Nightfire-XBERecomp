"""Finds the textures in your copy of the game and names each the way the runtime's texture packs do."""
import glob
import os
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
CACHE = os.path.join(REPO, ".local", "hd_textures")
sys.path.insert(0, os.path.join(REPO, "tools", "wheel_icons", "game"))
import game_icons  # noqa: E402  (its unpacker)

# the console's formats: id, name, bytes a 4x4 block or 0, bytes a texel
A8R8G8B8, P8, DXT1, DXT3, DXT5 = 0x06, 0x0B, 0x0C, 0x0E, 0x0F
NAMES = {A8R8G8B8: "A8R8G8B8", P8: "P8", DXT1: "DXT1", DXT3: "DXT3", DXT5: "DXT5"}
BLOCK = {DXT1: 8, DXT3: 16, DXT5: 16}
TEXEL = {A8R8G8B8: 4, P8: 1}
PALETTE_BYTES = 1024

# a texture in the on foot game's files: "KXT" 6, id, size, width, height, kind, mipmaps ... name at 52, texels at 88
KXT = re.compile(b"KXT\x06")
KXT_NAME = 52
KXT_TEXELS = 88
KXT_FORMATS = {0: DXT1, 1: DXT1, 4: DXT5, 8: A8R8G8B8}
WORLD = 0xFFFFFFFF  # the id of one no 2D picture uses

# a picture in the driving game's "SHPX" sets: kind (byte), size to the next part (24 bits), width, height; texels at 16
SHPX_FORMATS = {96: DXT1, 97: DXT3, 123: P8, 125: A8R8G8B8}
SHPX_TEXELS = 16
MAX_SHAPES = 5000


class Texture:
    def __init__(self, fmt, width, height, texels, palette, name, flat, driving):
        self.fmt, self.width, self.height = fmt, width, height
        self.texels, self.palette, self.name = texels, palette, name
        self.flat, self.driving = flat, driving  # flat: a 2D picture, of a menu or the HUD
        self.key = key_of(fmt, width, height, texels, palette)

    @property
    def stem(self):
        return f"{self.width}x{self.height}_{self.key:016x}_{NAMES[self.fmt]}"


# --- the runtime's key: gpu::Hash over the shape, level 0 and the palette --------------------------------------------

MASK = (1 << 64) - 1
K0, K1 = 0x9E3779B97F4A7C15, 0xE7037ED1A0B428DB
START = 1469598103934665603


def mix(a, b):
    r = a * b
    return (r ^ (r >> 64)) & MASK


def hash64(b, h):
    n = len(b)
    seed = h ^ K0
    whole = n & ~15
    for x, y in struct.iter_unpack("<QQ", b[:whole]):
        r = (x ^ K1) * (y ^ seed)
        seed = (r ^ (r >> 64)) & MASK
    rest = n - whole
    if rest >= 8:
        x, = struct.unpack_from("<Q", b, whole)
        y, = struct.unpack_from("<Q", b, n - 8)
        seed = mix(x ^ K1, y ^ seed ^ rest)
    elif rest:
        seed = mix(int.from_bytes(b[whole:], "little") ^ K1, seed ^ rest)
    return mix(seed ^ K0, n ^ K1)


def key_of(fmt, width, height, texels, palette):
    k = hash64(texels, hash64(struct.pack("<3I", fmt, width, height), START))
    if palette:
        k = hash64(palette, k)
    return k or 1


def level_bytes(fmt, width, height):
    if fmt in BLOCK:
        return max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * BLOCK[fmt]
    return width * height * TEXEL[fmt]


# --- pictures ---------------------------------------------------------------------------------------------------------

def unswizzled(width, height):
    """The place of each texel in the console's order: x and y bits in turn, the longer side's last ones alone."""
    xs, ys = np.zeros(width, np.int64), np.zeros(height, np.int64)
    bit, at = 0, 1
    while (1 << bit) < max(width, height):
        if (1 << bit) < width:
            xs |= ((np.arange(width) >> bit) & 1) * at
            at <<= 1
        if (1 << bit) < height:
            ys |= ((np.arange(height) >> bit) & 1) * at
            at <<= 1
        bit += 1
    return ys[:, None] | xs[None, :]


def picture(t):
    """RGBA bytes, height x width x 4."""
    if t.fmt in BLOCK:
        kind = {DXT1: 1, DXT3: 2, DXT5: 3}[t.fmt]
        w, h = max(t.width, 4), max(t.height, 4)
        image = Image.frombytes("RGBA", (w, h), t.texels, "bcn", kind)
        return np.array(image)[:t.height, :t.width]
    order = unswizzled(t.width, t.height)
    if t.fmt == P8:
        colours = np.frombuffer(t.palette, np.uint8).reshape(256, 4)
        bgra = colours[np.frombuffer(t.texels, np.uint8)[order]]
    else:
        bgra = np.frombuffer(t.texels, np.uint8).reshape(-1, 4)[order]
    return bgra[..., [2, 1, 0, 3]].copy()


# --- on foot ----------------------------------------------------------------------------------------------------------

def power_of_two(v):
    return 4 <= v <= 4096 and v & (v - 1) == 0


def in_file(b):
    for m in KXT.finditer(b):
        at = m.start()
        if at + KXT_TEXELS > len(b):
            continue
        _, ident, _, width, height, kind = struct.unpack_from("<6I", b, at)
        if kind not in KXT_FORMATS or not power_of_two(width) or not power_of_two(height):
            continue
        fmt = KXT_FORMATS[kind]
        texels = b[at + KXT_TEXELS:at + KXT_TEXELS + level_bytes(fmt, width, height)]
        if len(texels) < level_bytes(fmt, width, height):
            continue
        name = b[at + KXT_NAME:at + KXT_TEXELS].split(b"\0")[0].decode("latin1")
        yield fmt, width, height, texels, None, name, ident != WORLD, False


def unpacked(archive, exe):
    """Each file in an archive, unpacked by the game's own code."""
    lines = []
    with open(archive, "rb") as f:
        at = 0
        while head := f.read(0x800):
            if head[:4] == b"KXC\x04" and head[8:11] == b"EDL":
                lines.append(f"{archive} {at} {os.path.join(CACHE, '%08x.bin' % at)}\n")
            at += 0x800
    listing = os.path.join(CACHE, "list.txt")
    open(listing, "w").writelines(lines)
    out = subprocess.run([exe, CACHE, listing], capture_output=True, text=True, check=True).stdout
    for line in out.splitlines():
        path = line.split()[0]
        with open(path, "rb") as f:
            b = f.read()
        os.remove(path)
        yield b


def on_foot(assets, maps):
    os.makedirs(CACHE, exist_ok=True)
    game_icons.CACHE = CACHE
    game_icons.make_blob(os.path.join(assets, "default.xbe"))
    exe = game_icons.build_unpacker()
    for archive in sorted(glob.glob(os.path.join(assets, "eurocom", "filesys.d[0-9][0-9]"))):
        print("reading", os.path.basename(archive), flush=True)
        for b in unpacked(archive, exe):
            yield from in_file(b)
    for path in sorted(glob.glob(os.path.join(maps, "*.bin"))) if maps else []:
        with open(path, "rb") as f:
            yield from in_file(f.read())


# --- driving ----------------------------------------------------------------------------------------------------------

def refpack(b):
    """Unpacks EA's "RefPack" (10 FB): copies of what came before and bytes as they are."""
    at = 5 + (3 if b[0] & 1 else 0)
    size = int.from_bytes(b[2:5], "big")
    out = bytearray()
    while True:
        c = b[at]
        copy = 0
        if c < 0x80:
            plain, copy = c & 3, ((c & 0x1C) >> 2) + 3
            back = ((c & 0x60) << 3) + b[at + 1] + 1
            at += 2
        elif c < 0xC0:
            plain, copy = b[at + 1] >> 6, (c & 0x3F) + 4
            back = ((b[at + 1] & 0x3F) << 8) + b[at + 2] + 1
            at += 3
        elif c < 0xE0:
            plain, copy = c & 3, ((c & 0x0C) << 6) + b[at + 3] + 5
            back = ((c & 0x10) << 12) + (b[at + 1] << 8) + b[at + 2] + 1
            at += 4
        else:
            plain = ((c & 0x1F) << 2) + 4 if c < 0xFC else c & 3
            at += 1
        out += b[at:at + plain]
        at += plain
        if c >= 0xFC:
            break
        if copy:
            start = len(out) - back
            if back >= copy:
                out += out[start:start + copy]
            else:  # it runs into itself: the last bytes again and again
                out += (out[start:] * (copy // back + 1))[:copy]
    if len(out) != size:
        raise ValueError("a packed file did not unpack to its size")
    return bytes(out)


def in_viv(path):
    with open(path, "rb") as f:
        b = f.read()
    count, = struct.unpack_from(">I", b, 8)
    at = 16
    for _ in range(count):
        start, size = struct.unpack_from(">II", b, at)
        at = b.index(0, at + 8) + 1
        data = b[start:start + size]
        yield refpack(data) if data[:2] == b"\x10\xfb" else data


def palette_after(d, at):
    """The 256 colours that follow a picture in its set."""
    for _ in range(6):
        step = struct.unpack_from("<I", d, at)[0] >> 8
        if not step:
            return None
        at += step
        if d[at] & 0xF0 == 0x20:
            return d[at + 16:at + 16 + PALETTE_BYTES].ljust(PALETTE_BYTES, b"\0")
    return None


def in_set(d, start):
    count, = struct.unpack_from("<I", d, start + 8)
    for i in range(count if count < MAX_SHAPES else 0):
        tag, offset = struct.unpack_from("<4sI", d, start + 16 + 8 * i)
        at = start + offset
        if at + SHPX_TEXELS > len(d):
            continue
        kind, width, height = struct.unpack_from("<IHH", d, at)
        fmt = SHPX_FORMATS.get(kind & 0xFF)
        if not fmt or not width or not height:
            continue
        palette = palette_after(d, at) if fmt == P8 else None
        texels = d[at + SHPX_TEXELS:at + SHPX_TEXELS + level_bytes(fmt, width, height)]
        if len(texels) == level_bytes(fmt, width, height) and (palette or fmt != P8):
            yield fmt, width, height, texels, palette, tag.decode("latin1"), False, True


def driving(assets):
    for path in sorted(glob.glob(os.path.join(assets, "driving", "*.viv"))):
        print("reading", os.path.basename(path), flush=True)
        for d in in_viv(path):
            at = d.find(b"SHPX")
            while at >= 0:
                yield from in_set(d, at)
                at = d.find(b"SHPX", at + 4)


def once(found):
    """Each different picture once for each use."""
    seen = set()
    for parts in found:
        what = parts[:5] + parts[6:]
        if what not in seen:
            seen.add(what)
            yield Texture(*parts)
