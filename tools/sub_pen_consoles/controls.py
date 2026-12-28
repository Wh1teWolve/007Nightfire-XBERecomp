"""What stands on the consoles, each on a flat place (kit.Plane): x to the right, y up, heights out of it, in metres. A Panel
is a screwed plate with a name and rows of them."""
import math

import numpy as np

import far
import art
import kit
from kit import BLACK, DARK, DARKCAP, KNOB, LAMPA, LAMPOFF, LAMPW, RUBBER, STEEL, Plane, cell, key, lathe, picture, plain, rbox, screw, slab

V = np.array
GLOW = {art.LAMPR: 140, art.LAMPG: 128, LAMPA: 128, LAMPW: 124}
FACE_LIGHT = 74, 73, 68         # the gauges' own lamps
G, R, A, W, O = art.LAMPG, art.LAMPR, LAMPA, LAMPW, LAMPOFF


def ring(B, pl, x, y, profile, k, c, tints):
    """Turned like kit's, but open in the middle: what lies in it is seen."""
    if far.ON and len(profile) > 4:
        profile, tints = [profile[0], profile[2], profile[-1]], [tints[0], tints[-1]]
    t = np.arange(k) * 2 * math.pi / k
    loops = [pl(np.c_[x + r * np.cos(t), y + r * np.sin(t)], h) for r, h in profile]
    for a, b, q in zip(loops, loops[1:], tints):
        B.band(a, b, q, plain(c))


def tube(B, a, b, r, c, k=6, tint=1.0, ends=True):
    """A round bar from a to b."""
    k = far.n(k, 3 if r < .008 else 4)
    a, b = V(a, float), V(b, float)
    n = (b - a) / np.linalg.norm(b - a)
    u = np.cross(n, [0, 1, 0] if abs(n[1]) < .9 else [1, 0, 0])
    u /= np.linalg.norm(u)
    v = np.cross(n, u)
    t = np.arange(k) * 2 * math.pi / k
    ring = lambda p, q: p + q * (np.cos(t)[:, None] * u + np.sin(t)[:, None] * v)
    B.band(ring(a, r), ring(b, r), tint, plain(c))
    if ends:
        B.face(ring(b, r), plain(c), tint)
        B.face(ring(a, r)[::-1], plain(c), tint)


