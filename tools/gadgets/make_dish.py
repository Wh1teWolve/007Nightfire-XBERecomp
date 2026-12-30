"""Makes the satellite dish of Demolition and Bomb Defusal anew: src/data/dish.pcg.

    python tools/gadgets/make_dish.py [--out FOLDER] [--picture PNG]

Shape and picture are our own, to the measures of the game's mesh 0x200064E, so it stands in the same place: a block 1.66 m
square and 0.51 m high, a bowl of 0.88 m whose rim has its middle at (-.27, 1.757, 0) and which looks to -x and up, 2.55 m
high in all. The axes are the game's, in metres, the origin in the middle of the block's underside. The paint is a middling
grey, as on the game's own; what makes it light or dark is baked into the corners' colours (baked_light.py).
"""
import argparse
import os
from concurrent.futures import ThreadPoolExecutor

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")      # its own threads and those of baked_light.py do not go together

import numpy as np  # noqa: E402

import low_poly
from prop_kit import (Kit, bake, bar, box_off, dark, filled_cells, line, lit, mix, pack, ring_off, rough, round_section, rounded, screws, small, tool,
                      turn, unit, within, write)

SIDE = 1024
OPEN = .66      # how open every place lies, for the dirt: the same all over, as nothing in the picture tells of light
R, DEEP, FLAT = .872, .304, .27
RIM = np.array([-.270, 1.757, 0.])
LOOKS = unit((-.899, .438, 0))
ACROSS = np.array([0., 0, 1])
RISES = np.cross(ACROSS, LOOKS) * (1 if np.cross(ACROSS, LOOKS)[1] > 0 else -1)
BOWL = np.stack([np.cross(RISES, LOOKS), RISES, LOOKS], 1)      # its own axes: across, up, where it looks
ALONG = BOWL @ np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]])        # for what is turned about where it looks


def depth(r):
    return -DEEP * (1 - np.clip((np.asarray(r, float) - FLAT) / (R - FLAT), 0, 1) ** 1.25)


def plates(c, q):
    """The slab's top: four plates with rivets along their seams."""
    x, z = np.abs(q[:, 0]), np.abs(q[:, 1])
    far, along = np.maximum(x, z), np.minimum(x, z)
    c = dark(c, .46 * line(far - .60, .010, .006) + .40 * line(x - z, .010, .006) * (far < .60) + .28 * np.clip(1 - (np.hypot(x, z) - .46) / .09, 0, 1))
    row = (along / .10 % 1 - .5) * .10
    return dark(c, .50 * within(np.hypot(far - .572, row) - .007, .004) + .50 * within(np.hypot(far - .655, row) - .007, .004))


