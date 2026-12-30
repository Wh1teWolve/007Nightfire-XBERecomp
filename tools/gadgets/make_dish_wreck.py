"""Makes the destroyed satellite dish of a Bomb Defusal site: src/data/dish_wreck.pcg, which the build copies beside the exe
into models/.

    python tools/gadgets/make_dish_wreck.py [--out FOLDER] [--picture PNG]

Shape and picture are our own, made here from nothing but the size of the dish it stands in for: a block 1.66 m square and
0.51 m high, a bowl of 0.88 m that looks to -x. The game's axes, in metres: y up from the ground, the origin in the middle
of the block's underside. The block is a set of convex solids broken along the planes of a power diagram; the bowl and the
other plates are sheets with two sides. Soot and hollows are painted into the picture, the light is baked (baked_light.py).
"""
import argparse
import os

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")      # its own threads and those of baked_light.py do not go together

import numpy as np  # noqa: E402
from PIL import Image

import fine_dxt1
import make_grapple_gun as tool
import make_weapons as weapons

SIDE = 1024
TRIANGLES = 3000
CONCRETE, BROKEN, FRONT, BACK, STEEL, ROD = range(6)
R, DEEP, HUB = .88, .30, .27        # the bowl's
rng = np.random.default_rng(7)
UP = np.array([0., 1, 0])


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def turn(axis, degrees):
    x, y, z = unit(axis)
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + s * k + (1 - c) * k @ k


# ---- noise ----

def scatter(i, salt=0):
    """A number from 0 to 1 for each place of a lattice."""
    i = i.astype(np.int64).astype(np.uint64)
    h = (i[..., 0] * 374761393 + i[..., 1] * 668265263 + i[..., 2] * 2147483629 + salt * 1274126177) & 0xFFFFFFFF
    h = ((h ^ h >> 13) * 1274126177) & 0xFFFFFFFF
    h = ((h ^ h >> 16) * 2246822519) & 0xFFFFFFFF
    return (h ^ h >> 15) / 0xFFFFFFFF


def noise(p, size, salt=0):
    q = np.asarray(p, float) / size + 100
    i = np.floor(q)
    f = q - i
    f = f * f * (3 - 2 * f)
    out = 0
    for k in range(8):
        o = np.array([k & 1, k >> 1 & 1, k >> 2])
        out = out + scatter(i + o, salt) * np.prod(np.where(o, f, 1 - f), -1)
    return out


def rough(p, size, salt=0, steps=4):
    """Noise of several sizes, 0 to 1 about a half."""
    return sum(noise(p, size / 2 ** k, salt + k) / 2 ** k for k in range(steps)) / (2 - 2 ** (1 - steps))


def cells(p, size, salt=0):
    """How far each point is from the border between two cells: thin lines where it is near 0."""
    q = np.asarray(p, float) / size + 100
    i = np.floor(q)
    near = np.full((2, len(q)), 9.)
    for k in range(27):
        c = i + np.array([k % 3, k // 3 % 3, k // 9]) - 1
        d = np.linalg.norm(c + np.stack([scatter(c, salt + s) for s in (0, 1, 2)], -1) - q, axis=1)
        near[1] = np.minimum(near[1], np.maximum(near[0], d))
        near[0] = np.minimum(near[0], d)
    return (near[1] - near[0]) * size


def wild(p, size, salt=0):
    return np.stack([rough(p, size, salt + 10 * k, 3) for k in range(3)], -1) * 2 - 1


# ---- what the shape is gathered in ----

class Patches:
    """Triangles in patches, each with a flat place of its own in the picture."""
    def __init__(self):
        self.all = []

    def add(self, p, n, flat, kind, rest=None, edge=None, dense=1.):
        """p, n: (triangles, 3, 3). flat: the picture's (triangles, 3, 2) in metres. rest: where its paint is taken from."""
        p, n = np.asarray(p, float), np.asarray(n, float)
        if not len(p):
            return
        self.all.append(dict(p=p, n=n, flat=np.asarray(flat, float), kind=kind, rest=p if rest is None else np.asarray(rest, float),
                             edge=np.zeros(p.shape[:2]) if edge is None else np.asarray(edge, float), dense=dense))


def smooth_normals(p, tris):
    n = np.zeros_like(p)
    f = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
    for k in range(3):
        np.add.at(n, tris[:, k], f)
    return unit(n)


def sheet(out, p, tris, flat, kinds, thick, rest, edge=None, dense=(1, 1), rim=True, hard=False):
    """A plate with two sides and, where it ends, its thickness. tris face along the first side."""
    n = smooth_normals(p, tris)
    borders = {}
    for t in tris:
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            borders[(a, b)] = borders.get((a, b), 0) + 1
    ends = np.array([k for k in borders if k[::-1] not in borders]).reshape(-1, 2)
    torn = np.zeros(len(p))
    torn[ends.ravel()] = 1
    torn = torn if edge is None else np.maximum(edge, 0) * torn
    other = p - n * thick
    side = np.repeat(unit(np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]]))[:, None], 3, 1) if hard else n[tris]
    out.add(p[tris], side, flat[tris], kinds[0], rest[tris], torn[tris], dense[0])
    back = tris[:, ::-1]
    out.add(other[back], -n[back], (flat * (-1, 1))[back], kinds[1], rest[back], torn[back], dense[1])
    if rim and len(ends):
        a, b = ends.T
        q = np.concatenate([np.stack([p[b], p[a], other[a]], 1), np.stack([p[b], other[a], other[b]], 1)])
        m = np.repeat(unit(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]))[:, None], 3, 1)
        i = np.concatenate([np.stack([b, a, a], 1), np.stack([b, a, b], 1)])
        out.all.append(dict(p=q, n=m, like=len(out.all) - 2, flat=flat[i], kind=kinds[0], rest=rest[i], edge=np.ones(q.shape[:2]), dense=1))


def curve(points, n=5):
    p = [np.array(v, float) for v in points]
    p = [2 * p[0] - p[1]] + p + [2 * p[-1] - p[-2]]
    out = []
    for i in range(1, len(p) - 2):
        a, b, d, e = p[i - 1:i + 3]
        for t in np.arange(n) / n:
            out.append(.5 * ((2 * b) + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t * t + (3 * b - a - 3 * d + e) * t ** 3))
    return np.array(out + [p[-2]])


PLAIN = []      # how far a bar may leave its line and how many sides it has, while a plain model is built (low_poly.py)


def bar(out, way, section, kind, dense=1., torn=(0, 1), level=UP, flat_sides=False, tip=1.):
    if not PLAIN:
        return fine_bar(out, way, section, kind, dense, torn, level, flat_sides, tip)
    import low_poly
    off, sides = PLAIN[0]
    if len(section) > sides:
        section = round_section(np.linalg.norm(section, axis=1).max() * 1.08, sides)
    at = len(out.all)
    fine_bar(out, low_poly.straight(way, off), section, kind, dense, torn, level, flat_sides, tip)
    for q in out.all[at:]:
        q["bar"] = True


