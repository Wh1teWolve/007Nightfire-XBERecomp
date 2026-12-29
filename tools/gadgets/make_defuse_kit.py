"""Makes Bomb Defusal's defuse kit: the Decryptor of ours, to its size beside the bomb, and its two leads.

    python tools/gadgets/make_defuse_kit.py [--out FILE]

It writes src/data/defuse_kit.pcg, which the build copies beside the exe into models/ (src/game/bomb_props.cpp reads it):
the body, its screen while it is at work and once it is done, what shines, a clip and a piece of the lead for each of the
two, ten figures at work and ten found, and the marks under them. The body's shape and picture are the Decryptor's
(tools/gadgets/decryptor); the figures are made as the bomb's.

Its axes: x right, y up its face and z out of it, metres. A clip's: x to its jaws, from the middle of its grip's end; a
piece of the lead's: x along it, a metre long.
"""
import argparse
import os

import numpy as np
from PIL import Image

import fine_dxt1
import make_bomb as bomb
import make_decryptor as decryptor
import make_grapple_gun as tool

SIZE, DEEP = .215, .165     # of the model's axes, metres; flatter than it was drawn
LEADS = (178, 26, 20), (196, 194, 186)
STEEL, LEAD = (138, 140, 142), .00115
WORKS, DIM, FOUND = (255, 170, 62), (84, 52, 18), (92, 255, 120)


def placed(p):
    return np.stack([p[..., 0] * SIZE, p[..., 2] * SIZE, -p[..., 1] * DEEP], -1)


def turned(n):
    n = np.stack([n[..., 0] / SIZE, n[..., 2] / SIZE, -n[..., 1] / DEEP], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def rings(sections, uv, sides=10):
    """Closed, along x: at, half its height, half its width and how high its middle is, of each section."""
    turn = (np.arange(sides) + .5) * 2 * np.pi / sides
    p = np.array([np.c_[np.full(sides, x), h * np.sin(turn) + y, w * np.cos(turn)] for x, h, w, y in sections])
    middle = np.array([(x, y, 0) for x, _, _, y in sections])
    points = []
    for i in range(len(p) - 1):
        for j in range(sides):
            k = (j + 1) % sides
            points += [[p[i, j], p[i, k], p[i + 1, k]], [p[i, j], p[i + 1, k], p[i + 1, j]]]
    for i in (0, -1):
        points += [[middle[i], p[i, j], p[i, (j + 1) % sides]] for j in range(sides)]
    points = np.array(points, float)
    normals = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    out = points.mean(1) - p.reshape(-1, 3).mean(0)
    # outwards; a face about the axis by its own section, an end along it
    side = np.abs(normals[:, 0]) < .9 * np.linalg.norm(normals, axis=1)
    out[side, 0] = 0
    back = (normals * out).sum(1) < 0
    points[back] = points[back][:, ::-1]
    normals[back] *= -1
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-12
    return points, np.repeat(normals[:, None], 3, 1), np.tile(np.asarray(uv, float), (len(points), 3, 1))


def joined(parts):
    return [np.concatenate(v) for v in zip(*parts)]


def clip():
    """Of a crocodile's: a ribbed grip in its colour, two steel jaws, closed on the wire at 8 mm."""
    colour, steel = (.25, .5), (.75, .5)
    grip = [(-.0225, .0016, .0016, 0), (-.0205, .0022, .0021, 0)]
    for i in range(4):
        x, k = -.0185 + i * .0035, i / 3
        grip += [(x, .0026 + .0012 * k, .0024 + .0010 * k, 0), (x + .0008, .0030 + .0012 * k, .0028 + .0010 * k, 0),
                 (x + .0024, .0030 + .0012 * k, .0028 + .0010 * k, 0)]
    grip += [(-.0005, .0036, .0032, 0), (.0008, .0028, .0026, 0)]
    jaws = [rings([(0, .0013, .0020, s * .0019), (.0045, .0011, .0017, s * .0021), (.0085, .0008, .0014, s * .0010), (.0105, .0006, .0011, s * .0009)], steel, 6)
            for s in (1, -1)]
    return joined([rings(grip, colour), *jaws])


def lead_picture(colour):
    im = Image.new("RGB", (16, 8), STEEL)
    im.paste(colour, (0, 0, 8, 8))
    return im


def mark():
    w, h = .0042, .0011
    p, n, uv = decryptor.quads([(-w, -h, w, h, 0, 0, 0, 1, 1)])
    return np.stack([p[..., 0], p[..., 2], p[..., 1] * 0], -1), np.tile([0., 0, 1], (len(p), 3, 1)), uv


def parts():
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"kit {what}: {len(p)} triangles")

    m = np.load(os.path.join(decryptor.HERE, "decryptor", "model.npz"))
    uvs = m["uvs"].astype(float)
    uvs[..., 1] = 1 - uvs[..., 1]
    picture = Image.open(os.path.join(decryptor.HERE, "decryptor", "picture.png")).convert("RGB").resize((1024, 1024), Image.LANCZOS)
    add("body", placed(m["points"].astype(float)), turned(m["normals"].astype(float)), uvs, picture)
    p, n, uv = decryptor.quads([(*decryptor.SCREEN, 0, 0, 1, 1)])
    add("screen", placed(p), turned(n), uv, Image.new("RGB", (4, 4), (44, 25, 8)))
    add("screen, done", placed(p), turned(n), uv, Image.new("RGB", (4, 4), (10, 46, 18)))
    cell, e = (decryptor.SIDE // 5) / decryptor.SIDE, .008
    at = lambda i: (i % 5 * cell + e, i // 5 * cell + e, (i % 5 + 1) * cell - e, (i // 5 + 1) * cell - e)
    places = [(x - .0150, z - .0138, x + .0150, z + .0138, decryptor.KEY_TOP - .0007, *at(i)) for i, (x, z) in enumerate(decryptor.KEYS)]
    places += [(x - .0043, z - .0043, x + .0043, z + .0043, -.0597, *at(16)) for x, z in decryptor.LAMPS]
    p, n, uv = decryptor.quads(places)
    add("keys", placed(p), turned(n), uv, decryptor.shining())
    for i, colour in enumerate(LEADS):
        add(f"clip {i + 1}", *clip(), lead_picture(colour))
    for i in range(len(LEADS)):
        add(f"lead {i + 1}", *rings([(0, LEAD, LEAD, 0), (1, LEAD, LEAD, 0)], (.25, .5), 6))
    for what, colour in ("at work", WORKS), ("found", FOUND):
        for s in "0123456789":
            add(f"{s} {what}", *bomb.sign(s), Image.new("RGB", (8, 8), colour) if s == "0" else None)
    for what, colour in ("dim", DIM), ("found", FOUND):
        add(f"mark, {what}", *mark(), Image.new("RGB", (8, 8), colour))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data", "defuse_kit.pcg"))
    args = ap.parse_args()
    with open(args.out, "wb") as f:
        f.write(b"DFK1" + b"".join(parts()))
    print(f"{os.path.getsize(args.out)} bytes: {args.out}")


if __name__ == "__main__":
    main()
