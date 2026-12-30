"""Makes what stands round the dish at a site of Bomb Defusal, a field post for its signals: src/data/bomb_site.pcg, and the
same after the blast: src/data/bomb_site_wreck.pcg.

    python tools/gadgets/make_bomb_site.py [--out FOLDER] [--only site|wreck] [--picture PNG]

Shape and picture are our own. The axes are the dish's (make_dish.py), in metres: the origin in the middle under its block,
y up. The radios, the generator and the fuel stand at +x, the crates at -z; -x and +z are left free. The wreck keeps clear of
make_dish_wreck.py's pieces. Both are built finely and then made as plain as the game's own things (low_poly.py).
"""
import argparse
import os

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")      # its own threads and those of baked_light.py do not go together

import numpy as np  # noqa: E402

import low_poly
import make_dish
from prop_kit import (Kit, bar, box_off, cells, curve, dark, line, mix, ring_off, rough, round_section, rounded, scratches, screws, sheet, tool, turn, unit,
                      wild, within, filled_cells, surface, write)

SIDE = 1024
FILL = dict(fill=1.9, cool=.35)       # these stand behind the dish, where its own light would leave them black
TRIANGLES = 3000    # of the plain wreck
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
PALE = 150, 148, 138       # of the plain bars


class Post(Kit):
    def __init__(self):
        super().__init__()
        self.OLIVE = self.material((72, 73, 59), .18, .07, 6, .45, (98, 97, 87), .5)
        self.OLIVE2 = self.material((84, 84, 71), .18, .07, 6, .45, (106, 104, 95), .5)
        self.GREY = self.material((92, 94, 95), .15, .10, 7, .40, (120, 119, 116), .5)
        self.PANEL = self.material((66, 69, 70), .12, .10, 8, .25, (98, 98, 96), .4)
        self.DARK = self.material((44, 45, 46), .16, .12, 8, .35, (78, 78, 77), .4)
        self.BLACK = self.material((27, 27, 28), .15, .10, 7, 0)
        self.STEEL = self.material((98, 99, 100), .15, .20, 9, .1, (118, 118, 117), .5)
        self.FOAM = self.material((40, 40, 42), .22, 0, 4, 0, dirt=.6)
        self.TAN = self.material((116, 108, 88), .14, .06, 6, .3, (134, 128, 112), .45)

    def knob(self, x, y, r=.013, high=.016, kind=None):
        """On a front that looks to +z, at z = 0."""
        self.rod((x, y, 0), (x, y, high), r, self.BLACK if kind is None else kind, 9, .003, caps=(False, True), soft=30,
                 cap_paint=lambda c, q: mix(c, PALE, within(box_off(q, 0, r * .5, .0012, r * .45)) * .7))

    def switch(self, x, y, up=1):
        self.rod((x, y, 0), (x, y, .005), .0085, self.STEEL, 6, caps=(False, True), soft=20)
        self.rod((x, y, .003), (x, y + .010 * up, .022), .0036, self.STEEL, 5, caps=(False, True))

    def grip(self, a, b, out, radius=.006, kind=None):
        a, b, out = (np.asarray(v, float) for v in (a, b, out))
        long = unit(b - a) * min(.02, .3 * np.linalg.norm(b - a))
        bar(self, np.array([a, a + out * .75, a + out + long, b + out - long, b + out * .75, b]), round_section(radius, 6), self.STEEL if kind is None else kind, .7, ())


def bars(at, many=3, size=(.030, .007), gap=.020, soft=.004):
    """Plain bars as from a stencil."""
    def paint(c, q):
        worn = .55 + .45 * np.clip((rough(np.c_[q[:, :2], q[:, 0] * 0], .03, 640, 3) - .36) * 6, 0, 1)
        for i in range(many):
            c = mix(c, PALE, within(box_off(q, at[0] + size[0] * (.0 if i < many - 1 else -.35), at[1] - i * gap, size[0] * (1 if i < many - 1 else .65), size[1]), soft) * worn * .8)
        return c
    return paint


def both(*paints):
    def paint(c, q):
        for f in paints:
            if f:
                c = f(c, q)
        return c
    return paint


def scuffs(seed, many=6, size=.12, to=(112, 111, 100), strength=.4):
    return lambda c, q: scratches(c, q, seed, many, size, to, strength)


def crate(k, half, kind, seed, lid=.075, latches=2, ribs=2, marks=True):
    """A hard case about its middle, on the ground at y = 0, its latches at +z."""
    x, z = half[0], half[2]
    high, foot = 2 * half[1], .022
    seam = high - lid
    for a in (-1, 1):
        k.box((a * (x - .09), foot / 2, 0), (.035, foot / 2 + .002, z - .012), k.DARK, .003, "yY", dense=.6)
    side = both(scuffs(seed), bars((-x + .115, -(seam - foot) / 2 + .092)) if marks else None)
    k.box((0, (foot + seam - .005) / 2, 0), (x, (seam - .005 - foot) / 2, z), kind, .012, "", {"Z": side, "z": scuffs(seed + 1), "X": bars((0, -.02), 2) if marks else None})
    k.box((0, seam, 0), (x - .010, .008, z - .010), k.BLACK, 0, "yY", dense=.6)
    top = lambda c, q: dark(both(scuffs(seed + 2, 9, .18), bars((x - .11, z - .06), 2) if marks else None)(c, q), .22 * line(box_off(q, 0, 0, x - .05, z - .05, .02), .006))
    k.box((0, (seam + .005 + high) / 2, 0), (x, (high - seam - .005) / 2, z), kind, .014, "y", {"Y": top})
    for i in range(ribs):       # pressed ribs, over the lid's top too
        a = (-1 + 2 * (i + .5) / ribs) * (x - .06) if ribs > 1 else 0
        for s in (-1, 1):
            k.box((a, (foot + seam) / 2, s * z), (.016, (seam - foot) / 2 - .018, .006), kind, .004, "z" if s > 0 else "Z", dense=.8)
        k.box((a, high, 0), (.016, .005, z - .03), kind, .004, "y", dense=.8)
    for a in (-1, 1):           # steel at the corners
        for b in (-1, 1):
            for y, h in ((foot + .024, .024), (high - .020, .021)):
                k.box((a * (x - .020), y, b * (z - .020)), (.0235, h, .0235), k.STEEL, .006, ("x" if a > 0 else "X") + ("z" if b > 0 else "Z") + ("Y" if y < seam / 2 else "y"), dense=.8)
    for i in range(latches):
        a = (-1 + 2 * (i + .5) / latches) * (x - .02)
        with k.at((a, seam, z)):
            k.box((0, -.030, .004), (.024, .022, .006), k.STEEL, .003, "z")
            k.box((0, .018, .004), (.024, .014, .006), k.STEEL, .003, "z")
            k.box((0, -.006, .012), (.015, .026, .004), k.STEEL, .003, "z")
    for a in (-1, 1):           # a grip at each end
        with k.at((a * x, (foot + seam) / 2 + .02, 0), turn(Y, 90 * a)):
            k.box((0, 0, .001), (.070, .032, .003), k.DARK, .002, "z", dense=.7)
            k.grip((-.052, .012, 0), (.052, .012, 0), (0, -.004, .024), .007, k.BLACK)


