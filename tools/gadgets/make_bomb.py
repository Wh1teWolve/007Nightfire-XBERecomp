"""Makes Bomb Defusal's bomb and pliers, models of our own.

    python tools/gadgets/make_bomb.py [--out FOLDER]

It writes src/data/bomb.pcg and pliers.pcg, which the build copies beside the exe into models/ (src/game/bomb_props.cpp reads
them). The bomb's file has all but its wires, the three wires whole, the three cut through, the light one for farther off,
the twelve signs of its screen and one light of the row above it. The pliers' has their two halves, closed, which turn
about the pivot in the middle of their axes. Shapes and pictures, made in Blender with the light painted in, are in
tools/gadgets/weapons.

The bomb's own axes: x along its pipes, y up its face and z out of it. The pliers': x to their tips, z along the pivot.
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

BODY, UNIT = 0, 9
WIRES = 1, 2, 3
# the wires' ways from the unit's socket to the detonators: red, yellow, blue
WAYS = {
    1: [(.075, -.029, .064), (.092, -.031, .070), (.1115, -.046, .0555), (.1395, -.050, .0535), (.173, -.050, .0455), (.188, -.047, .020), (.185, -.0375, .004), (.171, -.0375, 0)],
    2: [(.075, -.022, .064), (.094, -.021, .073), (.1135, -.018, .0605), (.1395, .004, .0555), (.173, .026, .0475), (.190, .034, .022), (.186, .0375, .005), (.171, .0375, .002)],
    3: [(.075, -.015, .064), (.090, -.010, .066), (.1055, .010, .0525), (.1355, .030, .0525), (.169, .044, .0475), (.184, .048, .018), (.183, .0425, -.002), (.171, .0415, -.004)],
}
CUT = .102      # how far along x the pliers cut them (src/game/bomb_props.cpp)
WIRE = .0014    # half as thick
SIZE = .066     # the unit's metres to half its width
SCREEN_UP, SCREEN_Z, LIGHT_UP, LIGHT_Z = .435, .08765, .765, .0876
COPPER = 150, 92, 52


def smooth(points, n=4):
    p = [np.array(v, float) for v in points]
    p = [p[0]] + p + [p[-1]]
    out = []
    for i in range(1, len(p) - 2):
        a, b, d, e = p[i - 1:i + 3]
        for t in np.arange(n) / n:
            out.append(.5 * ((2 * b) + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t * t + (3 * b - a - 3 * d + e) * t ** 3))
    return np.array(out + [p[-2]])


def tube(way, radius, uv, sides=6):
    """Along the way, closed at both its ends."""
    along = np.gradient(way, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    a = np.cross(along, (0, 0, 1.))
    a /= np.linalg.norm(a, axis=1, keepdims=True)
    b = np.cross(along, a)
    turn = np.arange(sides) * 2 * np.pi / sides
    n = np.cos(turn)[None, :, None] * a[:, None] + np.sin(turn)[None, :, None] * b[:, None]
    p = way[:, None] + n * radius
    points, normals = [], []
    for i in range(len(way) - 1):
        for j in range(sides):
            k = (j + 1) % sides
            for q in ((i, j), (i, k), (i + 1, k)), ((i, j), (i + 1, k), (i + 1, j)):
                points.append([p[v] for v in q])
                normals.append([n[v] for v in q])
    for i, s in ((0, -1), (len(way) - 1, 1)):
        for j in range(1, sides - 1):
            points.append([p[i, 0], p[i, j], p[i, j + 1]][::s])
            normals.append([along[i] * s] * 3)
    points, normals = np.array(points), np.array(normals)
    face = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    back = (face * normals.sum(1)).sum(1) < 0
    points[back], normals[back] = points[back][:, ::-1], normals[back][:, ::-1]
    return points, normals, np.tile(np.asarray(uv, float), (len(points), 3, 1))


def cut(wire, colour, copper):
    """Its two ends, sprung apart, with a little of the copper bare."""
    way = smooth(WAYS[wire], 8)
    at = np.r_[0, np.linalg.norm(np.diff(way, axis=0), axis=1).cumsum()]
    middle = np.interp(CUT, way[:30, 0], at[:30])
    out = []
    for s, side in ((-1, (0, 1.4, 1)), (1, (0, -1.6, 1.2))):
        ends = (0, middle - .002) if s < 0 else (middle + .002, at[-1])
        d = np.linspace(*ends, 14 if s < 0 else 26)
        p = np.stack([np.interp(d, at, way[:, c]) for c in range(3)], -1)
        near = np.clip(1 - (ends[1] - d if s < 0 else d - ends[0]) / .024, 0, 1) ** 2
        p += near[:, None] * np.array([s * .004, .0035 * side[1], .0060 * side[2]])
        out.append(tube(p, WIRE, colour))
        tip, before = (p[-1], p[-2]) if s < 0 else (p[0], p[1])
        on = (tip - before) / np.linalg.norm(tip - before)
        out.append(tube(np.array([tip, tip + on * .0012, tip + on * .0024]), WIRE * .55, copper, 5))
    return [np.concatenate(v) for v in zip(*out)]


def spot(image, uvs):
    """A free place of the picture for the copper."""
    side = image.width
    used = Image.new("L", (side, side))
    d = ImageDraw.Draw(used)
    for t in uvs * side:
        d.polygon([tuple(q) for q in t], fill=255, outline=255)
    free = np.asarray(used.filter(ImageFilter.BoxBlur(17))) == 0
    y, x = np.argwhere(free)[len(np.argwhere(free)) // 2]
    ImageDraw.Draw(image).rectangle((x - 12, y - 12, x + 12, y + 12), COPPER)
    return (x + .5) / side, (y + .5) / side


def flat(shapes):
    """Outlines in the unit's half widths, as the timed charge's, lying on the screen, to be seen from +z."""
    p, _, uv = weapons.flat(shapes)
    q = np.stack([p[..., 0] / weapons.UNIT * SIZE, p[..., 2] / weapons.UNIT * SIZE, np.zeros(p.shape[:2])], -1)
    q = np.where((np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, 2] < 0)[:, None, None], q[:, ::-1], q)
    return q, np.tile([0., 0, 1], (len(q), 3, 1)), uv


def sign(s):
    """One about the middle of the screen, as large as when there are two."""
    if s == ":":
        t = weapons.THICK * 1.15
        p, n, uv = flat([[(z * weapons.LEAN + x * t, z + y * t) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))] for z in (-.062, .062)])
    else:
        old = dict(weapons.BARS)
        weapons.BARS["-"] = "g"
        p, n, uv = weapons.figure(s)
        weapons.BARS.clear(), weapons.BARS.update(old)
        k = SIZE / weapons.UNIT
        p = np.stack([p[..., 0] - weapons.TENS * weapons.UNIT, p[..., 2] - weapons.FIGURE_UP * weapons.UNIT, p[..., 1] * 0], -1) * k
        turned = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])[:, 2] < 0
        p = np.where(turned[:, None, None], p[:, ::-1], p)
        n = np.tile([0., 0, 1], (len(p), 3, 1))
    return p, n, uv


def bomb():
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"bomb {what}: {len(p)} triangles")

    p, n, uv, part = weapons.shape("bomb")
    look = weapons.picture("bomb", uv)
    copper = spot(look, uv)
    body = ~np.isin(part, WIRES)
    add("body", p[body], n[body], uv[body], look)
    for w in WIRES:
        add(f"wire {w}", p[part == w], n[part == w], uv[part == w])
    for w in WIRES:
        k = np.flatnonzero(part == w)
        area = np.abs(np.cross(uv[k, 1] - uv[k, 0], uv[k, 2] - uv[k, 0]))
        add(f"wire {w} cut", *cut(w, uv[k[area.argmax()]].mean(0), copper))
    add("far", *weapons.shape("bomb_far")[:3])
    red = Image.new("RGB", (64, 64), (255, 34, 22))
    for s in "0123456789-:":
        add(s, *sign(s), None if len(out) > 8 else red)
    w, h = .036, .019
    add("light", *flat([[(-w, -h), (w, -h), (w, h), (-w, h)]]))
    return out


def pliers():
    p, n, uv, part = weapons.shape("pliers")
    look = weapons.picture("pliers", uv)
    out = [tool.record(p[part == k], n[part == k], uv[part == k], np.zeros((part == k).sum(), int), look if k == 0 else Image.new("RGB", (4, 4)), fine_dxt1.levels)[0]
           for k in (0, 1)]
    print(f"pliers: {len(p)} triangles")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    args = ap.parse_args()
    for name, magic, parts in ("bomb", b"BMB1", bomb), ("pliers", b"PLR1", pliers):
        path = os.path.join(args.out, name + ".pcg")
        with open(path, "wb") as f:
            f.write(magic + b"".join(parts()))
        print(f"{os.path.getsize(path)} bytes: {path}")


if __name__ == "__main__":
    main()
