"""The four consoles of a submarine's control room in Sub Pen, to the outline of the game's own, in metres: u to the right as
one faces it, v up from the floor, w out from the wall. The other boat's are the same turned about (turned)."""
import math

import numpy as np

import far
import art
import kit
from controls import A, G, O, R, W, Set, bed, panel, tube
from kit import BLACK, DARK, GASKET, RUBBER, STEEL, Plane, lathe, plain, rbox, screw, slab, vent

V = np.array
SLOPE = .293                    # the desk's fall to each metre out
LEAN = math.hypot(1, SLOPE)
WALL, FRONT, BACK = .137, .98, .878    # the back's face, where a desk's y begins, and where it ends at the wall
RD, BL, GN, YL = art.RED, art.BLUE, art.PRIMER, art.YELLOW
BLK, BRS, BRT = art.BAKELITE, art.BRASS, art.BRIGHT


def desk_plane(shift=0.0):
    return Plane((0, 1.2 - SLOPE * (FRONT - WALL), FRONT + shift), (1, 0, 0), (0, SLOPE, -1))


def y_of(w, shift):
    return (FRONT + shift - w) * LEAN


def on_wall(out=0.0):
    return Plane((0, 0, WALL + out), (1, 0, 0), (0, 1, 0))


def clip(poly, axis, value, side):
    """The part of a polygon on one side of a line."""
    out = []
    for a, b in zip(poly, [*poly[1:], poly[0]]):
        p, q = (a[axis] - value) * side, (b[axis] - value) * side
        if p >= 0:
            out.append(tuple(a))
        if p * q < 0:
            t = p / (p - q)
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def tidy(poly):
    out = [p for i, p in enumerate(poly) if math.dist(p, poly[i - 1]) > .004]
    return out


# ---- the parts of the body

EDGE = [(0, -.005), (.005, 0), (.040, 0), (.045, -.007), (.053, -.007), (.058, 0), (.093, 0), (.098, -.007), (.106, -.007), (.111, 0), (.148, 0), (.155, -.007)]


def desk(B, sections):
    for s in sections:
        shift, front = s.get("shift", 0), s["front"]
        pl = desk_plane(shift)
        q = [(u, y_of(w, shift)) for u, w in front]
        a, b = q[0][0], q[-1][0]
        low = [(a, BACK), *q, (b, BACK)]
        B.face(pl(low[::1], -.075 if s.get("well") else -.012), plain(BLACK), .6)
        if s.get("well"):
            x0, x1, y0, y1 = s["well"]
            f = q[0][1]
            parts = [[(a, f), (x0, f), (x0, BACK), (a, BACK)], [(x1, f), (b, f), (b, BACK), (x1, BACK)], [(x0, f), (x1, f), (x1, y0), (x0, y0)], [(x0, y1), (x1, y1), (x1, BACK), (x0, BACK)]]
        else:
            parts = [[*q, (b, BACK), (a, BACK)]]
        for p in parts:
            slab(B, pl, kit.inset(p, .0022), .012, .003, -.012, .96)
        # its edge: a lip, and two grooves with rubber in them
        d = np.diff(V(q), axis=0)
        n = np.c_[d[:, 1], -d[:, 0]] / np.linalg.norm(d, axis=1)[:, None]
        m = [n[0]] + [(e + f) / (1 + e @ f) for e, f in zip(n, n[1:])] + [n[-1]]
        ring = lambda o, depth: pl(V(q) + V(m) * (o - .003), -depth)
        for i, ((d0, o0), (d1, o1)) in enumerate(zip(EDGE, EDGE[1:])):
            rubber = o0 < -.006 and o1 < -.006
            for j in range(len(q) - 1):
                g0, g1 = ring(o1, d1), ring(o0, d0)
                B.face([g0[j], g0[j + 1], g1[j + 1], g1[j]], plain(RUBBER) if rubber else None, .7 if rubber else .92)
        under = ring(-.007, .155)
        for j in range(len(q) - 1):
            k0, k1 = V([q[j][0], .90, .50]), V([q[j + 1][0], .90, .50])
            B.face([k0, k1, under[j + 1], under[j]], tint=.35)


def knee(B, u0, u1, seed=0):
    """Under the desk: dark plates that lean to the wall's foot, a kick strip, vents, and a run of cable."""
    lo, hi = V([u0, .02, .21]), V([u0, .92, .507])
    pl = Plane(lo, (1, 0, 0), hi - lo)
    L, H = u1 - u0, np.linalg.norm(hi - lo)
    B.face(pl(rbox(0, -.02, L, H), -.004), plain(BLACK), .8)
    slab(B, pl, rbox(.004, -.02, L - .004, .105), .014, .004, -.004, .30, .7)
    n = max(1, round(L / .98))
    for i in range(n):
        x0, x1 = L * i / n, L * (i + 1) / n
        slab(B, pl, kit.inset(rbox(x0, .115, x1, H - .05), .003), .006, .003, -.004, .40)
        for x in (x0 + .03, x1 - .03):
            for y in (.15, H - .085):
                screw(B, pl, x, y, .007, .002, .6)
        m = (x0 + x1) / 2
        if (i + seed) % 3 == 0:
            vent(B, pl, m - .26, .25, m + .26, .45, 8, .002, .42)
        elif (i + seed) % 3 == 1:
            bed(B, pl, m - .30, .22, m + .30, .60, .002, .008, .46)
            for x in (m - .22, m + .22):    # its quarter-turn locks
                lathe(B, pl, (x, .41), [(.018, .010), (.016, .015), (.007, .015)], 10, STEEL, .7)
                B.face(pl(rbox(x - .012, .408, x + .012, .412), .0156), plain(BLACK), .5)
    for y in (H - .030, H - .012):
        tube(B, pl([(0, y)], .010)[0], pl([(L, y)], .010)[0], .008, RUBBER, 6, .9)


def strip(B, u0, u1, high):
    """The upright foot of the back, between the desk and its head, and its head."""
    pl = on_wall()
    B.face(pl(rbox(u0, 1.19, u1, high), -.006), plain(BLACK), .8)
    n = max(1, round((u1 - u0) / 1.3))
    for i in range(n):
        a, b = (u0 + (u1 - u0) * (i + k) / n for k in (0, 1))
        slab(B, pl, kit.inset(rbox(a, 1.19, b, high), .0018), .006, .002, -.006, .92)
        B.face([(a, high, WALL - .002), (b, high, WALL - .002), (b, high, 0), (a, high, 0)], tint=1.0)


def end(B, u, w, shift, high, left):
    """What closes a console at its side."""
    pl = desk_plane(shift)
    y = y_of(w, shift)
    f, g = pl([(u, y)], 0)[0], pl([(u, y)], -.155)[0]
    q = [V([u, 0, 0]), V([u, 0, .205]), V([u, .90, .50]), g, f, V([u, 1.2, WALL + shift]), V([u, high, WALL]), V([u, high, 0])]
    B.face(q if left else q[::-1], tint=.62)


