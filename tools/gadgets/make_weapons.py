"""Makes eleven weapons' bodies: models of our own in the places of the game's.

    python tools/gadgets/make_weapons.py [--out FOLDER] [NAME...]

It writes src/data/sg552.pcg, sg552_arctic.pcg, delta_repeater.pcg, spas12.pcg, mgl.pcg, mp9.pcg, mp5k.pcg, scorpion.pcg, sentinel.pcg, xm29.pcg and timed_charge.pcg, which the build copies beside the exe into models/
(src/game/weapon_models.cpp reads them). A gun's file has its body, magazine, slide and trigger, the light one
for others' hands and the ground, and, of the one with the scope, the pickup. The charge's has the one held, the one
placed, the two pickups, the ten figures and one light of its bar. The pictures have the light painted in: the game has none
of its own for shine, edges or hollows. They and the shapes, made in Blender, are in
tools/gadgets/weapons. The hands and the movements are the game's.

A gun's own axes: x to its muzzle, y across and z up. The charge's: x across, -y to the eyes and z up.
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import fine_dxt1
import make_grapple_gun as tool

HERE = os.path.dirname(os.path.abspath(__file__))
SHAPES = os.path.join(HERE, "weapons")

# --- the guns
SLANT = .149                                # the game's lies turned so far about its x, radians
LENS = .954, .954, .040                     # in the pictures: across, down, half as wide (src/d3d/glass.cpp)
GLASSES = (.0845, .040, 1), (-.4748, .0205, -1)     # where along the gun, how wide, and which way it looks
SCOPE_UP = .235
# the game's gun for others' hands in the held one's space: sizes, places, and a turn about x
FAR = {"sg552": (.50, .6692, .5829, .0003, -.0264, -.002, .0729), "sg552_arctic": (.50, .699, .5757, .0001, -.0212, -.0049, .1265)}
PICKUP = np.array([[0, 1.5, 0], [-1.5, 0, 0], [0, 0, 1.5]]), np.array([.0206, 0, .1267])      # of that one

# --- the guns drawn level and lying turned in the game's meshes: how far, about x and then up; the parts in the file's order
# and where the game holds each at rest; the others' gun in the held one's space (sizes, places, turns about x and up); the
# ones on the ground, of that one; and the glasses (along, half as wide, up, which way, colour), the first one to the eyes
EYE, FRONT = (.963, .947, .030), (.925, .985, .009)       # in the pictures: across, down, half as wide (src/d3d/glass.cpp)
SIDEWAYS = np.array([[0, 1.5, 0], [-1.5, 0, 0], [0, 0, 1.5]])
GUNS = {
    "delta_repeater": dict(
        magic=b"DRP1", slant=(-.01396, 0), far=((.5714, .5717, .5716), (0, 0, 0), 0, 0),
        parts=((0, 0, 0), (-.003, .004, -.004), (-.0004, -.0861, .3217), (0, 0, 0), (.6657, .0312, .2619), (-.6658, .0318, .2629), (0, .0859, .1294)),
        pickups=((1.5241 * np.eye(3), (.0086, .0132, .0133)),),
        glasses=((-.4340, .0262, .1635, -1, (52, 20, 7)), (-.1715, .0250, .1635, 1, (48, 17, 6))), frame=(-.4375, .0350)),
    "spas12": dict(
        magic=b"SPS1", slant=(-.05498, 0), far=((.6618, .6738, .6711), (-.0007, -.0004, -.0001), .0473, .03),
        parts=((0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (-.003, .036, -.126)),
        pickups=((SIDEWAYS, (.0331, -.0079, .0024)), (1.1545 * np.eye(3), (-.0061, -.0255, .0019))), glasses=(),
        others=.9),  # the game's is a little large for a person
    "mgl": dict(
        magic=b"MGL1", slant=(-.17715, 0), far=((.5989, .5985, .5991), (0, .0001, .0012), .1727, 0),
        parts=((0, 0, 0), (0, -.1002, .0779), (.0023, .0268, .0194), (.1182, -.0417, .0313)),
        pickups=((1.0319 * np.eye(3), (0, 0, -.0011)),),
        glasses=((-.1034, .0344, .2375, -1, (20, 14, 34)), (.1494, .0344, .2375, 1, (44, 12, 9)))),
    "mp9": dict(
        magic=b"MP91", slant=(-.08203, .23056), far=((.6119, .6273, .6215), (-.0013, -.0013, .0001), .0836, -.2339),
        parts=((0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0)), pickups=((np.eye(3), (-.0018, -.0001, .0136)),), glasses=(), silencer=.262),
    "mp5k": dict(
        magic=b"MP5K", slant=(0, 0), far=((.5513, .5525, .5524), (.0001, -.0043, -.0009), 0, 0),
        parts=((0, 0, 0), (0, 0, 0), (0, 0, 0), (.033, .135, .242), (0, .081, .347)), pickups=(), glasses=(), silencer=True),
}
# --- the AIMS-20, level in its drawing; the game's lies turned so far about its x
AIMS_SLANT = -.14399
AIMS_FAR = np.diag((.4753, .4492, .4604)), (.0002, .0009, .0124), .1391, .0028    # the others': sizes, place, turns about x and y
AIMS_PICKUP = 1.09 * np.eye(3), (0, .0087, -.028)                               # of that one
AIMS_EYE, AIMS_FRONT = (.963, .947, .030), (.925, .985, .009)                     # its two glasses in the picture
AIMS_GLASSES = (-.4000, .0299, .3130, -1, AIMS_EYE), (.1755, .0262, .3275, 1, AIMS_FRONT)  # along, half as wide, up, way
# the light of the last grenade, in the panel on its left side: its two ends, along and up, how far out the panel is and the tube
AIMS_LIGHT, AIMS_PANEL, AIMS_TUBE = ((-.2762, .3125), (-.2907, .3365)), .0528, (.0531, .00160)
AIMS_DARK = .0040, .0042, .0045  # the panel as painted
# where each part's middle lies in the held gun, as the game holds it at rest, none of them turned
AIMS_PARTS = {"trigger": (.0001, -.0334, -.0071), "lever": (.0240, .1504, .3060), "magazine": (.0010, -.1528, .2302), "grenades": (-.0013, -.1470, -.5507)}

# --- the rocket launchers: the two share the game's meshes. How Bond holds it, from their own axes to the held mesh's; from there
# to the one in others' hands and to the one that lies in a mission; and the one in a match, on its side
LAUNCHERS = {"scorpion": (b"SCL1", ((.2759, .0208, .155, .1425, -1), (.5055, .0408, .155, .1425, 1))),
             "sentinel": (b"STL1", ((.2819, .0208, .155, .1425, -1), (.5150, .0322, .147, .156, 1)))}   # glasses: along, half as wide, across, up, way
LAUNCHER_HELD = np.array([[-.12397226, -.00922238, .99224283], [.9911348, -.04929763, .12337563], [.0477774, .99874155, .01525216]])
LAUNCHER_AT = np.array([0, -.00039922, .07919069]) @ LAUNCHER_HELD
LAUNCHER_FAR = np.array([[.69405, .03336, -.08678], [-.03452, .69937, -.00725], [.08633, .01146, .69482]]), np.array([0, 0, .00013])
LAUNCHER_PICKUP = np.array([[.49556, .02381, -.06207], [-.02465, .49936, -.00526], [.06174, .00827, .4961]]), np.array([-.01244, .03371, -.1304])
LAUNCHER_LYING = 1.21 * np.array([[0, 0, 1], [0, 1, 0], [-1, 0, 0]])  # its middle where the game's has it

# --- the charge: the console's as it is placed, its back on z 0, its face to -z, y up
HOLD = np.array([[.9894, -.0188, .144], [-.1292, .3384, .9321], [-.0662, -.9408, .3324]])      # and in the hand
CASE = np.array([[-1, 0, 0], [0, 0, 1], [0, 1, 0]])
HELD_AT, PLACED_AT = np.array([0, -.012, -.066]), np.array([0, 0, -.0482])
PICKUPS = (1.1907 * np.array([[-1, 0, 0], [0, 0, -1], [0, -1, 0]]), np.array([0, -.0748, -.0031])), \
          (.8333 * np.array([[-1, 0, 0], [0, 0, -1], [0, -1, 0]]), np.zeros(3))
UNIT, FACE = .1, -.05185                    # metres to half its width; where what shines lies
FLOOR, DARK = -.0425, (.71875, .8125)     # the seam's floor, and an empty place of the picture for it
TENS, FIGURE_UP, WIDE, HIGH, THICK, LEAN = -.165, .435, .094, .137, .022, .12
BARS = {"0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abcdfg"}
LIGHT = -.44, .765, .038, .021              # the first of the row


def moved(points, normals, turn, at=(0, 0, 0)):
    """Rows as the game's: a point by the matrix. A mirror among them turns the triangles over."""
    n = normals @ np.linalg.inv(turn).T
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
    p = points @ turn + np.asarray(at)
    return (p, n) if np.linalg.det(turn) > 0 else (p[:, ::-1], n[:, ::-1])


