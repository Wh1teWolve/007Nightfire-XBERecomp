"""Makes the proximity grenade: src/data/proximity_grenade.pcg, which the build copies beside the exe into models/
(src/game/weapon_models.cpp draws it).

    python tools/gadgets/make_proximity_grenade.py [--out FOLDER]

It has the one in the player's hand, its lamp red and its lamp green (the game shows one or the other), and one by itself
for others' hands and where it sticks, and the pile of five that lies about, each with its lamps, which shine, after it. Our own shape and picture, made in Blender, are in tools/gadgets/weapons,
the light painted in. Its axes: z to its lamp, a unit ten centimetres; the game's: y to its lamp, in metres.
"""
import argparse
import os

import numpy as np
from PIL import Image

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

TO_GAME = .1 * np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])
ONE_AT = np.array([0, -.002, 0])
# from the one by itself to the one in the hand, whose mesh lies far from its middle
HELD = np.array([[.7108, -.0875, .6979], [.2299, .9666, -.1130], [-.6647, .2408, .7072]])
HELD_AT = np.array([.9891, .0533, 1.2796])
# the pile's: each one's middle, and which way its lamp is
PILE = (((0, .07705, 0), (0, 1, 0)), ((.16199, .07845, -.13156), (.80902, -.09195, -.58055)), ((-.16713, .07705, -.09791), (0, 1, 0)),
        ((.19583, .07945, .08961), (0, .01745, -.99985)), ((-.21888, .07914, .19245), (-.91355, .40674, 0)))


def turned_to(way):
    """The rows that turn y to it, by the shortest way."""
    y = np.asarray(way, float) / np.linalg.norm(way)
    x = np.cross(y, (0, 0, 1)) if abs(y[2]) < .9 else np.cross(y, (-1, 0, 0))
    x /= np.linalg.norm(x)
    return np.array([x, y, np.cross(x, y)])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    args = ap.parse_args()
    m = np.load(os.path.join(weapons.SHAPES, "proximity_grenade.npz"))
    def picture(name):
        return np.asarray(Image.open(os.path.join(weapons.SHAPES, name + ".png")).convert("RGB")).astype(float) / 255

    body, green = picture("proximity_grenade"), picture("proximity_grenade_lamp")
    unlit = body.copy()  # without what the green lamp throws on it
    unlit[..., 1] = np.minimum(body[..., 1], body[..., ::2].max(2) * 1.02)
    red = green[..., [1, 0, 0]] * (1, .15, .12)
    parts = []

    def add(p, n, uv, of=None):
        look = Image.new("RGB", (4, 4))
        if of is not None:
            look = weapons.filled(of, uv)
        parts.append(tool.record(p, n, uv, np.zeros(len(p), int), look, fine_dxt1.levels)[0])

    def shape(kind):
        uv = m[kind + "U"].astype(float) * (1, -1) + (0, 1)
        return *weapons.moved(m[kind + "P"].astype(float), m[kind + "N"].astype(float), TO_GAME, ONE_AT), uv

    for kind, look in (("", unlit), ("L", red), ("L", green)):
        p, n, uv = shape(kind)
        add(*weapons.moved(p, n, HELD, HELD_AT), uv, look)
    add(*shape(""), body)
    add(*shape("L"))
    for kind in ("F", "L"):  # the pile's are lighter
        p, n, uv = shape(kind)
        several = [weapons.moved(p - ONE_AT, n, turned_to(way), at) for at, way in PILE]
        add(np.concatenate([q[0] for q in several]), np.concatenate([q[1] for q in several]), np.tile(uv, (len(PILE), 1, 1)))
    data = b"PXG1" + b"".join(parts)
    path = os.path.join(args.out, "proximity_grenade.pcg")
    with open(path, "wb") as f:
        f.write(data)
    print(f"{len(m['P'])} triangles, {len(m['FP'])} in the pile, {len(data)} bytes: {path}")


if __name__ == "__main__":
    main()
