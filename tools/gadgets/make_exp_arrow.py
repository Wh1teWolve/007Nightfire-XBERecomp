"""Makes the head of the Delta Repeater's exploding arrows: a copper case with a point and four blades, its base thicker and
painted dark red, "HE" on it between each two blades.

    python tools/gadgets/make_exp_arrow.py [--out FOLDER]

It writes src/data/delta_repeater_exp.pcg, which the build copies beside the exe into models/ (src/game/weapon_models.cpp
draws it over the point of the ordinary arrow of make_weapons.py's crossbow, which it covers): the one on an arrow by itself,
the one for others' hands and the one on the ground, each in the space of that mesh. Shape, picture and letters are all made here.

The crossbow's own axes: x to the point, y across and z up, in metres.
"""
import argparse
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

SHAFT = .0841                              # how high the arrow lies on the bow
SCALE, ABOUT = 1.18, .704                  # drawn a little larger, from the end of the shaft on
RED_FROM, RED_TO, POINT = .7100, .7328, .7830
RINGS, RING_HALF, RING_OVER = (.7335, .7378), .0015, .0013
CASE, SWELL = .0142, .22                   # its radius, and how much more at the base
BLADES = np.pi / 4 + np.arange(4) * np.pi / 2
THICK, GROUND = .0010, .0042               # half a blade, and the width of its sharp edge
LEAD, BACK = np.array([(POINT - .0010, .0098), (.7185, .0445)]), np.array((.7095, .0100))
SIDE, ROUND_PART = 1024, .80               # the picture: what is round in its upper part, a blade in the rest


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def case(x):
    """The radius of the copper case: drawn in towards the point, thicker towards its base."""
    front = np.interp(x, [POINT - .0400, POINT - .0330, POINT - .0250, POINT - .0150, POINT - .0070, POINT], [CASE, .0137, .0127, .0111, .0097, .0084])
    base = 1 + SWELL * smooth((.7620 - x) / (.7620 - .7200))
    shoulder = np.interp(x, [.7100, .7110, .7124, .7142, .7160], [.0112 / .0173, .0140 / .0173, .955, .99, 1])
    return front * base * shoulder


def outline(fine):
    """Along and out, from the shaft to the point."""
    out = [(.6799, .0044), (.6828, .0068)]
    if fine:
        for i in range(8):
            out += [(.6832 + i * .0022, .0080), (.6843 + i * .0022, .0094)]
        out += [(.7006, .0080), (.7012, .0112), (.7070, .0112), (.7078, .0105), (.7099, .0105)]
    else:
        out += [(.6830, .0088), (.7004, .0088), (.7006, .0112), (.7074, .0112), (.7099, .0105)]
    xs = [.7100, .7110, .7124, .7142] + list(np.arange(.7160, .7318, .0026)) if fine else [.7100, .7118, .7150, .7240]
    out += [(x, float(case(x))) for x in xs]
    for ring in RINGS if fine else (sum(RINGS) / 2,):
        half = RING_HALF if fine else .0036
        r = float(case(ring))
        out += [(ring - half, float(case(ring - half))), (ring - half + .0001, r + RING_OVER * .7), (ring - half + .0005, r + RING_OVER),
                (ring + half - .0005, r + RING_OVER), (ring + half - .0001, r + RING_OVER * .7), (ring + half, float(case(ring + half)))] if fine else \
               [(ring - half, r + RING_OVER * .5), (ring + half, r + RING_OVER * .4)]
    out += [(x, float(case(x))) for x in (np.arange(.7410, POINT - .001, .0040) if fine else (.7560, .7700))]
    seat, tip = POINT + .0060, .0270
    out += [(POINT, float(case(POINT))), (POINT + .0001, .0098), (POINT + .0032, .0098), (POINT + .0038, .0088), (seat, .0086)] if fine else [(POINT, .0098), (seat, .0086)]
    return out + [(seat + tip * .35, .0062), (seat + tip * .7, .0030), (seat + tip, .0002)]


START, END = .6799, POINT + .0330


def row(x):
    """Where along the picture: the red base has twice the room of the rest."""
    at = lambda q: (q - START) + np.clip(q - RED_FROM, 0, RED_TO - RED_FROM)
    return (1 - at(np.asarray(x, float)) / at(END)) * ROUND_PART * .985 + .004