def matte(name, uvs):
    """What is plastic lies eight whole turns along the picture, where the steel's shine leaves it out (src/d3d/gold_hlsl.h)."""
    with np.load(os.path.join(SHAPES, name + ".npz")) as f:
        return uvs + f["matte"][:, None, None] * np.array([8, 0]) if "matte" in f else uvs


def picture(name, uvs):
    return filled(np.asarray(Image.open(os.path.join(SHAPES, name + ".png")).convert("RGB")).astype(float) / 255, uvs)


def filled(a, uvs):
    """A picture, the empty places filled with what is nearest, so that none of them shows in the small sizes."""
    side = len(a)
    seen = Image.new("L", (side, side))
    d = ImageDraw.Draw(seen)
    for t in uvs * side:
        d.polygon([tuple(q) for q in t], fill=255, outline=255)
    seen = np.asarray(seen.filter(ImageFilter.MaxFilter(5))) > 0
    levels = [(a * seen[..., None], seen.astype(float))]
    while len(levels[-1][1]) > 1:
        c, w = (v.reshape(len(v) // 2, 2, len(v) // 2, 2, -1).sum((1, 3)) for v in levels[-1])
        w = w[..., 0]
        levels.append((c / np.maximum(w, 1e-9)[..., None] * (w > 0)[..., None], (w > 0).astype(float)))
    out = levels[-1][0]
    for c, w in levels[-2::-1]:
        out = np.where(w[..., None] > 0, c, out.repeat(2, 0).repeat(2, 1))
    return Image.fromarray((out * 255).round().astype("u1"))


def shape(name):
    m = np.load(os.path.join(SHAPES, name + ".npz"))
    uvs = m["U"].astype(float)
    uvs[..., 1] = 1 - uvs[..., 1]
    return m["P"].astype(float), m["N"].astype(float), uvs, m["part"]


def glasses():
    points, normals, uvs = [], [], []
    n = 48
    ring = [(np.cos(2 * np.pi * i / n), np.sin(2 * np.pi * i / n)) for i in range(n)]
    for along, wide, way in GLASSES:
        for i in range(n):
            three = [(0, 0), ring[i], ring[(i + 1) % n]][::way]
            points.append([(along, y * wide, SCOPE_UP + z * wide) for y, z in three])
            normals.append([np.array([way, y * .35, z * .35]) / np.hypot(1, .35 * np.hypot(y, z)) for y, z in three])
            uvs.append([(LENS[0] + y * LENS[2] * .97, LENS[1] - z * LENS[2] * .97) for y, z in three])
    return np.array(points), np.array(normals), np.array(uvs)


def gun(name, scoped):
    p, n, uv, part = shape(name)
    look = picture(name, uv)
    if scoped:
        x, y, r = (v * look.width for v in LENS)
        ImageDraw.Draw(look).ellipse((x - r, y - r, x + r, y + r), (50, 58, 70))
    s, c = np.sin(SLANT), np.cos(SLANT)
    # along, across and up in the game's mesh; Blender's was drawn as the game holds it
    turn = np.array([[0, s, c], [1, 0, 0], [0, c, -s]])
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"{name} {what}: {len(p)} triangles")

    def with_glass(p, n, uv):
        return [np.concatenate(v) for v in zip((p, n, uv), glasses())] if scoped else (p, n, uv)

    for i, what in enumerate(("body", "magazine", "slide", "trigger")):
        k = part == i if i else (part == 0) | (part == 4)  # the selector never moves in the game
        own = with_glass(p[k], n[k], uv[k]) if not i else (p[k], n[k], uv[k])
        add(what, *moved(*own[:2], turn), own[2], None if i else look)
    p, n, uv = with_glass(*shape(name + "_far")[:3])
    f = FAR[name]
    fs, fc = np.sin(f[6]), np.cos(f[6])
    p, n = moved(*moved(p, n, turn), np.array([[1, 0, 0], [0, fc, fs], [0, -fs, fc]]) @ np.diag(f[:3]), f[3:6])
    add("far", p, n, uv)
    if scoped:
        add("pickup", *moved(p, n, *PICKUP), uv)
    return out


def aims_light():
    """One lit: its tube, bright along the middle and deep red at its edges, and what it throws on the panel."""
    (a0, h0), (a1, h1) = AIMS_LIGHT
    along = np.array([a1 - a0, h1 - h0])
    size = np.hypot(*along)
    along /= size
    across = np.array([along[1], -along[0]])  # to the front
    middle = np.array([a0 + a1, h0 + h1]) / 2
    tris = [[], [], []]
    place = lambda u, v, y: (middle[0] + across[0] * u + along[0] * v, y, middle[1] + across[1] * u + along[1] * v)

    def quad(points, normals, uvs):
        for k in ((0, 1, 2), (0, 2, 3)):
            q = np.array([points[i] for i in k])
            m = np.array([normals[i] for i in k], float)
            if np.cross(q[1] - q[0], q[2] - q[0]) @ m.sum(0) < 0:
                k = k[::-1]
            tris[0].append([points[i] for i in k])
            tris[1].append([normals[i] for i in k])
            tris[2].append([uvs[i] for i in k])

    wide, high, side = .0088, .0190, 256  # half of the lit place on the panel; the left half of the picture is it, the right the tube
    at = lambda u, v: (.25 + u / wide * .16, .5 - v / high * .49)
    ring = [(-wide, -high), (wide, -high), (wide, high), (-wide, high)]
    quad([place(*q, AIMS_PANEL) for q in ring], [(0, 1, 0)] * 4, [at(*q) for q in ring])
    y, r = AIMS_TUBE
    steps, ends = 12, [(-size / 2 - r, .02), (-size / 2 - r * .7, .72), (-size / 2, 1), (size / 2, 1), (size / 2 + r * .7, .72), (size / 2 + r, .02)]
    for (v0, k0), (v1, k1) in zip(ends, ends[1:]):
        for i in range(steps):
            t0, t1 = (np.pi * (i + q) / steps for q in (0, 1))
            points, normals, uvs = [], [], []
            for t, v, k in ((t0, v0, k0), (t1, v0, k0), (t1, v1, k1), (t0, v1, k1)):
                points.append(place(-np.cos(t) * r * k, v, y + np.sin(t) * r * k))
                normals.append(np.array(place(-np.cos(t), 0, np.sin(t))) - place(0, 0, 0))
                uvs.append((.75 - np.cos(t) * .15, .5 + v / size * .8))
            quad(points, normals, uvs)
    x, h = np.meshgrid((np.arange(side) + .5) / side, (np.arange(side) + .5) / side)
    u, v = (x - .25) / .16 * wide, (.5 - h) / .49 * high
    far = np.hypot(u, np.maximum(0, np.abs(v) - size / 2))
    fades = np.clip(1 - far / .0048, 0, 1) ** .7  # round about it, nothing left at the picture's edge
    glow = (.16 * np.exp(-np.maximum(0, far - .0020) / .0015) + .07 * np.exp(-far / .0045)) * fades
    panel = np.array(AIMS_DARK)[None, None] + glow[..., None] * (.62, .030, .012)
    of = np.abs(x - .75) / .15
    of = np.clip(of, 0, 1)[..., None]
    tube = np.array((.46, .062, .042)) * (1 - of) ** 1.5 + np.array((.27, .012, .008)) * (1 - (1 - of) ** 1.5) * (1 - .55 * of ** 3)
    picture_ = np.where((x < .5)[..., None], panel, tube).clip(0, 1)
    picture_ = np.where(picture_ < .0031308, picture_ * 12.92, 1.055 * np.maximum(picture_, 1e-9) ** (1 / 2.4) - .055)
    p, n, uv = map(np.array, tris)
    n = n / np.linalg.norm(n, axis=2, keepdims=True)
    return p, n, uv, Image.fromarray((picture_ * 255).round().astype("u1"))


def aims():
    p, n, uv, part = shape("xm29")
    look = picture("xm29", uv)
    d = ImageDraw.Draw(look)
    for (x, y, r), colour in ((AIMS_EYE, (74, 14, 10)), (AIMS_FRONT, (14, 20, 28))):
        d.ellipse([v * look.width for v in (x - r, y - r, x + r, y + r)], colour)
    x, y, r = AIMS_FRONT  # a soft gleam on it
    d.ellipse([v * look.width for v in (x - r * .6, y - r * .65, x + r * .1, y - r * .15)], (44, 62, 80))
    s, c = np.sin(AIMS_SLANT), np.cos(AIMS_SLANT)
    turn = np.array([[0, -s, c], [1, 0, 0], [0, c, s]])
    out, rings = [], [[], [], []]
    for along, wide, up, way, (u, v, r) in AIMS_GLASSES:
        ring = [(np.cos(2 * np.pi * i / 48), np.sin(2 * np.pi * i / 48)) for i in range(48)]
        for i in range(48):
            three = [(0, 0), ring[i], ring[(i + 1) % 48]][::way]
            rings[0].append([(along, y * wide, up + z * wide) for y, z in three])
            rings[1].append([np.array([way, y * .35, z * .35]) / np.hypot(1, .35 * np.hypot(y, z)) for y, z in three])
            rings[2].append([(u + y * r * .97, v - z * r * .97) for y, z in three])
    rings = [np.array(v) for v in rings]

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"xm29 {what}: {len(p)} triangles")

    for i, what in enumerate(("body", "trigger", "lever", "magazine", "grenades")):
        k = part == i
        own = p[k], n[k], uv[k]
        if not i:
            own = [np.concatenate(v) for v in zip(own, rings)]
        q, m = moved(*own[:2], turn)
        if i:
            q = q - np.array(AIMS_PARTS[what])
        add(what, q, m, own[2], None if i else look)
    q, m, w = (np.concatenate(v) for v in zip(shape("xm29_far")[:3], rings))
    sizes, at, pitch, yaw = AIMS_FAR
    a, b, e, f = np.sin(pitch), np.cos(pitch), np.sin(yaw), np.cos(yaw)
    q, m = moved(*moved(q, m, turn), np.array([[1, 0, 0], [0, b, a], [0, -a, b]]) @ np.array([[f, 0, e], [0, 1, 0], [-e, 0, f]]) @ sizes, at)
    add("far", q, m, w)
    add("pickup", *moved(q, m, *AIMS_PICKUP), w)
    p, n, uv, look = aims_light()
    add("light", *moved(p, n, turn), uv, look)
    return out