def build():
    k = Kit()
    STONE = k.material((108, 107, 104), .30, wear=0, dirt=.50)
    CAP = k.material((150, 146, 143), .26, wear=0, dirt=.40)
    GREY = k.material((150, 152, 148), .20, wear=0, dirt=.60)
    DARK = k.material((78, 80, 81), .20, wear=0, dirt=.55)
    HATCH = k.material((94, 97, 97), .22, wear=0, dirt=.65)
    BLUE = k.material((40, 52, 80), .26, wear=0, dirt=.50)
    BOWL_FRONT = k.material((166, 162, 157), .26, wear=0, dirt=.22)
    BOWL_BACK = k.material((134, 136, 134), .24, wear=0, dirt=.50)
    BLACK = k.material((34, 34, 35), .15, wear=0, dirt=0)
    STEEL = k.material((112, 114, 115), .18, wear=0, dirt=.50)

    # the block is one closed skin: the four corners stand out of its walls, with a groove round each
    def outline(d, y):
        """d: how far the corners' faces lie back here."""
        out, a, b, w, r = [], .450 + d, .825 - d, .742, .055
        for i in range(4):
            c, s = np.cos(i * np.pi / 2).round(), np.sin(i * np.pi / 2).round()
            one = [(w, a), (b - .012, a), (b, a + .012)] + [(b - r + r * np.cos(v), b - r + r * np.sin(v)) for v in np.radians((0, 45, 90))] + [(a + .012, b), (a, b - .012), (a, w)]
            out += [(u * c - v * s, y, u * s + v * c) for u, v in one]
        return np.array(out)

    k.loft([outline(d, y) for y, d in ((0, .004), (.166, 0), (.178, .018), (.199, .018), (.211, 0), (.380, 0))], STONE, (False, False), 28, 4)
    for i in range(4):
        with k.at(t=turn((0, 1, 0), 90 * i)):
            if i % 2:       # a hatch of steel in a frame
                k.box((0, .185, .744), (.272, .157, .008), DARK, .005, "z")
                k.box((0, .185, .754), (.250, .135, .009), HATCH, .005, "z", {"Z": lambda c, q: screws(dark(c, .30 * line(box_off(q, 0, 0, .205, .092, .01), .006)), q,
                                                                                                   [(a * .226, b * .112) for a in (-1, 1) for b in (-1, 1)], .008)})
                k.box((.175, .185, .771), (.013, .036, .010), STEEL, .004, "z")
                for y in (-.075, .075):
                    k.rod((-.258, .185 + y - .026, .760), (-.258, .185 + y + .026, .760), .010, STEEL, 6)
            else:           # louvres, over black
                k.box((0, .19, .743), (.330, .158, .003), BLACK, 0, "yYxXz")
                for s in (-1, 1):
                    k.box((s * .342, .19, .755), (.014, .172, .018), DARK, .005, "z")
                for y in (.355, .025):
                    k.box((0, y, .755), (.330, .012, .017), DARK, .004, "zxX")
                for j in range(7):
                    k.box((0, .068 + j * .041, .755), (.329, .023, .003), HATCH, 0, "xXy", t=turn((1, 0, 0), 38), dense=.8)
    # the slab on it, closed below as well
    ring = lambda h, y, r: rounded(0, 0, h, h, r, 3, y)
    k.loft([ring(.690, .3705, .02), ring(.822, .3705, .042), ring(.830, .379, .046), ring(.830, .428, .046), ring(.820, .441, .042), ring(.712, .505, .030), ring(.696, .511, .026)], CAP,
           (True, True), 32, 4, cap_paint=plates)

    # the turntable, round, on a flange with bolts
    k.lathe([(.462, .505), (.462, .527), (.454, .535), (.395, .535)], 32, DARK, caps=(False, False), parts=2, soft=30)
    k.lathe([(.400, .53), (.400, .624), (.421, .640), (.421, .692), (.412, .699), (.412, .708), (.421, .715), (.421, .775), (.406, .790), (.24, .790)], 32, GREY,
            caps=(False, False), parts=2, soft=30, paint=lambda c, q: dark(c, .30 * line(np.abs((q[:, 0] + 5) % .331 - .165), .004) * (q[:, 1] < .02)))
    for i in range(12):
        a = (i + .5) * np.pi / 6
        k.lathe([(.0135, .533), (.0135, .546)], 5, STEEL, (.434 * np.cos(a), 0, .434 * np.sin(a)), caps=(False, True), soft=20, dense=.8)

    # the plate of the yoke, square, two steps
    with k.at((-.020, 0, -.008)):
        k.box((0, .810, 0), (.262, .035, .286), GREY, .008, "y")
        k.box((0, .872, 0), (.238, .048, .262), GREY, .010, "y")
        for x in (-1, 1):
            for z in (-1, 1):
                k.lathe([(.017, .918), (.017, .930)], 5, STEEL, (x * .195, 0, z * .222), caps=(False, True), soft=20)

    # its two arms, an elbow each, with a brace and a cheek where the bowl's axle goes through
    arm = [(-.205, .915), (-.095, .915), (-.095, 1.085), (-.075, 1.107), (.105, 1.118), (.165, 1.150), (.192, 1.195), (.318, 1.455)]
    arm += [(.268 + .062 * np.cos(a), 1.520 + .062 * np.sin(a)) for a in np.radians(np.linspace(-20, 160, 6))]
    arm += [(.100, 1.255), (.075, 1.222), (.040, 1.210), (-.130, 1.200), (-.180, 1.175), (-.205, 1.125)]
    for z in (-.180, .186):
        s = np.sign(z)
        with k.at((0, 0, z)):
            k.slab(arm, .086, GREY, .009)
            k.slab([(.060, .915), (.110, .915), (.158, 1.150), (.112, 1.128)], .050, GREY, .006, .8)
            k.slab([(-.100, .960), (-.075, .915), (.074, .915), (.090, .955), (.080, 1.118), (.050, 1.112), (.040, .985), (-.055, 1.110), (-.098, 1.108)], .022, DARK, .004, .7)
        k.rod((.268, 1.520, z + s * .040), (.268, 1.520, z + s * .062), .046, DARK, 12, .006, caps=(False, True))
        k.rod((.268, 1.520, z + s * .058), (.268, 1.520, z + s * .078), .024, STEEL, 6, caps=(False, True), soft=20)
        for x, y in ((-.150, 1.02), (.215, 1.32)):
            k.rod((x, y, z + s * .040), (x, y, z + s * .053), .013, STEEL, 6, caps=(False, True), soft=20)
    k.rod((.268, 1.520, -.16), (.268, 1.520, .16), .038, STEEL, 12, caps=(False, False))

    # the bowl
    def seams(front):
        def paint(c, q):
            r, a = np.hypot(q[:, 0], q[:, 1]), np.arctan2(q[:, 0], q[:, 1])
            off = np.abs((a / (np.pi / 6) + 100) % 1 - .5) * np.pi / 6 * r
            c = dark(c, .48 * line(np.where(r > .30, off, 1), .009, .005) + .44 * line(r - .60, .009, .005))
            if front:
                beside = np.abs(off - .020)
                at = (r / .052 + .5) % 1 - .5
                c = dark(c, .46 * within(np.hypot(beside, at * .052) - .0065, .004) * (r > .33) * (r < .85))
                about = (a * 72 / (2 * np.pi) + 100) % 1 - .5
                c = dark(c, .46 * within(np.hypot(np.abs(r - .60) - .020, about * 2 * np.pi / 72 * r) - .0065, .004))
                run = np.clip((rough(np.c_[q[:, 0], q[:, 1] * .10, q[:, 0] * 0], .05, 510, 3) - .55) * 5, 0, 1)       # what the rain left, downwards
                c = mix(c, (84, 80, 72), run * .42 * np.clip((r - .25) * 3, 0, 1))
            return dark(c, .30 * np.clip((r - .775) / .02, 0, 1) if front else .22 * np.clip((r - .80) / .07, 0, 1))
        return paint

    many = 48
    a = np.arange(many) * 2 * np.pi / many
    for s, off, kind in ((1, 0, BOWL_FRONT), (-1, -.016, BOWL_BACK)):
        radii = np.array([.0, FLAT, .40, .57, .74, R]) if s > 0 else np.array([FLAT, .44, .66, R])
        q = np.array([[(r * np.sin(v), r * np.cos(v), depth(r) + off) for v in a] for r in radii])
        slope = np.gradient(depth(radii), radii)
        n = np.array([[unit((-g * np.sin(v), -g * np.cos(v), 1.)) * s for v in a] for g in slope])
        t = []
        for i in range(len(radii) - 1):
            for j in range(many):
                w = (j + 1) % many
                t += [((i, j), (i + 1, w), (i + 1, j))] + ([((i, j), (i, w), (i + 1, w))] if radii[i] else [])
        t = np.array(t)[:, ::s]
        p, m = q[t[..., 0], t[..., 1]], n[t[..., 0], t[..., 1]]
        turned = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])[:, 2] * s < 0
        p[turned], m[turned] = p[turned][:, ::-1], m[turned][:, ::-1]
        with k.at(RIM, BOWL):
            k.add(p, m, p[..., :2] * (s, 1), kind, rest=p * (1, 1, 0), dense=1.25 if s > 0 else .8, paint=seams(s > 0))
    # its rolled rim, smooth all round
    tube = np.radians(np.arange(4) * 90 + 45)
    k_rim = [[((R - .002 + .0145 * np.cos(v)) * np.sin(u), (R - .002 + .0145 * np.cos(v)) * np.cos(u), -.008 + .0145 * np.sin(v)) for v in tube] for u in a]
    p, n, f = [], [], []
    for i in range(many):
        for j in range(4):
            c = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]
            for t in ((0, 1, 2), (0, 2, 3)):
                p.append([k_rim[c[v][0] % many][c[v][1] % 4] for v in t])
                n.append([(np.cos(tube[c[v][1] % 4]) * np.sin(a[c[v][0] % many]), np.cos(tube[c[v][1] % 4]) * np.cos(a[c[v][0] % many]), np.sin(tube[c[v][1] % 4])) for v in t])
                f.append([(c[v][0] * .098, c[v][1] * .015) for v in t])
    p, n, f = np.array(p), np.array(n), np.array(f)
    turned = (np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) * n.sum(1)).sum(1) < 0
    p[turned], n[turned], f[turned] = p[turned][:, ::-1], n[turned][:, ::-1], f[turned][:, ::-1]
    with k.at(RIM, BOWL):
        for part in range(4):
            on = np.arange(len(p)) * 4 // len(p) == part
            k.add(p[on], n[on], f[on], HATCH, dense=.7)
        # ribs behind it, and the ring that ties them
        for i in range(12):
            u = i * np.pi / 6
            way = np.array([np.sin(u), np.cos(u), 0])
            rs = np.array([.31, .48, .66, .855])
            tall = np.array([.050, .043, .032, .010])
            side = np.array([np.cos(u), -np.sin(u), 0]) * .009
            low = np.array([way * r + (0, 0, depth(r) - .014) for r in rs])
            high = low - np.c_[np.zeros((4, 2)), tall]
            rings = [np.array([l - side, l + side, g + side, g - side]) for l, g in zip(low, high)]
            k.loft(rings, BOWL_BACK, (False, True), 20, dense=.55)
        ring = np.array([(.60 * np.sin(u), .60 * np.cos(u), depth(.60) - .052) for u in np.arange(33) * np.pi / 16])
        bar(k, ring, round_section(.013, 3), GREY, .5, ())
    # the collar in its middle, eight-sided, and the feed on its three struts
    with k.at(RIM + LOOKS * -DEEP, ALONG):
        k.lathe([(.345, .020), (.335, .046), (.300, .060), (.215, .060), (.205, .050), (.205, .012)], 8, GREY, caps=(False, True), soft=20,
                cap_paint=lambda c, q: dark(c, .3 * line(ring_off(q, 0, 0, .15), .005) + .25 * np.clip((np.hypot(q[:, 0], q[:, 1]) - .15) / .06, 0, 1)))
        k.lathe([(.085, .012), (.085, .085), (.075, .095), (.050, .100), (.050, .150), (.040, .158)], 16, DARK, caps=(False, True), soft=30)
    feed = .175
    with k.at(RIM, BOWL):
        for u in np.radians((0, 120, 240)):
            low = np.array([.555 * np.sin(u), .555 * np.cos(u), depth(.555) + .004])
            high = np.array([.050 * np.sin(u), .050 * np.cos(u), feed - .035])
            k.rod(low, high, .0105, GREY, 6, caps=(False, False), dense=.8)
            k.rod(low - (0, 0, .006), low + (0, 0, .012), .024, STEEL, 7, caps=(False, True), soft=30)
        ripple = lambda z, r: np.array([(r * np.sin(v), r * np.cos(v), z) for v in np.arange(14) * np.pi / 7])
        k.loft([ripple(z, r) for z, r in ((feed - .095, .052), (feed - .088, .062), (feed - .055, .062), (feed - .050, .055), (feed - .010, .055), (feed - .004, .068), (feed + .045, .068),
                                          (feed + .055, .058))], DARK, (False, True), 30)
        k.loft([ripple(z, r) for z, r in ((feed - .150, .020), (feed - .094, .040))], STEEL, (True, False), 30)

    # the housing behind it: dark blue, eight-sided, two ends, our mark on its sides
    def mark(c, q):
        c = dark(c, .4 * line(box_off(q, 0, 0, .070, .070, .008), .004))
        c = mix(c, (188, 96, 30), within(box_off(q, 0, 0, .063, .063, .006)) * .95)
        d = np.abs(q[:, 0]) + np.abs(q[:, 1])
        c = mix(c, (28, 27, 27), within(np.abs(d - .038) / 1.41 - .006))
        c = mix(c, (28, 27, 27), within(ring_off(q, 0, 0, .009)))
        return c

    eight = lambda r, y, b=.86: np.array([(r * f * np.cos(v), y, -r * f * np.sin(v)) for i in range(8) for v, f in
                                          (((i + .5) * np.pi / 4 - .06, 1), ((i + .5) * np.pi / 4 + .06, 1))])
    with k.at(RIM + LOOKS * -DEEP, ALONG):
        k.loft([eight(r, y) for r, y in ((.330, .012), (.375, -.018), (.392, -.030), (.392, -.058), (.374, -.074), (.272, -.236), (.258, -.250), (.220, -.250))], BLUE,
               (False, False), 32, 2, 1.15,
               paint=lambda c, q: dark(c, .30 * line(q[:, 1] + .028, .005)))
        plate = lambda c, q: dark(c, .35 * line(ring_off(q, 0, 0, .165), .005) + .30 * line(ring_off(q, 0, 0, .118), .004))
        k.loft([eight(r, y) for r, y in ((.222, -.262), (.232, -.246))], DARK, (True, False), 20, cap_paint=plate)
        k.lathe([(.040, -.310), (.086, -.306), (.098, -.292), (.098, -.258)], 12, GREY, caps=(True, False), soft=30, cap_paint=lambda c, q: dark(c, .4 * line(ring_off(q, 0, 0, .024), .005)))
        for i in range(8):
            u = i * np.pi / 4
            k.lathe([(.012, -.272), (.012, -.260)], 5, STEEL, (.196 * np.cos(u), 0, .196 * np.sin(u)), caps=(True, False), soft=20)
        # the mark lies on two of the eight sides, a thin plate
        inner, outer = np.array([.372, -.074]), np.array([.272, -.236])
        for i in range(8):
            u = i * np.pi / 4
            f = np.cos(np.pi / 8 - .06)
            m = (inner + outer) / 2
            out = np.array([np.cos(u), 0, -np.sin(u)])
            up = unit(out * (inner[0] - outer[0]) * f + (0, inner[1] - outer[1], 0))
            n = unit(np.cross(np.cross(up, out), up))
            n = n if n @ out > 0 else -n
            t = np.stack([np.cross(up, n), up, n], 1)
            by = out * m[0] * f + (0, m[1], 0)
            if i in (3, 7):
                k.box(by + n * .003, (.070, .070, .004), BLUE, .002, "z", {"Z": mark}, 1.3, t)
            elif i in (0, 4):       # vents
                for j in range(4):
                    k.box(by + n * .003 + up * (j - 1.5) * .026, (.060, .008, .005), DARK, 0, "z", t=t)

    # its cables: out of the housing, down the arm and over the slab to a box
    k.box((.545, .600, .430), (.075, .090, .055), GREY, .008, "y", {"X": lambda c, q: screws(dark(c, .4 * line(box_off(q, 0, 0, .040, .074, .006), .004)), q, [(a * .047, b * .082) for a in (-1, 1) for b in (-1, 1)], .005),
                                                                 "Z": lambda c, q: screws(dark(c, .4 * line(box_off(q, 0, 0, .060, .074, .006), .004)), q, [(a * .067, b * .082) for a in (-1, 1) for b in (-1, 1)], .005)})
    k.box((.545, .514, .430), (.095, .006, .075), DARK, .003, "y")
    k.rod((.545, .600, .372), (.545, .600, .350), .016, STEEL, 10)
    k.rod((.515, .688, .430), (.515, .708, .430), .015, STEEL, 10)
    k.cable([(.395, 1.440, .060), (.445, 1.330, .110), (.400, 1.130, .200), (.345, .950, .275), (.420, .815, .350), (.505, .800, .420), (.515, .705, .430)], .0130, BLACK, 3, 5)
    k.cable([(.400, 1.480, -.030), (.480, 1.340, .000), (.470, 1.060, .060), (.485, .760, .130), (.520, .570, .190), (.545, .545, .270), (.545, .600, .352)], .0100, BLACK, 2, 4)
    for by in ((.400, 1.130, .200),):
        k.box(by, (.016, .010, .022), STEEL, .003)
    return k