def pod(B, pictures, c, shift, name):
    """The little hooded desk set with a screen between two pads of keys."""
    P = lambda u, v, w: V([c + u, v, w + shift])
    pt = dict(a=(.44, 1.028, .742), b=(.54, 1.052, .66), c=(.54, 1.118, .435), d=(.44, 1.158, .332), l=(.31, 1.118, .732), m=(.375, 1.172, .682), n=(.375, 1.292, .512), t=(.31, 1.302, .462))
    q = lambda k, s: P(s * pt[k][0], *pt[k][1:])
    for s in (-1, 1):
        o = (lambda p: p) if s > 0 else (lambda p: p[::-1])
        for f, tn in (("abml", .95), ("bcnm", .85), ("cdtn", .8)):
            B.face(o([q(k, s) for k in f]), tint=tn)
        # the cheek inside, and the ridge over it
        i0, i1, i2 = P(s * .302, 1.137, .655), P(s * .302, 1.189, .478), P(s * .302, 1.290, .474)
        i3 = P(s * .302, 1.152, .690)
        B.face(o([i0, i3, i2, i1][::-1]), tint=.6)
        B.face(o([q("m", s), q("n", s), i2, i3]), tint=1.05)
        B.face(o([q("l", s), q("m", s), i3]), tint=1.0)
        B.face(o([q("n", s), q("t", s), i2]), tint=1.05)
        side = Plane((q("b", s) + q("c", s) + q("n", s) + q("m", s)) / 4, *((q("c", s) - q("b", s), q("n", s) - q("c", s)) if s > 0 else (q("b", s) - q("c", s), q("n", s) - q("c", s))))
        for x in (-.07, .07):
            screw(B, side, x, 0, .006, .001)
    B.face([q("a", -1), q("a", 1), q("l", 1), q("l", -1)], tint=1.0)
    B.face([q("l", -1), q("l", 1), P(.302, 1.137, .655), P(-.302, 1.137, .655)], tint=.9)
    B.face([q("d", 1), q("d", -1), q("t", -1), q("t", 1)], tint=.7)
    B.face([P(-.302, 1.290, .474), P(.302, 1.290, .474), q("t", 1), q("t", -1)], tint=1.05)
    B.face([P(-.302, 1.189, .478), P(.302, 1.189, .478), P(.302, 1.290, .474), P(-.302, 1.290, .474)], tint=.8)
    face = Plane(P(0, 1.137, .655), (1, 0, 0), (0, .052, -.177))
    B.face(face(rbox(-.302, 0, .302, .185), -.002), None, .55)
    s = Set(B, face, pictures, -.002)
    rim(B, face, (-.118, -.002, .118, .186), (-.108, .003, .108, .181), .008)
    for k in (-1, 1):
        for r in range(4):
            for i in range(3):
                n = r * 3 + i
                x, y = k * .206 + (i - 1) * .050, .158 - r * .043
                if k < 0:
                    kit.key(B, face, x, y, .042, .036, .008, kit.cell(kit.CAPS + (n if r < 3 else (55, 9, 54)[i])), -.002, 1.15)
                else:
                    s.cap(x, y, .042, .036, {1: 0, 6: 2, 11: 3}.get(n, 5 + (r + i) % 5), high=.008)
    brow = Plane(P(0, 1.189, .4775), (1, 0, 0), (0, 1, 0))
    b = Set(B, brow, pictures)
    b.word(name, 0, .062, .16, .022, "head")
    for i in range(5):
        for k in (-1, 1):
            b.lamp(k * (.120 + i * .034), .062, (G, G, A, O, R)[(i * 2 + (k > 0)) % 5], .006)
    lip = Plane((q("a", -1) + q("a", 1)) / 2, (1, 0, 0), q("l", 1) - P(.31, 1.028, .742))
    for x in (-.33, .33):
        screw(B, lip, x, .040, .006, 0)
    f = Set(B, lip, pictures)
    for i in range(6):
        f.cap(-.10 + i * .040, .045, .030, .020, (5, 6, 0, 8, 9, 5)[i], high=.006)


def rim(B, pl, outer, inner, high, c=GASKET):
    """A raised frame close round a small screen, whose glass lies at 0."""
    B.band(pl(rbox(*outer, .006, 2), -.003), pl(rbox(*outer, .006, 2), high), .9, plain(DARK))
    m = [o + (i - o) * .55 for o, i in zip(outer, inner)]
    B.band(pl(rbox(*outer, .006, 2), high), pl(rbox(*m, .005, 2), high), 1.25, plain(DARK))
    B.band(pl(rbox(*m, .005, 2), high), pl(rbox(*inner, .002, 2), .0004), .9, plain(c))


def bezel(B, pl, outer, scr, deep, screws=True):
    """The frame of a big screen, whose glass lies deep under the plane."""
    st = [(0, -.006, 1), (0, .012, .85), (.06, .018, .95), (.38, .020, 1.0), (.42, .015, .45), (.50, .015, .5), (.54, .020, .9), (.66, .018, 1.0)]
    kit.frame(B, pl, outer, scr, st, 1.0, .022, .006)
    b = lambda s: [o + (i - o) * s for o, i in zip(outer, scr)]
    B.band(pl(rbox(*b(.66), .022 - .016 * .66, 3), .018), pl(rbox(*b(1.01), .004, 3), -deep + .0015), .9, plain(GASKET))
    if screws:
        mx, my = (scr[0] - outer[0]) * .22, (scr[1] - outer[1]) * .22
        for x in (outer[0] + mx, (outer[0] + outer[2]) / 2, outer[2] - mx):
            for y in (outer[1] + my, outer[3] - my):
                screw(B, pl, x, y, .0065, .0185)


def tower(B, pictures, t):
    P0, P1, P2, P3 = poly = [tuple(p) for p in t["poly"]]
    pl = on_wall()
    B.face(pl(poly, -.034), plain(BLACK), .6)
    for a, b in ((P1, P2), (P2, P3), (P3, P0)):
        B.face([(*a, 0), (*b, 0), (*b, WALL), (*a, WALL)][::-1], tint=1.05 if a is P2 else .8)
    mx0, my0, mx1, my1 = mon = t["mon"]
    left, right = clip(poly, 0, mx0, -1), clip(poly, 0, mx1, 1)
    mid = clip(clip(poly, 0, mx0, 1), 0, mx1, -1)
    for p, cut in ((left, 2.10), (right, 2.10), (clip(mid, 1, my1, 1), None), (clip(mid, 1, my0, -1), None)):
        for q in [p] if cut is None or t.get("plain") else [clip(p, 1, cut, -1), clip(p, 1, cut, 1)]:
            q = tidy(q)
            if len(q) >= 3 and max(y for _, y in q) - min(y for _, y in q) > .02:
                slab(B, pl, kit.inset(q, .0018), .034, .004, -.034, .93)
    bezel(B, pl, mon, t["screen"], .029)
    # the two sides: a wide panel at the foot, instruments over it
    e0 = lambda y: P0[0] + (y - P0[1]) / (P3[1] - P0[1]) * (P3[0] - P0[0])
    e1 = lambda y: P1[0] + (y - P1[1]) / (P2[1] - P1[1]) * (P2[0] - P1[0])
    bands = (1.445, 1.715), (1.745, 2.085), (2.115, P2[1] - .05)
    for side, rows in ((0, t.get("left", ())), (1, t.get("right", ()))):
        for (y0, y1), row in zip(bands, rows):
            if row is None or y1 - y0 < .1:
                continue
            x0, x1 = (e0(y0) + .045, mx0 - .030) if side == 0 else (mx1 + .030, e1(y0) - .045)
            lean = (e0(y1) - e0(y0), 0) if side == 0 else (0, e1(y1) - e1(y0))
            title, *what = row
            panel(B, pl, pictures, x0, y0, x1, y1, title, what, seed=int(abs(x0 * 10)), lean=lean)
    if P2[1] - my1 > .12:
        m, y = (mx0 + mx1) / 2, (my1 + P2[1]) / 2
        s = Set(B, pl, pictures)
        s.word(t["name"], m, y + .052, .40, .034, "head")
        vent(B, pl, m - .30, y - .070, m + .30, y + .010, 5, 0, .85)
        for x in (mx0 + .03, mx1 - .03):
            for q in (my1 + .03, P2[1] - .035):
                screw(B, pl, x, q, .008)
    if "sub" in t:
        subpanel(B, pictures, mx0, mx1, my0, *t["sub"])