def level_gun(name, magic, slant, parts, far, pickups, glasses, silencer=None, frame=None, others=1):
    p, n, uv, part = shape(name)
    look = picture(name, uv)
    uv = matte(name, uv)
    d = ImageDraw.Draw(look)
    rings = [[], [], []]
    ring = [(np.cos(2 * np.pi * i / 48), np.sin(2 * np.pi * i / 48)) for i in range(48)]
    for (along, wide, up, way, colour), (u, v, r) in zip(glasses, (EYE, FRONT)):
        d.ellipse([q * look.width for q in (u - r, v - r, u + r, v + r)], colour)
        if way > 0:  # a soft gleam on it
            d.ellipse([q * look.width for q in (u - r * .6, v - r * .65, u + r * .1, v - r * .15)], tuple(int(c * 1.8) for c in colour))
        for i in range(48):
            three = [(0, 0), ring[i], ring[(i + 1) % 48]][::way]
            rings[0].append([(along, y * wide, up + z * wide) for y, z in three])
            rings[1].append([np.array([way, y * .35, z * .35]) / np.hypot(1, .35 * np.hypot(y, z)) for y, z in three])
            rings[2].append([(u + y * r * .97, v - z * r * .97) for y, z in three])
    if frame:  # the black ring between the glass to the eyes and the scope's edge, as the game's own has
        (along, wide, up, way, _), (u, v, r), (edge, reach) = glasses[0], EYE, frame
        for i, (shade, inner, outer) in enumerate((((3, 3, 4), (along, wide), (along + (edge - along) * .55, wide + (reach - wide) * .82)),
                                                   ((15, 15, 16), (along + (edge - along) * .55, wide + (reach - wide) * .82), (edge, reach)))):
            place = u + r * (.76 + .16 * i), v + r * .84  # beside the glass's circle in the picture
            d.rectangle([q * look.width for q in (place[0] - r * .07, place[1] - r * .1, place[0] + r * .07, place[1] + r * .1)], shade)
            for k in range(48):
                at = lambda j, of: (of[0], ring[j % 48][0] * of[1], up + ring[j % 48][1] * of[1])
                q = [at(k, inner), at(k, outer), at(k + 1, outer), at(k + 1, inner)]
                for three in ((q[0], q[1], q[2]), (q[0], q[2], q[3])):
                    rings[0].append(three[::way])
                    rings[1].append([(way, 0, 0)] * 3)
                    rings[2].append([place] * 3)
    with_rings = lambda *of: [np.concatenate(v) for v in zip(of, map(np.array, rings))] if glasses else of
    turned = lambda a: (np.sin(a), np.cos(a))
    (s, c), (t, e) = map(turned, slant)
    turn = np.array([[e, -t, 0], [t, e, 0], [0, 0, 1]]) @ np.array([[0, -s, c], [1, 0, 0], [0, c, s]])
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"{name} {what}: {len(p)} triangles")

    for i, at in enumerate(parts):
        k = part == i
        own = (p[k], n[k], uv[k]) if i else with_rings(p[k], n[k], uv[k])
        add(i, *moved(own[0], own[1], turn, -np.array(at, float)), own[2], None if i else look)
    p, n, uv, part = shape(name + "_far")
    uv = matte(name + "_far", uv)
    # the silencer apart: by its own mark, or all that lies further along
    without = part != len(parts) - 1 if silencer is True else p.mean(1)[:, 0] < (silencer or 9)
    sizes, at, pitch, yaw = far
    (a, b), (e, f) = turned(pitch), turned(yaw)
    to_far = np.array([[1, 0, 0], [0, b, a], [0, -a, b]]) @ np.array([[f, 0, e], [0, 1, 0], [-e, 0, f]]) @ np.diag(sizes)
    q, m, w = with_rings(p[without], n[without], uv[without])
    q, m = moved(*moved(q, m, turn), to_far, at)
    add("far", q * others, m, w)  # about the grip
    for i, way in enumerate(pickups):
        add(f"pickup {i}", *moved(q, m, *way), w)
    if silencer:
        add("far silencer", *moved(*moved(p[~without], n[~without], turn), to_far, at), uv[~without])
    return out