def module(k, high, wide, kind, what, seed):
    """One radio of the rack, its front at z = 0, about its middle."""
    h, w = high / 2 - .003, wide / 2
    places = [(a * (w - .012), b * (h - .014)) for a in (-1, 1) for b in (-1, 1)]

    def front(c, q):
        c = dark(c, .35 * line(box_off(q, 0, 0, w - .024, h - .010, .004), .003))
        c = screws(c, q, places, .005)
        if what == "radio":
            c = mix(c, (24, 28, 27), within(box_off(q, -.050, h * .35, .062, .017, .003)))
            c = dark(c, .4 * line(box_off(q, -.050, h * .35, .066, .021, .004), .003))
            for i in range(7):
                c = mix(c, PALE, within(box_off(q, -.105 + i * .018, h * .35 - .032, .005, .0015)) * .6)
        if what == "dials":
            for x in (-.105, -.015):
                r = min(.036, h * .72)
                c = mix(c, (150, 148, 138), within(ring_off(q, x, 0, r)) * .85)
                c = mix(c, (24, 24, 25), line(ring_off(q, x, 0, r), .006))
                a, d = np.arctan2(q[:, 1] + r * .3, q[:, 0] - x), np.hypot(q[:, 0] - x, q[:, 1] + r * .3)
                c = mix(c, (30, 30, 30), line(d - r * .95, .008) * (np.abs((a / .26 + 100) % 1 - .5) < .14) * (np.abs(a - 1.57) < 1.0) * within(ring_off(q, x, 0, r - .004)))
                c = mix(c, (40, 34, 32), within(np.abs((q[:, 0] - x) * .8 + (q[:, 1] + r * .3) * .6) - .0012) * within(ring_off(q, x, 0, r * .85)) * (q[:, 1] > -r * .3))
        if what == "scope":
            c = mix(c, (22, 27, 26), within(ring_off(q, -.075, 0, .050)))
            c = mix(c, (38, 46, 43), line(np.minimum(np.abs((q[:, 0] + .075 + .5) % .02 - .01), np.abs((q[:, 1] + .5) % .02 - .01)), .002) * within(ring_off(q, -.075, 0, .046)) * .8)
        if what == "vent":
            for i in range(9):
                c = mix(c, (20, 20, 21), within(box_off(q, -.13 + i * .0325, 0, .006, h * .62, .005)))
        if what == "patch":
            for j in (-1, 1):
                for i in range(10):
                    c = mix(c, (18, 18, 19), within(ring_off(q, -.16 + i * .0355, j * h * .40, .0075)))
                    c = mix(c, (122, 121, 118), line(ring_off(q, -.16 + i * .0355, j * h * .40, .0090), .003) * .8)
        return scratches(c, q, seed, 2, .06, (104, 104, 101), .35)

    k.box((0, 0, -.010), (w, h, .010), kind, .003, "z", {"Z": front}, 1.35)
    k.grip((-w + .030, -h * .62, 0), (-w + .030, h * .62, 0), (0, 0, .030), .005)
    k.grip((w - .030, -h * .62, 0), (w - .030, h * .62, 0), (0, 0, .030), .005)
    if what == "radio":
        k.knob(.060, h * .25, .021, .020)
        for i in range(3):
            k.knob(.108 + i * .030 - .003, h * .30, .009, .014)
        for i in range(4):
            k.switch(.050 + i * .028, -h * .48, 1 if i % 2 else -1)
        for i in range(3):
            k.rod((-.105 + i * .034, -h * .55, 0), (-.105 + i * .034, -h * .55, .012), .010, k.STEEL, 8, .002, caps=(False, True), soft=30)
    if what == "dials":
        for i in range(3):
            k.knob(.055 + i * .040, h * .30, .013)
            k.switch(.055 + i * .040, -h * .45, -1)
    if what == "scope":
        k.lathe([(.058, 0), (.058, .012), (.050, .014), (.048, .004)], 20, k.BLACK, (-.075, 0, 0), turn(X, 90), caps=(False, False), soft=30)
        for i in range(2):
            for j in range(3):
                k.knob(.020 + j * .040, (.5 - i) * h * .95, .011 if i else .014)


def rack(k, modules=True, bend=None):
    """A cabinet of radios, 0.54 wide, 0.42 deep and 1.04 high, its front to +z, on the ground at y = 0."""
    w, d, high = .27, .21, 1.04
    for a in (-1, 1):
        k.box((a * (w - .05), .022, 0), (.030, .022, d - .01), k.DARK, .005, "Y", dense=.6)
    mark = both(scuffs(60, 8, .2), bars((-.05, .34), 3, (.055, .011), .032))
    vents = lambda c, q: dark(c, .75 * np.clip(sum(within(box_off(q, 0, -.26 + i * .028, .10, .006, .005)) for i in range(7)), 0, 1))
    for a, name in ((-1, "x"), (1, "X")):
        k.box((a * (w - .008), .545, 0), (.008, .50, d), k.OLIVE2, .006, "", {name: both(mark, vents)}, .9)
        with k.at((a * w, .80, 0), turn(Y, 90 * a)):
            k.grip((-.075, 0, 0), (.075, 0, 0), (0, 0, .032), .008, k.BLACK)
    k.box((0, 1.034, 0), (w, .012, d), k.OLIVE2, .007, "", {"Y": scuffs(62, 9, .2)}, .8)
    k.box((0, .056, 0), (w - .012, .012, d - .002), k.OLIVE2, .004, "xX", dense=.6)
    k.box((0, .545, -d + .008), (w - .014, .49, .006), k.OLIVE2, 0, "yYxX", {"z": both(scuffs(63), vents)}, .6)
    for a in (-1, 1):
        k.box((a * (w - .030), .545, d - .020), (.014, .478, .008), k.DARK, .002, "zyY", {"Z": lambda c, q: dark(c, .6 * within(np.hypot(q[:, 0], (q[:, 1] + 5) % .045 - .0225) - .004))}, .7)
    k.box((0, .545, d - .055), (w - .018, .478, .002), k.BLACK, 0, "yYxXz", dense=.5)
    for a in (-1, 1):       # sockets on its top
        k.rod((a * .06, 1.045, -.12), (a * .06, 1.070, -.12), .012, k.STEEL, 8, .003, caps=(False, True))
    if modules:
        y = .072
        for i, (h, kind, what) in enumerate(((.190, k.DARK, "vent"), (.150, k.PANEL, "radio"), (.150, k.PANEL, "radio"), (.092, k.DARK, "patch"), (.130, k.GREY, "scope"), (.125, k.PANEL, "dials"),
                                              (.105, k.DARK, "vent"))):
            with k.at((0, y + h / 2, d - .012)):
                module(k, h, 2 * w - .045, kind, what, 70 + i)
            y += h


