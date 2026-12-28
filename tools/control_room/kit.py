"""Shapes and the one picture (atlas) that all the room's new parts share. Own drawing throughout; letters are Bahnschrift's."""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
# the atlas's side
A = 2048
METAL = (0, 0, 1024, 1024)
# its texels to a metre of plain metal
PER_M = 620
CELL = 64
# small cells, 15 across
CX, CY = (1040, 8)

def cell(i, wide=1, tall=1, m=3):
    x, y = (CX + i % 15 * 66, CY + i // 15 * 66)
    return (x + m, y + m, x + wide * 66 - 2 - m, y + tall * 66 - 2 - m)
CAPS, LIT, DARKCAP = (0, 60, 75)
STEEL, DARK, BLACK, LAMPB, LAMPW, LAMPA, LAMPOFF, KNOB, RUBBER, GASKET = (90, 91, 92, 93, 94, 95, 96, 97, 99, 100)
# what the small screens show
SMALL = [(x, y, x + 480, y + 360) for y in (540, 1540) for x in (1040, 1530)]
# little readouts
STRIPS = [(1040, 910, 1040 + 320, 910 + 100), (1370, 910, 1690, 1010), (1700, 910, 2020, 1010)]
# one lamp of the strip
LAMP = (0, 1040, 1536, 1040 + 256)
FABRIC = (0, 1310, 512, 1310 + 512)
LEATHER = (520, 1310, 1032, 1310 + 512)
LABELS = (1040, 1310, 2040, 1900)

class Body:

    def __init__(s, seed=1):
        s.p, s.n, s.uv, s.t, s.f = ([], [], [], [], [])
        s.rng = np.random.default_rng(seed)

    def tri(s, p, uv, tint, fixed, n=None):
        e = np.cross(p[1] - p[0], p[2] - p[0])
        l = np.linalg.norm(e)
        if l < 1e-09:
            return
        s.p.append(p)
        s.n.append(np.tile(e / l, (3, 1)) if n is None else n)
        s.uv.append(uv)
        s.t.append(np.broadcast_to(tint, 3).astype(float))
        s.f.append(np.broadcast_to(np.array(fixed if fixed is not None else (-1, -1, -1), float), (3, 3)))

    def face(s, pts, uv=None, tint=1.0, fixed=None, n=None, region=METAL, per=PER_M):
        """A flat face, corners anticlockwise as one sees it; uv in texels, or none for plain metal laid along it."""
        p = np.array(pts, float)
        k = len(p)
        nn = np.zeros(3)
        for i in range(k):
            nn += np.cross(p[i], p[(i + 1) % k])
        if np.linalg.norm(nn) < 1e-10:
            return
        nn /= np.linalg.norm(nn)
        a = np.cross([0, 1, 0], nn)
        if np.linalg.norm(a) < 0.2:
            a = np.array([1.0, 0, 0])
        a = a / np.linalg.norm(a)
        b = np.cross(nn, a)
        b /= np.linalg.norm(b)
        q = np.c_[p @ a, -(p @ b)]
        if uv is None:
            uv = s.lay(q, region, per)
        elif callable(uv):
            uv = uv(p)
        uv = np.array(uv, float)
        tint = np.broadcast_to(tint, k)
        for t in ears(np.c_[q[:, 0], -q[:, 1]]):
            t = list(t)
            s.tri(p[t], uv[t], tint[t], fixed, None if n is None else np.array(n)[t])

    def lay(s, q, region, per):
        lo, hi = (q.min(0), q.max(0))
        w, h = (region[2] - region[0] - 4, region[3] - region[1] - 4)
        k = min(per, w / max(hi[0] - lo[0], 1e-06), h / max(hi[1] - lo[1], 1e-06))
        size = (hi - lo) * k
        o = np.array([region[0] + 2 + s.rng.uniform(0, 1) * (w - size[0]), region[1] + 2 + s.rng.uniform(0, 1) * (h - size[1])])
        return (q - lo) * k + o

    def band(s, a, b, tint=1.0, uv=None, fixed=None, close=True, **k):
        """Between two outlines, a the outer or lower."""
        n = len(a)
        for i in range(n if close else n - 1):
            j = (i + 1) % n
            s.face([a[i], a[j], b[j], b[i]], uv, tint, fixed, **k)

    def add(s, o):
        for k in 'p n uv t f'.split():
            getattr(s, k).extend(getattr(o, k))

    def arrays(s):
        return [np.array(getattr(s, k)) for k in 'p n uv t f'.split()]

    def count(s):
        return len(s.p)

def ears(q):
    """Triangles of a simple polygon."""
    q = np.asarray(q, float)
    n = len(q)
    if n == 3:
        return [(0, 1, 2)]
    cr = lambda a, b, c: (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    area = sum((q[i][0] * q[(i + 1) % n][1] - q[(i + 1) % n][0] * q[i][1] for i in range(n)))
    sg = 1 if area > 0 else -1
    if n == 4 and all((sg * cr(q[i], q[(i + 1) % 4], q[(i + 2) % 4]) > 0 for i in range(4))):
        return [(0, 1, 2), (0, 2, 3)]
    idx = list(range(n))
    out = []
    while len(idx) > 3:
        best = None
        for i in range(len(idx)):
            a, b, c = (idx[i - 1], idx[i], idx[(i + 1) % len(idx)])
            x = sg * cr(q[a], q[b], q[c])
            if x <= 1e-12:
                continue
            if any((j not in (a, b, c) and all((sg * v > -1e-12 for v in (cr(q[a], q[b], q[j]), cr(q[b], q[c], q[j]), cr(q[c], q[a], q[j])))) for j
                    in idx)):
                continue
            l = [np.linalg.norm(q[a] - q[b]), np.linalg.norm(q[b] - q[c]), np.linalg.norm(q[c] - q[a])]
            g = x / max(l) ** 2
            if best is None or g > best[0]:
                best = (g, i)
        if best is None:
            break
        i = best[1]
        out.append((idx[i - 1], idx[i], idx[(i + 1) % len(idx)]))
        idx.pop(i)
    return out + [tuple(idx)]

def inset(poly, d):
    """A polygon (anticlockwise, 2D) with each side moved in by d; d may be one a side."""
    p = np.asarray(poly, float)
    n = len(p)
    d = np.broadcast_to(d, n)
    out = []
    e = np.roll(p, -1, 0) - p
    e /= np.linalg.norm(e, axis=1)[:, None]
    m = np.c_[-e[:, 1], e[:, 0]]
    for i in range(n):
        a, b = (i - 1, i)
        M = np.array([m[a], m[b]])
        r = np.array([m[a] @ p[a] + d[a], m[b] @ p[b] + d[b]])
        out.append(np.linalg.solve(M, r) if abs(np.linalg.det(M)) > 1e-06 else p[i] + m[b] * d[b])
    return np.array(out)

def rbox(x0, y0, x1, y1, r=0.0, k=3):
    if r <= 0:
        return np.array([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], float)
    o = []
    for cx, cy, a in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for i in range(k + 1):
            t = math.radians(a + 90 * i / k)
            o.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    return np.array(o)

class Plane:
    """A flat place: origin, right, up, and out of it."""

    def __init__(s, o, right, up):
        s.o = np.array(o, float)
        s.r = np.array(right, float)
        s.r /= np.linalg.norm(s.r)
        u = np.array(up, float)
        u -= s.r * (u @ s.r)
        s.u = u / np.linalg.norm(u)
        s.n = np.cross(s.r, s.u)

    def __call__(s, q, d=0.0):
        q = np.atleast_2d(np.asarray(q, float))
        return s.o + q[:, :1] * s.r + q[:, 1:2] * s.u + np.broadcast_to(d, len(q))[:, None] * s.n

    def to(s, p):
        d = np.atleast_2d(p) - s.o
        return np.c_[d @ s.r, d @ s.u]

def through(a, b, c):
    """A plane by three corners: a at the left foot, b at the right foot, c above."""
    a, b, c = map(np.array, (a, b, c))
    return Plane(a, b - a, c - a)

def spot(i, k=0.5):
    x0, y0, x1, y1 = cell(i)
    return ((x0 + x1) / 2, (y0 + y1) / 2)

def plain(i):
    c = spot(i)
    return lambda p: np.tile(c, (len(p), 1)) + np.asarray(p)[:, :2] % 0.01 * 600

def picture(box, pl, rect):
    """uv of a picture upright in rect of plane pl."""
    x0, y0, x1, y1 = rect
    u0, v0, u1, v1 = box

    def f(p):
        q = pl.to(p)
        return np.c_[u0 + (q[:, 0] - x0) / (x1 - x0) * (u1 - u0), v1 - (q[:, 1] - y0) / (y1 - y0) * (v1 - v0)]
    return f

def slab(B, pl, poly, h, bevel=0.004, z=0.0, tint=1.0, side=0.8, uv=None, top=True, fixed=None):
    """A plate on a plane, edges bevelled."""
    a, b = (pl(poly, z), pl(poly, z + h - bevel))
    c = pl(inset(poly, bevel), z + h)
    if h - bevel > 1e-05:
        B.band(a, b, tint * side, uv)
    B.band(b, c, tint * 0.97, uv)
    if top:
        B.face(c, uv, tint, fixed)
    return pl(inset(poly, bevel), z + h)

def grooves(poly_box, cols, rows, gap):
    """Rectangles of a grid with gaps: cols and rows are shares."""
    x0, y0, x1, y1 = poly_box
    cx = np.r_[0, np.cumsum(cols)] / sum(cols)
    cy = np.r_[0, np.cumsum(rows)] / sum(rows)
    return [(x0 + (x1 - x0) * cx[i] + (gap / 2 if i else 0), y0 + (y1 - y0) * cy[j] + (gap / 2 if j else 0),
            x0 + (x1 - x0) * cx[i + 1] - (gap / 2 if i < len(cols) - 1 else 0), y0 + (y1 - y0) * cy[j + 1] - (gap / 2 if j < len(rows) - 1 else
            0)) for j in range(len(rows)) for i in range(len(cols))]

def lathe(B, pl, c, profile, k, i=None, tint=1.0, fixed=None, start=0.0, box=None, tints=None):
    """Turned: radius and height from the outside in."""
    t = start + np.arange(k) * 2 * math.pi / k
    most = max((r for r, _ in profile))
    loop = lambda r, h: pl(np.c_[c[0] + r * np.cos(t), c[1] + r * np.sin(t)], h)
    if box is None and i is not None:
        box = cell(i)

    def uv(p):
        if box is None:
            return None
        q = pl.to(p) - np.array(c)
        x0, y0, x1, y1 = box
        return np.c_[(x0 + x1) / 2 + q[:, 0] / most * (x1 - x0) / 2, (y0 + y1) / 2 - q[:, 1] / most * (y1 - y0) / 2]
    u = uv if box is not None else None
    for (n, ((r0, h0), (r1, h1))) in enumerate(zip(profile, profile[1:])):
        tt = tint * (tints[n] if tints else 1)
        if r1 > 0:
            B.band(loop(r0, h0), loop(r1, h1), tt, u, fixed)
        else:
            a, m = (loop(r0, h0), pl([c], h1)[0])
            for j in range(k):
                B.face([a[j], a[(j + 1) % k], m], u, tt, fixed)
    r, h = profile[-1]
    if r > 0:
        B.face(loop(r, h), u, tint * (tints[-1] if tints and len(tints) >= len(profile) else 1), fixed)

def screw(B, pl, x, y, r=0.006, z=0.0, tint=1.0):
    lathe(B, pl, (x, y), [(r, z - 0.0002), (r * 0.86, z + r * 0.42)], 7, STEEL, tint * 0.92)
    lathe(B, pl, (x, y), [(r * 0.46, z + r * 0.42 + 0.0003)], 5, BLACK, 0.6)

def key(B, pl, x, y, w, h, high, box, z=0.0, tint=1.0, fixed=None, lean=None):
    """A cap on a plane, a picture on its top."""
    lean = min(0.0022, high * 0.5) if lean is None else lean
    r = (x - w / 2, y - h / 2, x + w / 2, y + h / 2)
    a = pl(rbox(*r), z)
    b = pl(rbox(r[0] + lean, r[1] + lean, r[2] - lean, r[3] - lean), z + high)
    u = picture(box, pl, r)
    B.face(b, u, tint, fixed)
    for i in (0, 1, 3):
        j = (i + 1) % 4
        B.face([a[i], a[j], b[j], b[i]], u, tint * 0.72, None if fixed is None else np.array(fixed) * 0.5)

def lamp(B, pl, x, y, r, kind, z=0.0):
    on = kind != LAMPOFF
    lathe(B, pl, (x, y), [(r * 1.4, z), (r, z + r * 0.4)], 6, STEEL, 0.75)
    lathe(B, pl, (x, y), [(r, z + r * 0.4), (r * 0.6, z + r * 0.75)], 6, kind, 1.0, (118, 118, 118) if on else None)

def vent(B, pl, x0, y0, x1, y1, slats, z=0.0, tint=1.0, deep=0.01, e=0.009):
    """A framed vent with leaning slats, dark behind."""
    d = plain(BLACK)
    B.face(pl(rbox(x0, y0, x1, y1), z + 0.0006), d, 0.5 * tint)
    o, i = (rbox(x0 - e, y0 - e, x1 + e, y1 + e), rbox(x0, y0, x1, y1))
    m = inset(o, 0.003)
    B.band(pl(o, z), pl(m, z + 0.005), 0.9 * tint)
    B.band(pl(m, z + 0.005), pl(i, z + 0.005), tint)
    B.band(pl(i, z + 0.005), pl(i, z + 0.0006), 0.4 * tint)
    s = (y1 - y0) / slats
    for k in range(slats):
        v = y0 + s * k
        q = lambda a, h: [(x0, v + s * a), (x1, v + s * a)]
        lo, mid, hi = (pl(q(0.06, 0), z + 0.0008), pl(q(0.14, 0), z + 0.0046), pl(q(0.74, 0), z + 0.0014))
        B.face([mid[0], mid[1], hi[1], hi[0]], None, 1.05 * tint)
        B.face([lo[0], lo[1], mid[1], mid[0]], None, 0.35 * tint)

def frame(B, pl, outer, inner, steps, tint=1.0, r=0.0, ri=0.0, uv=None):
    """A bezel: outlines between outer and inner boxes at shares of the way, each (share, height, tint of the band to it)."""
    k = 3
    loops = []
    for s, h, _ in steps:
        b = [o + (i - o) * s for o, i in zip(outer, inner)]
        loops.append(pl(rbox(*b, max(r + (ri - r) * s, 0.0005), k), h))
    for a, b, st in zip(loops, loops[1:], steps[1:]):
        B.band(a, b, tint * st[2], uv)
    return loops[-1]

def keyboard(B, pl, cx, cy, wide=0.44, deep=0.148, seed=0, lit=()):
    """A whole one: its case, six rows of caps and the pad of figures at the right."""
    x0, y0 = (cx - wide / 2, cy - deep / 2)
    case = rbox(x0, y0, x0 + wide, y0 + deep, 0.008, 2)
    slab(B, pl, case, 0.013, 0.003, 0, 0.82, 0.7)
    m = 0.01
    B.face(pl(rbox(x0 + m, y0 + m, x0 + wide - m, y0 + deep - m), 0.0133), plain(BLACK), 0.8)
    u = (wide - 2 * m) / 22.6
    rowh = (deep - 2 * m) / 6.25
    z = 0.0133
    rng = np.random.default_rng(seed)
    rows = [[1, 0.5, 1, 1, 1, 1, 0.5, 1, 1, 1, 1, 0.5, 1, 1, 1, 1], [1] * 13 + [2], [1.5] + [1] * 12 + [1.5], [1.75] + [1] * 11 + [2.25],
            [2.25] + [1] * 10 + [2.75], [1.5, 1.25, 1.25, 7, 1.25, 1.25, 1.5]]
    for r, row in enumerate(rows):
        x = x0 + m
        y = y0 + deep - m - rowh * (r + 0.5 + (0.25 if r else 0))
        k = 0
        first, skip = {1: (0, 1), 2: (12, 1), 3: (24, 1), 4: (35, 1)}.get(r, (None, 0))
        for w in row:
            gap = r == 0 and w == 0.5
            if not gap:
                key(B, pl, x + w * u / 2, y, w * u - 0.0022, rowh - 0.0024, 0.0062,
                        cell(CAPS + first + k - skip if first is not None and w == 1 and (k >= skip) else DARKCAP + 1), z, 1.05)
                k += 1
            x += w * u
        x = x0 + m + 15.3 * u
        # the middle block
        for c in range(3):
            if r in (0, 1, 2) or (r == 4 and c == 1) or r == 5:
                key(B, pl, x + (c + 0.5) * u, y, u - 0.0022, rowh - 0.0024, 0.0062, cell(DARKCAP + 1), z, 1.05)
        x += 3.3 * u
        for c in range(4):
            if r:
                key(B, pl, x + (c + 0.5) * u, y, u - 0.0022, rowh - 0.0024, 0.0062,
                        cell({(1, 2): 55, (2, 0): 45, (2, 1): 46, (2, 2): 47, (2, 3): 54, (3, 0): 48, (3, 1): 49, (3, 2): 50, (4, 0): 51, (4, 1): 52,
                        (4, 2): 53, (5, 0): 56}.get((r, c), DARKCAP + 1)), z, 1.05)
            else:
                lamp(B, pl, x + (c + 0.5) * u, y, 0.0022, LAMPB if c < 2 else LAMPOFF, z)

# ---- the picture
FINE = 2

def letters(size, bold=False):
    f = ImageFont.truetype('bahnschrift.ttf', max(1, round(size * FINE)))
    f.set_variation_by_axes([600 if bold else 400, 100])
    return f

def tone(c, k=1.0):
    return tuple((int(v) for v in np.clip(np.array(c, float) * k, 0, 255)))

def soft(rng, w, h, a, d):
    s = rng.standard_normal((max(int(h / d), 2) + 2, max(int(w / a), 2) + 2)).astype(np.float32)
    return np.clip(np.asarray(Image.fromarray(s).resize((w, h), Image.BICUBIC)), -2, 2) / 2
SKY, ICE, DEEP, MID = ((62, 160, 222), (158, 222, 250), (6, 20, 38), (16, 52, 82))

def atlas():
    rng = np.random.default_rng(7)
    a = np.full((A, A), 60.0)
    x0, y0, x1, y1 = METAL
    w, h = (x1 - x0, y1 - y0)
    m = 126 + 4.5 * soft(rng, w, h, 240, 190) + 3 * soft(rng, w, h, 60, 50) + 2.0 * soft(rng, w, h, 34, 1.4) + 1.5 * rng.standard_normal((h, w))
    im = Image.new('L', (w * 2, h * 2), 0)
    d = ImageDraw.Draw(im)
    # few scratches
    for _ in range(38):
        x, y, l, t = (rng.uniform(0, w), rng.uniform(0, h), rng.uniform(8, 46), rng.normal(0, 0.3))
        d.line((x * 2, y * 2, (x + l * math.cos(t)) * 2, (y + l * math.sin(t)) * 2), fill=int(rng.uniform(30, 105)), width=1)
    m += np.asarray(im.resize((w, h), Image.BOX)).astype(float) * 0.13
    a[y0:y1, x0:x1] = m
    rgb = a[..., None] * np.array([0.93, 1.0, 1.04])
    # the chair's cloth: a fine weave; its leather
    x0, y0, x1, y1 = FABRIC
    yy, xx = np.mgrid[0:512, 0:512]
    weave = 74 + 15 * np.sin(xx * math.pi / 4) * np.sin(yy * math.pi / 4) + 5 * soft(rng, 512, 512, 90, 80) + 4 * rng.standard_normal((512, 512))
    rgb[y0:y1, x0:x1] = weave[..., None] * np.array([0.95, 1, 1.05])
    x0, y0, x1, y1 = LEATHER
    lea = 62 + 5 * soft(rng, 512, 512, 7, 7) + 4 * soft(rng, 512, 512, 120, 90) + 2 * rng.standard_normal((512, 512))
    rgb[y0:y1, x0:x1] = lea[..., None] * np.array([0.96, 1, 1.05])
    rgb[LAMP[1]:LAMP[3], LAMP[0]:LAMP[2]] = lamp_picture()
    im = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((A * FINE, A * FINE), Image.BICUBIC)
    d = ImageDraw.Draw(im)
    small(d)
    screens(im, d)
    labels(d)
    return im.resize((A, A), Image.LANCZOS)

def lamp_picture():
    """One lamp: two tubes behind a frosted cover with fine ribs, the map's own blue at its ends."""
    x0, y0, x1, y1 = LAMP
    w, h = (x1 - x0, y1 - y0)
    y, x = np.mgrid[0:h, 0:w] / np.array([h, w])[:, None, None]
    along = np.clip(np.minimum(x, 1 - x) / 0.16, 0, 1)
    along = along * along * (3 - 2 * along)
    up = np.exp(-((y - 0.5) / 0.36) ** 4)
    tubes = np.exp(-((y - 0.3) / 0.13) ** 2) + np.exp(-((y - 0.7) / 0.13) ** 2)
    k = np.clip((0.62 * up + 0.38 * tubes) * (0.3 + 0.7 * along), 0, 1)
    # the cover's ribs
    k *= 1 - 0.055 * (np.cos(x * w * 2 * math.pi / 12) > 0.72)
    # the tubes' holders
    k *= 1 - 0.1 * np.exp(-((x * 4 + 0.5) % 1 - 0.5) ** 2 / 0.0006) * (abs(x - 0.5) < 0.45)
    stops = [(0, (6, 9, 60)), (0.25, (18, 34, 170)), (0.5, (52, 88, 238)), (0.75, (136, 164, 252)), (1, (206, 218, 255))]
    s, c = (np.array([t for t, _ in stops]), np.array([v for _, v in stops], float))
    return np.dstack([np.interp(k, s, c[:, j]) for j in range(3)])

def small(d):
    k = FINE
    d.rectangle(((CX - 8) * k, 0, A * k, 1030 * k), fill=(56, 62, 68))

    def at(i):
        x, y = (CX + i % 15 * 66, CY + i // 15 * 66)
        return (x * k, y * k)
    q = 64 * k

    def cap(i, face, text='', size=26, ink=(214, 226, 234)):
        x, y = at(i)
        d.rectangle((x, y, x + q - 1, y + q - 1), fill=tone(face, 0.62))
        d.rounded_rectangle((x + 6 * k, y + 5 * k, x + q - 6 * k, y + q - 8 * k), 6 * k, fill=tone(face))
        d.rounded_rectangle((x + 9 * k, y + 7 * k, x + q - 9 * k, y + q - 13 * k), 5 * k, fill=tone(face, 1.1))
        if text:
            d.text((x + q / 2, y + q / 2 - 3 * k), text, font=letters(size), fill=ink, anchor='mm')
    for i, c in enumerate('1234567890-=QWERTYUIOP[]ASDFGHJKL;#ZXCVBNM,./789456123+*0'):
        cap(CAPS + i, (72, 78, 84), c)
    ink = (14, 34, 46)
    for (n, (face, mark)) in enumerate((((62, 168, 214), 0), ((132, 196, 220), 1), ((206, 138, 58), 2), ((44, 132, 186), 3), ((54, 150, 200), 4),
            ((60, 66, 72), 0), ((60, 66, 72), 1), ((60, 66, 72), 2), ((60, 66, 72), 3), ((60, 66, 72), 4))):
        i = LIT + n
        cap(i, face)
        x, y = at(i)
        m = q / 2
        c = ink if n < 5 else (170, 184, 193)
        y -= 2 * k
        if mark == 0:
            d.ellipse((x + m - 11 * k, y + m - 11 * k, x + m + 11 * k, y + m + 11 * k), outline=c, width=3 * k)
        if mark == 1:
            [d.line((x + m - 13 * k, y + m + t * k, x + m + 13 * k, y + m + t * k), fill=c, width=3 * k) for t in (-9, 0, 9)]
        if mark == 2:
            d.polygon([(x + m, y + m - 13 * k), (x + m + 14 * k, y + m + 10 * k), (x + m - 14 * k, y + m + 10 * k)], outline=c, width=3 * k)
        if mark == 3:
            d.line((x + m - 13 * k, y + m, x + m + 13 * k, y + m), fill=c, width=3 * k)
            d.line((x + m, y + m - 13 * k, x + m, y + m + 13 * k), fill=c, width=3 * k)
        if mark == 4:
            d.rectangle((x + m - 11 * k, y + m - 8 * k, x + m + 11 * k, y + m + 8 * k), outline=c, width=3 * k)
    cap(DARKCAP, (60, 66, 72))
    cap(DARKCAP + 1, (72, 78, 84))
    for i, c in ((STEEL, (112, 121, 128)), (DARK, (52, 58, 64)), (BLACK, (20, 23, 26)), (LAMPB, (92, 196, 240)), (LAMPW, (196, 226, 240)),
            (LAMPA, (226, 158, 72)), (LAMPOFF, (44, 52, 60)), (RUBBER, (34, 38, 42)), (GASKET, (26, 29, 33))):
        x, y = at(i)
        d.rectangle((x, y, x + q - 1, y + q - 1), fill=c)
    x, y = at(KNOB)
    w = 2 * q + 2 * k
    m = w / 2
    d.rectangle((x, y, x + w, y + q), fill=(66, 73, 79))
    # a knob from above, on two cells' width, one cell high: only its left cell is used
    m = q / 2
    d.rectangle((x, y, x + q, y + q), fill=(60, 66, 72))
    for n in range(36):
        t = n * math.pi / 18
        d.line((x + m + math.cos(t) * m * 0.84, y + m + math.sin(t) * m * 0.84, x + m + math.cos(t) * m * 0.99, y + m + math.sin(t) * m * 0.99),
                fill=(30, 33, 36), width=2 * k)
    d.ellipse((x + m * 0.2, y + m * 0.2, x + m * 1.8, y + m * 1.8), fill=(84, 92, 99))
    d.line((x + m * 0.62, y + m * 0.62, x + m * 0.32, y + m * 0.32), fill=(206, 218, 226), width=4 * k)

def screens(im, d):
    """What the little monitors show: the ship and its state, a signal, doors, cooling; and three narrow readouts."""
    k = FINE

    def T(x, y, s, size, c=ICE, a='lm', b=False):
        d.text((x * k, y * k), s, font=letters(size, b), fill=c, anchor=a)

    def L(p, c=SKY, w=1.4):
        d.line([(x * k, y * k) for x, y in p], fill=c, width=max(1, round(w * k)), joint='curve')

    def R(x0, y0, x1, y1, f=None, o=None, w=1.2):
        d.rectangle((x0 * k, y0 * k, x1 * k, y1 * k), fill=f, outline=o, width=max(1, round(w * k)))
    for (n, (x0, y0, x1, y1)) in enumerate(SMALL):
        R(x0, y0, x1, y1, DEEP)
        for g in range(1, 16):
            L([(x0 + g * 30, y0), (x0 + g * 30, y1)], (9, 29, 52), 0.8)
        for g in range(1, 12):
            L([(x0, y0 + g * 30), (x1, y0 + g * 30)], (9, 29, 52), 0.8)
        R(x0 + 12, y0 + 12, x1 - 12, y0 + 44, (18, 62, 98))
        T(x0 + 24, y0 + 28.5, ('SHIP STATUS', 'SIGNAL', 'LOCKS', 'COOLING')[n], 21, ICE, 'lm', True)
        T(x1 - 24, y0 + 28.5, ('0732', 'CH 2', '6 / 8', 'LOOP A')[n], 19, SKY, 'rm')
        R(x0 + 12, y0 + 12, x1 - 12, y1 - 12, None, SKY, 1.4)
    x0, y0, x1, y1 = SMALL[0]
    cx, cy = (x0 + 170, y0 + 178)
    hull = [(-138, 0), (-70, -20), (40, -44), (118, -50), (128, -30), (128, 30), (118, 50), (40, 44), (-70, 20)]
    L([(cx + a, cy + b) for a, b in hull + hull[:1]], ICE, 2.4)
    L([(cx - 128, cy), (cx + 126, cy)], SKY, 1)
    inner = [(-40, -14), (44, -24), (96, -26), (96, 26), (44, 24), (-40, 14)]
    L([(cx + a, cy + b) for a, b in inner + inner[:1]], SKY, 1.6)
    for a in (0, 44, 70):
        L([(cx + a, cy - 22), (cx + a, cy + 22)], SKY, 1.2)
    R(cx + 72, cy - 18, cx + 94, cy + 18, (62, 160, 222))
    d.ellipse(((cx + 14) * k, (cy - 8) * k, (cx + 30) * k, (cy + 8) * k), outline=ICE, width=2 * k)
    for (i, (w, v)) in enumerate((('BAY', 0.9), ('FUEL', 0.72), ('POWER', 0.84), ('LINK', 0.46))):
        y = y0 + 78 + i * 49
        T(x0 + 342, y, w, 17, SKY)
        R(x0 + 342, y + 13, x1 - 24, y + 24, MID)
        R(x0 + 342, y + 13, x0 + 342 + (x1 - 24 - x0 - 342) * v, y + 24, SKY if v > 0.5 else (206, 138, 58))
    L([(x0 + 326, y0 + 58), (x0 + 326, y1 - 26)], (24, 80, 122), 1.2)
    for (i, (a, b)) in enumerate((('HEADING', '274'), ('DRAUGHT', '2.1 M'), ('SEA', '3'))):
        x = x0 + 26 + i * 102
        T(x, y1 - 68, a, 14.5, SKY)
        T(x, y1 - 42, b, 25, ICE, 'lm', True)
    x0, y0, x1, y1 = SMALL[1]
    rng = np.random.default_rng(4)
    t = np.linspace(0, 1, 300)
    for row, c, hi, f in ((116, ICE, 44, 60), (196, SKY, 26, 110)):
        L([(x0 + 24, y0 + row), (x1 - 24, y0 + row)], (24, 80, 122), 1)
        wv = np.sin(t * f) * np.exp(-((t - 0.36) / 0.12) ** 2) + 0.55 * np.sin(t * f * 1.7) * np.exp(-((t - 0.74) / 0.07) **
                2) + 0.05 * rng.standard_normal(300)
        L([(x0 + 24 + a * (x1 - x0 - 48), y0 + row - hi * b) for a, b in zip(t, wv)], c, 2)
    for i in range(44):
        v = 0.12 + 0.8 * abs(math.sin(i * 0.37) * math.exp(-((i - 17) / 13) ** 2)) + 0.08 * rng.random()
        x = x0 + 24 + i * 9.9
        R(x, y1 - 26 - 74 * v, x + 6.6, y1 - 26, SKY if v < 0.7 else ICE)
    # doors of a level, shut and open
    x0, y0, x1, y1 = SMALL[2]
    for i in range(8):
        a, b = (x0 + 24 + i % 4 * 110, y0 + 66 + i // 4 * 104)
        shut = i not in (2, 5)
        c = SKY if shut else (206, 138, 58)
        R(a, b, a + 100, b + 92, (8, 30, 54), c, 1.4)
        T(a + 50, b + 20, 'B%d' % (i + 1), 19, ICE, 'mm', True)
        for s_ in (-1, 1):
            d_ = 1 if shut else 16
            R(a + 50 + s_ * d_ - (22 if s_ < 0 else 0), b + 36, a + 50 + s_ * d_ + (22 if s_ > 0 else 0), b + 68, MID, c)
        T(a + 50, b + 80, 'SHUT' if shut else 'OPEN', 13, c, 'mm')
    R(x0 + 24, y1 - 66, x1 - 24, y1 - 28, (12, 42, 70))
    T(x0 + 38, y1 - 46.5, 'DECK 3', 19, SKY)
    T(x1 - 38, y1 - 46.5, 'WATCH 2', 19, ICE, 'rm')
    # a pump's round
    x0, y0, x1, y1 = SMALL[3]
    L([(x0 + 60, y0 + 100), (x0 + 250, y0 + 100), (x0 + 250, y0 + 230), (x0 + 60, y0 + 230), (x0 + 60, y0 + 100)], SKY, 3)
    for cx, cy, w in ((x0 + 60, y0 + 165, 'P1'), (x0 + 250, y0 + 165, 'P2')):
        d.ellipse(((cx - 27) * k, (cy - 27) * k, (cx + 27) * k, (cy + 27) * k), fill=DEEP, outline=ICE, width=3 * k)
        T(cx, cy, w, 20, ICE, 'mm', True)
    for cy, w in ((y0 + 100, 'TANK'), (y0 + 230, 'CORE')):
        R(x0 + 112, cy - 20, x0 + 198, cy + 20, MID, ICE, 2)
        T(x0 + 155, cy, w, 18, ICE, 'mm')
    for i, (w, v) in enumerate((('IN', '18.2'), ('OUT', '41.6'), ('BAR', '3.4'))):
        T(x0 + 306, y0 + 84 + i * 62, w, 17, SKY)
        T(x1 - 26, y0 + 86 + i * 62, v, 30, ICE, 'rm', True)
        L([(x0 + 306, y0 + 112 + i * 62), (x1 - 26, y0 + 112 + i * 62)], (24, 80, 122), 1.2)
    for i in range(39):
        v = 0.45 + 0.25 * math.sin(i * 0.33) + 0.12 * math.sin(i * 1.3)
        R(x0 + 26 + i * 11, y1 - 28 - 56 * v, x0 + 33 + i * 11, y1 - 28, SKY)
    for (n, (x0, y0, x1, y1)) in enumerate(STRIPS):
        R(x0, y0, x1, y1, DEEP)
        if n == 0:
            T(x0 + 16, y0 + 32, 'D0732', 30, ICE, 'lm', True)
            T(x1 - 16, y0 + 32, 'SAFE', 24, SKY, 'rm')
            for i in range(20):
                R(x0 + 16 + i * 14.6, y0 + 62, x0 + 26 + i * 14.6, y0 + 82, SKY if i < 13 else MID)
        if n == 1:
            for i in range(24):
                v = 0.25 + 0.6 * abs(math.sin(i * 0.5 + 1))
                R(x0 + 14 + i * 12.3, y1 - 12 - 74 * v, x0 + 22 + i * 12.3, y1 - 12, SKY if i % 7 else ICE)
        if n == 2:
            for (i, (a, b)) in enumerate((('AZ', '118.4'), ('EL', '032.7'))):
                T(x0 + 18, y0 + 30 + i * 42, a, 24, SKY)
                T(x0 + 150, y0 + 30 + i * 42, b, 30, ICE, 'rm', True)
            cx, cy = (x1 - 62, (y0 + y1) / 2)
            d.ellipse(((cx - 38) * k, (cy - 38) * k, (cx + 38) * k, (cy + 38) * k), outline=SKY, width=2 * k)
            L([(cx, cy), (cx + 25, cy - 26)], ICE, 2.6)
            L([(cx - 44, cy), (cx + 44, cy)], (24, 80, 122), 1)
WORDS = ['GRID', 'TRACK', 'LINK', 'LAMP', 'RANGE', 'GAIN', 'SCAN', 'HOLD', 'SAFE', 'ARM', 'BAY 1', 'BAY 2', 'PUMP', 'AUX', 'MAIN', 'TEST',
        'STATION 1', 'STATION 2', 'STATION 3', 'STATION 4', 'STATION 5', '0732-A', '0732-B', '0732-C', '0732-D']

def label_box(i):
    x, y = (LABELS[0] + i % 6 * 164, LABELS[1] + i // 6 * 42)
    return (x, y, x + 160, y + 40)

def labels(d):
    k = FINE
    x0, y0, x1, y1 = LABELS
    d.rectangle((x0 * k, y0 * k, x1 * k, (y0 + 42 * 5) * k), fill=(74, 81, 88))
    for i, w in enumerate(WORDS):
        a, b, c, e = label_box(i)
        d.text(((a + c) / 2 * k, (b + e) / 2 * k), w, font=letters(27), fill=(206, 219, 228), anchor='mm')

def label(B, pl, i, x, y, h, z=0.0004, tint=1.0):
    w = h * 4
    r = (x - w / 2, y - h / 2, x + w / 2, y + h / 2)
    B.face(pl(rbox(*r), z), picture(label_box(i), pl, r), tint)
if __name__ == '__main__':
    atlas().save('out/atlas.png')