def launcher(name, places):
    """The body with its glasses, the rockets that come out as one piece, the far one, the two lying and what shines, if it has any."""
    p, n, uv, part = shape(name)
    look = picture(name, uv[part < 2])
    lens = Image.open(os.path.join(SHAPES, name + "_lens.png"))
    rings = [[], [], []]
    ring = [(np.cos(2 * np.pi * i / 48), np.sin(2 * np.pi * i / 48)) for i in range(48)]
    for i, ((along, wide, across, up, way), (u, v, r)) in enumerate(zip(places, (EYE, FRONT))):
        side = round(2 * r * look.width)
        look.paste(lens.crop((i * 128, 0, i * 128 + 128, 128)).resize((side, side), Image.LANCZOS), (round((u - r) * look.width), round((v - r) * look.width)))
        for k in range(48):
            three = [(0, 0), ring[k], ring[(k + 1) % 48]][::way]
            rings[0].append([(along, across + y * wide, up + z * wide) for y, z in three])
            rings[1].append([np.array([way, y * .35, z * .35]) / np.hypot(1, .35 * np.hypot(y, z)) for y, z in three])
            rings[2].append([(u + way * y * r * .97, v - z * r * .97) for y, z in three])  # as whoever looks at it sees it
    with_rings = lambda *of: [np.concatenate(v) for v in zip(of, map(np.array, rings))]
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"{name} {what}: {len(p)} triangles")

    held = LAUNCHER_HELD, LAUNCHER_AT
    q, m, w = with_rings(*(a[part == 0] for a in (p, n, uv)))
    add("body", *moved(q, m, *held), w, look)
    add("rockets", *moved(p[part == 1], n[part == 1], *held), uv[part == 1])
    q, m, w = with_rings(*shape(name + "_far")[:3])
    for what, way in ("far", LAUNCHER_FAR), ("pickup", LAUNCHER_PICKUP):
        add(what, *moved(*moved(q, m, *held), *way), w)
    a, b = moved(q, m, LAUNCHER_LYING)
    low, high = a.min((0, 1)), a.max((0, 1))
    add("lying", a - (low + high) / 2, b, w)
    k = part == 2
    if k.any():
        add("lights", *moved(p[k], n[k], *held), uv[k], Image.open(os.path.join(SHAPES, "launcher_screen.png")).convert("RGB"))
    return out