def generator(k):
    """In a frame of pipes, 0.52 wide, 0.40 deep and 0.50 high, its board to +z."""
    w, d, high, r = .245, .185, .49, .014
    for z in (-1, 1):       # two hoops and what ties them
        o = np.concatenate([[(sx * (w - .05) + .05 * np.cos(t), sy * (high / 2 - .064) + high / 2 + .05 * np.sin(t), z * d) for t in np.radians(a + np.linspace(0, 90, 4))]
                            for sx, sy, a in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270))])
        way = np.r_[o, o[:1]]
        bar(k, way, round_section(r, 6), k.DARK, .7, ())
    for a in (-1, 1):
        for y in (.014, high - .014):
            k.rod((a * (w - .07), y, -d), (a * (w - .07), y, d), r * .9, k.DARK, 6, caps=(False, False), dense=.7)
        k.lathe([(.022, 0), (.022, .016)], 8, k.BLACK, (a * (w - .06), -.004, d - .01), caps=(False, False), dense=.5)
        k.lathe([(.022, 0), (.022, .016)], 8, k.BLACK, (a * (w - .06), -.004, -d + .01), caps=(False, False), dense=.5)
    # the tank on its top
    k.loft([rounded(0, 0, x, z, .05, 2, y) for x, z, y in ((.19, .145, .325), (.205, .16, .345), (.205, .16, .405), (.19, .145, .432), (.16, .115, .440))], k.OLIVE, (True, True), 40, 2,
           cap_paint=scuffs(80, 5), paint=scuffs(81, 6), edge=(0, .5, 0, .5, 0))
    k.lathe([(.034, .436), (.034, .458), (.028, .464)], 12, k.BLACK, (-.07, 0, 0), caps=(False, True), soft=30)
    # engine with its fins, the dynamo, the starter
    k.box((-.105, .165, -.01), (.085, .11, .11), k.DARK, .010, "", {"Z": lambda c, q: dark(c, .5 * line(np.abs((q[:, 1] + 1) % .022 - .011), .007) * (q[:, 1] > .0))})
    k.box((-.02, .040, 0), (.20, .012, .13), k.DARK, .004, "", dense=.7)
    k.lathe([(.085, -.10), (.100, -.085), (.100, .070), (.080, .095), (.035, .100)], 18, k.GREY, (.095, .165, -.01), turn(Z, 90), caps=(True, True), soft=30,
            paint=lambda c, q: dark(c, .55 * within(np.abs((q[:, 0] + 1) % .040 - .020) - .007) * within(np.abs(q[:, 1] - .14) - .035)))
    k.lathe([(.082, 0), (.088, .008), (.084, .024), (.040, .030)], 18, k.OLIVE, (-.105, .175, .100), turn(X, 90), caps=(False, True), soft=35,
            cap_paint=None, paint=lambda c, q: dark(c, .6 * within(np.abs((q[:, 0] + 1) % .043 - .0215) - .008) * (q[:, 1] > .045)))
    k.rod((-.225, .275, -.06), (-.225, .275, .10), .036, k.STEEL, 12, .008, soft=30)
    k.rod((-.225, .275, .10), (-.225, .275, .125), .013, k.DARK, 8, caps=(False, True))
    # its board

    def board(c, q):
        c = screws(dark(c, .35 * line(box_off(q, 0, 0, .093, .073, .006), .004)), q, [(a * .086, b * .066) for a in (-1, 1) for b in (-1, 1)], .005)
        for x in (-.052, .008):
            c = mix(c, (24, 24, 25), within(ring_off(q, x, -.022, .024)))
            c = dark(c, .4 * line(ring_off(q, x, -.022, .027), .003))
            for a in (0, 2.09, 4.19):
                c = mix(c, (92, 88, 74), within(ring_off(q, x + .012 * np.sin(a), -.022 + .012 * np.cos(a), .0034)))
        c = mix(c, (146, 144, 134), within(box_off(q, -.045, .036, .032, .017, .003)) * .85)
        c = mix(c, (36, 34, 33), line(np.abs(q[:, 0] + .045 + (q[:, 1] - .024) * .5), .0025) * within(box_off(q, -.045, .034, .030, .011)))
        return c
    k.box((.105, .170, .150), (.105, .085, .022), k.PANEL, .005, "", {"Z": board}, 1.3)
    with k.at((.105, .170, .172)):
        k.knob(.060, .036, .016)
        for i in range(2):
            k.switch(.052 + i * .026, -.022)


def fuel(k):
    """A can of fuel, 0.34 wide, 0.165 deep and 0.47 high, about its middle, on the ground at y = 0."""
    side = [(-.17, .03), (-.14, 0), (.14, 0), (.17, .03), (.17, .335), (.115, .405), (-.14, .405), (-.17, .375)]
    with k.at():
        k.slab(side, .160, k.OLIVE, .020, 1, both(scuffs(90, 8), lambda c, q: dark(c, .3 * line(box_off(q, 0, -.012, .125, .145, .02), .006))))
        for s in (-1, 1):
            with k.at((0, .19, s * .080)):
                for a in (-1, 1):
                    k.box((0, 0, 0), (.165, .012, .005), k.OLIVE, .004, "z" if s > 0 else "Z", t=turn(Z, a * 45), dense=.8)
        for z in (-.045, 0, .045):
            k.grip((-.105, .402, z), (.055, .402, z), (0, .045, 0), .008, k.OLIVE)
        with k.at((.135, .378, 0), turn(Z, -45)):
            k.lathe([(.030, -.01), (.030, .018), (.036, .020), (.036, .042), (.028, .046)], 12, k.DARK, caps=(False, True), soft=30)
            k.box((-.03, .046, 0), (.040, .005, .010), k.STEEL, .003)


def radio_unit(k):
    """Of the open case, its face to +y, about its middle."""
    def face(c, q):
        c = screws(dark(c, .35 * line(box_off(q, 0, 0, .098, .060, .005), .003)), q, [(a * .094, b * .056) for a in (-1, 1) for b in (-1, 1)], .005)
        c = mix(c, (24, 28, 27), within(box_off(q, -.040, .026, .048, .016, .003)))
        for i in range(6):
            c = mix(c, PALE, within(box_off(q, -.078 + i * .015, .001, .004, .0014)) * .6)
        for j in range(3):
            for i in range(4):
                c = mix(c, (108, 106, 98), within(box_off(q, -.076 + i * .020, -.014 - j * .015, .007, .005, .002)) * .85)
        return c
    k.box((0, 0, 0), (.110, .030, .070), k.PANEL, .005, "y", {"Y": face}, 1.5)
    with k.at((0, .030, 0), turn(X, -90)):
        k.knob(.040, .026, .017, .020)
        k.knob(.080, .026, .010)
        for i in range(3):
            k.switch(.036 + i * .022, -.012)
        k.rod((.040, -.042, 0), (.040, -.042, .012), .010, k.STEEL, 8, .002, caps=(False, True), soft=30)
        k.rod((.076, -.042, 0), (.076, -.042, .012), .010, k.STEEL, 8, .002, caps=(False, True), soft=30)
    k.grip((-.112, .010, -.045), (-.112, .010, .045), (0, .030, 0), .005)


