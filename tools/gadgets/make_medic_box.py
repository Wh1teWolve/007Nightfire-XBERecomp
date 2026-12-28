"""Makes the medic box of a match, a white metal case with two straps and a white cross on green: src/data/medic_box.pcg,
which the build copies beside the exe into models/ (src/game/medic_box.cpp draws it). The sign on its lid is there once
more, a hair over it, for the game to draw as a light.

    python tools/gadgets/make_medic_box.py [--out FOLDER]

Our own shape and picture, made in Blender, are in tools/gadgets/weapons; the picture has a soft light from above painted
in. The game's axes: x across, y up from its underside and -z to its back, in metres.
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageFilter

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

HALF_HIGH, SIZE = .065, 2.5  # much larger than life, to be seen from across a room
TO_GAME = np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])

SIGN, SIGN_ACROSS, SIDES = (262.5, 839.5), 76, 40  # its middle and half its width in the picture
BRIGHTER, OVER = 1.6, .0015


def sign(p, n, uv, look):
    """The round sign as a flat piece of its own, with its part of the picture, brighter."""
    size = look.size[0]
    lid = n.reshape(-1, 3, 3).mean(1)[:, 2] > .9
    places, corners = np.concatenate([uv[lid] * size, np.ones((lid.sum(), 3, 1))], 2), p[lid]
    whole = np.abs(np.linalg.det(places)) > 1
    places, corners = places[whole], corners[whole]
    shares = np.stack([np.linalg.solve(t.T, (*SIGN, 1)) for t in places])
    under = int(shares.min(1).argmax())  # the lid's triangle with the middle of the sign in it
    assert shares[under].min() > -1e-3
    to_shape = np.linalg.solve(places[under], corners[under])
    turns = np.linspace(0, 2 * np.pi, SIDES, endpoint=False)
    rim = SIGN + SIGN_ACROSS * np.c_[np.cos(turns), np.sin(turns)]
    flat = np.array([(SIGN, rim[i], rim[(i + 1) % SIDES]) for i in range(SIDES)], float)
    at = np.concatenate([flat, np.ones((SIDES, 3, 1))], 2) @ to_shape
    at[..., 2] += OVER
    if np.cross(at[0, 1] - at[0, 0], at[0, 2] - at[0, 0])[2] < 0:
        at, flat = at[:, ::-1], flat[:, ::-1]
    corner = np.array(SIGN) - SIGN_ACROSS
    part = look.convert("RGB").crop([int(v) for v in (*corner, *(corner + 2 * SIGN_ACROSS))]).resize((128, 128), Image.LANCZOS)
    part = part.filter(ImageFilter.GaussianBlur(.5)).point(lambda v: min(255, int(v * BRIGHTER)))
    return at, np.tile((0., 0, 1), (SIDES, 3, 1)), (flat - corner) / (2 * SIGN_ACROSS), part


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    args = ap.parse_args()
    p, n, uv, _ = weapons.shape("medic_box")
    look = weapons.picture("medic_box", uv)
    data = b"MED2"
    for points, normals, places, image in ((p, n, uv, look), sign(p, n, uv, look)):
        points, normals = weapons.moved(points + (0, 0, HALF_HIGH), normals, SIZE * TO_GAME)
        data += tool.record(points, normals, places, np.zeros(len(points), int), image, fine_dxt1.levels)[0]
    path = os.path.join(args.out, "medic_box.pcg")
    with open(path, "wb") as f:
        f.write(data)
    print(f"medic box: {len(p)} triangles, {len(data)} bytes: {path}")


if __name__ == "__main__":
    main()