def flat(shapes):
    """Flat outlines on its face, in half widths, to the eyes; all of one dot of the picture."""
    points = []
    for s in shapes:
        points += [[(x * UNIT, FACE, z * UNIT) for x, z in (s[0], s[i], s[i + 1])] for i in range(1, len(s) - 1)]
    points = np.array(points, float)
    return points, np.tile([0., -1, 0], (len(points), 3, 1)), np.full((len(points), 3, 2), .5)


def figure(sign):
    w, h, t, m = WIDE, HIGH, THICK, .017
    out = []
    for bar, (x0, z0, x1, z1) in dict(a=(-w, h, w, h), d=(-w, -h, w, -h), g=(-w, 0, w, 0), f=(-w, 0, -w, h), b=(w, 0, w, h),
                                      e=(-w, -h, -w, 0), c=(w, -h, w, 0)).items():
        if bar not in BARS[sign]:
            continue
        p = [(x0 + m, z0 - t), (x1 - m, z0 - t), (x1 - m + t * .8, z0), (x1 - m, z0 + t), (x0 + m, z0 + t), (x0 + m - t * .8, z0)] if z0 == z1 else \
            [(x0 - t, z0 + m), (x0, z0 + m - t * .8), (x0 + t, z0 + m), (x0 + t, z1 - m), (x0, z1 - m + t * .8), (x0 - t, z1 - m)]
        out.append([(TENS + x + LEAN * z, FIGURE_UP + z) for x, z in p])
    return flat(out)