def open_case(k, lid=True, inside=True):
    """0.44 wide, 0.36 deep, open at its top, its front to +z; the lid stands up behind."""
    x, z, high, t = .22, .18, .185, .012
    k.box((0, .014, 0), (x - .02, .014, z - .02), k.DARK, .003, "yY", dense=.6)
    for s in (-1, 1):
        k.box((0, high / 2 + .008, s * (z - t / 2)), (x, high / 2 - .008, t / 2), k.OLIVE, .005, "", {"Z" if s > 0 else "z": both(scuffs(100 + s), bars((-.11, -.02), 2))})
        k.box((s * (x - t / 2), high / 2 + .008, 0), (t / 2, high / 2 - .008, z - t), k.OLIVE, .004, "zZ")
        for b in (-1, 1):
            k.box((s * (x - .018), .040, b * (z - .018)), (.0215, .022, .0215), k.STEEL, .005, ("x" if s > 0 else "X") + ("z" if b > 0 else "Z"), dense=.8)
    k.box((0, .022, 0), (x - .01, .006, z - .01), k.OLIVE, 0, "xXzZY", dense=.4)
    with k.at((0, high, z)):
        for a in (-.11, .11):
            k.box((a, -.030, .004), (.020, .018, .005), k.STEEL, .003, "z")
        k.grip((-.045, -.055, 0), (.045, -.055, 0), (0, -.004, .024), .007, k.BLACK)
    if inside:      # foam, cut out for the radio and its handset
        egg = lambda c, q: dark(c, .28 * (.5 + .5 * np.sin(q[:, 0] * 180) * np.sin(q[:, 1] * 180)))
        k.box((0, .135, .145), (x - t, .030, .023), k.FOAM, .006, "yxXz")
        k.box((0, .135, -.145), (x - t, .030, .023), k.FOAM, .006, "yxXz")
        k.box((-.190, .135, 0), (.018, .030, .123), k.FOAM, .006, "yzZx")
        k.box((.088, .135, 0), (.018, .030, .123), k.FOAM, .006, "yzZ")
        k.box((.194, .135, 0), (.014, .030, .123), k.FOAM, .006, "yzZX")
        k.box((0, .085, 0), (x - t, .006, z - t), k.FOAM, 0, "yxXzZ")
        with k.at((-.050, .128, 0)):
            radio_unit(k)
        with k.at((.143, .110, 0)):     # the handset, and its curled lead
            k.box((0, .008, 0), (.014, .010, .050), k.BLACK, .005)
            for s in (-1, 1):
                k.lathe([(.022, -.008), (.026, 0), (.026, .016), (.020, .024)], 12, k.BLACK, (0, .004, s * .068), soft=30)
    if lid:
        egg = lambda c, q: dark(c, .34 * (.5 + .5 * np.sin(q[:, 0] * 170) * np.sin(q[:, 1] * 170)))
        with k.at((0, high + .004, -z + .006), turn(X, -3)):
            k.box((0, .180, -.032), (x, .180, .008), k.OLIVE, .006, "", {"z": both(scuffs(105, 7), bars((-.08, .05), 3))})
            for s in (-1, 1):
                k.box((s * (x - t / 2), .180, .002), (t / 2, .180, .028), k.OLIVE, .004, "z")
                k.box((0, .180 + s * (.180 - t / 2), .002), (x - t, t / 2, .028), k.OLIVE, .004, "zxX")
            k.box((0, .180, .000), (x - t, .180 - t, .016), k.FOAM, .008, "zxXyY", {"Z": egg})
            for a in (-.11, .11):
                k.box((a, .362, .010), (.020, .006, .014), k.STEEL, .003, "y")
        for a in (-1, 1):
            k.rod((a * (x - .020), high, -.06), (a * (x - .020), high + .165, -z - .020), .004, k.STEEL, 5, caps=(False, False), dense=.6)


def terminal(k):
    """A rugged computer, shut off, its keys towards +z."""
    def keys(c, q):
        u, v = (q[:, 0] + .125) / .0193, (q[:, 1] + .020) / .0190
        on = (u > 0) & (u < 13) & (v > 0) & (v < 5)
        c = mix(c, (22, 22, 23), within(box_off(q, 0, .027, .132, .052, .004)))
        c = mix(c, (62, 63, 62), on * within(np.maximum(np.abs(u % 1 - .5), np.abs(v % 1 - .5)) * .019 - .0072))
        return mix(c, (36, 37, 38), within(box_off(q, 0, -.062, .032, .022, .003)))
    glass = lambda c, q: mix(dark(c, .3 * line(box_off(q, 0, 0, .137, .088, .004), .004)), (19, 23, 24), within(box_off(q, 0, .004, .124, .076, .003)))
    k.box((0, .016, 0), (.155, .016, .110), k.GREY, .007, "", {"Y": keys}, 1.4)
    for a in (-1, 1):
        for b in (-1, 1):
            k.box((a * .146, .016, b * .101), (.014, .0175, .014), k.BLACK, .005, "y", dense=.8)
    with k.at((0, .030, -.104), turn(X, -20)):
        k.box((0, .108, 0), (.155, .106, .010), k.GREY, .006, "", {"Z": glass, "z": bars((-.08, .03), 2)}, 1.2)


def coil(k, by, r=.12):
    a = np.linspace(0, 2 * np.pi * 3.2, 33)
    way = np.stack([(r + .010 * np.sin(a * 1.7)) * np.cos(a), .012 + a * .0024 + .004 * np.sin(a * 2.3), (r + .010 * np.cos(a * 1.3)) * np.sin(a)], -1) + by
    bar(k, way, round_section(.0095, 5), k.BLACK, .5, (0, 1))


def mast(k, x, z):
    k.lathe([(.075, 0), (.075, .012), (.030, .022), (.030, .10)], 12, k.DARK, (x, 0, z), caps=(False, False), soft=30)
    k.rod((x, .02, z), (x, 1.10, z), .019, k.OLIVE2, 10, caps=(False, True))
    k.rod((x, 1.08, z), (x, 1.13, z), .025, k.DARK, 10, .004)
    k.rod((x, 1.12, z), (x, 1.72, z), .013, k.OLIVE2, 8, caps=(False, True))
    k.rod((x, 1.70, z), (x, 1.76, z), .021, k.DARK, 8, .004)
    k.rod((x, 1.76, z), (x, 2.12, z), .0065, k.DARK, 6)
    for i in range(4):
        a = i * np.pi / 2 + .5
        k.rod((x, 1.735, z), (x + .21 * np.cos(a), 1.65, z + .21 * np.sin(a)), .0055, k.DARK, 5, dense=.7)


