"""Makes the x-ray glasses' textures from your own copy of the PC version.

    python tools/xray/make_xray.py "<path to the PC disc image .iso, or its Nightfire\\bond\\assets.007>" [--out DIR]

The PC version's x-ray view shows some characters' underwear: textures of their own that its models switch to. Where
a PC character has the console's art (its texture the same picture), its underwear texture fits the console model as
it is. This reads those from the PC data, packs them as the console's DXT1, and writes them to
resources/xray/<console texture>.xry, where nightfire.exe looks for them. They are the game's art: they stay
out of git, and only your own build has them.
"""
import argparse
import io
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))

# console texture: the PC's x-ray texture for it
SWAPS = {
    "Kikodress2": "models/textures/Kikodress_underwear.png",  # Kiko's party dress (Paris, the castle)
    "lowerdress": "models/textures/Kikolowerdress_underwear.png",
    "AluraCombat_torso": "models/textures/Alura_underwear_torso.PNG",  # Alura's combat outfit
    "AluraCombat_arms_legs": "models/textures/Alura_underwear_legs.PNG",
}

ARCHIVE = "NIGHTFIRE/BOND/ASSETS.007"


# --- the PC disc ------------------------------------------------------------------------------------------------------

def iso_file(f, want):
    """A file's (offset, size) in an ISO 9660 image, by its path."""
    f.seek(16 * 2048)
    pvd = f.read(2048)
    if pvd[1:6] != b"CD001":
        sys.exit("not an ISO 9660 disc image")
    root = pvd[156:156 + 34]
    lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
    for part in want.split("/"):
        f.seek(lba * 2048)
        data = f.read(size)
        at, found = 0, None
        while at < len(data):
            n = data[at]
            if n == 0:
                at = (at // 2048 + 1) * 2048
                continue
            name = data[at + 33:at + 33 + data[at + 32]].decode("latin1").split(";")[0].upper()
            if name == part:
                found = (struct.unpack_from("<I", data, at + 2)[0], struct.unpack_from("<I", data, at + 10)[0])
                break
            at += n
        if not found:
            sys.exit(f"{want} is not on this disc")
        lba, size = found
    return lba * 2048, size


def open_archive(source):
    """The PC's assets.007, open, and where it starts in it: from its disc image, its drive or folder, or itself."""
    if os.path.isdir(source):
        there = [os.path.join(source, *parts, "assets.007") for parts in (("Nightfire", "bond"), ("bond",), ())]
        source = next((p for p in there if os.path.exists(p)), None) or sys.exit("no Nightfire\\bond\\assets.007 in that folder")
    f = open(source, "rb")
    return f, iso_file(f, ARCHIVE)[0] if source.lower().endswith(".iso") else 0


def archive_files(f, start):
    """The PC's assets.007: a tree of folders, each its files (zlib packed or stored), the data after the tree."""
    f.seek(start)
    head = f.read(8 << 20)
    p = 8
    files = []

    def name():
        nonlocal p
        n = struct.unpack_from("<I", head, p)[0]
        s = head[p + 4:p + 4 + n].decode("latin1")
        p += 4 + n
        return s

    def folder(path):
        nonlocal p
        here = path + name() + "/"
        subs = struct.unpack_from("<I", head, p)[0]
        p += 8
        while struct.unpack_from("<I", head, p)[0]:
            fn = name()
            packed, size, stored = head[p], *struct.unpack_from("<II", head, p + 1)
            p += 9
            files.append((here + fn, packed, size, stored))
        p += 4
        for _ in range(subs):
            folder(here)

    folder("")
    out, at = {}, start + p
    for path, packed, size, stored in files:
        out[path.split("/", 1)[1].lower()] = (at, packed, size, stored)
        at += stored
    return out


def read_file(f, entry):
    at, packed, size, stored = entry
    f.seek(at)
    data = f.read(stored)
    return zlib.decompress(data) if packed else data


# --- DXT1 -------------------------------------------------------------------------------------------------------------

def to565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.int32)
    return ((c[..., 0] * 31 + 127) // 255 << 11) | ((c[..., 1] * 63 + 127) // 255 << 5) | ((c[..., 2] * 31 + 127) // 255)


def from565(v):
    return np.stack([(v >> 11 & 31) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31], -1)


def dxt1(rgb):
    """An RGB image (h, w, 3) as DXT1 blocks, the ends of each block's colours along their main direction."""
    h, w, _ = rgb.shape
    bh, bw = max(h // 4, 1), max(w // 4, 1)
    if h < 4 or w < 4:
        rgb = np.pad(rgb, ((0, max(0, 4 - h)), (0, max(0, 4 - w)), (0, 0)), mode="edge")
    px = rgb[:bh * 4, :bw * 4].astype(np.float64).reshape(bh, 4, bw, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)
    mean = px.mean(1, keepdims=True)
    d = px - mean
    cov = np.einsum("nki,nkj->nij", d, d)
    axis = np.ones((len(px), 3))
    for _ in range(8):  # power iteration
        axis = np.einsum("nij,nj->ni", cov, axis)
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-9
    t = np.einsum("nki,ni->nk", d, axis)
    lo = mean[:, 0] + axis * t.min(1, keepdims=True)
    hi = mean[:, 0] + axis * t.max(1, keepdims=True)
    c0, c1 = to565(hi), to565(lo)
    swap = c0 < c1
    c0[swap], c1[swap] = c1[swap], c0[swap]
    a, b = from565(c0), from565(c1)
    pal = np.stack([a, b, (2 * a + b) / 3, (a + 2 * b) / 3], 1)  # (n, 4, 3)
    dist = ((px[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)
    idx = dist.argmin(-1)
    same = c0 == c1
    idx[same] = 0
    bits = (idx.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    out = np.zeros(len(px), dtype=[("c0", "<u2"), ("c1", "<u2"), ("i", "<u4")])
    out["c0"], out["c1"], out["i"] = c0, c1, bits
    return out.tobytes()


def levels(img):
    """DXT1 of every level, the picture's own size down to 1x1."""
    data = b""
    w, h = img.size
    while True:
        data += dxt1(np.asarray(img.convert("RGB")))
        if w == 1 and h == 1:
            return data
        w, h = max(w // 2, 1), max(h // 2, 1)
        img = img.resize((w, h), Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source", help="the PC disc image (.iso), or its assets.007")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "xray"))
    args = ap.parse_args()
    with open(args.source, "rb") as f:
        start = iso_file(f, ARCHIVE)[0] if args.source.lower().endswith(".iso") else 0
        files = archive_files(f, start)
        os.makedirs(args.out, exist_ok=True)
        for console, pc in SWAPS.items():
            entry = files.get(pc.lower())
            if not entry:
                print("not in this PC data:", pc)
                continue
            img = Image.open(io.BytesIO(read_file(f, entry)))
            with open(os.path.join(args.out, console + ".xry"), "wb") as o:
                o.write(b"XRY1" + struct.pack("<II", *img.size) + levels(img))
            print(f"{console}: {os.path.basename(pc)} {img.size[0]}x{img.size[1]}")
    print("written to", args.out)


if __name__ == "__main__":
    main()
