"""The room's new parts, each in the place of one of the game's, in metres. Consoles are made in their own frame (plans.py)."""
import math
import numpy as np
from kit import *
import plans
V = np.array

def smooth(B, i0, deg=50):
    p = np.array(B.p[i0:])
    n = np.array(B.n[i0:])
    a = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
    q = p.reshape(-1, 3).round(4)
    _, inv = np.unique(q, axis=0, return_inverse=True)
    inv = inv.ravel()
    fn = n[:, 0]
    co = math.cos(math.radians(deg))
    by = {}
    for k, i in enumerate(inv):
        by.setdefault(i, []).append(k // 3)
    for k, i in enumerate(inv):
        f = fn[k // 3]
        l = by[i]
        m = sum((fn[j] * a[j] for j in l if fn[j] @ f > co), np.zeros(3))
        B.n[i0 + k // 3] = B.n[i0 + k // 3].copy()
        B.n[i0 + k // 3][k % 3] = m / (np.linalg.norm(m) + 1e-12)

def quad_plate(B, a, b, c, d, h=0.004, gap=0.004, bevel=0.002, tint=1.0, splits=(), across=(), screws=False):
    """Plates over a flat (or nearly) four-cornered place, from its left foot round; splits up it, across along it."""
    a, b, c, d = map(V, (a, b, c, d))
    n = np.cross(b - a, d - a)
    n = n / np.linalg.norm(n)
    at = lambda u, v: (a * (1 - u) + b * u) * (1 - v) + (d * (1 - u) + c * u) * v
    us, vs = ([0, *across, 1], [0, *splits, 1])
    for u0, u1 in zip(us, us[1:]):
        for v0, v1 in zip(vs, vs[1:]):
            q = [at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)]
            pl = Plane(q[0], q[1] - q[0], q[3] - q[0])
            po = pl.to(q)
            po = inset(po, gap / 2)
            z = (V(q) - q[0]) @ pl.n
            top = pl(inset(po, bevel), z + h)
            mid = pl(po, z + h - bevel * 0.8)
            low = pl(po, z)
            B.face(pl(pl.to(q), z - 0.002), plain(BLACK), 0.8)
            B.band(low, mid, tint * 0.7)
            B.band(mid, top, tint * 0.95)
            B.face(top, None, tint)
            if screws:
                for x, y in inset(po, 0.024):
                    screw(B, pl, x, y, 0.0055, h + float(np.mean(z)), tint)
    return (at, n)

def monitor(B, pl, outer, scr, depth, station, lampkind=LAMPB, controls=True):
    """The frame of a big screen on plane pl: outer and scr are boxes on it. What it shows stays a part of its own."""
    st = [(0, -depth, 1), (0, 0.01, 0.85), (0.035, 0.02, 0.95), (0.4, 0.025, 1.0), (0.415, 0.019, 0.45), (0.455, 0.019, 0.5), (0.47, 0.026, 0.9),
            (0.6, 0.029, 1.0), (0.7, 0.024, 0.9)]
    last = frame(B, pl, outer, scr, st, 1.0, 0.03, 0.006)
    g = plain(GASKET)
    k = 3
    b = lambda s: [o + (i - o) * s for o, i in zip(outer, scr)]
    i0 = pl(rbox(*b(0.7), 0.03 - 0.024 * 0.7, k), 0.024)
    i1 = pl(rbox(*b(0.97), 0.006, k), 0.002)
    i2 = pl(rbox(*b(1.02), 0.004, k), 0.0015)
    B.band(i0, i1, 0.9, g)
    B.band(i1, i2, 0.8, g)
    mx, my = ((scr[0] - outer[0]) * 0.215, (scr[1] - outer[1]) * 0.215)
    z = 0.0235
    for x in (outer[0] + mx, outer[2] - mx):
        for y in (outer[1] + my, outer[3] - (outer[3] - scr[3]) * 0.215):
            screw(B, pl, x, y, 0.01, z)
    if controls:
        y = outer[1] + (scr[1] - outer[1]) * 0.215
        label(B, pl, WORDS.index('STATION %d' % station), outer[0] + 0.3, y, 0.03, z + 0.0012)
        for i in range(5):
            key(B, pl, outer[2] - 0.19 - i * 0.034, y, 0.026, 0.015, 0.004, cell(DARKCAP), z + 0.0005)
        lamp(B, pl, outer[2] - 0.19 - 5 * 0.034 - 0.012, y, 0.0042, lampkind, z + 0.0005)
        for i in range(12):
            x = (outer[0] + outer[2]) / 2 - 0.11 + i * 0.02
            B.face(pl(rbox(x, y - 0.011, x + 0.008, y + 0.011), z + 0.0015), plain(BLACK), 0.5)

# ---- controls

def plate(B, pl, x0, y0, x1, y1, h=0.004, tint=0.8, screws=True, z=0.0):
    o = rbox(x0, y0, x1, y1, 0.01, 2)
    slab(B, pl, o, h, 0.002, z, tint, 0.7, top=False)
    c = np.asarray(inset(o, 0.002), float)
    a, b = (c.min(0), c.max(0))
    nx, ny = (max(1, round((b[0] - a[0]) / 0.28)), max(1, round((b[1] - a[1]) / 0.2)))
    # its top in even squares, so that baked light has no long slivers to streak along
    for i in range(nx):
        for j in range(ny):
            q = c
            for ax, v, s in ((0, a[0] + (b[0] - a[0]) * i / nx, 1), (0, a[0] + (b[0] - a[0]) * (i + 1) / nx, -1),
                    (1, a[1] + (b[1] - a[1]) * j / ny, 1), (1, a[1] + (b[1] - a[1]) * (j + 1) / ny, -1)):
                r = []
                for k in range(len(q)):
                    e, f = (q[k], q[(k + 1) % len(q)])
                    de, df = ((e[ax] - v) * s, (f[ax] - v) * s)
                    if de >= -1e-09:
                        r.append(e)
                    if de > 1e-09 and df < -1e-09 or (de < -1e-09 and df > 1e-09):
                        r.append(e + (f - e) * de / (de - df))
                q = np.array(r)
            B.face(pl(q, z + h), None, tint)
    if screws:
        for x in (x0 + 0.013, x1 - 0.013):
            for y in (y0 + 0.013, y1 - 0.013):
                screw(B, pl, x, y, 0.0045, z + h, tint)
    return z + h

def pad(B, pl, x, y, cols, rows, lit, z, step=0.031, size=0.0255, seed=0):
    for r in range(rows):
        for c in range(cols):
            i = r * cols + c
            on = lit.get(i)
            key(B, pl, x + c * step, y - r * step, size, size, 0.006, cell(LIT + (on if on is not None else 5 + (i * 3 + seed) % 5)), z, 1.05,
                    None if on is None else (104, 104, 104) if on in (0, 1, 3) else (84, 84, 84))

def dial(B, pl, x, y, r, z, turn=0.0):
    lathe(B, pl, (x, y), [(r * 1.32, z), (r * 1.28, z + 0.002), (r * 1.08, z + 0.0025)], 10, STEEL, 0.72)
    lathe(B, pl, (x, y), [(r, z + 0.002), (r * 0.96, z + 0.013), (r * 0.86, z + 0.0155)], 10, KNOB, 1.1, start=turn)

def switch(B, pl, x, y, z, up=True, kind=LAMPB, word=None):
    lathe(B, pl, (x, y), [(0.0095, z), (0.0088, z + 0.003), (0.0052, z + 0.003)], 10, STEEL, 0.9)
    t = np.arange(6) * math.pi / 3
    l = 0.005 if up else -0.005
    a = pl(np.c_[x + 0.003 * np.cos(t), y + 0.003 * np.sin(t)], z + 0.003)
    b = pl(np.c_[x + 0.0036 * np.cos(t), y + l + 0.0036 * np.sin(t)], z + 0.0165)
    B.band(a, b, 1.05, plain(STEEL))
    B.face(b, plain(STEEL), 1.1)
    lamp(B, pl, x, y + 0.03, 0.004, kind, z)
    if word is not None:
        label(B, pl, word, x, y - 0.024, 0.0105, z + 0.0005)

def readout(B, pl, x0, y0, w, h, n, z):
    r = (x0, y0, x0 + w, y0 + h)
    a, b, c = (rbox(*r), inset(rbox(*r), 0.004), inset(rbox(*r), 0.007))
    s = plain(DARK)
    B.band(pl(a, z), pl(a, z + 0.004), 0.8, s)
    B.band(pl(a, z + 0.004), pl(b, z + 0.006), 1.0, s)
    B.band(pl(b, z + 0.006), pl(c, z + 0.002), 0.6, s)
    q = (x0 + 0.007, y0 + 0.007, x0 + w - 0.007, y0 + h - 0.007)
    B.face(pl(c, z + 0.002), picture(STRIPS[n], pl, q), 1, (112, 112, 112))

def fader(B, pl, x, y0, y1, at, z):
    B.face(pl(rbox(x - 0.0025, y0, x + 0.0025, y1), z + 0.0005), plain(BLACK), 0.5)
    for i in range(5):
        v = y0 + (y1 - y0) * i / 4
        B.face(pl(rbox(x + 0.006, v - 0.0005, x + 0.012, v + 0.0005), z + 0.0005), plain(STEEL), 1.2)
    key(B, pl, x, y0 + (y1 - y0) * at, 0.017, 0.011, 0.008, cell(DARKCAP + 1), z, 1.15)

def control_ledge(B, pl, W, D, seed):
    """A sloping panel, W wide and D deep, dressed from its left to its right."""
    m = W / 2
    # the middle: a keyboard with a readout at each side over it
    z = plate(B, pl, m - 0.4, 0.03, m + 0.4, D - 0.03, tint=0.84)
    keyboard(B, pl, m - 0.055, 0.03 + 0.115, 0.56, 0.19, seed)
    x = m + 0.285
    lathe(B, pl, (x, 0.15), [(0.046, z), (0.044, z + 0.004), (0.036, z + 0.004), (0.033, z + 0.001)], 20, STEEL, 0.8)
    i0 = B.count()
    lathe(B, pl, (x, 0.15), [(0.0325 * math.cos(q), z - 0.01 + 0.03 * math.sin(q)) for q in np.radians([18, 36, 56, 76])], 18, DARKCAP, 1.1)
    smooth(B, i0, 60)
    for s in (-1, 1):
        key(B, pl, x + s * 0.024, 0.082, 0.04, 0.014, 0.005, cell(DARKCAP), z, 1.05)
    readout(B, pl, m - 0.335, 0.272, 0.2, 0.065, seed % 3, z)
    readout(B, pl, m - 0.1, 0.272, 0.2, 0.065, (seed + 1) % 3, z)
    for i in range(6):
        lamp(B, pl, m + 0.15 + i * 0.035, 0.305, 0.0045, (LAMPB, LAMPB, LAMPW, LAMPOFF, LAMPB, LAMPA)[(i + seed) % 6], z)
    # its left: lit buttons, dials, faders
    x0, x1 = (0.07, m - 0.44)
    z = plate(B, pl, x0, 0.03, x1, D - 0.03, tint=0.8)
    pad(B, pl, x0 + 0.055, D - 0.085, 8, 3,
            ({0: 0, 1: 0, 5: 1, 10: 3, 11: 3, 16: 2, 20: 0, 23: 4}, {2: 0, 3: 1, 8: 0, 9: 3, 14: 0, 21: 2, 22: 4})[seed % 2], z, seed=seed)
    w = x1 - x0
    for i in range(3):
        dial(B, pl, x0 + 0.066 + i * 0.085, 0.11, 0.0255, z, i * 1.3 + seed)
        label(B, pl, (WORDS.index('RANGE'), WORDS.index('GAIN'), WORDS.index('SCAN'))[i], x0 + 0.066 + i * 0.085, 0.058, 0.0125, z + 0.0005)
    for i in range(7):
        fader(B, pl, x0 + 0.365 + i * 0.04, 0.07, 0.185, (0.3, 0.62, 0.5, 0.82, 0.45, 0.2, 0.7)[(i + seed) % 7], z)
    n = int((w - 0.36) / 0.034)
    for i in range(min(8, n)):
        lamp(B, pl, x0 + 0.365 + i * 0.034, D - 0.075, 0.0042, (LAMPB, LAMPOFF, LAMPB, LAMPB, LAMPW, LAMPOFF, LAMPB, LAMPOFF)[(i + seed) % 8], z)
    vent(B, pl, x0 + 0.37, D - 0.175, min(x0 + 0.62, x1 - 0.05), D - 0.11, 5, z, 0.85)
    readout(B, pl, x0 + 0.72, 0.19, 0.3, 0.105, seed % 3, z)
    pad(B, pl, x0 + 0.735, 0.125, 9, 2, ({2: 0, 12: 3}, {5: 3, 10: 0})[seed % 2], z, 0.034, 0.028, seed + 2)
    # its right: switches, a keypad, a readout
    x0, x1 = (m + 0.44, W - 0.07)
    z = plate(B, pl, x0, 0.03, x1, D - 0.03, tint=0.8)
    for i in range(8):
        switch(B, pl, x0 + 0.055 + i * 0.052, D - 0.115, z, (i * 5 + seed) % 3 > 0,
                (LAMPB, LAMPB, LAMPOFF, LAMPB, LAMPA, LAMPB, LAMPOFF, LAMPB)[(i + seed) % 8], (0, 1, 2, 3, 12, 13, 14, 15)[i])
    pad(B, pl, x0 + 0.055, 0.185, 5, 4, ({3: 0, 4: 3, 12: 0}, {1: 1, 7: 0, 18: 3})[seed % 2], z, 0.034, 0.028, seed + 1)
    readout(B, pl, x0 + 0.26, 0.06, 0.25, 0.08, (seed + 2) % 3, z)
    for i in range(3):
        dial(B, pl, x0 + 0.58 + i * 0.075, 0.105, 0.021, z, i + seed)
    for i in range(6):
        key(B, pl, x0 + 0.275 + i * 0.042, 0.182, 0.034, 0.02, 0.005, cell(LIT if i in (1, 4) else DARKCAP), z, 1,
                (96, 96, 96) if i in (1, 4) else None)

# ---- the consoles
LF = dict(of=(-1.727, 0.119, -1.299, 0.065), if_=(-1.641, 0.12, -1.235, 0.066), ob=(-1.778, -0.666, -1.307, -0.243),
        ib=(-1.643, -0.601, -1.24, -0.217), wall=(-1.499, -0.733, -1.117, -0.33), rear=(-1.497, -0.882, -1.115, -0.459))
RF = dict(of=(1.823, 0.164, 1.413, 0.099), if_=(1.743, 0.163, 1.353, 0.098), ob=(1.899, -0.62, 1.415, -0.181), ib=(1.762, -0.558, 1.356, -0.184),
        wall=(1.612, -0.694, 1.237, -0.301), rear=(1.624, -0.843, 1.247, -0.429))
Y0, Y1 = (0.982, 3.342)

def side_console(foot, scr_foot, mirror, station, seed):
    B = Body(seed)
    flip = lambda d: {k: (-v[0], v[1], -v[2], v[3]) for k, v in d.items()}
    L, R = (flip(RF), flip(LF)) if mirror else (LF, RF)
    lo = lambda f, k: V([f[k][0], Y0, f[k][1]])
    hi = lambda f, k: V([f[k][2], Y1, f[k][3]])
    for f, s in ((L, -1), (R, 1)):
        # its front, from the left foot
        o, i = ('of', 'if_') if s < 0 else ('if_', 'of')
        q = [lo(f, o), lo(f, i), hi(f, i), hi(f, o)]
        pl = through(q[0], q[1], q[3])
        po = pl.to(q)
        H = np.linalg.norm(q[3] - q[0])
        # the front: three plates in a row, a slim light let into the middle one
        t = lambda v: [q[0] + (q[3] - q[0]) * v, q[1] + (q[2] - q[1]) * v]
        cuts = [0, 0.3, 0.72, 1]
        B.face(q, plain(BLACK), 0.7)
        for a, b in zip(cuts, cuts[1:]):
            g = 0.0016
            e, h = (t(a + (g if a else 0)), t(b - (g if b < 1 else 0)))
            po = pl.to([e[0], e[1], h[1], h[0]])
            slab(B, pl, po, 0.006, 0.004, -0.001, 1.0)
        for v in (0.02, 0.28, 0.32, 0.7, 0.74, 0.98):
            a = t(v)
            c = (a[0] + a[1]) / 2
            c = pl.to(c)[0]
            screw(B, pl, c[0], c[1], 0.0065, 0.005)
        c0, c1 = [pl.to(sum(t(v)) / 2)[0] for v in (0.44, 0.6)]
        d = (c1 - c0) / np.linalg.norm(c1 - c0)
        e = V([d[1], -d[0]]) * 0.0065
        B.face(pl([c0 - e * 1.7 - d * 0.008, c0 + e * 1.7 - d * 0.008, c1 + e * 1.7 + d * 0.008, c1 - e * 1.7 + d * 0.008], 0.0054), plain(BLACK),
                0.7)
        for n in range(6):
            a, b = (c0 + (c1 - c0) * (n + 0.06) / 6, c0 + (c1 - c0) * (n + 0.94) / 6)
            on = n < (4, 3, 5, 4, 2)[station - 1]
            B.face(pl([a - e, a + e, b + e, b - e], 0.0058), plain(LAMPB if on else LAMPOFF), 1, (74, 74, 74) if on else None)
        # its two sides
        quad_plate(B, *((lo(f, 'ob'), lo(f, 'of'), hi(f, 'of'), hi(f, 'ob')) if s < 0 else (lo(f, 'of'), lo(f, 'ob'), hi(f, 'ob'), hi(f, 'of'))),
                splits=(0.34, 0.7), tint=0.95)
        quad_plate(B, *((lo(f, 'if_'), lo(f, 'ib'), hi(f, 'ib'), hi(f, 'if_')) if s < 0 else (lo(f, 'ib'), lo(f, 'if_'), hi(f, 'if_'), hi(f, 'ib'))),
                splits=(0.34, 0.7), tint=0.95)
        w = (lo(f, 'ib'), lo(f, 'wall'), hi(f, 'wall'), hi(f, 'ib'))
        B.face(w if s < 0 else [w[1], w[0], w[3], w[2]], tint=0.9)
        w = (lo(f, 'rear'), lo(f, 'ob'), hi(f, 'ob'), hi(f, 'rear'))
        B.face(w if s < 0 else [w[1], w[0], w[3], w[2]], tint=0.8)
        t_ = [hi(f, k) for k in ('of', 'if_', 'ib', 'wall', 'rear', 'ob')]
        B.face(t_ if s < 0 else t_[::-1])
    B.face([hi(L, 'wall'), hi(R, 'wall'), hi(R, 'rear'), hi(L, 'rear')])
    B.face([lo(R, 'rear'), lo(L, 'rear'), hi(L, 'rear'), hi(R, 'rear')], tint=0.7)
    quad_plate(B, lo(L, 'wall'), lo(R, 'wall'), hi(R, 'wall'), hi(L, 'wall'), splits=(0.5,), across=(0.12, 0.88), tint=0.9)
    # the big screen
    z = lambda y: 0.024 + (3.071 - y) * 0.0
    low = scr_foot
    a, b, c = (V([-0.925, low, 0.024]), V([0.925, low, 0.024]), V([-0.925, 3.072, -0.024]))
    pl = through(a, b, c)
    H = np.linalg.norm(c - a)
    monitor(B, pl, (-0.19, foot - low, 1.85 + 0.189, H + 0.242), (0, 0, 1.85, H), 0.19, station)
    scr = ([a, b, V([0.925, 3.072, -0.024]), c], pl, (0, 0, 1.85, H))
    # under it: a sloping panel between the fins and the plate behind it
    x0, x1 = (min(L['if_'][0], L['ib'][0]) + 0.004, max(R['if_'][0], R['ib'][0]) - 0.004)
    yf, zf, yb, zb = (1.03, 0.07, 1.165, -0.345)
    pl = through((x0, yf, zf), (x1, yf, zf), (x0, yb, zb))
    D = math.hypot(yb - yf, zf - zb)
    W = x1 - x0
    slab(B, pl, rbox(0, 0, W, D), 0.006, 0.004, -0.006, 0.92)
    B.face([(x0, Y0, zf + 0.004), (x1, Y0, zf + 0.004), (x1, yf - 0.006, zf + 0.001), (x0, yf - 0.006, zf + 0.001)], tint=0.8)
    inner = lambda y: (y - Y0) / (Y1 - Y0) * 0.4
    e = 0.05
    pl2 = Plane(pl([(e, 0)], 0)[0], pl.r, pl.u)
    control_ledge(B, pl2, W - 2 * e, D, seed)
    yt = foot + 0.1
    q = [(x0, yb - 0.004, zb), (x1, yb - 0.004, zb), (x1 - inner(yt), yt, zb - 0.02), (x0 + inner(yt), yt, zb - 0.02)]
    quad_plate(B, *q, across=(0.27, 0.73), tint=0.88)
    pl = through(q[0], q[1], q[3])
    if foot > 1.4:
        for x in (W * 0.135, W * 0.5, W * 0.865):
            vent(B, pl, x - 0.22, 0.075, x + 0.22, 0.185, 6, 0.0045, 0.85)
    B.face([(x0 + inner(yt), yt, zb - 0.02), (x1 - inner(yt), yt, zb - 0.02), (x1 - inner(yt), yt, zb - 0.3), (x0 + inner(yt), yt, zb - 0.3)],
            tint=0.7)
    return (B, scr)

def flat_panel(B, a, b, c, scr, n, seed):
    """A small flat screen: a its left foot, b its right one, c its left top; the picture and what holds it."""
    pl = through(a, b, c)
    w, h = (np.linalg.norm(V(b) - V(a)), np.linalg.norm(V(c) - V(a)))
    out = (0, 0, w, h)
    st = [(0, -0.022, 1), (0, 0.002, 0.8), (0.08, 0.005, 0.95), (0.62, 0.006, 1.0), (0.72, 0.005, 0.8)]
    frame(B, pl, out, scr, st, 0.92, 0.014, 0.003)
    k = [o + (i - o) * 0.72 for o, i in zip(out, scr)]
    B.band(pl(rbox(*k, 0.0061, 3), 0.005), pl(rbox(*scr, 0.003, 3), 0.0012), 0.8, plain(GASKET))
    B.face(pl(rbox(*scr), 0.001), picture(SMALL[n], pl, scr), 1, (118, 118, 118))
    m = w / 2
    y = scr[1] * 0.34
    label(B, pl, WORDS.index('0732-' + 'ABCD'[n]), 0.085, y, 0.014, 0.0068)
    lamp(B, pl, w - 0.035, y, 0.003, LAMPB, 0.0062)
    for i in range(4):
        key(B, pl, w - 0.062 - i * 0.021, y, 0.016, 0.008, 0.0022, cell(DARKCAP), 0.0062)
    back = rbox(0.07, 0.07, w - 0.07, h - 0.07, 0.02, 2)
    o = pl(rbox(*out, 0.014, 3), -0.022)
    B.face(o[::-1], tint=0.7)
    bk = Plane(pl([(w, 0)], -0.022)[0], -pl.r, pl.u)
    slab(B, bk, back, 0.026, 0.01, 0, 0.75, 0.65)
    vent(B, bk, 0.16, h - 0.16, w - 0.16, h - 0.1, 5, 0.026, 0.7)
    return (pl, w, h)

def centre_console(desk_back=0.0):
    B = Body(31)
    Z = lambda y: -0.345 + (y - 0.985) / 1.349 * 0.2 if y <= 2.334 else -0.145 - (y - 2.334) / 0.986 * 0.08
    P = lambda q: [V([x, y, Z(y)]) for x, y in q]

    def panel(q, tint=1.0, **k):
        # its foot first
        i = max(range(len(q)), key=lambda i: (q[(i + 1) % len(q)][0] - q[i][0], -q[i][1]))
        q = q[i:] + q[:i]
        pl = through(*[P(q)[i] for i in (0, 1, -1)])
        po = pl.to(P(q))
        slab(B, pl, inset(po, 0.004), 0.01, 0.003, -0.01, tint)
        return pl
    for s in (-1, 1):
        o = (lambda q: q) if s > 0 else lambda q: [(-x, y) for x, y in q][::-1]
        edge = lambda y: 2.822 - (y - 0.985) / 1.349 * 0.367

        def lower(x0, x1, y0, y1):
            return o([(x0, y0), (edge(y0) if x1 is None else x1, y0), (edge(y1) if x1 is None else x1, y1), (x0, y1)])
        roll = lambda q: q
        dark = [(1.05, 0.985), (edge(0.985), 0.985), (2.456, 2.334), (1.05, 2.334)]
        B.face([p + V([0, 0, -0.009]) for p in P(o(dark))], plain(BLACK), 0.8)
        dark = [(1.05, 2.334), (2.456, 2.334), (1.361, 2.762), (1.112, 3.318), (1.05, 3.318)]
        B.face([p + V([0, 0, -0.009]) for p in P(o(dark))], plain(BLACK), 0.8)
        a = panel(lower(1.055, 1.985, 0.985, 2.334))
        b = panel(lower(1.985, None, 0.985, 1.62))
        c = panel(lower(1.985, None, 1.62, 2.334))
        u = o([(1.055, 2.334), (2.44, 2.334), (1.361, 2.755), (1.112, 3.318), (1.055, 3.318)])
        pp = P(u)
        k = (0, 1, 2) if s > 0 else None
        x0, x1 = (1.055, 2.44) if s > 0 else (-2.44, -1.055)
        pl = through(V([x0, 2.334, Z(2.334)]), V([x1, 2.334, Z(2.334)]), V([x0, 3.0, Z(3.0)]))
        slab(B, pl, inset(pl.to(pp), 0.004), 0.01, 0.003, -0.01)
        up = pl
        # what is on them
        A = lambda pl, x, y: pl.to([V([x, y, Z(y)])])[0]
        x, y = A(c, s * 2.24, 1.98)
        vent(B, c, x - 0.17, y - 0.12, x + 0.17, y + 0.12, 9, 0, 0.9)
        for dx, yy in ((2.045, 1.665), (2.045, 2.285), (2.42, 2.285), (2.58, 1.665)):
            x, y = A(c, s * dx, yy)
            screw(B, c, x, y, 0.008)
        for dx, yy in ((2.045, 1.575), (2.6, 1.575), (2.7, 1.24), (2.045, 1.24)):
            x, y = A(b, s * dx, yy)
            screw(B, b, x, y, 0.008)
        for dx, yy in ((1.115, 2.275), (1.925, 2.275), (1.115, 1.3), (1.925, 1.3)):
            x, y = A(a, s * dx, yy)
            screw(B, a, x, y, 0.008)
        x, y = A(a, s * 1.55, 2.115)
        z = plate(B, a, x - 0.3, y - 0.062, x + 0.3, y + 0.062, 0.004, 0.84)
        readout(B, a, x - 0.265, y - 0.038, 0.245, 0.076, 1 if s > 0 else 2, z)
        for i in range(6):
            lamp(B, a, x + 0.035 + i * 0.04, y + 0.02, 0.0048, (LAMPB, LAMPB, LAMPOFF, LAMPW, LAMPB, LAMPOFF)[i if s > 0 else 5 - i], z)
            key(B, a, x + 0.035 + i * 0.04, y - 0.02, 0.03, 0.02, 0.005, cell(LIT + (0 if i == 1 else 3) if i in (1, 4) else DARKCAP), z, 1,
                    (96, 96, 96) if i in (1, 4) else None)
        for dx, yy in ((1.115, 2.4), (1.115, 3.25), (2.18, 2.385), (1.36, 2.7)):
            x, y = A(up, s * dx, yy)
            screw(B, up, x, y, 0.008)
        # the edges over it, back to the wall
        e = [(2.456, 2.334), (1.361, 2.762), (1.112, 3.32), (0, 3.32)]
        for ((xa, ya), (xb, yb)) in zip(e, e[1:]):
            q = [V([s * xa, ya, Z(ya)]), V([s * xa, ya, Z(ya) - 0.13]), V([s * xb, yb, Z(yb) - 0.13]), V([s * xb, yb, Z(yb)])]
            B.face(q if s > 0 else q[::-1], tint=1.0)
        # the wing at this side
        m = lambda q: [V([s * x, y, z]) for x, y, z in (q if s > 0 else q[::-1])]
        f = m([(2.971, Y0, 0.316), (3.054, Y0, 0.316), (2.737, 2.004, 0.257), (2.675, 2.004, 0.257)])
        f = f if s > 0 else [f[2], f[3], f[0], f[1]]
        pl = through(f[0], f[1], f[3])
        po = pl.to(f)
        B.face(f, plain(BLACK), 0.7)
        t = lambda v: [f[0] + (f[3] - f[0]) * v, f[1] + (f[2] - f[1]) * v]
        for v0, v1 in ((0, 0.45), (0.455, 1)):
            g, h = (t(v0), t(v1))
            slab(B, pl, pl.to([g[0], g[1], h[1], h[0]]), 0.006, 0.004, -0.001)
        for v in (0.05, 0.41, 0.5, 0.95):
            c_ = pl.to(sum(t(v)) / 2)[0]
            screw(B, pl, c_[0], c_[1], 0.0065, 0.005)
        f2 = m([(2.675, 2.004, 0.257), (2.737, 2.004, 0.257), (2.64, 2.283, -0.025), (2.578, 2.283, -0.025)])
        f2 = f2 if s > 0 else [f2[2], f2[3], f2[0], f2[1]]
        pl = through(f2[0], f2[1], f2[3])
        B.face(f2, plain(BLACK), 0.7)
        slab(B, pl, pl.to(f2), 0.006, 0.004, -0.001)
        o1 = m([(3.054, Y0, 0.316), (3.118, Y0, -0.406), (2.64, 2.283, -0.025), (2.737, 2.004, 0.257)])
        B.face(o1, tint=0.95)
        B.face(m([(3.118, Y0, -0.406), (2.84, Y0, -0.689), (2.46, 2.334, -0.27), (2.64, 2.283, -0.025)]), tint=0.85)
        i1 = m([(2.982, Y0, -0.405), (2.971, Y0, 0.316), (2.675, 2.004, 0.257), (2.578, 2.283, -0.025)])
        B.face(i1, tint=0.95)
        B.face(m([(2.835, Y0, -0.539), (2.982, Y0, -0.405), (2.578, 2.283, -0.025), (2.456, 2.334, -0.141)]), tint=0.9)
        B.face(m([(2.578, 2.283, -0.025), (2.64, 2.283, -0.025), (2.46, 2.334, -0.27), (2.456, 2.334, -0.141)]))
        B.face(m([(2.835, Y0, -0.539), (2.578, 2.283, -0.025), (2.456, 2.334, -0.141), (2.822, 0.985, -0.345)]), tint=0.9)
    B.face([V([2.84, Y0, -0.689]), V([-2.84, Y0, -0.689]), V([-2.46, 2.334, -0.27]), V([2.46, 2.334, -0.27])], tint=0.7)
    q = [(-2.46, 2.334), (-1.361, 2.762), (-1.112, 3.32), (1.112, 3.32), (1.361, 2.762), (2.46, 2.334)]
    B.face([V([x, y, Z(y) - 0.13]) for x, y in q], tint=0.7)
    # below the screen
    q = [(-1.05, 0.985), (1.05, 0.985), (1.05, 1.42), (-1.05, 1.42)]
    pl = through(*[P(q)[i] for i in (0, 1, 3)])
    B.face([p + V([0, 0, -0.009]) for p in P(q)], plain(BLACK), 0.8)
    for x0, x1 in ((-1.05, -0.35), (-0.35, 0.35), (0.35, 1.05)):
        slab(B, pl, inset(rbox(x0 + 1.05, 0, x1 + 1.05, 0.44), 0.004), 0.01, 0.003, -0.01)
        vent(B, pl, x0 + 1.05 + 0.13, 0.26, x1 + 1.05 - 0.13, 0.345, 5, 0, 0.85)
    B.face([V([-1.06, 3.318, -0.23]), V([1.06, 3.318, -0.23]), V([1.06, 3.0, -0.29]), V([-1.06, 3.0, -0.29])][::-1], tint=0.6)
    a, b, c = (V([-0.925, 1.464, -0.234]), V([0.925, 1.464, -0.234]), V([-0.925, 3.144, -0.231]))
    pl = through(a, b, c)
    H = np.linalg.norm(c - a)
    monitor(B, pl, (-0.135, -0.125, 1.985, H + 0.165), (0, 0, 1.85, H), 0.1, 3)
    scr = ([a, b, V([0.925, 3.144, -0.231]), c], pl, (0, 0, 1.85, H))
    i0 = B.count()
    desk(B)
    for i in range(i0, B.count()):
        B.p[i] = B.p[i] - V([0, 0, desk_back])
    return (B, scr)

def desk(B):
    """The sloping desk, in three lengths, and what lies and stands on it."""
    F = [V([-2.074, 0.999, 0.867]), V([-0.666, 0.997, 0.611]), V([0.604, 0.998, 0.609]), V([2.361, 0.999, 0.868])]
    K = [V([-2.147, 1.207, 0.478]), V([-0.664, 1.204, 0.222]), V([0.604, 1.206, 0.219]), V([2.361, 1.207, 0.477])]
    for i in range(3):
        a, b, c, d = (F[i], F[i + 1], K[i + 1], K[i])
        pl = through(a, b, d)
        B.face([p - pl.n * 0.03 for p in (a, b, c, d)], plain(BLACK), 0.7)
        po = pl.to([a, b, c, d])
        g = 0.003
        po = inset(po, [0, g if i < 2 else 0, 0, g if i else 0])
        slab(B, pl, po, 0.008, 0.005, -0.004, 0.96)
        B.face([a + V([0, -0.017, 0]), b + V([0, -0.017, 0]), b, a], tint=0.7)
        B.face([c + V([0, -0.22, 0]), d + V([0, -0.22, 0]), d, c], tint=0.7)
    B.face([F[0] - V([0, 0.017, 0]), F[0], K[0], K[0] - V([0, 0.22, 0])], tint=0.8)
    B.face([F[3], F[3] - V([0, 0.017, 0]), K[3] - V([0, 0.22, 0]), K[3]], tint=0.8)
    for i, xk in ((0, -1.545), (1, -0.035), (2, 1.5)):
        a, b, d = (F[i], F[i + 1], K[i])
        pl = through(a, b, d)
        L = np.linalg.norm(b - a)
        D = pl.to([K[i + 1]])[0][1]
        t = (xk - a[0]) / (b[0] - a[0]) * L
        pl = Plane(pl.o + pl.n * 0.004, pl.r, pl.u)
        if i == 1:
            z = plate(B, pl, 0.04, 0.035, L - 0.04, D - 0.045, tint=0.82)
            keyboard(B, pl, t, 0.165, 0.56, 0.19, 5)
            pad(B, pl, 0.085, 0.3, 5, 6, {0: 0, 3: 3, 7: 0, 13: 1, 22: 2, 26: 0}, z, 0.036, 0.029, 2)
            x = L - 0.2
            for j in range(2):
                dial(B, pl, x + j * 0.085, 0.115, 0.026, z, j + 0.5)
            readout(B, pl, x - 0.035, 0.185, 0.17, 0.06, 0, z)
            for j in range(9):
                lamp(B, pl, t - 0.2 + j * 0.05, 0.325, 0.0045, (LAMPB, LAMPB, LAMPOFF, LAMPB, LAMPW, LAMPB, LAMPOFF, LAMPA, LAMPB)[j], z)
        else:
            z = plate(B, pl, t - 0.31, 0.04, t + 0.31, 0.255, tint=0.82, screws=False)
            keyboard(B, pl, t, 0.148, 0.56, 0.19, 6 + i)
            side = (t + 0.36, L - 0.07) if i == 0 else (0.07, t - 0.36)
            x0, x1 = side
            z = plate(B, pl, x0, 0.04, x1, D - 0.055, tint=0.8)
            w = x1 - x0
            pad(B, pl, x0 + 0.055, D - 0.1, 6, 3, {1: 0, 2: 0, 9: 3, 12: 1, 17: 0} if i else {0: 0, 4: 3, 8: 2, 10: 0, 15: 1}, z, 0.034, 0.028, i)
            for j in range(min(6, int((w - 0.3) / 0.052))):
                switch(B, pl, x0 + 0.3 + j * 0.052, D - 0.145, z, j % 3 != 1, (LAMPB, LAMPOFF, LAMPB, LAMPB, LAMPA, LAMPB)[j],
                        (0, 1, 2, 3, 12, 13)[j])
            for j in range(3):
                dial(B, pl, x0 + 0.07 + j * 0.083, 0.12, 0.025, z, j * 1.1)
            readout(B, pl, x0 + 0.3, 0.085, min(0.25, w - 0.35), 0.078, 2 if i else 1, z)
            side = (0.05, t - 0.36) if i == 0 else (t + 0.36, L - 0.05)
            x0, x1 = side
            z = plate(B, pl, x0, 0.04, x1, D - 0.055, tint=0.8)
            n = max(1, int((x1 - x0 - 0.07) / 0.036))
            pad(B, pl, x0 + 0.05, D - 0.1, min(n, 8), 2, {1: 0, 5: 3}, z, 0.036, 0.029, 4)
            vent(B, pl, x0 + 0.04, 0.085, min(x1 - 0.04, x0 + 0.3), 0.165, 6, z, 0.85)
    # the two small screens and their feet
    for s, n in ((-1, 0), (1, 1)):
        if s > 0:
            a, b, c = (V([1.2, 1.343, 0.336]), V([1.848, 1.345, 0.417]), V([1.213, 1.864, 0.232]))
        else:
            a, b, c = (V([-1.909, 1.345, 0.417]), V([-1.262, 1.343, 0.336]), V([-1.923, 1.865, 0.313]))
        small_screen(B, a, b, c, n, 1.186)

def small_screen(B, a, b, c, n, top):
    """One of them on its foot, which stands at that height: its left foot, its right one and its left top."""
    pl, w, h = flat_panel(B, a, b, c, (0.052, 0.062, 0.6, 0.468), n, n)
    m = pl([(w / 2, 0.1)], -0.046)[0]
    r, nn = (pl.r, np.cross(pl.r, [0, 1, 0]))
    nn /= np.linalg.norm(nn)
    nn = nn if nn @ pl.n > 0 else -nn
    foot = m + nn * 0.055
    foot[1] = top - 0.013
    neck = lambda p, wd, dp: [p - r * wd + nn * dp, p + r * wd + nn * dp, p + r * wd - nn * dp, p - r * wd - nn * dp]
    B.band(neck(foot, 0.038, 0.014), neck(m, 0.034, 0.014), 0.85)
    base = Plane(V([foot[0], top, foot[2]]), r, -nn)
    slab(B, base, rbox(-0.12, -0.06, 0.12, 0.05, 0.02, 3), 0.03, 0.006, 0, 0.85)

def hanging_screen(B, a, b, c, high, n, ceiling):
    """A flat one that hangs from the ceiling: its glass's left foot, right foot and left top, and how high the glass is."""
    g = through(a, b, c)
    w = np.linalg.norm(V(b) - V(a))
    a, b, c = g([(-0.045, -0.062), (w + 0.045, -0.062), (-0.045, high + 0.045)])
    pl, w, h = flat_panel(B, a, b, c, (0.045, 0.062, w + 0.045, high + 0.062), n, n)
    # a hinge on its back, an arm up from it and a plate on the ceiling
    out = V([pl.n[0], 0, pl.n[2]]) / math.hypot(pl.n[0], pl.n[2])
    bk = Plane(pl([(w / 2, h * 0.55)], -0.046)[0], -pl.r, pl.u)
    slab(B, bk, rbox(-0.06, -0.05, 0.06, 0.05, 0.01, 2), 0.02, 0.005, 0, 0.8)
    j = bk([(0, 0)], 0.035)[0]
    square = lambda p, s, t: [p - pl.r * s + out * t, p + pl.r * s + out * t, p + pl.r * s - out * t, p - pl.r * s - out * t]
    top = V([j[0], ceiling, j[2]])
    B.band(square(j - V([0, 0.03, 0]), 0.02, 0.02), square(top, 0.02, 0.02), 0.9)
    B.face(square(j - V([0, 0.03, 0]), 0.02, 0.02)[::-1], tint=0.6)
    for y in (0.0, 0.05):
        B.band(square(j + V([0, y - 0.008, 0]), 0.026, 0.026), square(j + V([0, y + 0.008, 0]), 0.026, 0.026), 0.7)
    up = Plane(top, pl.r, out)
    down = Plane(top - V([0, 0.001, 0]), pl.r, -out)
    down = down if down.n[1] < 0 else up
    slab(B, down, rbox(-0.09, -0.07, 0.09, 0.07, 0.01, 2), 0.012, 0.004, 0, 0.85)
    for x in (-0.07, 0.07):
        for y in (-0.05, 0.05):
            screw(B, down, x, y, 0.006, 0.012)

def side_desk(B, left, right, back, n):
    """A sloping top for one, as long and as deep as its front's corners and its back's left one say."""
    left, right, back = map(V, (left, right, back))
    pl = through(left, right, back)
    L = np.linalg.norm(right - left)
    D = pl.to(back)[0][1]
    q = pl([(0, 0), (L, 0), (L, D), (0, D)])
    B.face([p - pl.n * 0.03 for p in q], plain(BLACK), 0.7)
    slab(B, pl, rbox(0, 0, L, D), 0.008, 0.005, -0.004, 0.96)
    down = V([0, 1.0, 0])
    B.face([q[0] - down * 0.017, q[1] - down * 0.017, q[1], q[0]], tint=0.7)
    B.face([q[2] - down * 0.22, q[3] - down * 0.22, q[3], q[2]], tint=0.7)
    B.face([q[0] - down * 0.017, q[0], q[3], q[3] - down * 0.22], tint=0.8)
    B.face([q[1], q[1] - down * 0.017, q[2] - down * 0.22, q[2]], tint=0.8)
    pl = Plane(pl.o + pl.n * 0.004, pl.r, pl.u)
    t = L - 0.38 if n else 0.38
    z = plate(B, pl, t - 0.31, 0.04, t + 0.31, 0.255, tint=0.82, screws=False)
    keyboard(B, pl, t, 0.148, 0.56, 0.19, 9 + n)
    x0, x1 = (0.05, L - 0.72) if n else (0.72, L - 0.05)
    z = plate(B, pl, x0, 0.04, x1, D - 0.04, tint=0.8)
    pad(B, pl, x0 + 0.05, D - 0.085, 8, 3, {1: 0, 5: 3, 9: 1, 14: 0, 18: 2} if n else {0: 0, 4: 3, 8: 2, 10: 0, 19: 1}, z, 0.036, 0.029, n)
    readout(B, pl, x0 + 0.03, 0.075, 0.17, 0.07, n, z)
    dial(B, pl, x0 + 0.27, 0.11, 0.024, z, n + 0.6)

def upper_screens():
    """The three over the windows, in the level's own place."""
    B = Body(41)
    out = []
    me = plans.M['screenf']
    for tx, fl, tri in me.groups:
        if not plans.T[tx][1].startswith('GENERIC_screen'):
            continue
        for q in tri.reshape(-1, 6):
            i = np.unique(q)
            P = me.P[i]
            uv = me.UV[i]
            low = P[np.argsort(P[:, 1])][:2]
            high = P[np.argsort(P[:, 1])][2:]
            mid = V([16.8, 1.7, -19])
            n = np.cross(low[1] - low[0], high[0] - low[0])
            n = n if n @ (mid - P.mean(0)) > 0 else -n
            r = np.cross([0, 1, 0], n)
            low = low[np.argsort(low @ r)]
            high = high[np.argsort(high @ r)]
            pl = through(low[0], low[1], high[0])
            q4 = pl.to([low[0], low[1], high[1], high[0]])
            s = (q4[:, 0].min(), q4[:, 1].min(), q4[:, 0].max(), q4[:, 1].max())
            monitor(B, pl, (s[0] - 0.19, s[1] - 0.165, s[2] + 0.19, s[3] + 0.13), s, 0.06, 4 + len(out) % 2, controls=False)
            out.append((pl(rbox(*s)), pl, s, plans.T[tx][1]))
    return (B, out)

# ---- the desk's edge, the lamps under it, the recesses
S = V([(7.065, -18.819, 0), (8.221, -21.189, 0.48), (10.0, -23.141, 1.218), (12.508, -24.683, 2.26), (16.706, -25.404, 4.002),
        (20.893, -24.731, 5.74), (23.28, -23.141, 6.731), (25.036, -20.92, 7.46), (26.337, -18.819, 8.0)])

class Path:
    """A line on the floor; places beside it, mitred at its bends. inward: towards the room's middle."""

    def __init__(s, pts, at, inward=1):
        s.p, s.t = (V(pts, float), V(at, float))
        d = np.diff(s.p, axis=0)
        d /= np.linalg.norm(d, axis=1)[:, None]
        n = np.c_[-d[:, 1], d[:, 0]] * inward
        m = [n[0]]
        for a, b in zip(n, n[1:]):
            v = a + b
            m.append(v / (v @ a))
        s.m = V(m + [n[-1]])

    def __call__(s, t, y, off):
        f = lambda c: np.interp(t, s.t, c)
        return V([f(s.p[:, 0]) + off * f(s.m[:, 0]), y, f(s.p[:, 1]) + off * f(s.m[:, 1])])

    def cuts(s, a, b, step):
        return sorted({a, b, *[t for t in s.t if a + 0.0001 < t < b - 0.0001],
                *[a + (b - a) * i / max(1, round((b - a) / step)) for i in range(max(1, round((b - a) / step)))]})

def under_desk():
    B = Body(51)
    path = Path(S[:, :2], S[:, 2], 1)
    if (path(4, 0, 1) - path(4, 0, 0))[2] < 0:
        path = Path(S[:, :2], S[:, 2], -1)
    # clear of the game's strip, which leans out at its top
    line = path
    path = lambda t, y, off: line(t, y, off + 0.022)
    path.cuts = line.cuts

    def run(a, b, prof, tints, step=0.25, uv=None, fixed=None):
        c = path.cuts(a, b, step)
        for t0, t1 in zip(c, c[1:]):
            for (((y0, o0), (y1, o1)), tn) in zip(zip(prof, prof[1:]), tints):
                q = [path(t0, y0, o0), path(t1, y0, o0), path(t1, y1, o1), path(t0, y1, o1)]
                B.face(q, None if uv is None else uv(t0, t1, y0, y1), tn, fixed)
    post = 0.085
    lo, hi = (0.15, 0.535)
    seg = [(k + post, k + 1 - post) for k in range(8)]
    # the foot and the head run all along, a groove at each lamp's side
    for k in range(8):
        for a, b in ((k, k + post), (k + post, k + 1 - post), (k + 1 - post, k + 1)):
            g = 0.0015
            run(a + g, b - g, [(0, 0.04), (0.118, 0.046), (0.124, 0.043)], (0.85, 0.9))
            run(a + g, b - g, [(0.556, 0.046), (0.562, 0.05), (0.655, 0.05), (0.668, 0.04), (0.668, 0.0)], (0.8, 0.95, 0.9, 0.8))
    run(0, 8, [(0, 0.008), (0.67, 0.01)], (0.35,), uv=lambda *a: [spot(BLACK)] * 4)
    for k in range(8):
        a, b = seg[k]
        run(a, b, [(0.124, 0.043), (0.15, 0.043), (0.156, 0.018)], (0.9, 0.55))
        run(a, b, [(0.529, 0.018), (0.535, 0.043), (0.556, 0.046)], (0.5, 0.9))
        x0, y0, x1, y1 = LAMP
        w = y1 - y0

        def uv(t0, t1, v0, v1):
            f = lambda t: x0 + 4 + (t - a) / (b - a) * (x1 - x0 - 8)
            return [(f(t0), y1 - 6), (f(t1), y1 - 6), (f(t1), y0 + 6), (f(t0), y0 + 6)]
        run(a, b, [(0.15, 0.02), (0.535, 0.02)], (1,), 0.2, uv, (126, 126, 126))
        # the frame's upright sides
        for t, s in ((a, 1), (b, -1)):
            e = 0.0035 * s
            q = [path(t, 0.124, 0.043), path(t + e, 0.15, 0.02), path(t + e, 0.535, 0.02), path(t, 0.556, 0.046)]
            B.face(q if s > 0 else q[::-1], tint=0.6)
        # thin bars that hold the cover
        for d in (1, 2, 3):
            t = a + (b - a) * d / 4
            r = 0.0022
            q = [path(t - r, 0.15, 0.026), path(t + r, 0.15, 0.026), path(t + r, 0.535, 0.026), path(t - r, 0.535, 0.026)]
            B.face(q, plain(DARK), 0.7)
            for i, j in ((0, -1), (1, 1)):
                o = [path(t + j * r, 0.15, 0.02), path(t + j * r, 0.535, 0.02)]
                z = [q[1], o[0], o[1], q[2]] if i else [o[0], q[0], q[3], o[1]]
                B.face(z, plain(DARK), 0.5)
        # the posts between
        for t0, t1 in ((k, a), (b, k + 1)):
            g = 0.0015
            run(t0 + g, t1 - g, [(0.128, 0.04), (0.132, 0.046), (0.548, 0.046), (0.552, 0.04)], (0.8, 0.95, 0.8), 0.3)
    for k in range(1, 8):
        for s in (-1, 1):
            c = path(k + s * post / 2, 0.34, 0.046)
            r = path(k + s * post / 2 + 0.01, 0.34, 0.046) - path(k + s * post / 2 - 0.01, 0.34, 0.046)
            pl = Plane(c, r, (0, 1, 0))
            vent(B, pl, -0.062, -0.085, 0.062, 0.085, 7, 0, 0.85)
            for y in (-0.175, 0.175):
                for x in (-0.07, 0.07):
                    screw(B, pl, x, y, 0.0065)
    return B
# The map's other lamps: where the wall shows each row of them, its left foot as one faces it, the way along, how long and
# how high it is, and how many are in it. The level paints two strips for each of them on the bare wall, one over the other.
ROWS = [((21.003, 0.69, 20.879), (-1, 0, 0), 5.569, 0.879, 2), ((9.713, 0.69, 20.879), (-1, 0, 0), 5.517, 0.879, 2),
        ((-3.753, 0.655, 13.274), (0, 0, -1), 15.679, 0.718, 4), ((37.166, 0.655, -2.405), (0, 0, 1), 15.679, 1.281, 4),
        ((7.479, -3.79, -12.347), (1, 0, 0), 15.881, 1.279, 4)]

def wall_lamps(row):
    """A row of the desk's lamps in their housing, as high as the wall's own strips; and its lamps' middles for their light."""
    o, along, length, high, count = row
    B = Body(91)
    wall = Plane(o, along, (0, 1, 0))
    s = high / 0.668  # of the desk's
    wide = s ** 0.4
    each, post = (length / count, 0.264 * wide)
    at = lambda x, y, d: wall([(x, y * s)], d)[0]

    def run(a, b, prof, tints, uv=None, fixed=None):
        n = max(1, round((b - a) / 0.8))
        for i in range(n):
            x0, x1 = (a + (b - a) * i / n, a + (b - a) * (i + 1) / n)
            for (((y0, d0), (y1, d1)), tn) in zip(zip(prof, prof[1:]), tints):
                q = [at(x0, y0, d0), at(x1, y0, d0), at(x1, y1, d1), at(x0, y1, d1)]
                B.face(q, None if uv is None else uv(x0, x1), tn, fixed)
    g = 0.0045  # half a groove
    # the wall behind, dark in the grooves
    run(0, length, [(0, 0.008), (0.668, 0.008)], (0.35,), uv=lambda *a: [spot(BLACK)] * 4)
    for k in range(count):
        left, right = (k * each, (k + 1) * each)
        a, b = (left + post, right - post)
        for x0, x1 in ((left, a), (a, b), (b, right)):
            run(x0 + g, x1 - g, [(0, 0), (0, 0.04), (0.118, 0.046), (0.124, 0.043)], (0.5, 0.85, 0.9))
            run(x0 + g, x1 - g, [(0.556, 0.046), (0.562, 0.05), (0.655, 0.05), (0.668, 0.04), (0.668, 0)], (0.8, 0.95, 0.9, 0.8))
        run(a, b, [(0.124, 0.043), (0.15, 0.043), (0.156, 0.018)], (0.9, 0.55))
        run(a, b, [(0.529, 0.018), (0.535, 0.043), (0.556, 0.046)], (0.5, 0.9))
        x0, y0, x1, y1 = LAMP

        def uv(p, q):
            f = lambda x: x0 + 4 + (x - a) / (b - a) * (x1 - x0 - 8)
            return [(f(p), y1 - 6), (f(q), y1 - 6), (f(q), y0 + 6), (f(p), y0 + 6)]
        run(a, b, [(0.15, 0.02), (0.535, 0.02)], (1,), uv, (126, 126, 126))
        for x, e in ((a, 0.011), (b, -0.011)):
            q = [at(x, 0.124, 0.043), at(x + e, 0.15, 0.02), at(x + e, 0.535, 0.02), at(x, 0.556, 0.046)]
            B.face(q if e > 0 else q[::-1], tint=0.6)
        for d in (1, 2, 3):
            x, r = (a + (b - a) * d / 4, 0.0068)
            B.face([at(x - r, 0.15, 0.026), at(x + r, 0.15, 0.026), at(x + r, 0.535, 0.026), at(x - r, 0.535, 0.026)], plain(DARK), 0.7)
            B.face([at(x + r, 0.15, 0.026), at(x + r, 0.15, 0.02), at(x + r, 0.535, 0.02), at(x + r, 0.535, 0.026)], plain(DARK), 0.5)
            B.face([at(x - r, 0.15, 0.02), at(x - r, 0.15, 0.026), at(x - r, 0.535, 0.026), at(x - r, 0.535, 0.02)], plain(DARK), 0.5)
        for x0, x1 in ((left, a), (b, right)):
            run(x0 + g, x1 - g, [(0.128, 0.04), (0.132, 0.046), (0.548, 0.046), (0.552, 0.04)], (0.8, 0.95, 0.8))
            pl = Plane(at((x0 + x1) / 2, 0.34, 0.046), along, (0, 1, 0))
            w, h = (0.062 * wide, 0.085 * s)
            vent(B, pl, -w, -h, w, h, 7, 0, 0.85)
            for y in (-0.175 * s, 0.175 * s):
                for x in (-0.09 * wide, 0.09 * wide):
                    screw(B, pl, x, y, 0.0065 * wide)
    # the ends, where the wall goes on
    side = [(0, 0), (0, 0.04), (0.118, 0.046), (0.548, 0.046), (0.562, 0.05), (0.655, 0.05), (0.668, 0.04), (0.668, 0)]
    for x, flip in ((g, True), (length - g, False)):
        q = [at(x, y, d) for y, d in side]
        B.face(q[::-1] if flip else q, tint=0.6)
    return B, [at((k + 0.5) * each, 0.34, 0.03) + wall.r * (each - 2 * post) * t for k in range(count) for t in (-0.375, -0.125, 0.125, 0.375)], wall.n, \
            (each - 2 * post) / 4 * 0.385 * s
E_ = V([(7.94, -18.82), (8.99, -20.86), (10.87, -22.52), (12.51, -23.67), (16.07, -24.31), (17.39, -24.32), (20.89, -23.92), (22.41, -22.74),
        (24.28, -20.86), (25.46, -18.82)])

def desk_top():
    B = Body(61)
    path = Path(E_, np.arange(10), 1)
    if (path(4.5, 0, 1) - path(4.5, 0, 0))[2] < 0:
        path = Path(E_, np.arange(10), -1)
    for i in range(9):
        B.face([path(i, 0.79, 0.0035), path(i + 1, 0.79, 0.0035), path(i + 1, 0.984, 0.0035), path(i, 0.984, 0.0035)], plain(BLACK), 0.7)
        B.face([path(i, 0.984, 0.0035), path(i + 1, 0.984, 0.0035), path(i + 1, 0.984, -1.15), path(i, 0.984, -1.15)], plain(BLACK), 0.7)
        L = np.linalg.norm(E_[i + 1] - E_[i])
        n = max(1, round(L / 1.35))
        g = 0.003 / L
        for j in range(n):
            a, b = (i + j / n + g, i + (j + 1) / n - g)
            prof = [(0.8, 0.004), (0.806, 0.01), (0.934, 0.01), (0.938, 0.005), (0.946, 0.005), (0.95, 0.01), (0.98, 0.01), (0.9885, 0.002)]
            tn = (0.8, 1, 0.5, 0.4, 0.5, 1, 1.0)
            for (((y0, o0), (y1, o1)), t) in zip(zip(prof, prof[1:]), tn):
                B.face([path(a, y0, o0), path(b, y0, o0), path(b, y1, o1), path(a, y1, o1)], tint=t)
            B.face([path(a, 0.9885, 0.002), path(b, 0.9885, 0.002), path(b, 0.9885, -1.15), path(a, 0.9885, -1.15)])
            for t, s in ((a, 1), (b, -1)):
                q = [path(t, 0.98, 0.004), path(t, 0.9885, 0.002), path(t, 0.9885, -1.15), path(t, 0.98, -1.15)]
                B.face(q[::-1] if s > 0 else q, tint=0.4)
            if n > 1 or L < 2.2:
                pl = Plane(path((a + b) / 2, 0.872, 0.01), path(b, 0, 0) - path(a, 0, 0), (0, 1, 0))
                w = L / n / 2 - 0.06
                for x in (-w, w):
                    screw(B, pl, x, 0.04, 0.0065)
                    screw(B, pl, x, -0.045, 0.0065)
    return B

def recesses():
    B = Body(71)
    Q = [((12.61, 1.67, -26.38), (16.34, 1.68, -26.87), (16.34, 3.84, -25.9), (12.61, 3.84, -25.41)),
            ((17.13, 1.68, -26.87), (20.86, 1.67, -26.38), (20.86, 3.84, -25.41), (17.13, 3.84, -25.9)), ((8.41, 1.65, -24.56),
            (11.22, 1.68, -26.43), (11.26, 3.85, -25.36), (9.0, 3.84, -23.79)), ((22.2, 1.68, -26.44), (25.01, 1.64, -24.57), (24.42, 3.84,
            -23.8), (22.16, 3.85, -25.36))]
    for q in Q:
        a, b, c, d = map(V, q)
        n = np.cross(b - a, d - a)
        n /= np.linalg.norm(n)
        a, b, c, d = [p + n * 0.02 for p in (a, b, c, d)]
        quad_plate(B, a, b, c, d, 0.012, 0.014, 0.005, 0.95, splits=(0.3, 0.86), across=(0.25, 0.5, 0.75))
        pl = Plane((a + b) / 2, b - a, d - a)
        W, H = (np.linalg.norm(b - a), np.linalg.norm(d - a))
        for i in (-1.5, -0.5, 0.5, 1.5):
            x = i * W / 4
            vent(B, pl, x - W * 0.075, H * 0.1, x + W * 0.075, H * 0.21, 7, 0.012, 0.85)
        for i in range(5):
            for y in (H * 0.325, H * 0.835):
                screw(B, pl, max(-W / 2 + 0.06, min(W / 2 - 0.06, (i - 2) * W / 4 + (0.045 if i < 4 else 0))), y, 0.008, 0.012)
    return B

def chair_place(name):
    """Of one of Phoenix Base's: +z of its frame is the way its back is."""
    me = plans.M[name]
    pole = np.concatenate(plans.group(name, 'METALTHIN_chromeflat'))
    c = (pole.min(0) + pole.max(0)) / 2
    d = me.P[me.P[:, 1] > 1.45].mean(0) - c
    return plans.Frame(c, math.atan2(-d[0], d[2]))

def chair():
    """In its own place: +z is the way its back is, the floor at 0."""
    B = Body(81)
    up = Plane((0, 0, 0), (1, 0, 0), (0, 0, -1))

    def soft_(pl, outline, prof, region, per=900, tint=1.0, cap=True):
        """A cushion: its outline drawn in and up by the profile's steps."""
        i0 = B.count()
        ctr = (outline.min(0) + outline.max(0)) / 2
        hf = (outline.max(0) - outline.min(0)) / 2
        loops = [pl(ctr + (outline - ctr) * (1 - i / hf), h) for i, h in prof]
        for a, b in zip(loops, loops[1:]):
            B.band(a, b, tint, region=region, per=per)
        if cap:
            m = loops[-1].mean(0) - pl.n * 0.004
            l = loops[-1]
            a = m + (l - m) * 0.5 - pl.n * 0.002
            B.band(l, a, tint, region=region, per=per)
            [B.face([a[i], a[(i + 1) % len(a)], m], None, tint, region=region, per=per) for i in range(len(a))]
        smooth(B, i0, 55)
    # the foot, its column and lever
    i0 = B.count()
    lathe(B, up, (0, 0), [(0.272, 0.028), (0.27, 0.036), (0.262, 0.042), (0.19, 0.056), (0.095, 0.076), (0.058, 0.098), (0.05, 0.118)], 24, None,
            1.0, tints=(0.7, 1, 1, 0.95, 0.9, 0.85, 0.8))
    smooth(B, i0, 40)
    i0 = B.count()
    lathe(B, up, (0, 0), [(0.047, 0.11), (0.047, 0.33), (0.043, 0.336), (0.03, 0.336), (0.03, 0.5)], 14, None, 0.95, tints=(1, 0.8, 0.5, 1.25))
    smooth(B, i0, 40)
    slab(B, Plane((0, 0.488, 0), (1, 0, 0), (0, 0, -1)), rbox(-0.13, -0.15, 0.13, 0.13, 0.03, 3), 0.03, 0.008, 0, 0.8)
    for q in (((0.1, 0.5, 0.02), (0.27, 0.492, 0.03)),):
        a, b = map(V, q)
        t = np.arange(8) * math.pi / 4
        ring = lambda p, r: p + np.c_[0 * t, r * np.cos(t), -r * np.sin(t)] * V([1, 1, 1])
        B.band(ring(a, 0.006), ring(b, 0.006), 0.9, plain(STEEL))
        B.band(ring(b + V([-0.05, 0, 0]), 0.011), ring(b, 0.01), 0.9, plain(RUBBER))
        B.face(ring(b, 0.01), plain(RUBBER))
    # the seat: a shell, the cushion's welt, and cloth let into its middle
    seat = Plane((0, 0.52, -0.012), (1, 0, 0), (0, 0.035, -1))
    o = V([(-0.255, -0.285), (0.255, -0.285), (0.318, -0.235), (0.33, -0.12), (0.325, 0.18), (0.285, 0.285), (0.2, 0.312), (-0.2, 0.312),
            (-0.285, 0.285), (-0.325, 0.18), (-0.33, -0.12), (-0.318, -0.235)])
    o = rounded(o, 1)
    soft_(seat, o, [(0.06, -0.002), (0.012, 0.004), (0.002, 0.02), (0.002, 0.046)], LEATHER, tint=0.85, cap=False)
    soft_(seat, o, [(0.004, 0.046), (0.0, 0.058), (0.0, 0.095), (0.006, 0.118), (0.02, 0.138), (0.038, 0.148), (0.046, 0.149)], LEATHER, tint=1.05,
            cap=False)
    soft_(seat, o, [(0.046, 0.149), (0.05, 0.144), (0.054, 0.15), (0.075, 0.158), (0.11, 0.16)], FABRIC, tint=1.05)
    # the back: a hard shell, cushions with two seams across
    # fr looks to the front
    b0, b1 = (V([0, 0.6, 0.262]), V([0, 1.352, 0.362]))
    bk = Plane(b0, (1, 0, 0), b1 - b0)
    H = np.linalg.norm(b1 - b0)
    fr = Plane(b0, (-1, 0, 0), b1 - b0)
    w = lambda y: 0.305 - 0.065 * y / H
    ob = rounded(V([(-w(0) + 0.05, 0), (w(0) - 0.05, 0), (w(0), 0.05), (w(0.4), 0.4), (w(H - 0.06), H - 0.06), (w(H) - 0.055, H), (-w(H) + 0.055, H),
            (-w(H - 0.06), H - 0.06), (-w(0.4), 0.4), (-w(0), 0.05)]), 1)
    soft_(bk, ob, [(0.004, -0.01), (0.0, -0.004), (0.0, 0.012), (0.006, 0.022), (0.02, 0.028), (0.03, 0.028)], LEATHER, tint=0.95, cap=False)
    B.face(bk(inset(ob, 0.03), 0.028), tint=0.62)
    slab(B, bk, rbox(-0.13, 0.1, 0.13, 0.3, 0.03, 3), 0.008, 0.003, 0.028, 0.75)
    vent(B, bk, -0.1, 0.5, 0.1, 0.6, 6, 0.028, 0.7)
    soft_(fr, ob[::1] * V([1, 1]), [(0.004, 0.008), (0.0, 0.016), (0.0, 0.044), (0.007, 0.064), (0.022, 0.078), (0.04, 0.084), (0.048, 0.084)],
            LEATHER, tint=1.05, cap=False)
    ys = [0.05, 0.27, 0.49, H - 0.05]
    for y0, y1 in zip(ys, ys[1:]):
        q = rounded(V([(-w(y0) + 0.05, y0), (w(y0) - 0.05, y0), (w(y1) - 0.05, y1), (-w(y1) + 0.05, y1)]), 2, 0.16)
        soft_(fr, q, [(-0.003, 0.08), (0.002, 0.078), (0.006, 0.085), (0.022, 0.096), (0.05, 0.1)], FABRIC, tint=1.05)
    # what joins them, and the head's cushion on two rods
    for s in (-1, 1):
        a = [V([s * 0.16 + e, 0.505, z]) for e, z in ((-0.028, 0.1), (0.028, 0.1), (0.028, 0.27), (-0.028, 0.27))]
        q = [V([s * 0.16 + e, y, z]) for e, y, z in ((-0.028, 0.528, 0.1), (0.028, 0.528, 0.1), (0.028, 0.545, 0.25), (-0.028, 0.545, 0.25))]
        B.band(a[::-1], q[::-1], 0.7)
        lo_, hi_ = [V([s * 0.16, 0.515, 0.262]), V([s * 0.16, 0.72, 0.306])]
        pl = Plane(lo_, (1, 0, 0), hi_ - lo_)
        slab(B, pl, rbox(-0.028, 0, 0.028, 0.21, 0.01, 2), 0.014, 0.004, 0, 0.75)
        t = np.arange(10) * math.pi / 5
        ring = lambda p: p + np.c_[0.0075 * np.cos(t), 0 * t, -0.0075 * np.sin(t)]
        B.band(ring(V([s * 0.085, 1.335, 0.345])), ring(V([s * 0.085, 1.43, 0.357])), 1.2, plain(STEEL))
    hd = Plane((0, 1.395, 0.342), (-1, 0, 0), (0, 1, 0.12))
    oh = rounded(V([(-0.17, 0), (0.17, 0), (0.205, 0.04), (0.195, 0.125), (0.15, 0.155), (-0.15, 0.155), (-0.195, 0.125), (-0.205, 0.04)]), 1)
    soft_(hd, oh, [(0.05, -0.04), (0.016, -0.036), (0.0, -0.018), (0.0, 0.012), (0.008, 0.03), (0.022, 0.038), (0.026, 0.036)], LEATHER, tint=1.05,
            cap=False)
    B.face(hd((oh - oh.mean(0)) * 0.7 + oh.mean(0), -0.04)[::-1], region=LEATHER, per=900)
    soft_(hd, oh, [(0.026, 0.036), (0.03, 0.04), (0.05, 0.046)], FABRIC, tint=1.05)
    return B

def rounded(p, n=2, k=0.25):
    """Corners cut round, n times."""
    p = V(p, float)
    for _ in range(n):
        p = np.concatenate([[a * (1 - k) + b * k, a * k + b * (1 - k)] for a, b in zip(p, np.roll(p, -1, 0))])
    return p
