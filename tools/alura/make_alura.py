"""Alura's multiplayer model rounded, each triangle but her face's cut into sixteen, out of the console's own mesh. She keeps her pictures,
the HD textures' where they are there, and her face.

    python tools/alura/make_alura.py [--assets DIR] [--out DIR]

Reads the multiplayer level from the game's archives in the assets folder and writes alura.rounded.xrm to OUT, the game's xray
folder. The game evens the skin out in each pose as it draws her (src/game/even_skin.cpp), with what the file's last part says.
It holds the game's art: it stays out of git, and only your own copy has it."""
import argparse
import os
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
sys.path[:0] = [str(HERE), str(TOOLS / "pc_content"), str(TOOLS / "mission_skins"), str(TOOLS / "hd_textures")]
import characters  # noqa: E402
import form  # noqa: E402
import models  # noqa: E402
import rounding  # noqa: E402
import shares  # noqa: E402
from mission_pictures import from_archives  # noqa: E402
from surface import Console, ramp, welded  # noqa: E402

MADE_AS = 1  # goes up when she is made otherwise, so the setup makes her again

LEVEL, MESH = "07000026.bin", 0x200089C
USE = 11  # kRounded in src/game/xray.cpp


def joined(strips):
    out = []
    for s in strips:
        if out:  # empty triangles between two, and the next on an even place
            out += [out[-1]] + ([s[0]] if len(out) % 2 else []) + [s[0]]
        out += s
    return out


def evening(places, triangles):
    """The part "EVEN", as Skin::Read has it: how many places and triangles; each vertex's place; how much each place is evened out
    and how much relaxed where it is squeezed; the triangles."""
    where, first = welded(places)
    x, y, _ = places[first].T
    across = np.abs(x)
    much = (1 - ramp(0.46, 0.50, y)) * (1 - ramp(0.60, 0.65, across)) * ramp(-0.86, -0.80, y)  # not the head, hands and boots
    much = much * (1 - (1 - 0.6) * ramp(0.27, 0.35, -y) * (across < 0.3))  # less on the legs: it rounds the knee off
    waist = ramp(0.0, 0.07, y) * (1 - ramp(0.20, 0.27, y)) * (1 - ramp(0.17, 0.21, across))
    f = where[triangles]
    f = f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 0] != f[:, 2])]
    return where, np.rint(np.stack([much, waist], 1) * 255).astype(np.uint8), f


def alura(box):
    console = Console(box)
    fine = rounding.Fine(console)
    places, normals, instead = form.shaped(console, fine)
    vertices = np.zeros((len(places), 8), np.uint32)
    vertices[:, :3], vertices[:, 3], vertices[:, 4] = characters.words(places), models.pack_normals(normals), 0xFFFFFFFF
    vertices[:, 5:7], vertices[:, 7] = characters.words(fine.uv), shares.stored(shares.spread(console, fine, places))
    triangles, _, strips = fine.drawn(instead)
    strips = [joined([s for fi, s in strips if console.group[fi] == g]) for g in range(len(box.groups))]

    # in the order the groups draw them: the renderer copies all from a draw's lowest number to its highest
    order = list(dict.fromkeys(i for s in strips for i in s))
    order = np.array(order + sorted(set(range(len(vertices))) - set(order)))
    new = np.empty(len(order), int)
    new[order] = np.arange(len(order))
    strips = [[int(new[i]) for i in s] for s in strips]
    where, much, faces = evening(places, triangles)
    even = struct.pack("<2I", len(much), len(faces)) + where[order].astype("<u2").tobytes() + much.tobytes() + faces.astype("<u2").tobytes()
    groups = [(models.with_count(entry, s), s) for (entry, _), s in zip(box.groups, strips)]
    return characters.packed(USE, box, vertices[order], groups, [], [-1] * len(groups)) + b"EVEN" + struct.pack("<I", len(even)) + even


def main():
    repo = TOOLS.parent
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=str(repo / "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=str(repo / "resources" / "xray"))
    args = ap.parse_args()
    level = from_archives(args.assets)(LEVEL)
    at = level.find(b"KXE\x06" + struct.pack("<I", MESH))
    if at < 0:
        sys.exit("Alura was not found in the game's files")
    made = alura(models.BoxMesh(level, at))
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(args.out, "alura.rounded.xrm")
    with open(path + ".part", "wb") as f:
        f.write(made)
    os.replace(path + ".part", path)
    print("written", path)


if __name__ == "__main__":
    main()
