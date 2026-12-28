"""The consoles of Sub Pen's two submarines, ours in place of the level's: four in each, MI6's the mirror of Phoenix's
(consoles.py), all in one picture (art.py), and each once more with fewer triangles for where it is far away (far.py).

    python tools/sub_pen_consoles/make_consoles.py --assets <your copy of the game, unpacked>

The level's own meshes give the places of the screens and the light; nothing of them goes into the files. --assets is
needed once. Writes src/data/sub_pen.pcg, which src/game/sub_pen.cpp draws, and src/game/sub_pen.inc: its parts and which
corners of the level's meshes they are there instead of. Needs numpy, Pillow, moderngl and Windows's Bahnschrift."""
import argparse
import os
import re
import struct
import sys
import types

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [HERE] + [os.path.join(REPO, "tools", d) for d in ("control_room", "chart_table", "holo_table")]
import far  # noqa: E402
import art  # noqa: E402
import consoles  # noqa: E402
import level  # noqa: E402

FLOOR = -9.533
# each console's own places (consoles.py) in Phoenix's submarine; MI6's is that one's mirror in x
WORLD = {
    "b4comdesk2": lambda q: np.c_[16.396 - q[:, 2], q[:, 1] + FLOOR, q[:, 0]],
    "b4comdesk3": lambda q: np.c_[q[:, 2] + 7.257, q[:, 1] + FLOOR, -q[:, 0]],
    "b4comdesk": lambda q: np.c_[q[:, 0], q[:, 1] + FLOOR, q[:, 2] - 5.847],
    "b4comdesk1": lambda q: np.c_[-q[:, 0], q[:, 1] + FLOOR, 9.063 - q[:, 2]]}
TWINS = {"Clongsilverpanel1": "b4comdesk2", "Clongsilverpanel": "b4comdesk3", "Csilverpanel": "b4comdesk", "Csilverpanel2": "b4comdesk1"}
# where a console is parted along itself: at the desks' seams, so that a strip holds it and what is near is told from the rest
CUTS = {"b4comdesk2": (-2.395, -.405, 2.095, 4.335, 6.595), "b4comdesk3": (-6.81, -4.545, -2.12, .145), "b4comdesk": (9.93,), "b4comdesk1": (-13.6,)}
MOST = 64500        # a strip's corners, which the game counts with 16 bits
GAIN, LIFT, DARK = 1.3, .55, 62.        # the level's light on them, and more of it where that is less than DARK
SCREENS = {"b": np.array([128, 30, 82.]), "C": np.array([34, 78, 150.])}        # the screens' own light: Phoenix's, MI6's
STRONG = {"Torpedoes", "Ballast"}


class Of:
    """The level, as bake.py has Phoenix Base."""
    LEVEL, MEANS = level.load(level.SUB_PEN)
    M = {m.name: m for m in LEVEL.meshes if m.ok}
    T = LEVEL.tex


sys.modules["plans"] = types.SimpleNamespace(M=Of.M, T=Of.T, MEANS={})       # bake.py's own: not wanted here
import bake  # noqa: E402
import make_table  # noqa: E402

Of.MEANS = {n: c for n, c in Of.MEANS.items() if not n.startswith("GENERIC") and "keypad" not in n}


def longer_strips():
    """holo_table's strips: three corners a triangle where separate ones have six."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("holo_make", os.path.join(REPO, "tools", "holo_table", "make_table.py"))
    text = open(spec.origin, encoding="utf-8").read()
    scope = {"sys": sys}
    exec(text[text.index("def strips(tris):"):text.index("ct.strip_of = strips")], scope)
    return scope["strips"]


def world(name):
    base, turn = WORLD[TWINS.get(name, name)], name in TWINS

    def to(q, way=False):
        q = np.asarray(q, float)
        p = base(q * [-1, 1, 1] if turn else q) - (base(np.zeros((1, 3))) if way else 0)
        return p * [-1, 1, 1] if turn else p
    return to


def screens(name):
    """The quads of a mesh's screens: first corner, what is on it. The pods of MI6's long ones have the game's own blue."""
    text = open(os.path.join(REPO, "src", "game", "terminal_art.h"), encoding="utf-8").read()
    out = {int(at): shows for mesh, at, shows in re.findall(r'\{"(\w+)", (\d+), PenPanel::k(\w+),', text) if mesh == name}
    for tx, _, tri in Of.M[name].groups:
        if Of.T[tx][1] == "GENERIC_bluescreen":
            out.update({int(at): "blue" for at in sorted({v - (v - tri.min()) % 4 for v in tri.ravel()})})
    return out