# what stands where: a middle, and how far it is turned from its front to +z
RACK, GENERATOR, FUEL = ((1.150, -.360), 90), ((1.150, .265), 90), ((1.060, .690), 78)
BIG, SMALL, THIRD, CASE = ((-.130, -1.165), 180), ((-.100, -1.150), 172), ((.565, -1.130), 184), ((-.742, -1.098), 178)
MAST = 1.02, -.755
# rack to dish, two; mast to rack, generator to rack, case to rack, computer to case
LEADS = (([(.945, .860, -.300), (.900, .800, -.255), (.850, .590, -.160), (.775, .522, .020), (.735, .522, .230), (.700, .530, .380), (.660, .565, .430), (.618, .590, .430)], .0115),
         ([(.945, .780, -.420), (.895, .660, -.330), (.830, .540, -.120), (.735, .522, .090), (.690, .522, .300), (.672, .548, .455), (.618, .565, .455)], .008),
         ([(MAST[0], 1.10, MAST[1] + .020), (1.03, 1.16, -.660), (1.03, 1.135, -.560), (1.030, 1.068, -.420)], .006),
         ([(1.335, .150, .150), (1.400, .110, .130), (1.440, .012, .060), (1.450, .012, -.120), (1.425, .012, -.260), (1.400, .090, -.330), (1.355, .160, -.360)], .011),
         ([(-.700, .175, -1.140), (-.700, .222, -1.220), (-.680, .160, -1.302), (-.610, .015, -1.360), (-.380, .011, -1.455), (-.040, .011, -1.468), (.300, .011, -1.430), (.640, .011, -1.395), (.900, .011, -1.215), (1.180, .011, -.900), (1.385, .011, -.690), (1.415, .060, -.560), (1.360, .165, -.480)], .009),
         ([(.050, .705, -1.10), (.140, .715, -1.13), (.200, .600, -1.17), (.262, .400, -1.28), (.285, .150, -1.385), (.300, .012, -1.440)], .006))


def there(k, spot, y=0.):
    (x, z), degrees = spot
    return k.at((x, y, z), turn(Y, degrees))


def site():
    k = Post()
    with there(k, RACK):
        rack(k)
    with there(k, GENERATOR):
        generator(k)
    with there(k, FUEL):
        fuel(k)
    with there(k, BIG):
        crate(k, (.380, .200, .245), k.OLIVE, 10, .085, 3, 3)
    with there(k, SMALL, .400):
        crate(k, (.270, .140, .195), k.GREY, 20, .070, 2, 2)
    with there(k, SMALL, .688):
        terminal(k)
    with there(k, THIRD):
        crate(k, (.245, .215, .205), k.OLIVE2, 30, .080, 2, 2)
    coil(k, np.array([.565, .432, -1.130]))
    with there(k, CASE):
        open_case(k)
    mast(k, *MAST)
    for y in (.45, .92):
        k.box((MAST[0], y, -.690), (.032, .012, .070), k.STEEL, .004, dense=.7)
    for points, radius in LEADS:
        k.cable(points, radius, k.BLACK, 3, 6 if radius > .01 else 5)
    return k


def plain_site():
    """The same with what makes its outline, and no more."""
    k = Post()
    s = low_poly.straight

    def lead(points, radius):
        bar(k, s(curve(points, 3), .006), round_section(radius * 1.10, 5), 0, .6, ())

    def case(half, latches):
        x, h, z = half
        soft = .012
        k.box((0, h + .010, 0), (x, h - .010, z), 0, soft)
        for i in range(latches):
            k.box(((-1 + 2 * (i + .5) / latches) * (x - .02), 2 * h - .080, z + .007), (.026, .044, .008), 0, 0, "z")
        for a in (-1, 1):
            with k.at((a * x, h - .02, 0), turn(Y, 90 * a)):
                bar(k, np.array([(-.052, .012, 0), (-.040, .008, .026), (.040, .008, .026), (.052, .012, 0)]), round_section(.009, 4), 0, .7, ())

    with there(k, RACK):
        k.box((0, .545, 0), (.27, .501, .210), 0, .008)
        k.box((0, .022, 0), (.250, .022, .190), 0, 0, "yY", dense=.5)
        for a in (-1, 1):
            with k.at((a * .27, .80, 0), turn(Y, 90 * a)):
                bar(k, np.array([(-.075, 0, 0), (-.060, 0, .034), (.060, 0, .034), (.075, 0, 0)]), round_section(.010, 4), 0, .7, ())
    with there(k, GENERATOR):
        w, d, high = .245, .185, .49
        o = [(-w, .064), (-w, high - .064), (-w + .050, high - .014), (w - .050, high - .014), (w, high - .064), (w, .064), (w - .050, .014), (-w + .050, .014), (-w, .064)]
        for z in (-1, 1):
            bar(k, np.array([(x, y, z * d) for x, y in o]), round_section(.0155, 6), 0, .7, ())
        for a in (-1, 1):
            for y in (.014, high - .014):
                k.rod((a * (w - .07), y, -d), (a * (w - .07), y, d), .014, 0, 4, caps=(False, False), dense=.7)
        k.loft([rounded(0, 0, x, z, .05, 2, y) for x, z, y in ((.19, .145, .325), (.205, .16, .350), (.205, .16, .405), (.165, .12, .440))], 0, (True, True), 50)
        k.lathe([(.034, .436), (.030, .464)], 7, 0, (-.07, 0, 0), caps=(False, True), soft=50)
        k.box((-.105, .165, -.01), (.085, .11, .11), 0, 0, "y")
        k.box((-.02, .040, 0), (.20, .012, .13), 0, 0, "", dense=.6)
        k.lathe([(.095, -.10), (.100, .075), (.060, .100)], 12, 0, (.095, .165, -.01), turn(Z, 90), caps=(True, True), soft=50)
        k.lathe([(.086, 0), (.086, .024), (.040, .030)], 12, 0, (-.105, .175, .100), turn(X, 90), caps=(False, True), soft=50)
        k.rod((-.225, .275, -.06), (-.225, .275, .10), .036, 0, 7, soft=50)
        k.box((.105, .170, .150), (.105, .085, .022), 0, 0, "")
    with there(k, FUEL):
        side = [(-.17, .02), (-.15, 0), (.15, 0), (.17, .02), (.17, .335), (.115, .405), (-.14, .405), (-.17, .375)]
        k.slab(side, .160, 0, .014)
        for z in (-.045, .045):
            bar(k, np.array([(-.105, .402, z), (-.085, .447, z), (.035, .447, z), (.055, .402, z)]), round_section(.010, 4), 0, .7, ())
        with k.at((.135, .378, 0), turn(Z, -45)):
            k.lathe([(.034, 0), (.034, .045)], 7, 0, caps=(False, True), soft=50)
    with there(k, BIG):
        case((.380, .200, .245), 3)
    with there(k, SMALL, .400):
        case((.270, .140, .195), 2)
    with there(k, SMALL, .688):
        k.box((0, .016, 0), (.156, .016, .111), 0, 0, "y", dense=1.2)
        with k.at((0, .030, -.104), turn(X, -20)):
            k.box((0, .108, 0), (.155, .106, .010), 0, 0, "y", dense=1.2)
    with there(k, THIRD):
        case((.245, .215, .205), 2)
    a = np.arange(17) * np.pi / 8
    for r, y in ((.128, .012), (.116, .034)):
        bar(k, np.stack([r * np.cos(a), a * 0 + y, r * np.sin(a)], -1) + (.565, .432, -1.130), round_section(.017, 5), 0, .6, ())
    with there(k, CASE):
        x, z, high, t = .22, .18, .185, .012
        k.box((0, high / 2 + .004, 0), (x, high / 2 - .004, z), 0, 0, "yY")
        for a in (-1, 1):
            k.box((0, high / 2 + .008, a * (z - t / 2)), (x, high / 2 - .008, t / 2), 0, 0, "yxX" + ("Z" if a > 0 else "z"))
            k.box((a * (x - t / 2), high / 2 + .008, 0), (t / 2, high / 2 - .008, z - t), 0, 0, "yzZ" + ("X" if a > 0 else "x"))
        k.box((0, .140, 0), (x - t, .018, z - t), 0, 0, "yxXzZ")
        k.box((-.050, .128, 0), (.110, .031, .070), 0, 0, "y", dense=1.3)
        k.box((.143, .118, 0), (.026, .020, .092), 0, 0, "y")
        with k.at((0, high + .004, -z + .006), turn(X, -3)):
            k.box((0, .180, -.005), (x, .180, .035), 0, 0, "y")
    x, z = MAST
    k.lathe([(.075, 0), (.070, .014), (.030, .024), (.028, .10)], 8, 0, (x, 0, z), caps=(False, False), soft=50)
    k.rod((x, .02, z), (x, 1.12, z), .020, 0, 8, caps=(False, True))
    k.rod((x, 1.08, z), (x, 1.13, z), .027, 0, 6, caps=(True, True))
    k.rod((x, 1.12, z), (x, 1.72, z), .0135, 0, 5, caps=(False, False))
    k.rod((x, 1.70, z), (x, 1.76, z), .022, 0, 5)
    k.rod((x, 1.76, z), (x, 2.12, z), .0075, 0, 4, caps=(False, True))
    for i in range(4):
        a = i * np.pi / 2 + .5
        k.rod((x, 1.735, z), (x + .21 * np.cos(a), 1.65, z + .21 * np.sin(a)), .0065, 0, 3, dense=.7)
    for y in (.45, .92):
        k.box((x, y, -.690), (.032, .012, .070), 0, 0, dense=.7)
    for points, radius in LEADS:
        lead(points, radius)
    return k