def scene_shade(n):
    """The scene in the lift shaft has no light of its own: the console's charge there has it in its vertices, dim, more of
    it on the face, the top and one side. In white ours shone, the magnets behind most of all."""
    return 50 + 58 * np.clip(n @ np.array([-.92, 1, -.76]), 0, 1.15)


def darker(look, p, uv):
    """The charge's case a third darker, its keys and lights as they are, and the magnets on its back, bright steel on the
    picture, darker than the case."""
    a = np.asarray(look).astype(float)
    side = look.width
    grey = np.clip(1 - (a.max(-1) - 78) / 30, 0, 1) * np.clip(1 - (a.max(-1) - a.min(-1) - 14) / 14, 0, 1)
    a *= (1 - .34 * grey)[..., None]
    at = (uv.mean(1) * side).astype(int).clip(0, side - 1)
    on_back = (p[..., 1].mean(1) > .03) & (np.asarray(look)[at[:, 1], at[:, 0]].mean(-1) > 90)
    mask = Image.new("L", (side, side))
    d = ImageDraw.Draw(mask)
    for t in uv[on_back] * side:
        d.polygon([tuple(q) for q in t], fill=255, outline=255)
    steel = np.asarray(mask.filter(ImageFilter.MaxFilter(3))) > 0
    a[steel] = a[steel] * .13 + np.array([1, 1, 2])
    return Image.fromarray(a.round().clip(0, 255).astype("u1"))