def lamps(name):
    """Their light."""
    out, me = [], Of.M[name]
    for at, shows in screens(name).items():
        q = me.P[at:at + 4]
        m = q.mean(0)
        around = sorted(range(4), key=lambda i: np.arctan2(*[(q[i] - m) @ a for a in (np.cross(me.N[at], q[0] - m), q[0] - m)]))
        a, b, c, d = q[around]
        area = np.linalg.norm(np.cross(b - a, d - a))
        n = me.N[at] / np.linalg.norm(me.N[at])
        g = (np.arange(5) + .5) / 5
        grid = np.array([(a * (1 - u) + b * u) * (1 - v) + (d * (1 - u) + c * u) * v for u in g for v in g]) + n * .01
        out.append((grid, n, area / len(grid), SCREENS[name[0]] * (1.6 if shows in STRONG else 1.15), .26 if shows in STRONG else .08))
    return out


def glow(p, n, lit):
    """bake.glow, but a little of it also goes along the glass, to the metal round a screen."""
    out = np.zeros((len(p), 3))
    for grid, m, area, c, along in lit:
        near = np.flatnonzero(np.linalg.norm(p - grid.mean(0), axis=1) < 2.5)
        for x in grid:
            d = x - p[near]
            r2 = (d ** 2).sum(1) + .004
            d /= np.sqrt(r2)[:, None]
            a, b = ((np.clip(v, -along, 1) + along) / (1 + along) for v in ((n[near] * d).sum(1), -d @ m))
            out[near] += (a * b / (np.pi * r2) * area)[:, None] * c
    return out


def near_light(p, n, src, reach=.25):
    """bake.light, with only what is near enough to count, and once for corners that are together."""
    axis = int(np.argmax(np.ptp(p, 0)))
    _, at, back = np.unique(np.c_[(p / .03).round(), (n / .12).round()].astype(int), axis=0, return_index=True, return_inverse=True)
    out, order = np.zeros((len(at), 3)), np.argsort(p[at, axis])
    for i in range(0, len(at), 1500):
        part = order[i:i + 1500]
        q = p[at[part]]
        out[part] = bake.light(q, n[at[part]], src[(src[:, axis] > q[:, axis].min() - 1.3) & (src[:, axis] < q[:, axis].max() + 1.3)], reach)
    return out[back.ravel()]


def baked(name, arrays, shade):
    """bake.finish for these: the arrays in the level, its light on them."""
    p, n, uv, t, f = bake.split(arrays, .9)
    to = world(name)
    q, m = to(p.reshape(-1, 3)), to(n.reshape(-1, 3), True)
    ao = .34 + .66 * shade(q.reshape(-1, 3, 3), q, m)
    c = near_light(q, m, bake.source([name], gap=.10, of=Of))
    c = c * (GAIN + LIFT * np.clip(1 - c.max(1, keepdims=True) / DARK, 0, 1)) * ao[:, None]
    c += glow(q, m, lamps(name)) * np.sqrt(ao)[:, None]
    c *= t.reshape(-1)[:, None]
    fixed = f.reshape(-1, 3)
    c = np.where(fixed >= 0, fixed, c)
    return [q.reshape(-1, 3, 3), m.reshape(-1, 3, 3), uv, np.clip(c, 0, 255).reshape(-1, 3, 3)], p.mean(1)[:, 0]


def parted(name, part, along):
    base = TWINS.get(name, name)
    cuts = sorted(-c for c in CUTS[base]) if name in TWINS else CUTS[base]
    which = np.searchsorted(cuts, along)
    return [[v[which == i] for v in part] for i in range(len(cuts) + 1)]