def fine_bar(out, way, section, kind, dense=1., torn=(0, 1), level=UP, flat_sides=False, tip=1.):
    """A section, (n, 2) and anticlockwise, along a way. torn: which of its ends are broken."""
    way, section = np.asarray(way, float), np.asarray(section, float)
    along = unit(np.gradient(way, axis=0))
    a = np.zeros_like(way)
    a[0] = unit(np.cross(level, along[0]) if abs(np.dot(level, along[0])) < .95 else np.cross((0, 0, 1.), along[0]))
    for i in range(1, len(way)):
        a[i] = unit(a[i - 1] - along[i] * np.dot(a[i - 1], along[i]))
    b = np.cross(along, a)
    size = np.ones(len(way))
    size[-1] = tip
    q = way[:, None] + (section[None, :, :1] * a[:, None] + section[None, :, 1:] * b[:, None]) * size[:, None, None]
    m = len(section)
    radius = np.linalg.norm(section, axis=1).max()
    at = np.r_[0, np.linalg.norm(np.diff(way, axis=0), axis=1).cumsum()]
    ring = np.r_[0, np.linalg.norm(np.diff(np.r_[section, section[:1]], axis=0), axis=1).cumsum()]
    p, n, f, e = [], [], [], []
    middle = way[:, None]
    out_of = unit(q - middle)
    ends = np.zeros(len(way))
    if 0 in torn:
        ends = np.maximum(ends, 1 - at / (radius * 1.5))
    if 1 in torn:
        ends = np.maximum(ends, 1 - (at[-1] - at) / (radius * 1.5))
    ends = np.clip(ends, 0, 1)
    for i in range(len(way) - 1):
        for j in range(m):
            k = (j + 1) % m
            for t in ((i, j, 0), (i, k, 1), (i + 1, k, 1)), ((i, j, 0), (i + 1, k, 1), (i + 1, j, 0)):
                p.append([q[u, v] for u, v, _ in t])
                if flat_sides:
                    n.append([unit(np.cross(p[-1][1] - p[-1][0], p[-1][2] - p[-1][0]))] * 3)
                else:
                    n.append([out_of[u, v] for u, v, _ in t])
                f.append([(at[u], ring[j + w]) for u, _, w in t])
                e.append([ends[u] for u, _, _ in t])
    out.add(p, n, f, kind, edge=e, dense=dense)
    if radius > .008:
        for i, s in ((0, -1), (len(way) - 1, 1)):
            fan = [(0, j, j + 1)[::s] for j in range(1, m - 1)]
            out.add([q[i, list(t)] for t in fan], [[along[i] * s] * 3] * len(fan), [section[list(t)] * (s, 1) for t in fan], kind, edge=np.ones((len(fan), 3)), dense=dense)


def round_section(radius, sides):
    t = np.arange(sides) * 2 * np.pi / sides
    return np.c_[np.cos(t), np.sin(t)] * radius


def box_section(w, h):
    return np.array([(-w, -h), (w, -h), (w, h), (-w, h)])


# ---- the block ----

class Solid:
    """Convex: its faces are (points, normal, whether it is where it broke: 1 along a crack, 2 in the open)."""
    def __init__(self, faces):
        self.faces = faces

    @staticmethod
    def prism(low, high, y0, y1):
        """Between two outlines of as many corners, anticlockwise as seen from above."""
        low, high = (np.array([(x, y, z) for x, z in o], float) for o, y in ((low, y0), (high, y1)))
        faces = [high, low[::-1]] + [np.array([low[i], low[(i + 1) % len(low)], high[(i + 1) % len(low)], high[i]]) for i in range(len(low))]
        middle = np.concatenate(faces).mean(0)
        out = []
        for f in faces:
            n = unit(np.cross(f[1] - f[0], f[2] - f[0]))
            if np.dot(n, f.mean(0) - middle) < 0:
                f, n = f[::-1], -n
            out.append((f, n, False))
        return Solid(out)

    def cut(self, n, d, broken_as=True):
        """What lies on the side where n . x < d, None for nothing."""
        n, d = np.asarray(n, float) / np.linalg.norm(n), d / np.linalg.norm(n)
        out, rim = [], []
        for f, m, broken in self.faces:
            s = f @ n - d
            if (s <= 1e-7).all():
                out.append((f, m, broken))
                continue
            keep = []
            for i in range(len(f)):
                j = (i + 1) % len(f)
                if s[i] <= 0:
                    keep.append(f[i])
                if (s[i] <= 0) != (s[j] <= 0):
                    q = f[i] + (f[j] - f[i]) * s[i] / (s[i] - s[j])
                    keep.append(q)
                    rim.append(q)
            if len(keep) > 2:
                out.append((np.array(keep), m, broken))
        if not out:
            return None
        if len(rim) > 2:
            rim = np.array(rim)
            a = unit(np.cross(n, (.31, .52, .79)))
            b = np.cross(n, a)
            v = rim - rim.mean(0)
            rim = rim[np.argsort(np.arctan2(v @ b, v @ a))]
            rim = rim[np.linalg.norm(rim - np.roll(rim, 1, 0), axis=1) > 1e-5]
            if len(rim) > 2:
                out.append((rim, n, broken_as))
        return Solid(out)

    def holds(self, p):
        return all((np.dot(p - f[0], n) < -1e-6) for f, n, _ in self.faces)


def ears(p, n):
    """The triangles of a flat outline."""
    a = unit(np.cross(n, (.31, .52, .79)))
    q = np.c_[p @ a, p @ np.cross(n, a)]
    area = lambda i, j, k: (q[j, 0] - q[i, 0]) * (q[k, 1] - q[i, 1]) - (q[j, 1] - q[i, 1]) * (q[k, 0] - q[i, 0])
    left, out = list(range(len(p))), []
    while len(left) > 3:
        best, at = -1, None
        for x in range(len(left)):
            i, j, k = left[x - 1], left[x], left[(x + 1) % len(left)]
            s = area(i, j, k)
            if s <= 1e-9 or any(min(area(i, j, m), area(j, k, m), area(k, i, m)) >= 0 for m in left if m not in (i, j, k)):
                continue
            lengths = sum(((q[u] - q[v]) ** 2).sum() for u, v in ((i, j), (j, k), (k, i)))
            if s / lengths > best:
                best, at = s / lengths, x
        if at is None:
            at = min(range(len(left)), key=lambda x: abs(area(left[x - 1], left[x], left[(x + 1) % len(left)])))
        i, j, k = left[at - 1], left[at], left[(at + 1) % len(left)]
        if area(i, j, k) > 1e-9:
            out.append((i, j, k))
        left.pop(at)
    return np.array(out + [tuple(left)])