def subpanel(B, pictures, mx0, mx1, top, a, b, c, d):
    """The leaning box under a tower's screen: two little screens, keys between them. a to d are where they begin and end."""
    pl = on_wall()
    f = Plane((0, 1.469, .2005), (1, 0, 0), (0, .1765, -.0275))
    y0, y1 = -.080, .246
    foot, head = rbox(mx0 + .008, 1.352, mx1 - .008, top - .004), rbox(mx0 + .035, y0, mx1 - .035, y1)
    lo, hi = pl(foot, 0), f(head, 0)
    B.band(lo, hi, .9)
    x0, x1 = mx0 + .035, mx1 - .035
    hole = rbox(a - .010, -.010, d + .010, .190)
    B.band(hi, f(hole, 0), 1.0)
    B.band(f(hole, 0), f(hole, -.004), .5, plain(GASKET))
    B.face(f(hole, -.004), plain(DARK), 1)
    s = Set(B, f, pictures, 0)
    for p, q in ((a, b), (c, d)):
        rim(B, Plane(f([(0, 0)], .0005)[0], f.r, f.u), (p - .006, -.007, q + .006, .185), (p + .002, .002, q - .002, .177), .007)
    s.z = -.004
    w = (c - b - .012) / 3
    for r in range(4):
        for i in range(3):
            s.cap(b + .006 + w * (i + .5), .158 - r * .046, w - .005, .038, {2: 0, 4: 2, 9: 0}.get(r * 3 + i, 5 + (r * 3 + i) % 5), high=.009)
    s.z = 0
    n = 9
    for i in range(n):
        s.lamp((a + d) / 2 + (i - (n - 1) / 2) * .055, -.046, (G, O, G, A, G, G, O, R, G)[i], .006)
    for x in (x0 + .014, x1 - .014):
        for y in (y0 + .014, y1 - .014):
            screw(B, f, x, y, .0055)


def tray(B, pictures, x0, x1, dw, panels):
    """The raised board on the desk before a screen."""
    P = lambda u, v, w: V([u, v, w + dw])
    k = .065
    f0, f1, b0, b1 = P(x0, 1.008, .81), P(x1, 1.008, .81), P(x0, 1.158, .30), P(x1, 1.158, .30)
    t0, t1, r0, r1 = P(x0 + k, 1.050, .75), P(x1 - k, 1.050, .75), P(x0 + k, 1.230, .33), P(x1 - k, 1.230, .33)
    B.band([f0, f1, b1, b0], [t0, t1, r1, r0], .9)
    pl = Plane(t0, t1 - t0, r0 - t0)
    W_, D = np.linalg.norm(t1 - t0), np.linalg.norm(r0 - t0)
    B.face([t0, t1, r1, r0], tint=.95)
    at = .012
    for share, title, *rows in panels:
        w = (W_ - .024) * share
        panel(B, pl, pictures, at + .004, .014, at + w - .004, D - .014, title, rows, seed=int(share * 100) + len(title))
        at += w


def well(B, pl, box, scr, deep=.060):
    """A screen let into the desk."""
    st = [(0, -.004, 1), (0, .006, .9), (.05, .011, 1.0), (.30, .012, 1.05), (.36, .008, .5), (.44, .008, .5), (.50, .010, .9)]
    kit.frame(B, pl, box, scr, st, 1.0, .02, .004)
    b = [o + (i - o) * .50 for o, i in zip(box, scr)]
    B.band(pl(rbox(*b, .012, 3), .010), pl(rbox(*scr, .004, 3), -deep + .0012), .62)
    for x in (box[0] + .022, (box[0] + box[2]) / 2, box[2] - .022):
        for y in (box[1] + .018, box[3] - .018):
            screw(B, pl, x, y, .0060, .0115)


def build(spec, pictures):
    B = far.Body()
    u0, u1 = spec["ends"]
    desk(B, spec["sections"])
    knee(B, u0 + .01, u1 - .01, spec.get("seed", 0))
    h0, h1 = spec["heads"]
    for a, b, h in spec["back"]:
        strip(B, a, b, h)
    first, last = spec["sections"][0], spec["sections"][-1]
    end(B, u0, first["front"][0][1], first.get("shift", 0), h0, True)
    end(B, u1, last["front"][-1][1], last.get("shift", 0), h1, False)
    for s in spec["sections"]:
        if s.get("well"):
            well(B, desk_plane(s.get("shift", 0)), (s["well"][0], s["well"][2], s["well"][1], s["well"][3]), s["glass"])
    for t in spec["towers"]:
        tower(B, pictures, t)
    for t in spec.get("trays", ()):
        tray(B, pictures, *t)
    for p in spec.get("pods", ()):
        pod(B, pictures, *p)
    for x0, x1, y0, y1, shift, title, *rows in spec["panels"]:
        panel(B, desk_plane(shift), pictures, x0, y0, x1, y1, title, rows, seed=int(abs(x0) * 7))
    for x0, x1, *rows in spec["strips"]:
        panel(B, on_wall(), pictures, x0, 1.213, x1, 1.399, "", rows, seed=int(abs(x0) * 9))
    for x0, x1, high, *rows in spec.get("lows", ()):
        panel(B, on_wall(), pictures, x0, 1.211, x1, high, "", rows, seed=int(abs(x0) * 9))
    for x0, x1, w in spec.get("rests", ()):     # rubber for the wrists before a keyboard
        pl = desk_plane()
        slab(B, pl, rbox(x0, y_of(w, 0) - .030, x1, y_of(w, 0) + .030, .012, 3), .016, .006, 0, 1.5, .8, plain(RUBBER))
    for u, w, shift, words in spec["names"]:
        pl = desk_plane(shift)
        f = pl([(u, y_of(w, shift))], 0)[0]
        q = Plane(f, (1, 0, 0), pl.n)
        Set(B, Plane(q([(0, -.0755)])[0], q.r, q.u), pictures).word(words, 0, 0, .0135 * len(words) + .04, .026, "head", z=.0012)
    return B


