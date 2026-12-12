"""Fails when a file in git looks like it is the game's, or a font's: python tools/check_repo.py"""
import os
import subprocess
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
ENDINGS = (".xbe", ".iso", ".007", ".bin", ".nav", ".vis", ".otf", ".ttf", ".ico", ".dds", ".wav", ".snd", ".xmv", ".bik",
           ".xry", ".xrm", ".xrp", ".pcg", ".mdl", ".bsp", ".wpt", ".exe", ".dll")
STARTS = (b"XBEH", b"KXC\x04", b"KXE\x06", b"KXT\x06", b"XRM2", b"XRY1", b"XRP1", b"PCG3", b"PCS1", b"NFPM", b"NFRV", b"RIFF",
          b"DDS ", b"OTTO", b"\0\1\0\0\0", b"MZ")
LARGEST = 2 << 20

bad = []
for name in subprocess.run(["git", "ls-files", "-z"], cwd=REPO, capture_output=True, text=True, check=True).stdout.split("\0"):
    path = os.path.join(REPO, name)
    if not name or not os.path.isfile(path):
        continue
    with open(path, "rb") as f:
        start = f.read(8)
    if name.lower().endswith(ENDINGS) or start.startswith(STARTS) or os.path.getsize(path) > LARGEST:
        bad.append(name)
for name in bad:
    print("should not be in git:", name)
sys.exit(bool(bad))