def split_edges(f, on, step):
    """The outline with more points where on says so of an edge's two ends."""
    out, marks = [], []
    for i in range(len(f)):
        a, b = f[i], f[(i + 1) % len(f)]
        many = max(1, int(np.ceil(np.linalg.norm(b - a) / step))) if on(a, b) else 1
        out += [a + (b - a) * k / many for k in range(many)]
    return np.array(out)


def lay(out, solid, others=(), place=None, step=.10, jag=.030, dense=1., deep=1.):
    """A solid, its broken faces rough and their edges jagged; place then moves it. Whole faces inside the others are left out."""
    place = place or (lambda p: p)
    key = lambda v: tuple(np.round(v, 4))
    planes = {}
    lines = [[(f[i], f[(i + 1) % len(f)]) for i in range(len(f))] for f, _, broken in solid.faces if broken]
    lines = {frozenset((key(a), key(b))) for l in lines for a, b in l}
    rough_edge = lambda a, b: frozenset((key(a), key(b))) in lines
    outlines = [split_edges(f, rough_edge, step) for f, _, _ in solid.faces]
    for q, (_, n, broken) in zip(outlines, solid.faces):
        for v in q:
            planes.setdefault(key(v), []).append((n, broken))

    def moved(v):
        its = planes.get(key(v), [])
        if not any(b for _, b in its):
            return v
        d = wild(v[None], .16, 3)[0] * jag * 1.6
        basis = []
        for n, broken in its:
            if not broken:
                m = n - sum(np.dot(n, b) * b for b in basis)
                if np.linalg.norm(m) > .05:
                    basis.append(unit(m))
        for b in basis:
            d = d - np.dot(d, b) * b
        return v + d

    for q, (f, n, broken) in zip(outlines, solid.faces):
        middle = f.mean(0)
        whole = not broken and not any(b for v in f for _, b in planes[key(v)])
        if whole and any(all(o.holds(v + (middle - v) * .02 + n * .004) for v in f) for o in others) or (n[1] < -.9 and middle[1] < .01 and place(middle)[1] < .03):
            continue
        rest = q
        q = np.array([moved(v) for v in q])
        if broken == 2 and len(q) > 5:
            inner = middle + (rest - middle) * .52
            inner = inner[::2]
            inner = inner + n * (rough(inner, .14, 40)[:, None] * 2 - 1.05) * jag * 1.5
            heart = middle + n * (noise(middle[None], .1, 44)[0] - .6) * jag * 2
            p = np.concatenate([q, inner, heart[None]])
            many, few = len(q), len(inner)
            tris = []
            for i in range(many):
                j, a, b = (i + 1) % many, i // 2, (i + 1) // 2 % few
                if i % 2 == 0 and not (i == many - 1):
                    tris.append((i, j, many + a))
                else:
                    tris += [(i, j, many + b), (i, many + b, many + a)] if a != b else [(i, j, many + a), (j, many, many + a)]
            tris += [(many + i, many + (i + 1) % few, many + few) for i in range(few)]
            tris = np.array(tris)
        else:
            p, tris = q, ears(q, n)
        w = place(p)
        t = w[tris]
        c = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        good = np.linalg.norm(c, axis=1) > 1e-8
        t, c, tris = t[good], c[good], tris[good]
        m = np.repeat(unit(c)[:, None], 3, 1)
        a = unit(np.cross(n, UP)) if abs(n[1]) < .95 else np.array([1., 0, 0])
        b = np.cross(n, a)
        up = np.concatenate([np.zeros(len(q)), np.ones(len(p) - len(q))])
        near = np.array([any(x for _, x in planes.get(key(v), [])) for v in rest] + [False] * (len(p) - len(q)), float)
        out.add(t, m, np.stack([p @ a, p @ b], -1)[tris], BROKEN if broken else CONCRETE, p[tris], (up if broken else near)[tris], dense * (deep if broken == 1 else 1))


def block_solids():
    s = []
    core, top = .695, .83
    square = lambda h: [(-h, -h), (h, -h), (h, h), (-h, h)]
    s.append(Solid.prism(square(core), square(core), 0, .38))
    s.append(Solid.prism(square(top), square(top), .375, .44))
    s.append(Solid.prism(square(top - .01), square(.70), .44, .51))
    for x in (-1, 1):
        for z in (-1, 1):
            for y0, y1, o in ((0, .185, 0), (.20, .375, .012)):
                a, b, c = .46, .80 - o, .10
                outline = [(a, a), (b, a), (b + .03, a + .06), (b + .03, b - c), (b - c, b + .03), (a + .06, b + .03), (a, b)]
                s.append(Solid.prism([(x * u, z * v) for u, v in outline], [(x * u, z * v) for u, v in outline], y0, y1))
    return s


# where the block parts: a place, how far its piece reaches, and how the piece then moves (None: it is gone)
PIECES = [
    ((-.42, .22, -.38), .00, ((-.012, 0, -.008), (0, 0, 1), 1.2)),
    ((.38, .22, -.46), .00, ((.022, 0, -.022), (1, 0, .4), -2.2)),
    ((-.34, .20, .44), .00, ((-.022, 0, .026), (1, .8, 0), 2.6)),
    ((.30, .10, .22), .00, ((.006, -.004, .006), (1, 0, 0), .8)),
    ((.72, .34, .70), .02, None),
    ((.80, .12, .30), -.12, ((.030, 0, .012), (0, 1, .4), -4)),
    ((.36, .16, .80), -.10, ((.016, 0, .040), (.5, 1, 0), 5)),
    ((.10, .50, -.86), -.20, None),
    ((-.86, .52, .78), -.13, None),
    ((.88, .52, -.38), -.24, None),
]


def block(out):
    solids = block_solids()
    gone = []
    for i, (at, reach, move) in enumerate(PIECES):
        at = np.array(at)
        its = []
        for s in solids:
            for j, (to, its_reach, _) in enumerate(PIECES):
                if j == i or s is None:
                    continue
                to = np.array(to)
                s = s.cut(2 * (to - at), to @ to - at @ at + reach - its_reach, 1 if PIECES[j][2] else 2)
            if s:
                its.append(s)
        if move is None:
            gone.append(its)
            continue
        by, axis, angle = move
        t, pivot = turn(axis, angle), np.array([at[0], 0, at[2]])
        for s in its:
            lay(out, s, [o for o in its if o is not s], lambda p: np.maximum((p - pivot) @ t.T + pivot + by, (-9, -.012, -9)), .20, deep=.4)
    return gone