def turned(spec):
    """The same for the other boat, whose consoles are the mirror of these: every group in its mirrored place, none of them
    mirrored itself, so that words and dials read as they should."""
    span = lambda a, b: (-b, -a)
    out = dict(spec, ends=span(*spec["ends"]), heads=spec["heads"][::-1])
    out["back"] = [(-b, -a, h) for a, b, h in spec["back"][::-1]]
    out["sections"] = []
    for s in spec["sections"][::-1]:
        s = dict(s, front=[(-u, w) for u, w in s["front"][::-1]])
        if s.get("well"):
            a, b, c, d = s["well"]
            g = s["glass"]
            s["well"], s["glass"] = (-b, -a, c, d), (-g[2], g[1], -g[0], g[3])
        out["sections"].append(s)
    out["towers"] = []
    for t in spec["towers"]:
        a, b, c, d = t["poly"]
        box = lambda q: (-q[2], q[1], -q[0], q[3])
        t = dict(t, poly=[(-x, y) for x, y in (b, a, d, c)], mon=box(t["mon"]), screen=box(t["screen"]), left=t.get("right", ()), right=t.get("left", ()))
        if "sub" in t:
            t["sub"] = tuple(-x for x in t["sub"][::-1])
        out["towers"].append(t)
    out["trays"] = [(-b, -a, w, p[::-1]) for a, b, w, p in spec.get("trays", ())]
    out["pods"] = [(-c, *more) for c, *more in spec.get("pods", ())]
    out["panels"] = [(-b, -a, *more) for a, b, *more in spec["panels"]]
    out["strips"] = [(-b, -a, *more) for a, b, *more in spec["strips"]]
    out["lows"] = [(-b, -a, *more) for a, b, *more in spec.get("lows", ())]
    out["rests"] = [(-b, -a, *more) for a, b, *more in spec.get("rests", ())]
    out["names"] = [(-u, *more) for u, *more in spec["names"]]
    return out


# ---- what is on them

ok, no, warn, bad, lit = "green", "off", "amber", "alarm", "white"

