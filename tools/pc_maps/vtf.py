"""Pictures and materials of Valve's Source engine, out of a level's own pack and, if they are installed, the games' archives."""
import glob
import io
import os
import re
import struct
import zipfile
import numpy as np
from PIL import Image

DXT = {13: b"DXT1", 14: b"DXT3", 15: b"DXT5", 20: b"DXT1"}
PLAIN = {0: "RGBA", 1: "ABGR", 2: "RGB", 3: "BGR", 5: "L", 12: "BGRA", 16: "BGRX"}


def size_of(kind, w, h):
    if kind in DXT:
        return max(w + 3, 4) // 4 * (max(h + 3, 4) // 4) * (8 if DXT[kind] == b"DXT1" else 16)
    return w * h * len(PLAIN[kind])


def picture(b, most=256):
    """A .vtf as a picture no larger than that, None for a kind not known."""
    if b[:4] != b"VTF\0":
        return None
    minor, head = struct.unpack_from("<2I", b, 8)
    w, h = struct.unpack_from("<2H", b, 16)
    frames, = struct.unpack_from("<H", b, 24)
    flags, = struct.unpack_from("<I", b, 20)
    kind, levels, low, lw, lh = struct.unpack_from("<IBIBB", b, 52)
    if kind not in DXT and kind not in PLAIN:
        return None
    at = head + (size_of(low, lw, lh) if low in DXT and lw else 0)
    if minor >= 3:
        count, = struct.unpack_from("<I", b, 68)
        for i in range(count):
            tag = b[80 + 8 * i:83 + 8 * i]
            if tag == b"\x30\0\0":
                at, = struct.unpack_from("<I", b, 84 + 8 * i)
    sides = 1 if not flags & 0x4000 else 6
    want = 0
    while want < levels - 1 and max(w >> want, h >> want) > most:
        want += 1
    for k in range(levels - 1, want, -1):
        at += size_of(kind, max(w >> k, 1), max(h >> k, 1)) * max(frames, 1) * sides
    w, h = max(w >> want, 1), max(h >> want, 1)
    data = b[at:at + size_of(kind, w, h)]
    if kind in DXT:
        dds = struct.pack("<4s7I44x2I4s5I4I4x", b"DDS ", 124, 0x81007, h, w, len(data), 0, 0, 32, 4, DXT[kind], 0, 0, 0, 0, 0, 0x1000, 0, 0, 0)
        im = Image.open(io.BytesIO(dds + data))
        im.load()
        return im.convert("RGBA")
    a = np.frombuffer(data, np.uint8).reshape(h, w, -1)
    order = {0: [0, 1, 2, 3], 1: [3, 2, 1, 0], 2: [0, 1, 2], 3: [2, 1, 0], 5: [0, 0, 0], 12: [2, 1, 0, 3], 16: [2, 1, 0]}[kind]
    return Image.fromarray(a[..., order].copy()).convert("RGBA")


class Archive:
    """A game's .vpk archive."""

    def __init__(self, path):
        self.base, self.files = path[:-len("_dir.vpk")], {}
        b = open(path, "rb").read()
        magic, version, tree = struct.unpack_from("<3I", b)
        if magic != 0x55aa1234:
            return
        at = self.inner = 12 if version == 1 else 28
        self.inner += tree
        self.dir = path

        def word():
            nonlocal at
            end = b.index(b"\0", at)
            s = b[at:end].decode("latin1")
            at = end + 1
            return s
        while ending := word():
            while folder := word():
                while name := word():
                    _, small, part, start, size = struct.unpack_from("<IHHII", b, at)
                    at += 18
                    self.files[((folder + "/" if folder != " " else "") + name + "." + ending).lower()] = (part, start, size, b[at:at + small])
                    at += small

    def read(self, name):
        part, start, size, small = self.files[name]
        if not size:
            return small
        with open(self.dir if part == 0x7fff else f"{self.base}_{part:03}.vpk", "rb") as f:
            f.seek(start + (self.inner if part == 0x7fff else 0))
            return small + f.read(size)


def libraries():
    """The folders Steam keeps games in."""
    out = []
    for base in (r"C:\Program Files (x86)\Steam", r"C:\Program Files\Steam"):
        listing = os.path.join(base, "steamapps", "libraryfolders.vdf")
        if os.path.exists(listing):
            out += re.findall(r'"path"\s+"([^"]+)"', open(listing, encoding="utf-8", errors="replace").read())
    return [os.path.join(p.replace("\\\\", "\\"), "steamapps", "common") for p in out]


def archives(newer):
    """The archives of the installed games a Counter-Strike map may take from. newer: CS:GO's first."""
    out = []
    for mod in ("csgo", "cstrike", "hl2") if newer else ("cstrike", "hl2", "csgo"):
        for lib in libraries():
            out += [p for p in sorted(glob.glob(os.path.join(glob.escape(lib), "*", mod, "*_dir.vpk"))) if not re.search("sound|lang|_[a-z]+ese_|audio", os.path.basename(p))]
    return out


class Files:
    """What a level can use, by name: its own pack first."""

    def __init__(self, pack, folder=None, newer=False):
        self.zip = zipfile.ZipFile(io.BytesIO(pack)) if pack[:2] == b"PK" else None
        self.own = {n.replace("\\", "/").lower(): n for n in self.zip.namelist()} if self.zip else {}
        self.folder = folder
        self.games = [Archive(p) for p in archives(newer)]

    def read(self, name):
        name = re.sub("/+", "/", name.replace("\\", "/").lower())
        if name in self.own:
            return self.zip.read(self.own[name])
        if self.folder and ".." not in name and ":" not in name and os.path.isfile(os.path.join(self.folder, name)):
            return open(os.path.join(self.folder, name), "rb").read()
        return next((g.read(name) for g in self.games if name in g.files), None)

    def material(self, name, deep=0):
        """What a .vmt says: its shader and the keys, small letters all."""
        b = self.read("materials/" + name + ".vmt")
        if b is None:
            return None
        text = re.sub(r"//[^\n]*", "", b.decode("latin1"))
        shader = re.match(r'\s*"?([^"\s{]+)', text)
        keys = {k.lower(): v.strip().lower().replace("\\", "/") for k, v in re.findall(r'"?([$%\w]+)"?[ \t]+"?([^"\n{}]+?)"?[ \t]*(?:\r?\n|$|\})', text)}
        said = dict(keys, shader=shader[1].lower() if shader else "")
        if said["shader"] == "patch" and deep < 4 and "include" in keys:
            under = self.material(re.sub(r"^materials/|\.vmt$", "", keys["include"]), deep + 1) or {}
            said = {**said, **under, **{k: v for k, v in keys.items() if k.startswith("$")}}
        return said

    def texture(self, name):
        b = self.read("materials/" + re.sub(r"\.vtf$", "", name) + ".vtf")
        return picture(b) if b else None