def rest_on_ground(solids, t, x, z, sink=.015):
    p = np.concatenate([f for s in solids for f, _, _ in s.faces])
    middle = p.mean(0)
    low = ((p - middle) @ t.T)[:, 1].min()
    return lambda q: (np.asarray(q) - middle) @ t.T + (x, -low - sink, z)


def rubble(out, gone):
    # the corner that broke off, in two, beside its place
    big = gone[0]
    a = [s.cut((1, .3, -1), .12, 2) for s in big]
    b = [s.cut((-1, -.3, 1), -.12, 2) for s in big]
    for its, t, x, z in ((a, turn((1, 0, .5), 62) @ turn(UP, 35), .94, .50), (b, turn((.3, .2, 1), -58) @ turn(UP, 200), .50, .92)):
        its = [s for s in its if s]
        place = rest_on_ground(its, t, x, z)
        for s in its:
            lay(out, s, [o for o in its if o is not s], place, .20, .024, .8)
    # small ones
    for k, (x, z, size, y) in enumerate(((1.02, .88, .075, 0), (.84, 1.08, .05, 0), (.25, 1.08, .06, 0), (1.13, .12, .055, 0), (-.28, -1.02, .06, 0),
                                         (.18, -1.08, .085, 0), (.42, -.99, .045, 0), (-1.02, .84, .07, 0), (-.72, 1.10, .045, 0), (.52, .40, .05, .50), 
                                         (.30, -.60, .04, .50), (.85, .78, .055, 0), (.74, .92, .04, 0))):
        square = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
        s = Solid.prism(np.array(square) * size, np.array(square) * size * rng.uniform(.7, 1), -size * .7, size * .7)
        for _ in range(4):
            c = s.cut(unit(rng.normal(size=3)), size * rng.uniform(.55, .85))
            s = c or s
        s = Solid([(f, n, 1) for f, n, _ in s.faces])
        place = rest_on_ground([s], turn(rng.normal(size=3), rng.uniform(0, 180)), x, z, .006)
        lay(out, s, (), lambda p, place=place, y=y: place(p) + (0, y, 0), 9, .008, .7)
    # the iron in the concrete, bare where the corner was
    for way in ([(.40, .10, .52), (.60, .11, .60), (.78, .13, .66), (.92, .20, .70), (.97, .30, .69)],
                [(.42, .27, .60), (.58, .28, .68), (.72, .27, .80), (.79, .20, .93), (.80, .10, 1.0)],
                [(.52, .30, .36), (.68, .31, .50), (.86, .33, .54), (.98, .42, .50), (1.0, .53, .44)],
                [(.50, .43, .40), (.64, .44, .56), (.75, .47, .68), (.78, .56, .76), (.74, .66, .80)],
                [(.38, .42, .58), (.44, .43, .74), (.48, .47, .88), (.55, .56, .95)],
                [(.02, .42, -.62), (.06, .43, -.78), (.10, .46, -.88), (.18, .52, -.93)]):
        bar(out, curve(way, 2), round_section(.0115, 4), ROD, .7)


# ---- the bowl ----

LOOKS = unit((-.48, .40, .78))
ACROSS = unit(np.cross(LOOKS, UP))
RISES = np.cross(ACROSS, LOOKS)
MIDDLE = np.array([-.36, 1.12, .56])
SPIN = np.radians(14)


def bowl_rest(r, a):
    """In the bowl's own axes: across, up, and where it looks. a: from its top, towards +across."""
    r, a = np.asarray(r, float), np.asarray(a, float)
    z = -DEEP * (1 - np.clip((r - HUB * .8) / (R - HUB * .8), 0, None) ** 1.7)
    return np.stack([r * np.sin(a), r * np.cos(a), z], -1)


def fold(q, way, far, degrees, soft=.05):
    """What lies past a line across the bowl bends about it, forwards for more than 0."""
    way = np.array([np.sin(np.radians(way)), np.cos(np.radians(way)), 0])
    d = q @ way - far
    past = np.clip(d / soft, 0, 1)
    c, s = np.cos(np.radians(degrees) * past), np.sin(np.radians(degrees) * past)
    line = q - way * d[..., None]
    d = np.where(d > 0, d, 0) + np.minimum(d, 0)
    bent = line + way * (d * c)[..., None] + np.array([0, 0, 1.]) * (d * s)[..., None]
    return np.where((d > 0)[..., None], bent, q)


GAP = np.radians(-50)           # the middle of what the blast tore out, from the top
def left_of(q):
    """More than 0 where the bowl is still there; q in its own axes."""
    r, a = np.hypot(q[..., 0], q[..., 1]), np.arctan2(q[..., 0], q[..., 1])
    off = np.abs((a - GAP + np.pi) % (2 * np.pi) - np.pi)
    flat = q * (1, 1, 0)
    ragged = (rough(flat, .30, 60, 3) - .5) * .42
    out = np.maximum(off - .50 - .22 * (R - r), .36 - r) + ragged * .8
    for x, y, size in ((-.40, -.30, .10), (.40, .22, .07), (.12, -.62, .085), (.16, .60, .05)):
        out = np.minimum(out, np.hypot(q[..., 0] - x, q[..., 1] - y) - size - ragged * .22)
    for way, wide, deep in ((-112, .10, .17), (158, .13, .24)):      # bites out of the rim
        off = np.abs((a - np.radians(way) + np.pi) % (2 * np.pi) - np.pi) * r
        out = np.minimum(out, np.maximum(off - wide * np.clip((r - (R - deep)) / deep, 0, 1), (R - deep) - r) + ragged * .06)
    return out


def bend_bowl(q):
    q = np.array(q, float)
    r = np.hypot(q[..., 0], q[..., 1])
    live = left_of(q)
    q = q + np.array([0, 0, 1.]) * ((rough(q * (1, 1, 0), .42, 70, 3) - .5) * .30 * (r / R) ** 1.5)[..., None]
    curl = np.clip(1 - live / .20, 0, 1) ** 2 * np.clip(r / R, 0, 1)
    q = q + np.array([0, 0, 1.]) * (curl * (noise(q * (1, 1, 0), .20, 80) * 1.7 - 1.05) * .20)[..., None]
    q = fold(q, 196, .60, 44)
    q = fold(q, -78, .68, -24)
    q = fold(q, 118, .62, 16)
    q = fold(q, -14, .72, 22)
    return q


def in_place(q):
    c, s = np.cos(SPIN), np.sin(SPIN)
    x, y = q[..., 0] * c - q[..., 1] * s, q[..., 0] * s + q[..., 1] * c
    return MIDDLE + x[..., None] * ACROSS + y[..., None] * RISES + q[..., 2:] * LOOKS