def charge():
    out = []

    def floored(name):
        """Its shape, with a dark floor under the seam between the two plates of its face, else open to what is behind."""
        p, n, uv, _ = shape(name)
        x, low, high = .9, -.72, .02
        a, b, c, d = ((v * UNIT, FLOOR, w * UNIT) for v, w in ((-x, low), (x, low), (x, high), (-x, high)))
        return (np.concatenate([p, [[a, b, c], [a, c, d]]]), np.concatenate([n, np.tile([0., -1, 0], (2, 3, 1))]),
                np.concatenate([uv, np.full((2, 3, 2), DARK)]))

    def add(what, p, n, uv, image=None, shade=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels, shade)[0])
        print(f"charge {what}: {len(p)} triangles")

    p, n, uv = floored("timed_charge")
    look = picture("timed_charge", uv)
    x, y = (int(v * look.width) for v in DARK)
    look = darker(look, p, uv)
    ImageDraw.Draw(look).rectangle((x - 12, y - 12, x + 12, y + 12), (5, 5, 6))
    add("held", *moved(*moved(p, n, CASE, HELD_AT), HOLD), uv, look)
    p, n, uv = floored("timed_charge_far")
    p, n = moved(p, n, CASE, PLACED_AT)
    add("placed", p, n, uv)
    add("pickup", *moved(p, n, *PICKUPS[0]), uv)
    add("demo", *moved(p, n, *PICKUPS[1]), uv, None, scene_shade)
    red = Image.new("RGB", (64, 64), (255, 34, 22))
    for sign in "0123456789":
        p, n, uv = figure(sign)
        add(sign, *moved(p, n, CASE), uv, None if out[4:] else red)
    x, z, w, h = LIGHT
    p, n, uv = flat([[(x - w, z - h), (x + w, z - h), (x + w, z + h), (x - w, z + h)]])
    add("light", *moved(p, n, CASE), uv)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    ap.add_argument("names", nargs="*", help="only these")
    args = ap.parse_args()
    all_ = {"sg552": (b"SGR1", lambda: gun("sg552", True)), "sg552_arctic": (b"SGA1", lambda: gun("sg552_arctic", False)),
            **{name: (g["magic"], lambda name=name, g=g: level_gun(name, **g)) for name, g in GUNS.items()},
            **{name: (magic, lambda name=name, places=places: launcher(name, places)) for name, (magic, places) in LAUNCHERS.items()},
            "xm29": (b"XM91", aims), "timed_charge": (b"TCH1", charge)}
    for name in args.names or all_:
        magic, parts = all_[name]
        path = os.path.join(args.out, name + ".pcg")
        data = magic + b"".join(parts())
        with open(path, "wb") as f:
            f.write(data)
        print(os.path.getsize(path), "bytes:", path)


if __name__ == "__main__":
    main()