def replaced(name):
    """The runs of a mesh's corners that ours are there instead of: all but its screens'."""
    kept = {at + i for at in screens(name) for i in range(4)}
    runs, me = [], Of.M[name]
    for _, _, tri in me.groups:
        inside = np.isin(tri, list(kept))
        if (inside.any(1) != inside.all(1)).any():
            sys.exit(name + ": a screen shares a triangle")
    for i in range(me.nv):
        if i in kept:
            continue
        if runs and runs[-1][1] == i:
            runs[-1][1] += 1
        else:
            runs.append([i, i + 1])
    return runs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", help="your copy of the game, unpacked: the level is read out of it")
    ap.add_argument("--dump", help="also a folder for the parts and the picture, for a drawing of them")
    ap.add_argument("--only", help="with --dump: these consoles alone, and no files")
    args = ap.parse_args()
    make_table.strip_of = longer_strips()
    pictures, shade = art.Art(), bake.Shade()
    names = [*consoles.CONSOLES, *consoles.MIRRORED]
    made = {}
    # all of them once, near and far, so that the picture has every word whichever are asked for
    for far.ON in (False, True):
        for name in names:
            spec = consoles.CONSOLES.get(name) or consoles.turned(consoles.MIRRORED[name])
            made[name, far.ON] = consoles.build(spec, pictures).arrays()
    far.ON = False
    picture = pictures.picture()
    if args.dump:
        picture.save(os.path.join(args.dump, "atlas.png"))
    data, lines, count, total = b"SPC1", [], 0, [0, 0]
    for name in args.only.split(",") if args.only else names:
        both = []
        for distant in (False, True):
            part, along = baked(name, made[name, distant], shade)
            total[distant] += len(along)
            if args.dump:
                np.savez(os.path.join(args.dump, "%s_%d.npz" % (name, distant)), **dict(zip("pnuc", part)))
            both.append(parted(name, part, along))
        print("%-18s %6d triangles, %5d far away" % (name, *(sum(len(p[0]) for p in b) for b in both)), flush=True)
        if args.only:
            continue
        for part in (p for pair in zip(*both) for p in pair):
            p, n, uv, colour = part
            record, corners = make_table.record(p, n, uv / art.kit.A, colour, picture if not count else Image.new("RGB", (4, 4)))
            strip, = struct.unpack_from("<I", record, 16)
            if strip > MOST:
                sys.exit("%s: a part with %d corners in its strip" % (name, strip))
            print("    part %2d: %5d triangles, %5d vertices, %5d in the strip" % (count, len(p), corners, strip))
            data += record
            count += 1
        me = Of.M[name]
        lines.append((name, me.nv, me.ng, count - 2 * len(both[0]), len(both[0]), replaced(name), sorted(screens(name))))
    print(total, "triangles")
    if args.only:
        return
    with open(os.path.join(REPO, "src", "data", "sub_pen.pcg"), "wb") as f:
        f.write(data)
    text = ["// made by tools/sub_pen_consoles/make_consoles.py: the runs of corners that are gone, the first corners of the screens'",
            "// quads, and each console: its name and size, its first part, how many (each near, then far)"]
    for i, (_, _, _, _, _, runs, quads) in enumerate(lines):
        text.append("constexpr Run kGone%d[] = {%s};" % (i, ", ".join("{%d, %d}" % tuple(r) for r in runs)))
        text.append("constexpr uint16_t kQuads%d[] = {%s};" % (i, ", ".join(map(str, quads))))
    text.append("constexpr Own kOwn[] = {")
    text += ['    {"%s", %d, %d, %d, %d, kGone%d, kQuads%d},' % (*line[:5], i, i) for i, line in enumerate(lines)]
    text += ["};", "constexpr size_t kParts = %d;" % count]
    with open(os.path.join(REPO, "src", "game", "sub_pen.inc"), "w", newline="\n") as f:
        f.write("\n".join(text) + "\n")
    print(len(data), "bytes")


if __name__ == "__main__":
    main()