def grid(rows, columns, closed):
    tris = []
    many = columns if closed else columns + 1
    for i in range(rows):
        for j in range(columns):
            a, b, c, d = i * many + j, i * many + (j + 1) % many, (i + 1) * many + (j + 1) % many, (i + 1) * many + j
            tris += [(a, b, c), (a, c, d)] if (i + j) % 2 else [(a, b, d), (b, c, d)]
    return np.array(tris)


def facing(p, tris, way):
    t = p[tris]
    return tris if (np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]) @ way).sum() > 0 else tris[:, ::-1]


def bowl(out):
    rings = np.array([.0, .13, HUB, .36, .45, .54, .63, .72, .805, R])
    many = 34
    a = np.arange(many) * 2 * np.pi / many
    r, a = np.meshgrid(rings, a, indexing="ij")
    shake = rng.uniform(-1, 1, (2,) + r.shape) * ((r > .3) & (r < R - .01))
    r, a = r + shake[0] * .028, a + shake[1] * .05
    rest = bowl_rest(r, a).reshape(-1, 3)
    tris = grid(len(rings) - 1, many, True)
    t = rest[tris]
    live = left_of(t).min(1) * .5 + left_of(t.mean(1)) * .5 > 0
    live &= np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) > 1e-6
    tris = tris[live]
    used = np.unique(tris)
    again = np.full(len(rest), -1)
    again[used] = np.arange(len(used))
    rest, tris = rest[used], again[tris]
    p = in_place(bend_bowl(rest))
    tris = facing(p, tris, LOOKS)
    r = np.hypot(rest[:, 0], rest[:, 1])
    sheet(out, p, tris, rest[:, :2], (FRONT, BACK), .012, rest, np.where(r > R - .02, .45, 1), (1.40, .95))

    # the rolled rim, and what still hangs of it over the gap
    degrees = np.arange(0, 361, 9)
    ways, way = [], []
    for d in degrees:
        q = bowl_rest(R, np.radians(d))
        off = abs((np.radians(d) - GAP + np.pi) % (2 * np.pi) - np.pi)
        if left_of(q) > -.02:
            way.append(in_place(bend_bowl(q)))
        elif way:
            ways.append(way)
            way = []
    if way:
        ways[0] = way[:-1] + ways[0]
    for w in ways:
        if len(w) > 2:
            bar(out, np.array(w), round_section(.021, 4), STEEL, .7)
    end = in_place(bend_bowl(bowl_rest(R, GAP - .85)))
    bar(out, curve([end, end + (.03, .16, .10), end + (.12, .27, .16), end + (.26, .28, .13)], 3), round_section(.019, 5), STEEL, .7)

    # the ribs behind it, bare and bent where the plate is gone
    for k, d in enumerate(range(8, 360, 36)):
        way = []
        for r in np.linspace(HUB * .9, R - .02, 6):
            q = bowl_rest(r, np.radians(d))
            bent = bend_bowl(q) - (0, 0, .028)
            if left_of(q) < 0:
                past = max(0, r - .36)
                bent += np.array([np.sin(k * 2.1) * .5, np.cos(k * 1.3) * .35, (-1) ** k * .8 - .2]) * past ** 1.6 * .75
            way.append(in_place(bent))
        bar(out, curve(way, 1), round_section(.0135, 4), ROD, .7)

    # the cup it was held by, open at one side
    many, profile = 10, [(.27, -.31), (.33, -.40), (.31, -.52), (.22, -.62), (.10, -.63)]
    q = np.array([(r * np.sin(t), r * np.cos(t), z) for r, z in profile for t in np.arange(many) * 2 * np.pi / many])
    q = q + wild(q, .22, 90) * .045
    tris = grid(len(profile) - 1, many, True)
    middle = q[tris].mean(1)
    tris = tris[~((np.abs(np.arctan2(middle[:, 0], middle[:, 1]) - 1.2) < .75) & (middle[:, 2] < -.36))]
    around = np.repeat(np.arange(many), 1)
    flat = np.array([((.25 - z) * .9 * np.sin(t), (.25 - z) * .9 * np.cos(t)) for _, z in profile for t in around * 2 * np.pi / many])
    p = in_place(q)
    t = p[tris]
    if (np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]) * (t.mean(1) - in_place(np.array([0, 0, -.45])))).sum() < 0:
        tris = tris[:, ::-1]
    sheet(out, p, tris, flat, (STEEL, STEEL), .014, p, dense=(.62, .4), hard=True)

    # the feed's arm, snapped, and one of the stays it had
    put = lambda *v: [in_place(np.array(q, float)) for q in v]
    bar(out, curve(put((0, 0, -.32), (.0, .01, -.20), (.01, .0, -.08), (.05, -.05, .02), (.10, -.15, .06)), 3), round_section(.032, 7), STEEL, .8)
    bar(out, curve(put((0, 0, -.31), (0, 0, -.26)), 1), round_section(.085, 9), STEEL, .7, ())
    bar(out, curve(put((-.52, -.30, -.10), (-.36, -.24, .06), (-.22, -.22, .10), (-.14, -.32, .12)), 3), round_section(.011, 4), ROD, .7)


def shard(out, r, a, place, salt, many=(4, 5), bend=.07):
    """A torn piece of the bowl, laid somewhere else."""
    r, a = np.meshgrid(np.linspace(*r, many[0] + 1), np.radians(np.linspace(*a, many[1] + 1)), indexing="ij")
    ends = np.ones(r.shape)
    ends[1:-1, 1:-1] = .5
    r = np.minimum(r + rng.uniform(-1, 1, r.shape) * .045 * ends, R)
    a = a + rng.uniform(-1, 1, a.shape) * .09 * ends
    rest = bowl_rest(r, a).reshape(-1, 3)
    tris = grid(*many, False)
    corner = (many[1] + 1) * many[0]
    tris = tris[~np.isin(tris, (0, corner)).any(1)]
    q = rest + np.array([0, 0, 1.]) * ((rough(rest, .24, salt, 3) - .5) * bend * 5)[:, None]
    q = q - q.mean(0)
    p = place(q)
    tris = facing(p, tris, place(np.array([[0, 0, 1.]]))[0] - place(np.zeros((1, 3)))[0])
    used = np.unique(tris)
    again = np.full(len(p), -1)
    again[used] = np.arange(len(used))
    sheet(out, p[used], again[tris], rest[used, :2], (FRONT, BACK), .012, rest[used], dense=(.8, .6))


def lying(t, at):
    def place(q):
        p = np.asarray(q) @ t.T + at
        return p if len(p) == 1 else np.maximum(p, (-9, .006, -9))
    return place