# ---- after the blast ----

def plate(k, wide, high, kinds, seed, amp=.05, torn=.5, cell=.075, thick=.007, curl=0.):
    """A side of a case: buckled, its edges torn; about its middle, facing +z."""
    r = np.random.default_rng(seed)
    nx, ny = max(2, int(round(wide / cell))), max(2, int(round(high / cell)))
    x, y = np.meshgrid(np.linspace(-.5, .5, nx + 1), np.linspace(-.5, .5, ny + 1))
    border = (np.abs(x) > .49) | (np.abs(y) > .49)
    flat = np.stack([x * wide, y * high], -1)
    flat += r.uniform(-.28, .28, flat.shape) * cell * np.where(border, .5, 1)[..., None]
    flat = flat.reshape(-1, 2)
    q = np.c_[flat, np.zeros(len(flat))]
    q[:, 2] += (rough(q + seed, .22, 700, 3) - .5) * amp * 3.2 + curl * (flat[:, 1] / high + .5) ** 2 * high
    tris = []
    for i in range(ny):
        for j in range(nx):
            a, b, c, d = i * (nx + 1) + j, i * (nx + 1) + j + 1, (i + 1) * (nx + 1) + j + 1, (i + 1) * (nx + 1) + j
            tris += [(a, b, c), (a, c, d)] if (i + j) % 2 else [(a, b, d), (b, c, d)]
    tris = np.array(tris)
    m = flat[tris].mean(1)
    inside = np.minimum(.5 * wide - np.abs(m[:, 0]), .5 * high - np.abs(m[:, 1]))
    tris = tris[(rough(np.c_[m, m[:, 0] * 0 + seed], .13, 710, 3) - .5) * 2.4 + inside / .16 > torn - .42]
    if len(tris):
        used = np.unique(tris)
        again = np.full(len(q), -1)
        again[used] = np.arange(len(used))
        p = k.place(q[used])
        old, k.turned, k.by, k.bend = (k.turned, k.by, k.bend), np.eye(3), np.zeros(3), None      # p lies in place
        sheet(k, p, again[tris], flat[used], kinds, thick, np.c_[flat[used], np.zeros(len(used))], dense=(1, .7))
        k.turned, k.by, k.bend = old


def burst(k, half, kind, seed, out=(5, 13, 9, 20), torn=(.10, .30, .22, .36)):
    """A crate whose sides the blast pushed out, without its lid; out: degrees of its front, back, left and right."""
    x, z, h = half[0], half[2], 2 * half[1]
    k.box((0, .022, 0), (x, .022, z), kind, .008, "y", dense=.7)
    for (dx, dz, degrees, wide), o, v, s in zip(((0, z, 0, 2 * x), (0, -z, 180, 2 * x), (-x, 0, -90, 2 * z), (x, 0, 90, 2 * z)), out, torn, range(4)):
        with k.at((dx, .035, dz), turn(Y, degrees) @ turn(X, o)):
            with k.at((0, h / 2 - .02, 0)):
                plate(k, wide, h - .04, (kind, k.DARK), seed + s, .022, v, .095, curl=.12)
            for y in (.05, h - .08):        # a band that held
                if v < .3:
                    k.box((0, y, .008), (wide / 2 - .02, .010, .006), kind, .003, "z", dense=.7)
            for a in (-1, 1):
                if s == 0:
                    k.box((a * wide * .28, h - .075, .016), (.024, .030, .008), k.STEEL, .003, "z")
    r = np.random.default_rng(seed)
    for a in (-1, 1):           # its corners' steel, still on the floor of it
        for b in (-1, 1):
            k.box((a * (x - .012), .040, b * (z - .012)), (.022, .040, .022), k.STEEL, .005, "y", t=turn((b, 0, -a), r.uniform(4, 16)), dense=.7)
    for i in range(2):          # burnt foam
        k.box((r.uniform(-.75, .75) * x, .065 + .02 * i % .05, r.uniform(-.7, .7) * z), (r.uniform(.03, .10) * x * 2.6, .028, r.uniform(.04, .09)), k.FOAM, .012, "y",
              t=turn(r.normal(size=3), r.uniform(5, 28)), dense=.7)


def dented(k, seed, size=.05, over=.24):
    return lambda p: p + wild(np.asarray(p) + seed, over, 720) * size


