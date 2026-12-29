"""Spoken lines that only the PC version has, from your own copy of it, for src/game/pc_lines.cpp.

    python tools/pc_lines/make_pc_lines.py "<the PC disc: its .iso, drive or folder>" [--out DIR]

Writes DIR/xray/pc_lines.snd (DIR: out/build/release): "PCL1", a count and for each line, in the order of game::PcLine:
its rate, its size and the console's ADPCM. The recordings are the game's: they stay out of git, and only your own build
has them. The PC keeps speech that moves a mouth in .lwv files: WAVs with the words and mouth shapes after the sound.
"""
import argparse
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
sys.path[:0] = [os.path.join(TOOLS, "xray"), os.path.join(TOOLS, "retrowars")]
import make_xray  # noqa: E402
from retro_gun_sounds import encode  # noqa: E402

LINES = (
    [f"sound/kiko/kiko_greet{n}" for n in (6, 7, 3)]
    + [f"sound/mayhew/mayhew_scolding_{n}" for n in (1, 2, 3, 6, 8, 9, 11, 13)]
    + [f"sound/waiter/waiter_offer{n}" for n in (1, 2, 4)]
)


def samples(data):
    """A mono WAV's samples, -1 to 1, and its rate."""
    at, rate, bits, sound = 12, 0, 0, b""
    while at + 8 <= len(data):
        kind, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        body = data[at + 8:at + 8 + size]
        if kind == b"fmt ":
            channels, rate, bits = *struct.unpack_from("<HI", body, 2), struct.unpack_from("<H", body, 14)[0]
            if channels != 1 or bits not in (8, 16):
                sys.exit("a line that is not mono, 8 or 16 bits")
        elif kind == b"data":
            sound = body
        at += 8 + size + (size & 1)
    if bits == 16:
        return np.frombuffer(sound[:len(sound) & ~1], "<i2") / 32768, rate
    return (np.frombuffer(sound, np.uint8).astype(float) - 128) / 128, rate


def without_silence(x, rate):
    """The line from just before its first sound to just after its last."""
    loud = np.flatnonzero(np.abs(x) > 0.02)
    if not len(loud):
        return x
    before, after = int(rate * 0.04), int(rate * 0.12)
    return x[max(0, loud[0] - before):loud[-1] + after]


def make(source, out):
    f, start = make_xray.open_archive(source)
    files = make_xray.archive_files(f, start)
    packed = bytearray(b"PCL1" + struct.pack("<I", len(LINES)))
    for name in LINES:
        x, rate = samples(make_xray.read_file(f, files[name + ".lwv"]))
        data = encode(without_silence(x, rate))
        packed += struct.pack("<II", rate, len(data)) + data
    os.makedirs(os.path.join(out, "xray"), exist_ok=True)
    path = os.path.join(out, "xray", "pc_lines.snd")
    with open(path + ".part", "wb") as to:
        to.write(packed)
    os.replace(path + ".part", path)
    print(f"{path}: {len(LINES)} lines, {len(packed)} bytes")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("source")
    ap.add_argument("--out", default=os.path.join(make_xray.REPO, "out", "build", "release"))
    a = ap.parse_args()
    make(a.source, a.out)
