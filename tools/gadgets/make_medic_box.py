"""Makes the medic box of a match, a white metal case with two straps and a white cross on green: src/data/medic_box.pcg,
which the build copies beside the exe into models/ (src/game/medic_box.cpp draws it).

    python tools/gadgets/make_medic_box.py [--out FOLDER]

Our own shape and picture, made in Blender, are in tools/gadgets/weapons; the picture has a soft light from above painted
in. The game's axes: x across, y up from its underside and -z to its back, in metres.
"""
import argparse
import os

import numpy as np

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

HALF_HIGH, SIZE = .065, 2.5  # much larger than life, to be seen from across a room
TO_GAME = np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    args = ap.parse_args()
    p, n, uv, _ = weapons.shape("medic_box")
    look = weapons.picture("medic_box", uv)
    data = b"MED3"
    points, normals = weapons.moved(p + (0, 0, HALF_HIGH), n, SIZE * TO_GAME)
    data += tool.record(points, normals, uv, np.zeros(len(points), int), look, fine_dxt1.levels)[0]
    path = os.path.join(args.out, "medic_box.pcg")
    with open(path, "wb") as f:
        f.write(data)
    print(f"medic box: {len(p)} triangles, {len(data)} bytes: {path}")


if __name__ == "__main__":
    main()
