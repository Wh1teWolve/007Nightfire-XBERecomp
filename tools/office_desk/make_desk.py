"""Makes the computers on the desks of Night Shift's offices (Phoenix Fire has the same): a flat monitor, a keyboard and a mouse
of our own, grey and dark, in place of the level's.

    python tools/office_desk/make_desk.py [--out FILE] [--work FOLDER] [--blender EXE]

It has Blender model them and bake their pictures (model.py, keys.py), and writes src/data/office_desk.pcg, which the build
copies beside the exe as models/office_desk.pcg (src/game/office_desk.cpp reads it): the meshes of the monitor, the keyboard,
the mouse and each way a cord lies, then the grey ones' picture and the dark ones'. Where each desk's are is in
src/game/office_desk.inc, read off the levels' files.

A piece lies as model.py has it, but in the game's axes: x to the right of who sits there, y up from the desk, z towards them."""
import argparse
import importlib.util
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.dont_write_bytecode = True
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "chart_table"), os.path.join(REPO, "tools", "holo_table")]
import keys  # noqa: E402

spec = importlib.util.spec_from_file_location("holo_make", os.path.join(REPO, "tools", "holo_table", "make_table.py"))
holo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(holo)
record = holo.ct.record

FOOT = 24  # rows at the picture's foot that are the cords'
CORD = {"grey": .13, "dark": .05}  # how light, of 1
THICK, SIDES = .0024, 6
# the ways of the level's drawn cords, from the mouse's tail: to the right of the mouse as it points, and away
WAYS = [
    [(-0.006, -0.003), (-0.037, 0.035), (-0.077, 0.068), (-0.112, 0.107), (-0.128, 0.157), (-0.141, 0.206), (-0.19, 0.224),
     (-0.228, 0.258), (-0.264, 0.291), (-0.315, 0.302), (-0.352, 0.337), (-0.386, 0.375), (-0.406, 0.391)],
    [(-0.006, -0.003), (-0.017, 0.016), (-0.039, 0.037), (-0.066, 0.059), (-0.092, 0.08), (-0.112, 0.107), (-0.124, 0.139),
     (-0.131, 0.173), (-0.14, 0.204), (-0.17, 0.217), (-0.201, 0.231), (-0.224, 0.254), (-0.231, 0.268)],
    [(-0.004, 0.003), (-0.031, 0.045), (-0.069, 0.084), (-0.085, 0.135), (-0.084, 0.189), (-0.118, 0.222), (-0.167, 0.244),
     (-0.197, 0.286), (-0.247, 0.305), (-0.301, 0.311), (-0.342, 0.344), (-0.382, 0.378), (-0.406, 0.391)],
]
WAYS += [[(-x, y) for x, y in WAYS[0]], [(-x, y) for x, y in WAYS[2]]]  # some desks are left-handed


def cord(way):
    """A tube on the desk, from what it comes out of at the tail."""
    start = [(0, .009, .0090), (0, .016, .0076)]
    q = np.array([(0, .016)] + [p for p in way if math.hypot(*p) > .036], float)
    for _ in range(2):
        q[1:-1] = (q[:-2] + 2 * q[1:-1] + q[2:]) / 4
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))]
    t = np.linspace(0, far[-1], round(far[-1] / .021) + 1)[1:]
    flat = np.c_[np.interp(t, far, q[:, 0]), np.interp(t, far, q[:, 1])]
    way = np.array(start + [(x, y, THICK + (.0022 if i == 0 else 0)) for i, (x, y) in enumerate(flat)])
    p, n, uv = [], [], []
    rings = []
    for i, at in enumerate(way):
        ahead = way[min(i + 1, len(way) - 1)] - way[max(i - 1, 0)]
        ahead /= np.linalg.norm(ahead)
        side = np.cross(ahead, (0, 0, 1))
        side /= np.linalg.norm(side)
        up = np.cross(side, ahead)
        turns = [2 * math.pi * k / SIDES for k in range(SIDES)]
        out = np.array([math.cos(a) * side + math.sin(a) * up for a in turns])
        rings.append((at + out * THICK, out))
    place = lambda out: ((8 + 40 * (out[0] + 1)) / holo.SIZE, 1 - (FOOT / 2 + out[2] * (FOOT / 2 - 4)) / holo.SIZE)
    for (a, na), (b, nb) in zip(rings, rings[1:]):
        for k in range(SIDES):
            j = (k + 1) % SIDES
            for tri in (((a, na, k), (b, nb, j), (b, nb, k)), ((a, na, k), (a, na, j), (b, nb, j))):
                p.append([r[c] for r, _, c in tri]), n.append([m[c] for _, m, c in tri]), uv.append([place(m[c]) for _, m, c in tri])
    p, n, uv = map(np.array, (p, n, uv))
    out = np.einsum("ij,ij->i", np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), n.mean(1)) < 0
    for v in (p, n, uv):
        v[out] = v[out][:, ::-1]
    return p, n, uv


def mesh(p, n, uv):
    """As the game has them: its axes, and no picture yet."""
    turn = lambda v: np.stack([v[..., 0], v[..., 2], -v[..., 1]], -1)
    data, count = record(turn(p), turn(n), uv, np.full(p.shape, 128.0), Image.new("RGB", (4, 4)))
    size = struct.unpack_from("<I", data)[0]
    print(len(p), "triangles,", count, "vertices,", size, "bytes")
    return data[:4 + size]


def picture(path, light):
    px = np.asarray(Image.open(path).convert("RGB")).astype(float)
    up = np.linspace(1, 0, FOOT)[:, None, None]  # the cord's top, and its underside
    tone = light * (.35 + .75 * up)
    px[-FOOT:] = 255 * np.where(tone < .0031308, 12.92 * tone, 1.055 * tone ** (1 / 2.4) - .055)
    image = Image.fromarray(np.clip(np.rint(px), 0, 255).astype(np.uint8))
    levels = holo.ct.fine_dxt1.levels(image)
    return struct.pack("<3I", *image.size, len(levels)) + levels


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data", "office_desk.pcg"))
    ap.add_argument("--work", help="a folder to keep the models and pictures in; with them there Blender is not run")
    ap.add_argument("--blender", default=shutil.which("blender") or r"C:\Program Files\Blender Foundation\Blender 5.2\blender.exe")
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as spare:
        work = os.path.abspath(args.work or spare)
        os.makedirs(work, exist_ok=True)
        if not all(os.path.exists(os.path.join(work, name)) for name in ("desk.npz", "grey.png", "dark.png")):
            letters = os.path.join(work, "legends.png")
            keys.legends(letters)
            subprocess.run([args.blender, "-b", "--python-use-system-env", "-P", os.path.join(HERE, "model.py"), "--", work, letters], check=True)
        parts = np.load(os.path.join(work, "desk.npz"))
        data = b"ODK1"
        for name in ("monitor", "keyboard", "mouse"):
            data += mesh(*(parts[f"{name}_{k}"] for k in "pnu"))
        for way in WAYS:
            data += mesh(*cord(way))
        for colour, light in CORD.items():
            data += picture(os.path.join(work, colour + ".png"), light)
    with open(args.out, "wb") as f:
        f.write(data)
    print(args.out, len(data), "bytes")


if __name__ == "__main__":
    main()