def lathe(profile, sides, crease=32):
    """The round part's triangles, its normals smooth but for sharp steps."""
    p = np.array(profile)
    d = np.diff(p, axis=0)
    way = np.arctan2(d[:, 1], d[:, 0])                    # of each stretch
    out = np.stack([-np.sin(way), np.cos(way)], -1)       # its normal: along, out
    points, normals, uvs = [], [], []
    turn = 2 * np.pi * np.arange(sides + 1) / sides
    at = lambda k, t: (p[k, 0], p[k, 1] * np.cos(t), p[k, 1] * np.sin(t))
    faces = lambda n, t: (n[0], n[1] * np.cos(t), n[1] * np.sin(t))
    bend = lambda a, b: abs((way[a] - way[b] + np.pi) % (2 * np.pi) - np.pi) < np.radians(crease)
    for i in range(len(d)):
        first = out[i] + (out[i - 1] if i and bend(i, i - 1) else 0)
        last = out[i] + (out[i + 1] if i + 1 < len(d) and bend(i, i + 1) else 0)
        first, last = first / np.linalg.norm(first), last / np.linalg.norm(last)
        v0, v1 = row(p[i, 0]), row(p[i + 1, 0])
        for j in range(sides):
            a, b = turn[j], turn[j + 1]
            u, w = j / sides, (j + 1) / sides
            for three in (((i, a, first, u, v0), (i, b, last * 0 + first, w, v0), (i + 1, b, last, w, v1)), ((i, a, first, u, v0), (i + 1, b, last, w, v1), (i + 1, a, last, u, v1))):
                points.append([at(k, t) for k, t, *_ in three])
                normals.append([faces(n, t) for _, t, n, *_ in three])
                uvs.append([(s, q) for *_, s, q in three])
    return points, normals, uvs


BLADE_X, BLADE_R = (.7090, .7830), (.0030, .0450)


def on_blade(x, r):
    return (.01 + (x - BLADE_X[0]) / (BLADE_X[1] - BLADE_X[0]) * .60, ROUND_PART + .012 + (BLADE_R[1] - r) / (BLADE_R[1] - BLADE_R[0]) * (1 - ROUND_PART - .020))


def blade_lines():
    """The line where the ground edge ends, from the point back."""
    along = (LEAD[1] - LEAD[0]) / np.linalg.norm(LEAD[1] - LEAD[0])
    inward = np.array([along[1], -along[0]])
    inward = inward if inward[1] < 0 else -inward
    back = (BACK - LEAD[1]) / np.linalg.norm(BACK - LEAD[1])
    return np.array([LEAD[0] + inward * GROUND, LEAD[1] + back * GROUND * 1.12])


def blades():
    points, normals, uvs = [], [], []
    inner = blade_lines()

    def face(corners, normal, picture):
        normal = np.array(normal, float) / np.linalg.norm(normal)
        for k in range(1, len(corners) - 1):
            three = [corners[0], corners[k], corners[k + 1]]
            q = np.array([c for c, _ in three])
            if np.cross(q[1] - q[0], q[2] - q[0]) @ normal < 0:
                three = three[::-1]
            points.append([c for c, _ in three])
            normals.append([normal] * 3)
            uvs.append([on_blade(*(picture or w)) for _, w in three])

    for t in BLADES:
        out, off = np.array([0, np.cos(t), np.sin(t)]), np.array([0, -np.sin(t), np.cos(t)])
        at = lambda p, side: (np.array([p[0], 0, 0]) + out * p[1] + off * side * THICK, tuple(p))
        foot = np.array((LEAD[0][0], .0040))
        for side in (-1, 1):
            face([at(p, side) for p in (foot, inner[0], inner[1], BACK)], off * side, None)
            slope = np.array([0, *(LEAD[1] - LEAD[0])[::-1] * (-1, 1)])[[1, 2]]  # out of the ground edge, along and out
            slope = slope / np.linalg.norm(slope) * (1 if slope[1] > 0 else -1)
            tilt = off * side * GROUND + (np.array([slope[0], 0, 0]) + out * slope[1]) * THICK
            face([at(LEAD[0], 0), at(LEAD[1], 0), at(inner[1], side), at(inner[0], side)], tilt, None)
        behind = np.array([BACK[1] - LEAD[1][1], LEAD[1][0] - BACK[0]])
        behind = behind if behind[0] < 0 else -behind
        face([at(BACK, -1), at(BACK, 1), at(inner[1], 1), at(LEAD[1], 0), at(inner[1], -1)], np.array([behind[0], 0, 0]) + out * behind[1], (.7300, .0250))
    return points, normals, uvs