def wreck():
    k = Post()
    floor = lambda p: np.maximum(p, (-9, .004, -9))
    # the rack lies on its side, its radios half out
    d = dented(k, 3, .060, .30)
    with k.at((1.180, .285, -.215), turn(X, -96) @ turn(Y, 90), lambda p: floor(d(p))):
        w, deep = .27, .21
        for s, a, amp, torn in ((1, -1, .03, .3), (2, 1, .06, .62)):
            for part in range(2):
                with k.at((a * w, .29 + part * .50, 0), turn(Y, 90 * a)):
                    plate(k, 2 * deep, .50, (k.OLIVE2, k.DARK), s * 7 + part, amp, torn, .11)
        with k.at((0, .54, -deep), turn(Y, 180)):
            plate(k, 2 * w, 1.0, (k.OLIVE2, k.DARK), 31, .04, .40, .16)
        with k.at((0, 1.05, 0), turn(X, -78)):
            plate(k, 2 * w, 2 * deep, (k.OLIVE2, k.DARK), 41, .05, .4, .10, curl=-.2)
        k.box((0, .040, 0), (w, .020, deep), k.OLIVE2, .006, dense=.7)
        for a in (-1, 1):
            k.box((a * (w - .030), .545, deep - .020), (.014, .478, .010), k.DARK, .002, dense=.6)
        y = .072
        r = np.random.default_rng(12)
        for i, (h, kind, what) in enumerate(((.190, k.DARK, "vent"), (.150, k.PANEL, "radio"), (.150, k.PANEL, "radio"), (.092, k.DARK, "patch"), (.130, k.GREY, "scope"), (.125, k.PANEL, "dials"))):
            out = (0, .035, -.05, None, .055, -.02)[i]
            if out is not None:
                with k.at((r.uniform(-.012, .012), y + h / 2, deep - .012 + out), turn(Y, r.uniform(-9, 9)) @ turn(Z, r.uniform(-5, 5)) @ turn(X, r.uniform(-7, 7))):
                    k.box((0, 0, -.12), (.225, h / 2 - .008, .10), k.DARK, .004, "Z", dense=.5)
                    if i in (2, 4):
                        module(k, h, 2 * w - .045, kind, what, 70 + i)
                    else:
                        k.box((0, 0, -.010), (w - .022, h / 2 - .003, .010), kind, .003, "z", {"Z": lambda c, q: mix(c, (16, 16, 16), within(box_off(q, .02, 0, .15, .028, .01)) * .8)}, 1)
            y += h
    # one of its radios, thrown out
    with k.at((1.585, .070, -.560), turn(Y, 60) @ turn(X, -72), lambda p: floor(dented(k, 5, .02, .15)(p))):
        k.box((0, 0, -.10), (.215, .066, .09), k.DARK, .004, "Z", dense=.6)
        module(k, .150, .480, k.PANEL, "radio", 77)

    # the generator on its side, its tank burst
    g = dented(k, 9, .055, .20)
    with k.at((1.395, .262, .030), turn(Y, 68) @ turn(Z, 97) @ turn(X, 8), lambda p: floor(g(p))):
        with k.at((0, -.245, 0)):
            generator_wreck(k)
    # the can, split
    with k.at((1.485, .092, .720), turn(Y, 25) @ turn(X, -84), lambda p: floor(dented(k, 11, .020, .15)(p))):
        with k.at((0, -.20, 0)):
            side = [(-.17, .03), (-.14, 0), (.14, 0), (.17, .03), (.17, .335), (.115, .405), (-.14, .405), (-.17, .375)]
            k.slab(side, .150, k.OLIVE, .018, 1, lambda c, q: mix(c, (12, 12, 12), within(np.abs(q[:, 0] * .5 + q[:, 1] + .014 * np.sin(q[:, 0] * 60) + .008 * np.sin(q[:, 0] * 170)) - .034 * (1 - (q[:, 0] / .13) ** 2), .006) * .95))
            for z in (-.045, .045):
                k.grip((-.105, .402, z), (.055, .402, z), (0, .045, 0), .008, k.OLIVE)
            with k.at((.135, .378, 0), turn(Z, -45)):
                k.lathe([(.030, -.01), (.030, .018)], 10, k.DARK, caps=(False, False), soft=30)

    # the crates: the big one burst where it stood, its lid against it, the others thrown about
    with k.at((-.150, .004, -1.300), turn(Y, 186), floor):
        burst(k, (.380, .200, .235), k.OLIVE, 200)
    with k.at((-.170, .330, -.945), turn(Y, 183) @ turn(X, -13), floor):
        plate(k, .72, .46, (k.OLIVE, k.DARK), 230, .030, .14, .10, .012)
    with k.at((.475, .190, -1.430), turn(Y, 150) @ turn(X, 82) @ turn(Z, 9), lambda p: floor(dented(k, 15, .022, .22)(p))):
        with k.at((0, -.14, 0)):
            burst(k, (.250, .135, .180), k.GREY, 240, (4, 30, 3, 14), (.05, .30, .1, .32))
    with k.at((.900, .004, -1.480), turn(Y, 24), lambda p: floor(dented(k, 17, .024, .25)(p))):
        burst(k, (.200, .165, .165), k.OLIVE2, 260, (4, 24, 14, 5), (.12, .35, .40, .08))
    # the case on its back, charred within, and the radio beside it
    with k.at((-1.060, .012, -.985), turn(Y, 150) @ turn(Z, 7), lambda p: floor(dented(k, 19, .022, .20)(p))):
        open_case(k, False, False)
        for i in range(4):
            k.box(((-.11, .04, .12, -.02)[i], .075, (-.05, .07, -.06, -.10)[i]), (.075, .030, .045), k.FOAM, .012, "y", t=turn((1, .4 * i, .6), 9 + 7 * i), dense=.7)
    with k.at((-1.335, .190, -.900), turn(Y, 232) @ turn(X, -22), floor):
        plate(k, .43, .35, (k.OLIVE, k.FOAM), 270, .05, .45, .075, .010)
    with k.at((-1.150, .055, -1.300), turn(Y, 40) @ turn((1, 0, .4), 24), lambda p: floor(dented(k, 21, .018, .12)(p))):
        radio_unit(k)
    # what is left of the computer
    with k.at((.120, .140, -1.560), turn(Y, 160) @ turn(X, -24), floor):
        k.box((0, 0, 0), (.150, .012, .105), k.DARK, .005, "", {"Y": lambda c, q: mix(c, (14, 14, 14), within(box_off(q, 0, .02, .13, .055, .004)) * .8)}, .9)

    # the mast, snapped over the rack
    k.lathe([(.075, .004), (.075, .012), (.030, .022), (.034, .13)], 10, k.DARK, (1.000, 0, -1.330), turn(Z, -4), caps=(False, False), soft=30)
    bar(k, curve([(1.000, .02, -1.330), (1.020, .40, -1.325), (1.060, .66, -1.240), (1.150, .72, -.960), (1.270, .67, -.620), (1.430, .58, -.300)], 2), round_section(.018, 6), k.OLIVE2, .8)
    bar(k, curve([(1.56, .012, -.93), (1.68, .06, -.70), (1.70, .03, -.40), (1.66, .010, -.15)], 3), round_section(.012, 6), k.OLIVE2, .8)
    # leads, burnt through
    for way in ([(1.03, .30, -.24), (.98, .52, -.18), (.90, .56, -.10), (.83, .54, -.02), (.78, .535, .04)], [(1.42, .010, -1.16), (1.50, .012, -1.02), (1.66, .012, -1.08), (1.60, .05, -1.20)],
                [(-.45, .012, -1.62), (-.20, .012, -1.66), (.05, .05, -1.70), (.20, .10, -1.66)], [(1.44, .40, -.62), (1.52, .47, -.56), (1.58, .34, -.50), (1.62, .20, -.52)],
                [(1.43, .36, -.88), (1.52, .40, -.92), (1.56, .24, -.90)], [(-.92, .15, -1.05), (-.99, .30, -1.10), (-1.08, .22, -1.20), (-1.12, .09, -1.26)]):
        bar(k, curve(way, 3), round_section(.0085, 4), k.BLACK, .6)
    # scraps of steel about
    r = np.random.default_rng(33)
    for x, z in ((1.34, -1.42), (-.42, -1.02 - .45), (.36, -1.72), (1.66, -.98), (-.92, -1.56), (1.02, -1.62)):
        with k.at((x, .030, z), turn(Y, r.uniform(0, 360)) @ turn(X, r.uniform(-80, -50)), floor):
            plate(k, r.uniform(.10, .18), r.uniform(.08, .13), ((k.OLIVE, k.DARK), (k.GREY, k.DARK), (k.STEEL, k.DARK))[int(r.integers(3))], int(x * 100) % 97 + 300, .05, .15, .05)
    return k


