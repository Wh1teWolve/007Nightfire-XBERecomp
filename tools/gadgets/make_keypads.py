"""Makes the missions' wall keypads: src/data/keypads.pcg, which the build copies beside the exe into models/
(src/game/keypad_model.cpp draws them).

    python tools/gadgets/make_keypads.py [--out FOLDER]

Three looks: the Phoenix building's, and Countdown's in grey and in red. Each has three states: locked between two blinks,
locked and lit, and open; and in each the case, whose picture has what its light throws on it, and what shines by itself.
Our own shapes and pictures, made in Blender, are in tools/gadgets/weapons, the light of a room painted in. Their axes: x
across, -y out of the wall and z up, a unit ten centimetres. The game's: x across, y up and z out of the wall, in metres.
"""
import argparse
import os

import numpy as np
from PIL import Image

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

LOOKS = ("keypad_a", "keypad_a"), ("keypad_b", "keypad_b_grey"), ("keypad_b", "keypad_b_red")  # shape and pictures
TO_GAME = .1 * np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])


# how light the room leaves them, of 255: the game draws them as they are, without its light, and 128 is the picture itself
CASE, LAMP = 96, 140


def linear(image):
    c = np.asarray(image.convert("RGB")).astype(float) / 255
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def shown(c):
    c = c.clip(0, 1)
    return Image.fromarray((np.where(c < .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055) * 255).round().astype("u1"))


def opened(name):
    return Image.open(os.path.join(weapons.SHAPES, name + ".png"))


def look(mesh, name):
    m = np.load(os.path.join(weapons.SHAPES, mesh + ".npz"))
    out = []

    def add(p, n, uv, image, shade):
        uv = uv.astype(float) * (1, -1) + (0, 1)
        p, n = weapons.moved(p.astype(float), n.astype(float), TO_GAME)
        image = weapons.filled(np.asarray(image).astype(float) / 255, uv)
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image, fine_dxt1.levels, lambda n: np.full(len(n), shade))[0])

    case = linear(opened(name))
    lamps = opened(name + "_lamps")
    side = lamps.height
    for i, thrown in enumerate((None, "red", "green")):
        light = linear(opened(f"{name}_{thrown}").resize(case.shape[1::-1], Image.BICUBIC)) if thrown else 0
        add(m["P"], m["N"], m["U"], shown(case + light), CASE)
        add(m["LP"], m["LN"], m["LU"], lamp(lamps, side, i), LAMP)
    print(f"{name}: {len(m['P'])} triangles and {len(m['LP'])} that shine")
    return out


def lamp(lamps, side, state):
    """As the room lights it, with its own light over that. Its glass is dark until it is lit, and its own colour does not
    tint what shines through: green light in the red glass would look yellow."""
    part = [linear(lamps.crop((side * i, 0, side * (i + 1), side))) for i in (0, state + 1)]
    lit = part[1].max(2, keepdims=True)
    return shown(part[0] * .2 * (1 - 12 * lit).clip(0, 1) + part[1] * (lit / .25).clip(.3, 1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    args = ap.parse_args()
    data = b"KYP1" + b"".join(part for names in LOOKS for part in look(*names))
    path = os.path.join(args.out, "keypads.pcg")
    with open(path, "wb") as f:
        f.write(data)
    print(f"{len(data)} bytes: {path}")


if __name__ == "__main__":
    main()