class Set:
    """The controls on one plane, z over it."""

    def __init__(s, B, pl, pictures, z=0.0):
        s.B, s.pl, s.art, s.z = B, pl, pictures, z

    def at(s, x, y, h=0.0):
        return s.pl([(x, y)], s.z + h)[0]

    def word(s, text, x, y, w, h, style="plate", light=None, z=.0009):
        """A plate, as wide in the picture as its shape asks."""
        wide = max(1, min(6, round(w / h / (art.WIDE / art.HIGH))))
        r = x - w / 2, y - h / 2, x + w / 2, y + h / 2
        light = {"plate": 58, "head": 62, "red": 70, "digits": 128, "bars": 120, "off": 46}.get(style, 124) if light is None else light
        s.B.face(s.pl(rbox(*r), s.z + z), picture(s.art.word(text, style, wide), s.pl, r), 1, (light,) * 3 if light else None)

    def lamp(s, x, y, c=G, r=.0055):
        lit = GLOW.get(c)
        if far.ON:
            q = r * 1.0
            return s.B.face(s.pl([(x, y - q), (x + q, y), (x, y + q), (x - q, y)], s.z + r), plain(c), 1, (lit,) * 3 if lit else None)
        lathe(s.B, s.pl, (x, y), [(r * 1.5, s.z), (r * 1.1, s.z + r * .7)], 6, STEEL, .8)
        lathe(s.B, s.pl, (x, y), [(r * 1.1, s.z + r * .7), (r * .6, s.z + r * 1.3)], 6, c, 1, (lit,) * 3 if lit else None)

    def bezel(s, x, y, r, k, high, c=DARK, tint=1.1):
        ring(s.B, s.pl, x, y, [(r * 1.13, s.z), (r * 1.13, s.z + high * .7), (r * 1.06, s.z + high), (r * .97, s.z + high), (r * .94, s.z + .003)], k, c,
             [tint * q for q in (.75, 1.05, 1.25, .5)])

    def dial(s, x, y, r, name, value, turned=0.0):
        """A round gauge under glass: its face, its needle."""
        k, high = (24 if r > .09 else 18 if r > .05 else 14), max(.010, r * .16)
        k = far.n(k, k // 2 + 1)
        t = np.arange(k) * 2 * math.pi / k
        s.B.face(s.pl(np.c_[x + r * .95 * np.cos(t), y + r * .95 * np.sin(t)], s.z + .003), picture(art.face_box(art.ORDER.index(name)), s.pl, (x - r, y - r, x + r, y + r)), 1, FACE_LIGHT)
        s.bezel(x, y, r, k, high)
        a = art.turn_of(name, value)
        d, e = V([math.cos(a), math.sin(a)]), V([-math.sin(a), math.cos(a)])
        c, w = V([x, y]), r * .055
        s.B.face(s.pl([c - d * r * .22 - e * w, c - d * r * .22 + e * w, c + d * r * .74 + e * w * .25, c + d * r * .74 - e * w * .25][::-1], s.z + .0055), plain(LAMPA if name != "air" else BLACK), 1, (108,) * 3 if name != "air" else (60,) * 3)
        if not far.ON:
            lathe(s.B, s.pl, (x, y), [(r * .11, s.z + .0055), (r * .08, s.z + .0085)], 8, DARK, 1.2)
        if r > .06:
            for q in (45, 135, 225, 315):
                q = math.radians(q)
                screw(s.B, s.pl, x + math.cos(q) * r * 1.27, y + math.sin(q) * r * 1.27, min(.006, r * .06), s.z)

    def meter(s, x, y, w, name, value):
        """A square one, as electricians' are."""
        h = w / 2
        o, i = rbox(x - h, y - h, x + h, y + h, far.n(.006, 0), 2), rbox(x - h * .86, y - h * .86, x + h * .86, y + h * .86, far.n(.003, 0), 2)
        s.B.band(s.pl(o, s.z), s.pl(o, s.z + .010), .8, plain(art.BAKELITE))
        s.B.band(s.pl(o, s.z + .010), s.pl(kit.inset(o, .003), s.z + .013), 1.6, plain(art.BAKELITE))
        s.B.band(s.pl(kit.inset(o, .003), s.z + .013), s.pl(i, s.z + .013), 1.2, plain(art.BAKELITE))
        s.B.band(s.pl(i, s.z + .013), s.pl(i, s.z + .009), .6, plain(art.BAKELITE))
        s.B.face(s.pl(i, s.z + .009), picture(art.face_box(art.ORDER.index(name)), s.pl, (x - h * .86, y - h * .86, x + h * .86, y + h * .86)), 1, (62, 61, 57))
        a, q = art.turn_of(name, value), h * .86
        c, d, e = V([x, y - q * .52]), V([math.cos(a), math.sin(a)]), V([-math.sin(a), math.cos(a)]) * .0009
        s.B.face(s.pl([c - e, c + d * q * 1.05 - e, c + d * q * 1.05 + e, c + e], s.z + .0105), plain(BLACK), 1, (50,) * 3)

    def toggle(s, x, y, up=True, c=None, word=None, wide=.044):
        if far.ON:
            s.B.face(s.pl(kit.rbox(x - .008, y - .008, x + .008, y + .008), s.z + .003), plain(STEEL), .95)
        else:
            lathe(s.B, s.pl, (x, y), [(.0105, s.z), (.0095, s.z + .003), (.0055, s.z + .004)], 8, STEEL, .95)
        l = .0085 if up else -.0085
        t = np.arange(far.n(6, 3)) * math.pi / far.n(3, 1.5) + .5
        a, b = s.pl(np.c_[x + .0032 * np.cos(t), y + .0032 * np.sin(t)], s.z + .003), s.pl(np.c_[x + .0048 * np.cos(t), y + l + .0048 * np.sin(t)], s.z + .021)
        s.B.band(a, b, 1.15, plain(art.BRIGHT))
        s.B.face(b, plain(art.BRIGHT), 1.3)
        if c is not None:
            s.lamp(x, y + .030, c)
        if word:
            s.word(word, x, y - .027, wide, .0113)

    def guarded(s, x, y, open_=False, c=None, word=None, wide=.044):
        """A toggle under a red cover."""
        if open_:
            s.toggle(x, y, True)
            q = [(x - .012, y + .017), (x + .012, y + .017)]
            a, b = s.pl(q, s.z + .002), s.pl([(x - .012, y + .024), (x + .012, y + .024)], s.z + .036)
            s.B.face([a[0], a[1], b[1], b[0]], plain(art.RED), .8)
            s.B.face([b[0], b[1], a[1], a[0]], plain(art.RED), 1.1)
        else:
            o = rbox(x - .0125, y - .020, x + .0125, y + .019)
            up = s.pl([(x - .011, y - .016), (x + .011, y - .016), (x + .011, y + .018), (x - .011, y + .018)], [s.z + .017, s.z + .017, s.z + .025, s.z + .025])
            s.B.band(s.pl(o, s.z), up, .75, plain(art.RED))
            s.B.face(up, plain(art.RED), 1.15)
        if c is not None:
            s.lamp(x, y + .034, c)
        if word:
            s.word(word, x, y - .030, wide, .0113)

    def knob(s, x, y, r=.021, turn=0.0, word=None, scale=True):
        if scale:
            q = r * 1.75
            t = np.arange(far.n(16, 8)) * math.pi / far.n(8, 4)
            s.B.face(s.pl(np.c_[x + q * np.cos(t), y + q * np.sin(t)], s.z + .0006), picture(art.face_box(art.ORDER.index("scale")), s.pl, (x - q, y - q, x + q, y + q)), 1.15)
        lathe(s.B, s.pl, (x, y), [(r * 1.12, s.z + .001), (r * 1.08, s.z + .005), (r * .92, s.z + .006)], 12, art.BAKELITE, 1.2, tints=(.8, 1.3, 1.2))
        # its cap's mark turns with it
        t = turn + np.arange(far.n(12, 6)) * math.pi / far.n(6, 3)
        ring = lambda q, h: s.pl(np.c_[x + q * np.cos(t), y + q * np.sin(t)], s.z + h)
        s.B.band(ring(r * .92, .006), ring(r * .84, .021), 1.0, plain(art.BAKELITE))
        x0, y0, x1, y1 = cell(KNOB)
        m, h = V([(x0 + x1) / 2, (y0 + y1) / 2]), (x1 - x0) / 2
        cap = V([(m[0] + h * math.cos(q - turn), m[1] - h * math.sin(q - turn)) for q in t])
        s.B.face(ring(r * .84, .021), cap, 1.3)
        if word:
            s.word(word, x, y - r * 1.75 - .010, max(.05, r * 2.6), .0125)

    def cap(s, x, y, w=.026, h=.026, i=5, light=None, high=.007):
        """A square button, i of the lit ones and the dark."""
        lit = i < 5
        key(s.B, s.pl, x, y, w, h, high, cell(art.LIT + i), s.z, 1.15, (light or 126,) * 3 if lit else None)

    def push(s, x, y, r=.012, c=BLACK, tint=1.0, collar=STEEL):
        """A round button."""
        lathe(s.B, s.pl, (x, y), [(r * 1.5, s.z), (r * 1.4, s.z + .004), (r * 1.08, s.z + .004)], 10, collar, .9)
        lathe(s.B, s.pl, (x, y), [(r, s.z + .003), (r * .95, s.z + .010), (r * .7, s.z + .012)], 10, c, tint)

    def alarm(s, x, y, r=.026, word=None):
        """The red mushroom on its yellow plate."""
        slab(s.B, s.pl, rbox(x - r * 1.7, y - r * 1.7, x + r * 1.7, y + r * 1.7, .006, 2), .005, .002, s.z, 1, .8, plain(art.YELLOW))
        lathe(s.B, s.pl, (x, y), [(r * .6, s.z + .005), (r * .6, s.z + .018), (r, s.z + .020), (r * .97, s.z + .028), (r * .55, s.z + .035)], 14, art.RED, 1.2, tints=(.6, .5, .8, 1.1, 1.25))
        if word:
            s.word(word, x, y - r * 1.7 - .011, r * 3.4, .0135, "red")

    def wheel(s, x, y, r, c=art.RED, high=.055, turn=.3):
        """A valve's handwheel on its stem."""
        k, m = far.n((18, 6), (10, 3))
        lathe(s.B, s.pl, (x, y), [(r * .42, s.z), (r * .40, s.z + .010), (r * .22, s.z + .013), (r * .19, s.z + high * .75), (r * .24, s.z + high * .8), (r * .24, s.z + high + .008), (r * .12, s.z + high + .014)], 10, STEEL, 1.05)
        t, u = turn + np.arange(k) * 2 * math.pi / k, np.arange(m) * 2 * math.pi / m
        i0 = s.B.count()
        ring = [s.pl(np.c_[x + (r + r * .115 * math.cos(q)) * np.cos(t), y + (r + r * .115 * math.cos(q)) * np.sin(t)], s.z + high + r * .115 * math.sin(q)) for q in u]
        for a, b in zip(ring, ring[1:] + ring[:1]):
            s.B.band(a, b, 1.1, plain(c))
        soften(s.B, i0)
        for i in range(5):
            q = turn + i * 2 * math.pi / 5
            tube(s.B, s.at(x + math.cos(q) * r * .2, y + math.sin(q) * r * .2, high * .95), s.at(x + math.cos(q) * r * .93, y + math.sin(q) * r * .93, high), r * .065, c, 4, 1, False)

    def lever(s, x, y, w, long, lean, c=art.BAKELITE, words=(), grip="bar"):
        """A quadrant: a curved housing with a slot, and its lever at lean (-1 to 1 of the way)."""
        n, H, h = far.n(10, 4), long / 2, long * .30
        t = np.linspace(math.pi, 0, n + 1)
        prof = [(y - math.cos(q) * -H, s.z + math.sin(q) * h) for q in t]
        prof = prof[::-1] if prof[0][0] > prof[-1][0] else prof
        put = lambda px, py, pz: s.pl([(px, py)], pz)[0]
        for (y0, z0), (y1, z1) in zip(prof, prof[1:]):
            s.B.face([put(x - w / 2, y0, z0), put(x + w / 2, y0, z0), put(x + w / 2, y1, z1), put(x - w / 2, y1, z1)], None, .8)
            s.B.face([put(x - .003, y0, z0 + .0009), put(x + .003, y0, z0 + .0009), put(x + .003, y1, z1 + .0009), put(x - .003, y1, z1 + .0009)], plain(BLACK), .5)
            for q in far.n((-1, 1), ()):   # the notches
                m, mz = (y0 + y1) / 2, (z0 + z1) / 2 + .0011
                s.B.face([put(x + q * w * .22 - w * .07, m - .0012, mz), put(x + q * w * .22 + w * .07, m - .0012, mz), put(x + q * w * .22 + w * .07, m + .0012, mz), put(x + q * w * .22 - w * .07, m + .0012, mz)], plain(art.ENAMEL), .9)
        for q in (-1, 1):
            side = [put(x + q * w / 2, a, b) for a, b in prof]
            s.B.face(side if q < 0 else side[::-1], None, .62)
        slab(s.B, s.pl, rbox(x - w / 2 - .008, y - H - .010, x + w / 2 + .008, y + H + .010, .006, 2), .003, .001, s.z, .75, .7)
        a = math.pi / 2 - lean * .85
        foot, top = (y + math.cos(a) * H * .8, s.z + math.sin(a) * h * .9), (y + math.cos(a) * (H + .055), s.z + math.sin(a) * (h + .085))
        tube(s.B, put(x, *foot), put(x, *top), .0055, art.BRIGHT, 6, 1.1)
        if grip == "ball":
            b = Plane(put(x, *top), s.pl.r, s.pl.u)
            i0 = s.B.count()
            lathe(s.B, b, (0, 0), [(.010, -.012), (.0165, -.004), (.0165, .006), (.011, .014), (0, .018)], 10, c, 1.2)
            soften(s.B, i0)
        else:
            tube(s.B, put(x - w * .52, *top), put(x + w * .52, *top), .0115, c, 8, 1.3)
        for i, q in enumerate(words):
            s.word(q, x, y + (H + .020) * (1 if i == 0 else -1), max(w, .06), .0125)

    def phone(s, x, y, c=art.BAKELITE):
        """A handset on its cradle, its cord at its foot."""
        slab(s.B, s.pl, rbox(x - .052, y - .115, x + .052, y + .115, .010, 2), .016, .005, s.z, .72, .7)
        for q in (-1, 1):
            slab(s.B, s.pl, rbox(x - .040, y + q * .078 - .012, x + .040, y + q * .078 + .012, .004, 1), .030, .004, s.z, .6, .6, plain(DARK))
            i0 = s.B.count()
            lathe(s.B, s.pl, (x, y + q * .078), [(.027, s.z + .024), (.030, s.z + .030), (.028, s.z + .043), (.018, s.z + .052), (.0, s.z + .054)], 12, c, 1.25)
            soften(s.B, i0)
        path = [(-.078, .040), (-.055, .056), (.0, .064), (.055, .056), (.078, .040)]
        for (y0, z0), (y1, z1) in zip(path, path[1:]):
            tube(s.B, s.at(x, y + y0, z0), s.at(x, y + y1, z1), .0125, c, 8, 1.35, False)
        # the cord hangs in coils to its socket
        n = far.n(40, 6)
        p = [s.at(x + .062 + .007 * math.cos(i * 1.57) + .012 * math.sin(i / n * math.pi), y - .085 + .15 * i / n, .009 + .007 * math.sin(i * 1.57)) for i in range(n + 1)]
        for a, b in zip(p, p[1:]):
            tube(s.B, a, b, .0028, RUBBER, 3, 1.1, False)
        s.word("СВЯЗЬ", x, y - .102, .05, .0125, z=.0168)

    def telegraph(s, x, y, r, order=.18):
        """The engine telegraph: its drum, and the handle that points at an order."""
        high = .030
        ring(s.B, s.pl, x, y, [(r * 1.10, s.z), (r * 1.10, s.z + high * .8), (r * 1.02, s.z + high + .002), (r * .97, s.z + high)], far.n(28, 14), art.BRASS, (.6, .9, .8))
        t = np.arange(far.n(28, 14)) * math.pi / far.n(14, 7)
        s.B.face(s.pl(np.c_[x + r * .97 * np.cos(t), y + r * .97 * np.sin(t)], s.z + high), picture(art.face_box(art.ORDER.index("telegraph")), s.pl, (x - r, y - r, x + r, y + r)), 1, (84, 83, 78))
        lathe(s.B, s.pl, (x, y), [(r * .30, s.z + high), (r * .28, s.z + high + .014), (r * .16, s.z + high + .018)], 14, art.BRASS, 1.0)
        a = math.pi / 2 - order * 2 * math.pi
        d = V([math.cos(a), math.sin(a)])
        q = lambda k, h: s.at(x + d[0] * r * k, y + d[1] * r * k, high + h)
        tube(s.B, q(-.25, .012), q(1.12, .016), .006, art.BRASS, 6, 1.1)
        tube(s.B, q(1.06, .010), q(1.06, .058), .0105, art.BAKELITE, 8, 1.3)

    def breaker(s, x, y, on=True, word=None):
        slab(s.B, s.pl, rbox(x - .017, y - .030, x + .017, y + .030, far.n(.003, 0), 1), .016, .002, s.z, 1.5, .9, plain(art.BAKELITE))
        l = .010 if on else -.010
        key(s.B, s.pl, x, y + l, .013, .016, .012, cell(art.WHITE + art.LIT if on else art.REDCAP + art.LIT), s.z + .016, 1.0, None)
        if word:
            s.word(word, x, y - .040, .034, .0095)

    def fuse(s, x, y):
        lathe(s.B, s.pl, (x, y), [(.0125, s.z), (.0125, s.z + .010), (.0105, s.z + .012), (.0105, s.z + .019), (.007, s.z + .021)], 10, art.BAKELITE, 1.3)

    def windows(s, x0, y0, x1, y1, cols, words):
        """The lit board: words in windows, each with how it stands."""
        rows = math.ceil(len(words) / cols)
        o = rbox(x0, y0, x1, y1)
        i = kit.inset(o, .005)
        s.B.band(s.pl(o, s.z), s.pl(o, s.z + .008), .8, plain(DARK))
        s.B.band(s.pl(o, s.z + .008), s.pl(i, s.z + .008), 1.2, plain(DARK))
        s.B.band(s.pl(i, s.z + .008), s.pl(i, s.z + .004), .6, plain(DARK))
        s.B.face(s.pl(i, s.z + .004), plain(BLACK), .6)
        w, h = (x1 - x0 - .012) / cols, (y1 - y0 - .012) / rows
        for n, (text, style) in enumerate(words):
            x, y = x0 + .006 + (n % cols + .5) * w, y1 - .006 - (n // cols + .5) * h
            s.word(text, x, y, w - .003, h - .003, style, z=.0052)

    def ball(s, x, y, r=.034):
        lathe(s.B, s.pl, (x, y), [(r * 1.5, s.z), (r * 1.45, s.z + .005), (r * 1.1, s.z + .005), (r * 1.02, s.z + .001)], 20, DARK, 1.1)
        i0 = s.B.count()
        lathe(s.B, s.pl, (x, y), [(r * math.cos(q), s.z - r * .3 + r * math.sin(q)) for q in np.radians([18, 36, 56, 76])] + [(0, s.z + r * .7)], 16, art.BAKELITE, 1.4)
        soften(s.B, i0)

    def slide(s, x, y0, y1, share, word=None):
        s.B.face(s.pl(rbox(x - .0025, y0, x + .0025, y1), s.z + .0006), plain(BLACK), .5)
        for i in range(far.n(6, 0)):
            v = y0 + (y1 - y0) * i / 5
            s.B.face(s.pl(rbox(x + .007, v - .0006, x + .014, v + .0006), s.z + .0006), plain(art.ENAMEL), .9)
        key(s.B, s.pl, x, y0 + (y1 - y0) * share, .020, .013, .011, cell(DARKCAP + 1), s.z, 1.3)
        if word:
            s.word(word, x, y0 - .013, .038, .0100)

    def handle(s, x0, y0, x1, y1, high=.035):
        """A steel bar to hold on to."""
        a, b, c, d = s.at(x0, y0), s.at(x0, y0, high), s.at(x1, y1, high), s.at(x1, y1)
        for p, q in ((a, b), (b, c), (c, d)):
            tube(s.B, p, q, .008, art.BRIGHT, 8, 1.0)
        for x, y in ((x0, y0), (x1, y1)):
            lathe(s.B, s.pl, (x, y), [(.018, s.z), (.016, s.z + .005), (.008, s.z + .005)], 10, STEEL, .9)

    def letters(s, x, y, wide=.50, deep=.165):
        """A keyboard with Russian letters."""
        kit.keyboard(s.B, Plane(s.pl([(0, 0)], s.z)[0], s.pl.r, s.pl.u), x, y, wide, deep)


def soften(B, i0, deg=60):
    """Round things' normals from a part's first triangle on."""
    p, n = np.array(B.p[i0:]), np.array(B.n[i0:])[:, 0]
    if not len(p):
        return
    area = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
    _, at = np.unique(p.reshape(-1, 3).round(4), axis=0, return_inverse=True)
    at, least = at.ravel(), math.cos(math.radians(deg))
    by = {}
    for k, i in enumerate(at):
        by.setdefault(i, []).append(k // 3)
    for f in range(len(p)):
        out = []
        for c in range(3):
            m = sum((n[j] * area[j] for j in by[at[f * 3 + c]] if n[j] @ n[f] > least), np.zeros(3))
            out.append(m / (np.linalg.norm(m) + 1e-12))
        B.n[i0 + f] = V(out)


# ---- a plate with rows

def bed(B, pl, x0, y0, x1, y1, z=0.0, h=.005, tint=.74, screws=True, r=.010, lean=(0, 0)):
    """The plate itself, its top in even pieces, so that its light has no long slivers."""
    o = np.array(rbox(x0, y0, x1, y1, r, 2), float)
    up = (o[:, 1] - y0) / (y1 - y0)
    o[:, 0] += np.where(o[:, 0] < (x0 + x1) / 2, lean[0], lean[1]) * up
    slab(B, pl, o, h, .002, z, tint * 1.15, .7, top=False)
    c = kit.inset(o, .002)
    B.face(pl(c, z + h), None, tint)
    if screws:
        nx = max(1, round((x1 - x0) / .45))
        for i in range(nx + 1):
            for y in (y0 + .012, y1 - .012):
                a, b = (q + w * (y - y0) / (y1 - y0) for q, w in ((x0, lean[0]), (x1, lean[1])))
                screw(B, pl, a + .012 + (b - a - .024) * i / nx, y, .0048, z + h, 1.15)
    return z + h


STATES = (G, G, O, G, A, G, O, G, G, R, G, O)
HIGH = {"dials": .135, "small": .098, "meters": .105, "toggles": .088, "guards": .092, "knobs": .102, "big": .150, "caps": .034, "windows": .034, "wheels": .175, "levers": .185, "breakers": .092,
        "slides": .125, "digits": .034, "keys": .175, "phone": .245, "telegraph": .275, "ball": .115, "lamps": .024, "fuses": .034, "pushes": .062, "alarm": .118, "course": .212, "bars": .030}


def high_of(row):
    kind, *more = row
    if kind == "caps":
        return HIGH[kind] * more[0]
    if kind == "windows":
        return HIGH[kind] * math.ceil(len(more[1]) / more[0]) + .012
    return HIGH[kind]


def panel(B, pl, pictures, x0, y0, x1, y1, title, rows, z=0.0, tint=.74, seed=0, lean=(0, 0)):
    """A plate, its name at its head and its rows from there down, evenly apart."""
    z = bed(B, pl, x0, y0, x1, y1, z, tint=tint, lean=lean)
    side = lambda y: (x0 + lean[0] * (y - y0) / (y1 - y0), x1 + lean[1] * (y - y0) / (y1 - y0))
    s = Set(B, pl, pictures, z)
    top = y1 - .010
    if title:
        a, b = side(y1)
        w = min(b - a - .05, .0145 * len(title) + .03)
        s.word(title, (a + b) / 2, y1 - .020, w, .020, "head")
        top = y1 - .034
    need = sum(map(high_of, rows))
    room = top - (y0 + .010) - need
    gap = max(room, 0) / (len(rows) + (0 if len(rows) > 1 else 1))
    if room < -.004:
        if not far.ON:
            print("  %-14s %.3f m too tall for its plate" % (title, -room))
    y = top - gap / 2
    for n, row in enumerate(rows):
        h = high_of(row)
        a, b = side(y)
        lay(s, a + .022, b - .022, y - h / 2, h, row, seed + n)
        y -= h + gap
    return s


def spread(x0, x1, step, most=99):
    n = max(1, min(most, int((x1 - x0 + 1e-6) / step)))
    each = (x1 - x0) / n
    return [x0 + each * (i + .5) for i in range(n)], each


def lay(s, x0, x1, y, h, row, seed):
    kind, *a = row
    rng = np.random.default_rng(seed * 101 + 7)
    if kind in ("dials", "small"):
        r = .052 if kind == "dials" else .036
        n = len(a[0])
        for i, (name, value) in enumerate(a[0]):
            x = x0 + (x1 - x0) * (i + .5) / n
            s.dial(x, y, min(r, (x1 - x0) / n / 2.35), name, value)
    if kind == "meters":
        n = len(a[0])
        for i, (name, value) in enumerate(a[0]):
            s.meter(x0 + (x1 - x0) * (i + .5) / n, y, min(.094, (x1 - x0) / n - .012), name, value)
    if kind in ("toggles", "guards"):
        words = a[0]
        xs, each = spread(x0, x1, .050, len(words))
        for i, x in enumerate(xs):
            c = STATES[(i * 5 + seed) % len(STATES)]
            if kind == "guards":
                s.guarded(x, y - .002, c in (R,), c, words[i], min(.056, each - .006))
            else:
                s.toggle(x, y - .002, c != O, c, words[i], min(.056, each - .006))
    if kind == "knobs":
        xs, each = spread(x0, x1, .078, len(a[0]))
        for i, x in enumerate(xs):
            s.knob(x, y + .012, .0195, rng.uniform(-2.2, 2.2), a[0][i])
    if kind == "big":
        xs, each = spread(x0, x1, .125, len(a[0]))
        for i, x in enumerate(xs):
            s.knob(x, y + .014, .0330, rng.uniform(-2, 2), a[0][i])
    if kind == "caps":
        xs, each = spread(x0, x1, .034, a[1] if len(a) > 1 else 99)
        each = min(each, .040)
        mid = (x0 + x1) / 2
        for r in range(a[0]):
            for i in range(len(xs)):
                lit = rng.random()
                c = 0 if lit < .16 else 2 if lit < .24 else 1 if lit < .31 else 3 if lit < .35 else 5 + int(rng.integers(5))
                s.cap(mid + (i - (len(xs) - 1) / 2) * each, y + ((a[0] - 1) / 2 - r) * .034, .028, .026, c)
    if kind == "windows":
        w = min(x1 - x0, a[0] * .125)
        m = (x0 + x1) / 2
        s.windows(m - w / 2, y - h / 2, m + w / 2, y + h / 2, a[0], a[1])
    if kind == "wheels":
        n = len(a[0])
        for i, (word, c) in enumerate(a[0]):
            x = x0 + (x1 - x0) * (i + .5) / n
            s.wheel(x, y + .012, min(.064, (x1 - x0) / n / 2.5), c, turn=rng.uniform(0, 1))
            s.word(word, x, y - h / 2 + .008, min(.10, (x1 - x0) / n - .01), .0145)
    if kind == "levers":
        n = len(a[0])
        for i, (word, lean, c, grip) in enumerate(a[0]):
            s.lever(x0 + (x1 - x0) * (i + .5) / n, y + .008, min(.058, (x1 - x0) / n - .03), .125, lean, c, (), grip)
            s.word(word, x0 + (x1 - x0) * (i + .5) / n, y - h / 2 + .008, min(.09, (x1 - x0) / n - .008), .0135)
    if kind == "breakers":
        xs, each = spread(x0, x1, .040, len(a[0]))
        for i, x in enumerate(xs):
            s.breaker(x, y + .010, rng.random() > .22, a[0][i])
    if kind == "slides":
        xs, each = spread(x0, x1, .044, len(a[0]))
        for i, x in enumerate(xs):
            s.slide(x, y - h / 2 + .026, y + h / 2 - .006, rng.uniform(.1, .9), a[0][i])
    if kind == "digits":
        n = len(a[0])
        for i, (word, figures) in enumerate(a[0]):
            x, w = x0 + (x1 - x0) * (i + .5) / n, min(.17, (x1 - x0) / n - .01)
            s.word(word, x - w * .25, y, w * .46, .0150)
            s.word(figures, x + w * .25, y, w * .46, .026, "digits")
    if kind == "bars":
        n = len(a[0])
        for i, v in enumerate(a[0]):
            w = (x1 - x0) / n
            s.word(str(v), x0 + w * (i + .5), y, w - .008, .018, "bars")
    if kind == "keys":
        s.letters((x0 + x1) / 2, y, min(.50, x1 - x0), .165)
    if kind == "phone":
        s.phone((x0 + x1) / 2 - .008, y)
    if kind == "telegraph":
        s.telegraph((x0 + x1) / 2, y, min(.118, (x1 - x0) / 2.4), a[0])
    if kind == "ball":
        m = (x0 + x1) / 2
        s.ball(m, y, .036)
        for q in (-1, 1):
            if x1 - x0 > .2:
                s.cap(m + q * .082, y, .034, .030, 5)
    if kind == "lamps":
        xs, each = spread(x0, x1, .030, a[0])
        for i, x in enumerate(xs):
            s.lamp(x, y, STATES[(i * 7 + seed) % len(STATES)], .006)
    if kind == "fuses":
        for x in spread(x0, x1, .034, a[0])[0]:
            s.fuse(x, y)
    if kind == "pushes":
        xs, each = spread(x0, x1, .054, len(a[0]))
        for i, x in enumerate(xs):
            word, c = a[0][i]
            s.push(x, y + .008, .0125, c, 1.25)
            s.word(word, x, y - .022, min(.056, each - .006), .0113)
    if kind == "alarm":
        n = len(a[0])
        for i, word in enumerate(a[0]):
            s.alarm(x0 + (x1 - x0) * (i + .5) / n, y + .010, .027, word)
    if kind == "course":
        s.dial((x0 + x1) / 2, y, min(.092, (x1 - x0) / 2.4), a[0], a[1])