# across from the big monitor: diving, the contact, sonar, the chart, signals and the ship's power
SONAR = dict(
    ends=(-5.07, 7.94), heads=(1.41, 1.41), seed=0, back=[(-5.10, 7.88, 1.41)],
    sections=[
        dict(front=[(-5.07, .772), (-2.47, .842), (-2.32, .920)], shift=-.056),
        dict(front=[(-2.32, .920), (-.47, .920)], shift=-.056, well=(-2.018, -.992, .135, .820), glass=(-1.934, .2175, -1.082, .7735)),
        dict(front=[(-.47, .920), (-.34, .880), (2.02, .900), (2.17, .978)]),
        dict(front=[(2.17, .978), (4.26, .978)], well=(2.842, 3.888, .135, .820), glass=(2.934, .2165, 3.800, .7735)),
        dict(front=[(4.26, .978), (4.41, .900), (6.53, .830), (6.66, .920)]),
        dict(front=[(6.66, .920), (7.94, .930)])],
    towers=[dict(
        poly=[(-.79, 1.41), (2.45, 1.41), (1.50, 2.725), (.17, 2.725)], mon=(.388, 1.742, 1.252, 2.432), screen=(.486, 1.820, 1.170, 2.376), sub=(.489, .706, .897, 1.115), name="ГИДРОАКУСТИКА",
        left=(("ШУМОПЕЛЕНГАТОР", ("small", (("bearing", .12), ("speed", .30), ("pressure", .55), ("heat", .42), ("turns", .35))), ("toggles", ("ПИТ", "ФИЛЬТР", "УСИЛ", "ЗАПИСЬ", "КАНАЛ 1", "КАНАЛ 2", "СТРОБ", "ЭХО", "КОНТР", "РЕЗЕРВ"))),
              ("ПЕЛЕНГ", ("course", "bearing", .124), ("caps", 1), ("bars", (.7, .45, .85))),
              ("", ("windows", 2, (("ЦЕЛЬ 1", bad), ("ЦЕЛЬ 2", no), ("ШУМ", warn), ("СВОЙ", ok))), ("dials", (("heat", .55),)), ("lamps", 9))),
        right=(("АКТИВНЫЙ РЕЖИМ", ("knobs", ("ЧАСТОТА", "МОЩНОСТЬ", "ДИСТ", "СЕКТОР", "ФАЗА", "ТОН")), ("guards", ("ПУСК", "ИМПУЛЬС", "БЛОК", "СБРОС", "АВАР", "ОБОГРЕВ", "ПРОВЕРКА"))),
               ("ГЛУБИНА", ("course", "depth", .32), ("caps", 1), ("digits", (("м", "0128"),))),
               ("", ("windows", 2, (("ГОТОВ", ok), ("ИЗЛУЧ", no), ("ОТКАЗ", no), ("СЕТЬ", lit))), ("dials", (("turns", .4),)), ("lamps", 9))))],
    pods=[(-3.302, -.056, "ДИФФЕРЕНТ"), (.803, 0, "ЦЕЛЕУКАЗАНИЕ"), (5.527, 0, "РАДИОУЗЕЛ")],
    panels=[
        (-5.00, -3.90, .235, .840, -.056, "ЦИСТЕРНЫ ГЛАВНОГО БАЛЛАСТА", ("wheels", (("НОС", RD), ("СРЕДНЯЯ", RD), ("КОРМА", RD), ("УРАВНИТ", GN), ("ВВД", BRS))), ("windows", 6, (("ЦГБ 1", ok), ("ЦГБ 2", ok), ("ЦГБ 3", warn), ("ЦГБ 4", ok), ("ЦГБ 5", no), ("ЦГБ 6", ok))), ("guards", ("КЛАПАН 1", "КЛАПАН 2", "КЛАПАН 3", "КЛАПАН 4", "КЛАПАН 5", "КЛАПАН 6", "КИНГСТ 1", "КИНГСТ 2", "КИНГСТ 3", "КИНГСТ 4", "ПРОДУТЬ", "СТОП")),
         ("slides", ("ЦГБ 1", "ЦГБ 2", "ЦГБ 3", "ЦГБ 4", "ЦГБ 5", "ЦГБ 6", "ЦУ 1", "ЦУ 2", "ЦУ 3", "ЦУ 4", "ЦБП"))),
        (-2.72, -2.37, .235, .840, -.056, "ПОМПЫ", ("small", (("pressure", .4), ("turns", .6))), ("knobs", ("НАСОС 1", "НАСОС 2", "НАСОС 3")), ("toggles", ("ПУСК 1", "ПУСК 2", "ПУСК 3", "СТОП")), ("fuses", 7), ("caps", 2)),
        (-2.290, -2.045, .120, .835, -.056, "ЦЕЛЬ", ("caps", 5), ("knobs", ("ЯРКОСТЬ", "ФОКУС")), ("lamps", 6), ("toggles", ("ВИД", "СЕТКА", "АВТО")), ("small", (("bearing", .3), ("speed", .5)))),
        (-.965, -.500, .120, .835, -.056, "ТОРПЕДНЫЙ АВТОМАТ", ("windows", 3, (("ТА 1", ok), ("ТА 2", ok), ("ТА 3", warn), ("ТА 4", no), ("ТА 5", no), ("ТА 6", no))), ("guards", ("ТА 1", "ТА 2", "ТА 3", "ТА 4", "ТА 5", "ТА 6", "ЗАЛП")),
         ("big", ("ГЛУБИНА", "УГОЛ", "СКОРОСТЬ")), ("digits", (("УГОЛ", "214"), ("ХОД", "045"))), ("caps", 2), ("alarm", ("ПУСК", "ОТБОЙ"))),
        (-.315, .235, .165, .840, 0, "ПРИЁМ", ("big", ("ПЕЛЕНГ", "УСИЛЕНИЕ", "ФИЛЬТР")), ("slides", ("63", "125", "250", "500", "1К", "2К", "4К", "8К", "16К")), ("toggles", ("НОС", "БОРТ", "КОРМА", "БУКСИР", "ФАЗА", "ЗАПИСЬ")), ("caps", 4)),
        (1.375, 1.985, .165, .840, 0, "СЛЕЖЕНИЕ", ("digits", (("ПЕЛЕНГ", "044.6"), ("ДИСТ", "03.7"))), ("ball",), ("caps", 3), ("knobs", ("КУРСОР", "МАСШТАБ", "СТРОБ", "ПОРОГ")), ("toggles", ("ЦЕЛЬ 1", "ЦЕЛЬ 2", "ЦЕЛЬ 3", "ЦЕЛЬ 4", "АВТО", "РУЧН", "СБРОС"))),
        (2.215, 2.820, .060, .840, 0, "КУРС И ГЛУБИНА", ("dials", (("course", .63), ("depth", .32), ("rudder", .5))), ("levers", (("РУЛЬ", .25, BLK, "bar"), ("НОС ГР", -.2, BLK, "ball"), ("КОРМ ГР", .1, BLK, "ball"))), ("digits", (("КУРС", "227"), ("ГЛУБ", "128"))), ("knobs", ("АВТО", "КРЕН", "ДИФФ", "СКОР")), ("toggles", ("АВТОПИЛ", "РУЧНОЙ", "СТАБ", "ГИРО", "ЛАГ", "ЭХОЛОТ", "СИГНАЛ"))),
        (3.915, 4.235, .060, .840, 0, "ПРОКЛАДКА", ("caps", 6), ("ball",), ("knobs", ("МАСШТАБ", "ЯРКОСТЬ", "СВЕТ")), ("digits", (("ЧАС", "21.07"),)), ("toggles", ("GPS", "ИНС", "ЛАГ", "РЛС")), ("bars", (.6, .3))),
        (4.455, 4.960, .165, .840, 0, "ТЕЛЕФОН", ("phone",), ("caps", 2), ("pushes", (("ТРЮМ", BLK), ("РЕАКТ", BLK), ("ТОРП", BLK), ("МОСТИК", RD), ("ШТУРМ", BLK), ("КАЮТ", BLK), ("ОБЩИЙ", art.ENAMEL))), ("toggles", ("ЛИНИЯ 1", "ЛИНИЯ 2", "ЛИНИЯ 3", "ЛИНИЯ 4", "СРОЧНО", "ШИФР"))),
        (6.095, 6.500, .200, .840, 0, "ПЕРЕДАТЧИК", ("meters", (("amps", .45), ("volts", .6))), ("big", ("ДИАПАЗОН", "АНТЕННА")), ("digits", (("кГц", "8364.5"),)), ("knobs", ("ТОН", "ГРОМК", "ШУМ")), ("toggles", ("ПРИЁМ", "ПЕРЕД", "КЛЮЧ", "НЕСУЩ", "СЕТЬ")), ("caps", 1)),
        (6.700, 7.880, .110, .840, 0, "ГЛАВНЫЙ РАСПРЕДЕЛИТЕЛЬНЫЙ ЩИТ", ("meters", (("volts", .55), ("amps", .5), ("volts", .57), ("amps", .35), ("volts", .52), ("amps", .66), ("volts", .4), ("amps", .2))),
         ("breakers", tuple("%d" % (i + 1) for i in range(26))), ("breakers", tuple("%d" % (i + 1) for i in range(26))), ("guards", ("ГЕН 1", "ГЕН 2", "БАТ 1", "БАТ 2", "ДИЗЕЛЬ", "БЕРЕГ", "СЕКЦИЯ", "АВАР")),
         ("big", ("СЕКЦИЯ 1", "СЕКЦИЯ 2", "НАГРУЗКА", "ВОЗБУЖД", "ЧАСТОТА", "ФАЗА")), ("toggles", ("СВЕТ 1", "СВЕТ 2", "СВЕТ 3", "ВЕНТ 1", "ВЕНТ 2", "ВЕНТ 3", "ОТОПЛ", "КАМБУЗ", "НАСОС", "ГИДРО", "РЕГЕН", "ХОЛОД", "КОМПР", "РЕЗЕРВ")))],
    strips=[
        (-5.02, -3.66, ("dials", (("air", .74), ("air", .70), ("pressure", .42), ("pressure", .46), ("depth", .32), ("trim", .45), ("heel", .5), ("air", .66), ("pressure", .38), ("pressure", .50)))),
        (-3.62, -2.42, ("windows", 9, tuple((w, k) for w, k in zip(("КИНГСТОНЫ", "ВЕНТ ЦГБ", "ПОГРУЖЕНИЕ", "ВСПЛЫТИЕ", "ВВД", "ГИДРАВЛ", "ТЕЧЬ", "ДИФФЕРЕНТ", "ПОМПА", "ЛЮК НОС", "ЛЮК РУБКА", "ЛЮК КОРМА", "ТРЮМ 1", "ТРЮМ 2", "ТРЮМ 3", "ТРЮМ 4", "СНОРКЕЛЬ", "ШАХТА"),
                                                                                                          (ok, ok, no, no, ok, ok, no, warn, lit, ok, ok, bad, no, no, warn, no, ok, no)))), ("toggles", tuple("%d" % i for i in range(1, 21)))),
        (-2.38, -.86, ("dials", (("course", .63), ("speed", .28), ("turns", .3), ("bearing", .12), ("depth", .32), ("clock", .76), ("heat", .4), ("pressure", .5), ("heat", .5), ("air", .8), ("speed", .2)))),
        (-.82, .37, ("breakers", tuple("%d" % i for i in range(1, 26))), ("lamps", 34)),
        (1.27, 2.46, ("breakers", tuple("%d" % i for i in range(1, 26))), ("lamps", 34)),
        (2.50, 4.10, ("dials", (("course", .63), ("rudder", .55), ("trim", .5), ("heel", .52), ("depth", .32), ("speed", .28), ("clock", .76), ("turns", .3), ("turns", .33), ("heat", .5), ("bearing", .6)))),
        (4.14, 5.44, ("windows", 10, tuple((w, k) for w, k in zip(("ВЫЗОВ", "ШИФР", "АНТЕННА 1", "АНТЕННА 2", "СДВ", "КВ", "УКВ", "СПУТНИК", "БУЙ", "ТРЕВОГА", "КАНАЛ 1", "КАНАЛ 2", "КАНАЛ 3", "КАНАЛ 4", "ЗАПИСЬ", "СЕТЬ", "ПОМЕХИ", "МАЧТА", "ОБОГРЕВ", "ПИТАНИЕ"),
                                                                                                          (warn, ok, ok, no, ok, no, no, no, no, bad, ok, no, ok, no, lit, ok, warn, no, no, ok)))), ("toggles", tuple("%d" % i for i in range(1, 23)))),
        (5.48, 6.60, ("dials", (("heat", .5), ("speed", .4), ("pressure", .5), ("clock", .76), ("air", .5), ("heat", .3), ("pressure", .62), ("turns", .3)))),
        (6.64, 7.84, ("meters", (("amps", .5), ("volts", .55), ("amps", .3), ("volts", .6), ("amps", .62), ("volts", .5), ("amps", .4), ("volts", .58))), ("fuses", 34))],
    names=[(-4.45, .789, -.056, "ПОСТ ПОГРУЖЕНИЯ И ВСПЛЫТИЯ"), (-1.395, .920, -.056, "ТОРПЕДНЫЙ РАСЧЁТ"), (.80, .890, 0, "ГИДРОАКУСТИЧЕСКИЙ ПОСТ"), (3.215, .978, 0, "ШТУРМАНСКИЙ ПОСТ"), (5.52, .863, 0, "ПОСТ СВЯЗИ"), (7.30, .925, 0, "ЭЛЕКТРОЩИТ")])