def look(k, held, free):
    """The paint: large soft patches, dirt in what lies hidden, and what the rain left, more here and less there."""
    p, n, rest, number = held[:, :3], unit(held[:, 3:6]), held[:, 6:9], held[:, 9].round().astype(int)
    fine, mid, wide = rough(p, .022, 200, 2), rough(p, .10, 210), rough(p, .42, 220, 3)
    runs = np.clip((rough(p * (1, .09, 1), .040, 230, 3) - .47) * 5, 0, 1) * np.clip((rough(p, .30, 240) - .34) * 3, 0, 1) * np.clip(1.25 - np.abs(n[:, 1]) * 1.6, 0, 1)
    c, dirt = np.zeros((len(p), 3)), np.zeros(len(p))
    order = np.argsort(number, kind="stable")
    for i in np.split(order, np.flatnonzero(np.diff(number[order])) + 1):
        patch = k.all[number[i[0]]]
        m = k.kinds[patch["kind"]]
        a = m["base"] * (1 + m["vary"] * ((mid[i] - .5) * .9 + (wide[i] - .5) * 1.5 + (fine[i] - .5) * .35))[:, None]
        c[i] = patch["paint"](a, rest[i]) if patch["paint"] else a
        dirt[i] = m["dirt"]
        if patch["kind"] < 2:       # the block: drawn along, and dull on its ledges
            c[i] = dark(c[i], .30 * np.clip(rough(p[i] * (.10, 1, .10), .011, 250, 2) - .42, 0, 1) + (patch["kind"] == 0) * .5 * np.clip(n[i, 1], 0, 1))
    splashed = np.clip((.13 - p[:, 1]) / .13 + (mid - .5) * 1.2, 0, 1) * .45
    much = dirt * np.clip((.70 - free) * 1.15 + (mid - .5) * .8 + runs * .55 + splashed, 0, .85)
    return mix(c, c * .38 + (9, 8, 6), much) / 255