def generator_wreck(k):
    w, d, high, r = .245, .185, .49, .014
    for z in (-1, 1):
        o = np.array([(-w, .06), (-w, .24), (-w, .43), (-w + .05, .476), (0, .476), (w - .05, .476), (w, .43), (w, .24), (w, .06), (w - .05, .014), (0, .014), (-w + .05, .014), (-w, .06)])
        way = np.c_[o, np.full(len(o), z * d)]
        bar(k, way[:-2] if z > 0 else way, round_section(r, 6), k.DARK, .7)
    for a in (-1, 1):
        for y in (.014, high - .014):
            k.rod((a * (w - .07), y, -d), (a * (w - .07), y, d), r * .9, k.DARK, 6, caps=(False, False), dense=.7)
    k.box((-.105, .165, -.01), (.085, .11, .11), k.DARK, .010, "", {"Z": lambda c, q: dark(c, .5 * line(np.abs((q[:, 1] + 1) % .022 - .011), .007) * (q[:, 1] > .0))})
    k.box((-.02, .040, 0), (.20, .012, .13), k.DARK, .004, "", dense=.7)
    k.lathe([(.085, -.10), (.100, -.085), (.100, .070), (.080, .095), (.035, .100)], 14, k.GREY, (.095, .165, -.01), turn(Z, 90), caps=(True, True), soft=30)
    k.rod((-.225, .275, -.06), (-.225, .275, .10), .036, k.STEEL, 10, .008, soft=30)
    k.box((.105, .170, .150), (.105, .085, .022), k.PANEL, .005, "", {"Z": lambda c, q: mix(c, (14, 14, 14), np.clip(sum(within(ring_off(q, x, -.022, .026)) for x in (-.052, .008)), 0, 1))})
    # the tank: its floor and what is left of its walls, opened out
    k.box((0, .335, 0), (.19, .008, .145), k.OLIVE, .004, dense=.6)
    for i, (x, z, degrees, wide) in enumerate(((0, .15, 0, .36), (0, -.15, 180, .36), (-.195, 0, -90, .27), (.195, 0, 90, .27))):
        with k.at((x, .34, z), turn(Y, degrees) @ turn(X, (34, 18, 40, 10)[i])):
            with k.at((0, .06, 0)):
                plate(k, wide, .13, (k.OLIVE, k.DARK), 400 + i, .04, .42, .055, curl=.45)


def burn(k, c, gloss, p, n, sky, number, mid, wide, fine, edge):
    """Soot as make_dish_wreck.py has it, thickest towards the dish, with rust where the paint is gone."""
    kind = np.array([q["kind"] for q in k.all])[number]
    foam = kind == k.FOAM
    c = c * np.where((kind == k.GREY) | (kind == k.STEEL), .62, 1)[:, None]
    gone = np.clip((rough(p, .13, 800) - .40) * 6, 0, 1)
    bare = np.array([44., 42, 41]) * (.75 + .5 * mid)[:, None]
    bare = mix(bare, np.array([72., 54, 41]) * (.7 + .6 * fine)[:, None], np.clip((rough(p, .08, 810) - .54) * 7, 0, 1) * .7)
    c = c + (bare - c) * (gone * np.where(foam, .2, .80))[:, None]
    c = mix(c, (70, 62, 54), np.clip(edge, 0, 1) ** 3 * (.25 + .4 * fine) * ~foam)
    far = np.linalg.norm(p - (0, .5, 0), axis=1)
    soot = np.clip(1.08 - far / 2.2 + (rough(p, .24, 820) - .5) * 2.0 + (.55 - sky) * .5, 0, 1)
    soot = soot * soot * (3 - 2 * soot)
    black = np.array([23., 22, 22]) * (.75 + .5 * mid + .4 * (fine - .5))[:, None]
    c = c + (black - c) * (soot * .82)[:, None]
    ash = np.clip(n[:, 1] - .5, 0, 1) * np.clip((rough(p, .10, 830) - .50) * 5, 0, 1) * (1 - soot * .6)
    return mix(c, (88, 86, 83), ash * .26), gloss * .45 * (1 - soot)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    ap.add_argument("--only", choices=("site", "wreck"))
    ap.add_argument("--picture", help="also the picture by itself, a PNG")
    args = ap.parse_args()
    for name, file, magic, built, soot in (("site", "bomb_site", b"BST1", site, None), ("wreck", "bomb_site_wreck", b"BSW1", wreck, burn)):
        if args.only in (None, name):
            cloud = low_poly.Cloud(*surface(built(), SIDE, soot, BLOCK))
            if name == "site":
                patches = plain_site().all
                low_poly.by_sight(patches, filled_cells(np.concatenate([q["p"] for q in patches] + [BLOCK])))
            else:
                low_poly.wreck.PLAIN.append((.014, 4))
                patches = low_poly.plain(built().all, TRIANGLES, BLOCK)
                low_poly.wreck.PLAIN.clear()
            made = low_poly.paint(patches, SIDE, cloud, **FILL)
            if args.picture:
                made[3].save(args.picture)
            write(os.path.join(args.out, file + ".pcg"), magic, made)


def block():
    """The dish's own block, which keeps light from what stands beside it."""
    k = Kit()
    k.box((0, .255, 0), (.83, .255, .83), k.material((0, 0, 0)), 0)
    return np.concatenate([q["p"] for q in k.all])


BLOCK = block()

if __name__ == "__main__":
    main()