KEYS = ("keys",)
# under the big monitor: the torpedoes, the helm in the middle and the trim at the right
HELM = dict(
    ends=(-8.94, 2.27), heads=(1.36, 1.36), seed=1, back=[(-8.87, -6.74, 1.36), (-6.74, -4.62, 1.41), (-4.62, -2.06, 1.363), (-2.06, .13, 1.41), (.13, 2.26, 1.36)],
    sections=[
        dict(front=[(-8.94, .910), (-6.88, .918), (-6.74, .822)]), dict(front=[(-6.74, .822), (-4.62, .890), (-4.47, .972)]), dict(front=[(-4.47, .972), (-2.20, .972), (-2.04, .890)]),
        dict(front=[(-2.04, .890), (.08, .822), (.21, .918)]), dict(front=[(.21, .918), (2.14, .910), (2.27, .800)])],
    towers=[
        dict(poly=[(-8.87, 1.36), (-6.74, 1.41), (-7.19, 2.59), (-8.52, 2.59)], mon=(-8.272, 1.742, -7.412, 2.432), screen=(-8.189, 1.820, -7.502, 2.376), sub=(-8.176, -7.959, -7.769, -7.550), name="ТОРПЕДНЫЙ ОТСЕК",
             left=(("ВОЗДУХ", ("small", (("air", .75), ("air", .68), ("pressure", .5))), ("toggles", ("БАЛ 1", "БАЛ 2", "БАЛ 3", "БАЛ 4", "ОБЩИЙ", "СТРАВ"))), ("", ("dials", (("pressure", .4),)), ("dials", (("air", .8),))), ("", ("lamps", 5), ("dials", (("heat", .4),)))),
             right=(("СТРЕЛЬБА", ("caps", 2), ("guards", ("ТА 1", "ТА 2", "ТА 3", "ТА 4", "ЗАЛП"))), ("", ("dials", (("depth", .32),)), ("windows", 1, (("ГОТОВ", ok), ("ВОДА", warn), ("КРЫШКА", no), ("СТОП", bad)))), ("", ("lamps", 6), ("dials", (("speed", .5),))))),
        dict(poly=[(-4.62, 1.366), (-2.06, 1.366), (-2.26, 3.02), (-4.39, 3.02)], mon=(-4.372, 1.365, -2.308, 2.940), screen=(-4.265, 1.436, -2.412, 2.868), name="", plain=True),
        dict(poly=[(.13, 1.41), (2.26, 1.36), (1.91, 2.475), (.58, 2.475)], mon=(.800, 1.742, 1.662, 2.432), screen=(.893, 1.820, 1.581, 2.376), sub=(.909, 1.126, 1.316, 1.535), name="БАЛЛАСТ",
             left=(("ПРОДУВКА", ("caps", 2), ("guards", ("НОС", "СРЕД", "КОРМА", "ВСЕ", "АВАР"))), ("", ("dials", (("depth", .32),)), ("windows", 1, (("ПОЛН", ok), ("ПУСТ", no), ("УТЕЧКА", bad), ("АВТО", lit)))), ("", ("lamps", 5), ("dials", (("trim", .45),)))),
             right=(("НАСОСЫ", ("small", (("pressure", .5), ("turns", .6), ("turns", .4))), ("toggles", ("Н1", "Н2", "Н3", "Н4", "ОСУШ"))), ("", ("dials", (("pressure", .55),)), ("dials", (("air", .7),))), None))],
    trays=[
        (-8.68, -6.91, 0, [(.40, "УПРАВЛЕНИЕ ОГНЁМ", KEYS, ("caps", 3), ("lamps", 16)), (.33, "ТОРПЕДНЫЕ АППАРАТЫ", ("windows", 4, (("ТА 1", ok), ("ТА 2", ok), ("ТА 3", ok), ("ТА 4", warn))), ("guards", ("ПУСК 1", "ПУСК 2", "ПУСК 3", "ПУСК 4", "ЗАЛП", "БЛОК")), ("knobs", ("ГЛУБИНА", "УГОЛ", "ХОД", "РЕЖИМ")), ("toggles", ("КРЫШКА 1", "КРЫШКА 2", "КРЫШКА 3", "КРЫШКА 4", "ВОДА", "ВОЗДУХ"))),
                           (.27, "ПУСК", ("alarm", ("ОГОНЬ", "ОТБОЙ")), ("big", ("ВЫБОР", "ЗАДЕРЖКА")), ("caps", 2))]),
        (-4.19, -2.42, 0, [(.34, "РУЛИ", ("levers", (("ВЕРТИК", .2, BLK, "bar"), ("НОС ГР", -.25, BLK, "ball"), ("КОРМ ГР", .1, BLK, "ball"))), ("dials", (("rudder", .55), ("trim", .45), ("heel", .52))), ("lamps", 14)),
                           (.37, "", KEYS, ("caps", 2), ("digits", (("КУРС", "227"), ("ГЛУБ", "128"), ("ХОД", "08.4"))), ("toggles", ("АВТО", "РУЧН", "ГИРО", "ЛАГ", "СТАБ", "ЭХОЛОТ", "СВЕТ", "СИГНАЛ"))),
                           (.29, "МАШИННЫЙ ТЕЛЕГРАФ", ("telegraph", .16), ("pushes", (("ЛЕВАЯ", BLK), ("ОБЕ", BLK), ("ПРАВАЯ", BLK), ("ОТВЕТ", art.ENAMEL), ("СТОП", RD))))]),
        (.37, 2.14, 0, [(.27, "ДИФФЕРЕНТ", ("big", ("НОС", "КОРМА")), ("dials", (("trim", .45), ("heel", .52))), ("caps", 2)), (.33, "ЦИСТЕРНЫ", ("slides", ("Ц1", "Ц2", "Ц3", "Ц4", "Ц5", "Ц6", "Ц7", "Ц8", "Ц9", "Ц10")), ("guards", ("КЛ 1", "КЛ 2", "КЛ 3", "КЛ 4", "КЛ 5", "КЛ 6", "КЛ 7")), ("toggles", ("НАСОС 1", "НАСОС 2", "НАСОС 3", "НАСОС 4", "ПРИЁМ", "СБРОС", "АВТО"))),
                        (.40, "ВВОД", KEYS, ("caps", 3), ("lamps", 16))])],
    pods=[(-5.739, 0, "ГИДРАВЛИКА"), (-.923, 0, "ДВИЖЕНИЕ")],
    panels=[
        (-6.700, -6.310, .200, .840, 0, "ГИДРАВЛИКА", ("dials", (("pressure", .6), ("heat", .35))), ("wheels", (("ЛИНИЯ 1", GN), ("ЛИНИЯ 2", GN))), ("toggles", ("НАСОС 1", "НАСОС 2", "НАСОС 3", "АККУМ")), ("caps", 2), ("lamps", 9)),
        (-5.150, -4.660, .160, .840, 0, "МАЧТЫ", ("windows", 3, (("ПЕРИСКОП", ok), ("РЛС", no), ("АНТЕННА", ok), ("РДП", no), ("ПЕЛЕНГ", no), ("БУЙ", no))), ("levers", (("ПЕРИСКОП", -.6, RD, "ball"), ("РЛС", .5, BLK, "ball"), ("РДП", .5, BLK, "ball"))), ("toggles", ("ПОДЪЁМ 1", "ПОДЪЁМ 2", "ПОДЪЁМ 3", "ЗАМОК", "ОБОГРЕВ", "СВЕТ")), ("knobs", ("СКОР", "ВЫСОТА", "УГОЛ", "ЯРК")), ("caps", 1)),
        (-2.000, -1.510, .160, .840, 0, "ГЛАВНЫЕ МОТОРЫ", ("meters", (("amps", .5), ("volts", .6), ("amps", .55))), ("levers", (("ЛЕВЫЙ", .35, BLK, "bar"), ("ПРАВЫЙ", .35, BLK, "bar"))), ("guards", ("ПУСК", "РЕВЕРС", "МУФТА", "АВАР")), ("knobs", ("ОБ/МИН", "ТОК", "ШАГ", "ФАЗА")), ("caps", 1)),
        (-.350, .040, .200, .840, 0, "ВАЛЫ", ("dials", (("turns", .33), ("turns", .35))), ("big", ("ЛЕВЫЙ", "ПРАВЫЙ")), ("toggles", ("ТОРМОЗ", "СМАЗКА", "ОХЛАЖД", "СИГНАЛ")), ("digits", (("ОБ", "0098"),)), ("caps", 3), ("lamps", 9))],
    strips=[
        (-6.68, -4.66, ("dials", (("pressure", .5), ("pressure", .52), ("heat", .4), ("air", .7), ("depth", .32), ("speed", .28), ("course", .63), ("clock", .76), ("trim", .46), ("heel", .52), ("rudder", .54), ("turns", .33), ("air", .62), ("heat", .5)))),
        (-2.02, .09, ("dials", (("turns", .33), ("turns", .35), ("heat", .42), ("pressure", .5), ("turns", .4), ("speed", .28), ("course", .63), ("depth", .32), ("clock", .76), ("pressure", .6), ("air", .7), ("turns", .3), ("heat", .36), ("air", .55))))],
    lows=[(-4.44, -3.42, 1.356, ("lamps", 30), ("toggles", ("СВЕТ 1", "СВЕТ 2", "СВЕТ 3", "СЕТЬ", "ВЫЗОВ", "ЗАПИСЬ", "КАНАЛ 1", "КАНАЛ 2", "КАНАЛ 3", "КАНАЛ 4", "ВЕНТ 1", "ВЕНТ 2", "ВЕНТ 3", "ОБОГРЕВ", "РЕЗЕРВ", "ПУСК", "СТОП", "СИГНАЛ"))),
          (-3.26, -2.24, 1.356, ("lamps", 30), ("toggles", ("НАСОС 1", "НАСОС 2", "НАСОС 3", "НАСОС 4", "ГИДРО", "ВВД", "КРЫШКА 1", "КРЫШКА 2", "КРЫШКА 3", "КРЫШКА 4", "ЛЮКИ", "ШАХТА", "СМАЗКА", "ЗАМОК", "БЛОК", "АВТО", "РУЧН", "СБРОС")))],
    rests=[(-3.62, -2.98, .885), (-8.62, -7.98, .855), (1.45, 2.05, .855)],
    names=[(-7.90, .914, 0, "ТОРПЕДНЫЙ ПОСТ"), (-3.33, .972, 0, "ПУЛЬТ РУЛЕВОГО"), (1.20, .914, 0, "ПОСТ УРАВНИТЕЛЬНЫХ ЦИСТЕРН"), (-5.70, .855, 0, "ПОДЪЁМНО-МАЧТОВЫЕ УСТРОЙСТВА"), (-.95, .855, 0, "ЭНЕРГЕТИЧЕСКАЯ УСТАНОВКА")])