def in_parts(f, *a, many=8):
    """The same over parts of the points, some at a time."""
    with ThreadPoolExecutor(6) as pool:
        return np.concatenate(list(pool.map(lambda v: f(*v), zip(*(np.array_split(x, many) for x in a)))))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    ap.add_argument("--picture", help="also the picture by itself, a PNG")
    args = ap.parse_args()
    k = build()
    patches = k.all
    p, n = np.concatenate([q["p"] for q in patches]), unit(np.concatenate([q["n"] for q in patches]))
    low_poly.by_sight(patches, filled_cells(p))
    pack(patches, SIDE)
    held, seen = bake([dict(q, dots=q["dots"] * 2) for q in patches], SIDE * 2)

    whole = np.zeros((SIDE * 2, SIDE * 2, 4))
    whole[seen] = np.c_[in_parts(lambda h: look(k, h, OPEN), held), np.ones(len(held))]
    whole = small(whole)
    image = low_poly.spread(np.clip(whole[..., :3] / np.maximum(whole[..., 3:], 1e-9), 0, .74), whole[..., 3] > 0)
    if args.picture:
        image.save(args.picture)
    write(os.path.join(args.out, "dish.pcg"), b"DSH1", (p, n, np.concatenate([q["dots"] for q in patches]) / SIDE, image, lit(patches)))


if __name__ == "__main__":
    main()