def shards(out):
    # one leans on the block, one lies before it, one on top
    shard(out, (.36, .86), (28, 78), lying(turn((0, 0, 1), 64) @ turn((0, 1, 0), 90) @ turn((0, 0, 1), 38), (-1.02, .27, -.30)), 110)
    shard(out, (.50, .87), (80, 112), lying(turn((1, .2, .3), -82) @ turn((0, 0, 1), 10), (.72, .075, -1.02)), 120, (4, 4), .05)
    shard(out, (.45, .80), (0, 26), lying(turn((0, 1, 0), 40) @ turn((1, 0, .2), -74), (.50, .57, -.22)), 130, (4, 3), .06)


# ---- between the two ----

def stand(out):
    lean = turn((.25, 0, 1), 9)
    foot = np.array([.0, .50, .0])
    put = lambda p: (np.asarray(p, float) - foot) @ lean.T + foot
    many, profile = 16, [(.415, .47), (.42, .64), (.385, .69), (.41, .73), (.40, .785), (.20, .80), (.0, .80)]
    t = np.arange(many) * 2 * np.pi / many
    q = np.array([(r * np.cos(a), y, r * np.sin(a)) for r, y in profile for a in t])
    way = np.arctan2(q[:, 2], q[:, 0])
    dent = np.exp(-(((way - .75 + np.pi) % (2 * np.pi) - np.pi) / .42) ** 2) * (np.hypot(q[:, 0], q[:, 2]) > .3)
    q[:, [0, 2]] *= (1 - .34 * dent)[:, None]
    q[:, 1] -= .05 * dent * (q[:, 1] > .7)
    q = q + wild(q, .25, 140) * .014
    tris = grid(len(profile) - 1, many, True)
    c = q[tris]
    tris = tris[np.linalg.norm(np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]), axis=1) > 1e-6]
    p = put(q)
    c = p[tris]
    f = np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0])
    if (f * (c.mean(1) - put((0, .6, 0)))).sum() < 0:
        tris = tris[:, ::-1]
    c = p[tris]
    n = np.repeat(unit(np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]))[:, None], 3, 1)
    # the side unrolled, the top as it lies
    side = tris.max(1) < 5 * many
    a = np.array([(np.arange(many) * .165)[i % many] for i in range(len(q))])
    b = np.repeat(np.r_[0, np.cumsum(np.hypot(*np.diff(np.array(profile), axis=0).T))], many)
    flat = np.c_[a, b][tris[side]]
    wraps = np.ptp(flat[..., 0], axis=1) > 1
    flat[..., 0] += np.where(wraps[:, None] & (flat[..., 0] < 1), many * .165, 0)
    out.add(p[tris[side]], n[side], flat, STEEL, dense=.85)
    out.add(p[tris[~side]], n[~side], q[:, [0, 2]][tris[~side]], STEEL, dense=.8)

    # the plate the arms stood on
    s = Solid.prism([(-.25, -.26), (.22, -.26), (.22, .25), (-.25, .25)], [(-.24, -.25), (.21, -.25), (.21, .24), (-.24, .24)], .79, .90)
    s = s.cut((1, .4, 1), .62)
    at = len(out.all)
    lay(out, s, (), lambda p: put(np.asarray(p) + wild(np.asarray(p), .3, 150) * .012), .12, .02, .8)
    for patch in out.all[at:]:
        patch["kind"] = STEEL
        patch["edge"] = patch["edge"] * .7

    # the mast: a pipe, split along its length and burst where it bends over
    way = curve([(.03, .86, -.02), (.05, 1.00, -.03), (.05, 1.15, -.03), (.02, 1.30, .0), (-.05, 1.40, .07), (-.13, 1.42, .17)], 2)
    way = np.array([put(v) for v in way])
    many, rows = 10, len(way)
    along = unit(np.gradient(way, axis=0))
    a = unit(np.cross(along, (0, 0, 1.)))
    b = np.cross(along, a)
    t = np.arange(many + 1) * 2 * np.pi / many + 2.2     # the slit is where it begins and ends, on the outside of the bend
    burst = np.exp(-((np.arange(rows) - 6.5) / 2.4) ** 2)
    q = []
    for i in range(rows):
        open_ = .14 + .95 * burst[i]
        u = 2.2 + open_ + (t - 2.2) * (1 - 2 * open_ / (2 * np.pi))
        lip = np.maximum(np.exp(-(np.arange(many + 1)) / 1.3), np.exp(-(many - np.arange(many + 1)) / 1.3))
        r = .105 * (1 + .55 * burst[i] * lip) + (rng.uniform(-.018, .018, many + 1) * burst[i])
        q.append(way[i] + np.cos(u)[:, None] * a[i] * r[:, None] + np.sin(u)[:, None] * b[i] * r[:, None])
    p = np.concatenate(q)
    tris = grid(rows - 1, many, False)
    c = p[tris]
    if (np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]) * (c.mean(1) - way[np.minimum(tris[:, 0] // (many + 1), rows - 1)])).sum() < 0:
        tris = tris[:, ::-1]
    flat = np.array([(i * .058, j * .056) for i in range(rows) for j in range(many + 1)])
    sheet(out, p, tris, flat, (STEEL, STEEL), .014, p, dense=(.9, .5))

    # its two arms: one still up and bent out, its end torn, the other snapped and folded down
    arm = box_section(.048, .028)
    bar(out, [put(v) for v in curve([(-.02, .88, -.20), (-.02, 1.05, -.205), (.05, 1.17, -.22), (.16, 1.30, -.27), (.20, 1.47, -.36), (.16, 1.66, -.42), (.06, 1.80, -.43)], 2)], arm, STEEL, .85,
        level=np.array([0, 0, 1.]), flat_sides=True, tip=.35)
    bar(out, [put(v) for v in curve([(.0, .88, .20), (.0, 1.0, .21), (.06, 1.09, .27), (.15, 1.08, .39), (.22, .95, .48), (.26, .78, .52)], 2)], arm, STEEL, .85,
        level=np.array([0, 0, 1.]), flat_sides=True, tip=.5)
    bar(out, [put(v) for v in curve([(.12, .88, -.19), (.13, 1.0, -.20), (.22, 1.12, -.17), (.36, 1.16, -.08)], 2)], box_section(.016, .012), STEEL, .8, flat_sides=True)
    # cables out of the pipe and the cup
    for way in ([(.0, 1.36, .06), (.10, 1.16, .16), (.14, .86, .28), (.26, .60, .42), (.45, .53, .50), (.60, .525, .42)],
                [(-.12, 1.1, -.10), (.02, .92, -.30), (-.05, .64, -.50), (-.12, .53, -.66), (-.16, .45, -.86), (-.20, .16, -.90), (-.32, .02, -1.0)],
                [(-.08, 1.40, .10), (.04, 1.52, .06), (.18, 1.46, .02), (.27, 1.26, .02)]):
        bar(out, curve(way, 2), round_section(.0105, 4), ROD, .6)


# ---- the picture ----

def pack(patches):
    """A place in the picture for each patch, as large as they all fit, in dots."""
    boxes = []
    for q in patches:
        if "like" in q:
            boxes.append(None)
            continue
        f = q["flat"].reshape(-1, 2)
        a = [(np.ptp(f @ np.array([[np.cos(t), -np.sin(t)], [np.sin(t), np.cos(t)]]), axis=0).prod(), t) for t in np.radians(np.arange(0, 90, 6))]
        t = min(a)[1]
        q["flat"] = q["flat"] @ np.array([[np.cos(t), -np.sin(t)], [np.sin(t), np.cos(t)]])
        q["flat"] = q["flat"] - q["flat"].min((0, 1))
        if q["flat"][..., 0].max() < q["flat"][..., 1].max():
            q["flat"] = np.stack([q["flat"][..., 1].max() - q["flat"][..., 1], q["flat"][..., 0]], -1)
        boxes.append(q["flat"].max((0, 1)) * q["dense"])

    def fits(scale):
        sizes = {i: np.ceil(np.maximum(b * scale, 1.5)).astype(int) + 3 for i, b in enumerate(boxes) if b is not None}
        line, places = np.zeros(SIDE, int), {}
        for i in sorted(sizes, key=lambda i: (-sizes[i][1], -sizes[i][0])):
            w, h = sizes[i]
            if w > SIDE:
                return None
            tops = np.lib.stride_tricks.sliding_window_view(line, w).max(1)
            x = int(tops.argmin())
            if tops[x] + h > SIDE:
                return None
            places[i] = x + 1.5, tops[x] + 1.5
            line[x:x + w] = tops[x] + h
        return places

    low, high = 20., 400.
    for _ in range(12):
        middle = (low + high) / 2
        low, high = (middle, high) if fits(middle) else (low, middle)
    places = fits(low)
    for i, q in enumerate(patches):
        if "like" not in q:
            q["dots"] = q["flat"] * q["dense"] * low + places[i]
    for q in patches:
        if "like" in q:     # its paint is the plate's own at that edge
            of = patches[q["like"]]
            known = {tuple(np.round(p, 6)): d for p, d in zip(of["p"].reshape(-1, 3), of["dots"].reshape(-1, 2))}
            q["dots"] = np.array([known[tuple(np.round(v, 6))] if tuple(np.round(v, 6)) in known else (np.nan, np.nan) for v in q["p"].reshape(-1, 3)]).reshape(-1, 3, 2)
            d = q["dots"]
            half = len(d) // 2      # the far side of the edge takes the near side's
            d[:half, 2] = d[:half, 1]
            d[half:, 1], d[half:, 2] = d[:half, 1], d[half:, 0]
    print(f"{low:.0f} dots a metre")


def bake(patches):
    """What is under each dot: place, normal, paint's place, kind, how near to a torn edge."""
    held = np.zeros((SIDE, SIDE, 11))
    seen = np.zeros((SIDE, SIDE), bool)
    for grown in (.75, 0):
        for q in patches:
            if "like" in q:
                continue
            what = np.concatenate([q["p"], q["n"], q["rest"], np.full(q["p"].shape[:2] + (1,), q["kind"]), q["edge"][..., None]], -1)
            for d, w in zip(q["dots"], what):
                x0, y0 = np.maximum(np.floor(d.min(0) - 1), 0).astype(int)
                x1, y1 = np.minimum(np.ceil(d.max(0) + 1), SIDE).astype(int)
                x, y = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
                a, b = d[1] - d[0], d[2] - d[0]
                area = a[0] * b[1] - a[1] * b[0]
                if abs(area) < 1e-6:
                    continue
                v = ((x - d[0, 0]) * b[1] - (y - d[0, 1]) * b[0]) / area
                u = (a[0] * (y - d[0, 1]) - a[1] * (x - d[0, 0])) / area
                g = [grown * np.linalg.norm(e) / abs(area) for e in (b, a, d[2] - d[1])]
                inside = (v >= -g[0]) & (u >= -g[1]) & (1 - u - v >= -g[2])
                v, u = v[inside], u[inside]
                held[y0:y1, x0:x1][inside] = w[0] + v[:, None] * (w[1] - w[0]) + u[:, None] * (w[2] - w[0])
                seen[y0:y1, x0:x1][inside] = True
    return held[seen], seen


GRID, LOW = .024, np.array([-1.6, 0., -1.6])


def solid_grid(patches):
    """Which cells of the space about it hold something."""
    size, low = GRID, LOW
    filled = np.zeros((134, 100, 134), bool)
    for q in patches:
        t = q["p"]
        many = np.clip(np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) / 2 / size ** 2 * 4, 4, 3000).astype(int)
        for v, m in zip(t, many):
            u = np.random.default_rng(m).random((m, 2))
            u[u.sum(1) > 1] = 1 - u[u.sum(1) > 1]
            i = ((v[0] + u[:, :1] * (v[1] - v[0]) + u[:, 1:] * (v[2] - v[0]) - low) / size).astype(int)
            filled[tuple(np.clip(i, 0, np.array(filled.shape) - 1).T)] = True
    return filled


def hollows(filled, p, n, rays=40, step=.032, far=22):
    """How much of the sky each dot sees, 0 to 1, by steps through a grid of what is filled."""
    size, low = GRID, LOW
    k = np.arange(rays) + .5
    h, a = 1 - 2 * k / rays, k * 2.399963
    ways = np.stack([np.sqrt(1 - h * h) * np.cos(a), h, np.sqrt(1 - h * h) * np.sin(a)], -1)
    got, whole = np.zeros(len(p)), np.zeros(len(p))
    for w in ways:
        up = n @ w
        on = np.flatnonzero(up > .08)
        weight = up[on] * (.55 + .45 * w[1])
        clear = np.ones(len(on))
        for s in range(1, far):
            q = p[on] + n[on] * .034 + w * (s * step)
            i = ((q - low) / size).astype(int)
            hit = (q[:, 1] < 0) | filled[tuple(np.clip(i, 0, np.array(filled.shape) - 1).T)] & (i < filled.shape).all(1) & (i >= 0).all(1)
            clear = np.where(hit & (clear == 1), .55 * s / far, clear)
        got[on] += clear * weight
        whole[on] += weight
    return got / np.maximum(whole, 1e-6)


def mix(a, b, t):
    t = np.clip(t, 0, 1)
    return a + (np.asarray(b, float) - a) * (t[:, None] if np.ndim(t) else t)


def paint(held, sky):
    p, n, rest, kind, edge = held[:, :3], unit(held[:, 3:6]), held[:, 6:9], np.round(held[:, 9]).astype(int), np.clip(held[:, 10], 0, 1)
    fine, mid, wide = rough(rest, .02, 200, 3), rough(rest, .11, 210), rough(rest, .45, 220)
    c = np.zeros((len(p), 3))

    # concrete: grey, with stains and cracks; where it broke, coarse with stones
    k = kind == CONCRETE
    q = rest[k]
    a = np.tile([96., 95, 92], (k.sum(), 1)) * (.80 + .30 * mid[k] + .16 * (fine[k] - .5))[:, None]
    line = cells(q + wild(q, .10, 300) * .035, .34, 310)
    small = cells(q + wild(q, .06, 320) * .02, .12, 330)
    a *= (1 - .72 * np.clip(1 - line / .0085, 0, 1))[:, None]
    a *= (1 - .45 * np.clip(1 - small / .005, 0, 1) * (rough(q, .3, 340)[:] > .52))[:, None]
    a = mix(a, (92, 84, 74), edge[k] ** 2 * .5)
    c[k] = a
    k = kind == BROKEN
    q = rest[k]
    stones = cells(q, .055, 350)
    a = np.tile([92., 88, 81], (k.sum(), 1)) * (.62 + .5 * mid[k] + .35 * (fine[k] - .5))[:, None]
    a *= (.84 + .20 * np.clip(stones / .016, 0, 1))[:, None]
    c[k] = a

    # the bowl: old grey paint, seams with rivets, burnt off from the tears inwards
    for side in (FRONT, BACK):
        k = kind == side
        q = rest[k]
        r, t = np.hypot(q[:, 0], q[:, 1]), np.arctan2(q[:, 0], q[:, 1])
        a = np.tile([80., 79, 77] if side == FRONT else [64., 64, 63], (k.sum(), 1)) * (.86 + .24 * mid[k] + .10 * (fine[k] - .5))[:, None]
        seam = np.abs((t / (np.pi / 5) + .5) % 1 - .5) * np.pi / 5 * r
        ring = np.abs(r - .60)
        line = np.minimum(np.where(r > HUB, seam, 1), ring)
        a *= (1 - .50 * np.clip(1 - line / .013, 0, 1))[:, None]
        rivets = np.hypot(np.where(r > HUB, seam, 1) - .034, (r / .088 % 1 - .5) * .088)
        a *= (1 - .42 * np.clip(1.5 - rivets / .010, 0, 1))[:, None]
        bare = np.clip((rough(q, .16, 360) - .40 + .55 * np.clip(1 - left_of(q) / .22, 0, 1)) * 5, 0, 1)
        burnt = np.array([42., 40, 39]) * (.72 + .55 * mid[k])[:, None]
        rust = np.array([66., 50, 39]) * (.7 + .6 * fine[k])[:, None]
        burnt = mix(burnt, rust, np.clip((rough(q, .09, 370) - .55) * 7, 0, 1) * .75)
        a = a + (burnt - a) * bare[:, None]
        a = mix(a, np.array([92., 82, 72]), edge[k] ** 3 * (.35 + .5 * fine[k]))
        c[k] = a

    k = kind == STEEL
    a = np.tile([64., 64, 64], (k.sum(), 1)) * (.72 + .45 * mid[k] + .18 * (fine[k] - .5))[:, None]
    a = mix(a, (68, 52, 41), np.clip((rough(p[k], .10, 380) - .58) * 7, 0, 1) * .6)
    a = mix(a, (92, 82, 72), edge[k] ** 2 * (.3 + .5 * fine[k]))
    c[k] = a
    k = kind == ROD
    a = np.tile([60., 50, 43], (k.sum(), 1)) * (.65 + .7 * mid[k])[:, None]
    c[k] = a

    # soot: thickest about the stand, in tongues away from it and in the hollows
    middle = p - (.05, .70, .05)
    far = np.linalg.norm(middle * (1, .8, 1), axis=1)
    way = unit(middle)
    tongues = rough(way, .28, 400, 4)
    metal = (kind == FRONT) | (kind == BACK)
    soot = 1.12 - far / 1.28 + (tongues - .5) * 1.35 + (wide - .5) * .8 + (.60 - sky) * .45
    soot = np.where(kind == FRONT, soot * .85 + .14, soot)
    soot = np.where((kind == CONCRETE) | (kind == BROKEN), soot + .10, soot)
    soot = np.where((kind == STEEL) | (kind == ROD), soot * .7, soot)
    soot = np.clip(soot + .12, 0, 1)
    soot = soot * soot * (3 - 2 * soot)
    black = np.array([25., 24, 24]) * (.75 + .5 * mid + .45 * (fine - .5))[:, None]
    c = c * (1 - .20 * wide)[:, None]
    c = c + (black - c) * (soot * .86)[:, None]
    # ash that settled on what faces up
    ash = np.clip(n[:, 1] - .45, 0, 1) * np.clip((rough(p, .13, 420) - .47) * 5, 0, 1) * (1 - soot * .55)
    c = mix(c, (92, 90, 87), ash * np.where(metal | (kind == STEEL), .10, .28))

    # the light itself comes with the plain model (baked_light.py)
    return np.clip(c * (.60 + .40 * np.clip(sky * 1.5, 0, 1))[:, None] * 1.30, 8, 150)


def build():
    out = Patches()
    gone = block(out)
    print("block", sum(len(q["p"]) for q in out.all))
    rubble(out, gone)
    print("and rubble", sum(len(q["p"]) for q in out.all))
    bowl(out)
    print("and bowl", sum(len(q["p"]) for q in out.all))
    shards(out)
    stand(out)
    return out.all


def surface():
    """The fine model's places, normals and colours, 0 to 1."""
    patches = build()
    filled = solid_grid(patches)
    for q in patches:       # what is hardly seen gets a small place
        if "like" not in q:
            seen = hollows(filled, q["p"].mean(1), unit(q["n"].mean(1)), 24)
            q["dense"] *= np.clip(.4 + 1.3 * seen.max(), .4, 1)
    pack(patches)
    held, seen = bake(patches)
    sky = hollows(filled, held[:, :3], unit(held[:, 3:6]))
    return held[:, :3], unit(held[:, 3:6]), paint(held, sky) / 255


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(tool.REPO, "src", "data"))
    ap.add_argument("--picture", help="also the picture by itself, a PNG")
    args = ap.parse_args()
    import low_poly
    cloud = low_poly.Cloud(*surface())
    PLAIN.append((.014, 4))
    # the module low_poly.py knows, when this one is run by itself
    low_poly.wreck.PLAIN[:] = PLAIN
    low_poly.wreck.rng = np.random.default_rng(7)
    patches = low_poly.plain(low_poly.wreck.build(), TRIANGLES)
    made = low_poly.paint(patches, SIDE, cloud, fill=1.4)
    if args.picture:
        made[3].save(args.picture)
    low_poly.kit.write(os.path.join(args.out, "dish_wreck.pcg"), b"DSW1", made)


if __name__ == "__main__":
    main()