# at the room's one end: the periscope
PERISCOPE = dict(
    ends=(8.30, 11.56), heads=(1.36, 1.41), seed=1, back=[(8.30, 11.56, 1.36)],
    sections=[dict(front=[(8.30, .800), (8.43, .912), (11.42, .918), (11.56, .820)])],
    towers=[dict(
        poly=[(8.30, 1.36), (11.555, 1.41), (10.585, 2.610), (9.260, 2.614)], mon=(9.500, 1.742, 10.360, 2.432), screen=(9.588, 1.820, 10.275, 2.376), sub=(9.591, 9.807, 9.998, 10.217), name="ПЕРИСКОП",
        left=(("ПРИВОД ПЕРИСКОПА", ("small", (("pressure", .5), ("heat", .5), ("bearing", .2), ("depth", .32))), ("guards", ("ПОДЪЁМ", "СПУСК", "СТОП", "ЗАМОК", "АВАР", "СМАЗКА", "ОБОГРЕВ"))), ("ПЕЛЕНГ", ("course", "bearing", .21), ("bars", (.5, .8))), ("", ("windows", 1, (("ПОДНЯТ", ok), ("ОПУЩЕН", no), ("ТРЕВОГА", bad))), ("lamps", 6))),
        right=(("ОПТИКА", ("knobs", ("ФОКУС", "СВЕТ", "ФИЛЬТР", "СЕТКА", "УВЕЛИЧ")), ("toggles", ("ФОТО", "ТВ", "ИК", "ЛАЗЕР", "ОСУШ", "СЕТЬ", "ЗАПИСЬ"))), ("ГЛУБИНА", ("course", "depth", .04), ("digits", (("м", "0016"),))), ("", ("windows", 1, (("ФОТО", lit), ("ТВ", ok), ("ИК", no))), ("lamps", 6))))],
    trays=[(9.045, 10.810, -.020, [(.40, "ДАЛЬНОМЕР", KEYS, ("caps", 3), ("lamps", 16)), (.27, "НАВОДКА", ("ball",), ("digits", (("ПЕЛ", "074.0"),)), ("knobs", ("УГОЛ", "ВЫСОТА", "СКОР")), ("caps", 2)), (.33, "ПОВОРОТ И ПОДЪЁМ", ("levers", (("ПОВОРОТ", .3, BLK, "bar"), ("ПОДЪЁМ", -.5, RD, "ball"), ("УВЕЛИЧ", 0, BLK, "ball"))), ("toggles", ("x1.5", "x6", "x12", "ФИЛЬТР", "СТАБ", "СЕТЬ")), ("caps", 1), ("lamps", 12))])],
    panels=[
        (8.470, 9.020, .150, .840, 0, "ВНУТРЕННЯЯ СВЯЗЬ", ("phone",), ("pushes", (("РУЛЕВОЙ", BLK), ("АКУСТИК", BLK), ("ТОРПЕДЫ", BLK), ("РЕАКТОР", BLK), ("ОБЩИЙ", RD))), ("toggles", ("ЛИНИЯ 1", "ЛИНИЯ 2", "ЛИНИЯ 3", "ЛИНИЯ 4", "СРОЧНО", "ГРОМК")), ("caps", 2)),
        (10.835, 11.390, .150, .840, 0, "ТРЕВОГИ", ("alarm", ("БОЕВАЯ", "АВАРИЙНАЯ", "ХИМ")), ("windows", 3, (("ПОЖАР", no), ("ВОДА", no), ("РАДИАЦИЯ", warn), ("ГОТОВ 1", ok), ("ГОТОВ 2", no), ("ОТБОЙ", lit))), ("guards", ("РЕВУН", "КОЛОКОЛ", "СВЕТ", "ЛЮКИ", "ВЕНТ", "ЛОХ")), ("knobs", ("ГРОМК", "ОТСЕК", "ТОН", "ЯРК")), ("caps", 2))],
    strips=[(8.34, 9.47, ("breakers", tuple("%d" % i for i in range(1, 24)))), (10.39, 11.52, ("breakers", tuple("%d" % i for i in range(1, 24))))],
    rests=[(9.12, 9.76, .850)],
    names=[(9.92, .915, 0, "ПОСТ КОМАНДИРА")])