def shape(fine):
    parts = zip(lathe(outline(fine), 64 if fine else 18), blades())
    points, normals, uvs = (np.concatenate([np.array(a, float), np.array(b, float)]) for a, b in parts)
    points = (points - (ABOUT, 0, 0)) * SCALE + (ABOUT, 0, SHAFT)
    return points, normals, uvs


# --- its picture
COPPER, RED, DARK, STEEL, TIP, PAINT = ((186, 114, 80), (72, 23, 20), (44, 44, 47), (124, 126, 128), (45, 45, 48), (196, 190, 172))


def grain(rng, high, wide, soft_down, soft_across):
    """Noise from -1 to 1 that meets itself at the sides."""
    a = np.fft.rfft2(rng.standard_normal((high, wide)))
    fy, fx = np.fft.fftfreq(high)[:, None], np.fft.rfftfreq(wide)[None]
    a = np.fft.irfft2(a * np.exp(-2 * np.pi ** 2 * ((fy * soft_down) ** 2 + (fx * soft_across) ** 2)), (high, wide))
    return np.clip(a / (a.std() * 2.5), -1, 1)


def letters(size):
    """HE as a stencil cuts it, white on black, upright."""
    k = 8
    high = size * k
    bar, gap, wide = round(high * .18), round(high * .06), round(high * .66)
    image = Image.new("L", (2 * wide + round(high * .26), high))
    d = ImageDraw.Draw(image)
    box = lambda x0, y0, x1, y1: d.rectangle((x0, y0, x1 - 1, y1 - 1), 255)
    box(0, 0, bar, high)
    box(wide - bar, 0, wide, high)
    box(bar + gap, (high - bar) // 2, wide - bar - gap, (high + bar) // 2)
    x = wide + round(high * .26)
    box(x, 0, x + bar, high)
    for y, end in ((0, wide), ((high - bar) // 2, wide - bar // 2), (high - bar, wide)):
        box(x + bar + (0 if y != (high - bar) // 2 else gap), y, x + end, y + bar)
    return image.resize((image.width // k, size), Image.LANCZOS)


def picture():
    rng = np.random.default_rng(7)
    high = round(SIDE * ROUND_PART)
    places = np.linspace(START, END, 20001)
    x = np.interp((np.arange(high) + .5) / SIDE, row(places)[::-1], places[::-1])
    t = (np.arange(SIDE) + .5) / SIDE * 2 * np.pi
    p = np.array(outline(True))
    order = np.maximum.accumulate(p[:, 0] + np.arange(len(p)) * 1e-9)
    r = np.interp(x, order, p[:, 1])
    fine_brush, brush, blotch = grain(rng, high, SIDE, .8, 14), grain(rng, high, SIDE, 3, 60), grain(rng, high, SIDE, 26, 34)
    speck = grain(rng, high, SIDE, 1.2, 1.2)
    a = np.zeros((high, SIDE, 3))
    of = lambda c: np.array(c, float)[None, None]
    ring = np.min([np.abs(x - q) for q in RINGS], 0) <= RING_HALF
    red, copper = (x >= .7099) & (x < .7322) & ~ring, (x >= .7322) & (x < POINT) & ~ring
    steel, tip = x < .7099, x >= POINT
    a[steel] = of(STEEL)[0] * (1 + .05 * brush + .05 * fine_brush)[steel][..., None]
    a[tip] = of(TIP)[0] * (1 + .10 * blotch + .05 * fine_brush)[tip][..., None]
    a[ring] = of(DARK)[0]
    a[copper] = of(COPPER)[0] * (1 + .06 * brush + .05 * fine_brush + .06 * blotch)[copper][..., None]
    a[red] = of(RED)[0] * (1 + .07 * blotch + .035 * speck)[red][..., None]
    # the letters: round the base, their heads to the point
    size = 44
    word = np.asarray(letters(size), float) / 255
    middle = np.searchsorted(-x, -.7212)
    for q in range(4):
        across = (np.arange(word.shape[1]) - word.shape[1] // 2 + round((q * np.pi / 2) / (2 * np.pi) * SIDE)) % SIDE
        down = np.arange(size) + middle - size // 2
        worn = np.clip(.90 + .10 * speck[np.ix_(down, across)] - .35 * np.clip(blotch[np.ix_(down, across)] - .55, 0, 1), 0, 1)
        k = (word * worn)[..., None]
        a[np.ix_(down, across)] = a[np.ix_(down, across)] * (1 - k) + of(PAINT)[0] * k
    # hollows: beside what stands out, and along the blades' feet
    about = np.array([np.interp(x + s, order, p[:, 1]) for s in np.linspace(-.0016, .0016, 17)]).max(0)
    a *= (1 - .62 * np.clip((about - r) / .0022, 0, 1))[:, None, None]
    near = np.min([np.abs((t - b + np.pi) % (2 * np.pi) - np.pi) for b in BLADES], 0)[None] * r[:, None]
    foot = smooth((x - .7095) / .003) * smooth((POINT - x) / .004)
    a *= (1 - .42 * foot[:, None] * np.exp(-np.maximum(near - THICK, 0) / .0018))[..., None]
    out = np.zeros((SIDE, SIDE, 3))
    out[:high] = a
    # a blade: its flat dark and brushed along, the ground edge lighter, darker at its foot
    rest = SIDE - high
    v, u = np.mgrid[high:SIDE, 0:SIDE] + .5
    bx = BLADE_X[0] + (u / SIDE - .01) / .60 * (BLADE_X[1] - BLADE_X[0])
    br = BLADE_R[1] - (v / SIDE - ROUND_PART - .012) / (1 - ROUND_PART - .020) * (BLADE_R[1] - BLADE_R[0])
    q0, q1 = blade_lines()
    n = np.array([-(q1 - q0)[1], (q1 - q0)[0]]) / np.linalg.norm(q1 - q0)
    n = n if n[1] > 0 else -n
    over = (bx - q0[0]) * n[0] + (br - q0[1]) * n[1]
    ground = smooth(over / .0003 + .5)[..., None]
    scratches, dirt = grain(rng, rest, SIDE, .7, 26), grain(rng, rest, SIDE, 16, 22)
    b = of((62, 62, 65)) * (1 + .07 * scratches + .10 * dirt)[..., None] * (1 - ground) + of((112, 113, 116)) * (1 + .10 * scratches)[..., None] * ground
    b *= (1 - .45 * np.exp(-np.maximum(br - case(bx), 0) / .0022))[..., None]
    out[high:] = b
    return Image.fromarray(out.clip(0, 255).round().astype("u1"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    ap.add_argument("--picture", help="where to save its picture too")
    args = ap.parse_args()
    bow = weapons.GUNS["delta_repeater"]
    s, c = np.sin(bow["slant"][0]), np.cos(bow["slant"][0])
    turn = np.array([[0, -s, c], [1, 0, 0], [0, c, s]])  # as make_weapons.py lays that bow
    look = picture()
    if args.picture:
        look.save(args.picture)
    out = []

    def add(what, p, n, uv, image=None):
        out.append(tool.record(p, n, uv, np.zeros(len(p), int), image or Image.new("RGB", (4, 4)), fine_dxt1.levels)[0])
        print(f"exploding arrow {what}: {len(p)} triangles")

    p, n, uv = shape(True)
    add("head", *weapons.moved(p, n, turn, -np.array(bow["parts"][6], float)), uv, look)
    p, n, uv = shape(False)
    sizes, at = bow["far"][:2]
    p, n = weapons.moved(*weapons.moved(p, n, turn), np.diag(sizes), at)
    add("far", p, n, uv)
    add("pickup", *weapons.moved(p, n, *bow["pickups"][0]), uv)
    path = os.path.join(args.out, "delta_repeater_exp.pcg")
    with open(path, "wb") as f:
        f.write(b"DRX1" + b"".join(out))
    print(os.path.getsize(path), "bytes:", path)


if __name__ == "__main__":
    main()