# and at its other: the reactor
REACTOR = dict(
    ends=(-15.22, -11.96), heads=(1.41, 1.36), seed=1, back=[(-15.22, -11.96, 1.36)],
    sections=[dict(front=[(-15.22, .820), (-15.09, .918), (-12.10, .912), (-11.965, .800)])],
    towers=[dict(
        poly=[(-15.22, 1.41), (-11.97, 1.36), (-12.925, 2.614), (-14.25, 2.610)], mon=(-14.026, 1.742, -13.166, 2.432), screen=(-13.940, 1.820, -13.254, 2.376), sub=(-13.925, -13.708, -13.518, -13.299), name="РЕАКТОР",
        left=(("ПЕРВЫЙ КОНТУР", ("small", (("heat", .7), ("pressure", .62), ("heat", .5), ("pressure", .58))), ("toggles", ("НАСОС 1", "НАСОС 2", "НАСОС 3", "ПОДПИТ", "ОЧИСТКА", "СБРОС", "ДРЕНАЖ"))), ("МОЩНОСТЬ", ("course", "heat", .70), ("bars", (.82, .85))), ("", ("windows", 1, (("РАБОТА", ok), ("ПЕРЕГРЕВ", no), ("ЗАЩИТА", bad))), ("lamps", 6))),
        right=(("ВТОРОЙ КОНТУР", ("small", (("pressure", .5), ("heat", .45), ("turns", .7), ("pressure", .4))), ("toggles", ("ТУРБИНА 1", "ТУРБИНА 2", "КОНДЕНС", "ПАР 1", "ПАР 2", "ВАКУУМ", "ОХЛАЖД"))), ("ДАВЛЕНИЕ", ("course", "pressure", .62), ("digits", (("МПа", "15.6"),))), ("", ("windows", 1, (("ПАР", ok), ("ВОДА", ok), ("УТЕЧКА", no))), ("lamps", 6))))],
    trays=[(-14.490, -12.722, -.060, [(.40, "ЖУРНАЛ", KEYS, ("caps", 3), ("lamps", 16)), (.33, "СТЕРЖНИ", ("windows", 4, (("АР 1", ok), ("АР 2", ok), ("РР", warn), ("АЗ", no))), ("slides", ("КС 1", "КС 2", "КС 3", "КС 4", "КС 5", "КС 6", "КС 7", "АР 1", "АР 2", "РР")), ("guards", ("ВВЕРХ", "ВНИЗ", "СТОП", "АВТО", "ГРУППА", "ВЗВОД"))), (.27, "АВАРИЙНАЯ ЗАЩИТА", ("alarm", ("СБРОС АЗ", "ГЛУШЕНИЕ")), ("knobs", ("УСТАВКА", "ПЕРИОД", "ПОТОК")), ("caps", 2))])],
    panels=[
        (-15.050, -14.520, .150, .840, 0, "ПАРОГЕНЕРАТОРЫ", ("wheels", (("ПГ 1", RD), ("ПГ 2", RD), ("ПГ 3", GN))), ("dials", (("pressure", .55), ("heat", .6), ("pressure", .52))), ("toggles", ("КЛАПАН 1", "КЛАПАН 2", "КЛАПАН 3", "СБРОС", "ДРЕНАЖ", "ПРОДУВ")), ("caps", 2)),
        (-12.690, -12.140, .150, .840, 0, "ТУРБОГЕНЕРАТОРЫ", ("meters", (("volts", .57), ("amps", .5), ("volts", .55))), ("levers", (("ТГ 1", .3, BLK, "bar"), ("ТГ 2", .3, BLK, "bar"))), ("breakers", tuple("%d" % i for i in range(1, 13))), ("knobs", ("ЧАСТОТА", "ВОЗБУЖД", "НАГРУЗКА", "ФАЗА")), ("toggles", ("СИНХР", "ПАРАЛ", "СЕТЬ 1", "СЕТЬ 2", "РЕЗЕРВ", "БЕРЕГ")))],
    strips=[(-15.18, -14.06, ("breakers", tuple("%d" % i for i in range(1, 24)))), (-13.13, -12.00, ("breakers", tuple("%d" % i for i in range(1, 24))))],
    rests=[(-14.42, -13.78, .850)],
    names=[(-13.60, .915, 0, "ПУЛЬТ УПРАВЛЕНИЯ РЕАКТОРОМ")])

# Phoenix's boat; MI6's has the mirror of each (turned)
CONSOLES = {"b4comdesk2": SONAR, "b4comdesk3": HELM, "b4comdesk": PERISCOPE, "b4comdesk1": REACTOR}
MIRRORED = {"Clongsilverpanel1": SONAR, "Clongsilverpanel": HELM, "Csilverpanel": PERISCOPE, "Csilverpanel2": REACTOR}
