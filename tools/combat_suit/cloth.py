"""The suit's cloth as he stands, and pieces laid on it: stiff ones flat over it, straps along a line of its picture."""
import numpy as np
from carried import AROUND, SOFT, unit

WIDE = 1024  # places across a picture
PER_MM = 2.0  # places of the picture a millimetre on sides and webbing, so nothing is drawn out
# strips of the gear's picture for the sides of the pieces, where the pieces take nothing: first row, height
STRIPS = dict(web=(878, 24), cloth=(910, 40), metal=(958, 26), dark=(992, 26))


class Gear:
    """What is laid on a part of the suit: standing places, outward normals, places of the picture, which stiff piece
    each point is of (-1 none), triangles."""

    def __init__(self):
        self.v, self.n, self.uv, self.stiff, self.t = [], [], [], [], []

    def add(self, places, normals, at, triangles, stiff=-1):
        first = len(self.v)
        self.v += list(places)
        self.n += list(unit(normals))
        self.uv += list(at / WIDE)
        self.stiff += [stiff] * len(places)
        self.t += [tuple(int(i) + first for i in t) for t in triangles]


def nearest(points, triangles):
    """The closest spot of these triangles to each point: the triangle and its corners' shares."""
    a, b, c = (triangles[:, k][None] for k in range(3))
    p = points[:, None]
    ab, ac, bc = b - a, c - a, c - b
    dot = lambda u, v: (u * v).sum(2)  # noqa: E731
    tiny = 1e-15
    d1, d2, d3, d4, d5, d6 = dot(ab, p - a), dot(ac, p - a), dot(ab, p - b), dot(ac, p - b), dot(ab, p - c), dot(ac, p - c)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    whole = va + vb + vc
    whole = np.where(abs(whole) < tiny, tiny, whole)
    tried = [(vb / whole, vc / whole, (va >= 0) & (vb >= 0) & (vc >= 0))]  # inside, then along each edge
    t = np.clip(d1 / np.maximum(dot(ab, ab), tiny), 0, 1)
    tried.append((t, 0 * t, True))
    t = np.clip(d2 / np.maximum(dot(ac, ac), tiny), 0, 1)
    tried.append((0 * t, t, True))
    t = np.clip(dot(bc, p - b) / np.maximum(dot(bc, bc), tiny), 0, 1)
    tried.append((1 - t, t, True))
    best, best_v, best_w = np.full(d1.shape, np.inf), np.zeros(d1.shape), np.zeros(d1.shape)
    for v, w, there in tried:
        d = np.where(there, ((a + ab * v[..., None] + ac * w[..., None] - p) ** 2).sum(2), np.inf)
        nearer = d < best
        best, best_v, best_w = np.where(nearer, d, best), np.where(nearer, v, best_v), np.where(nearer, w, best_w)
    f = best.argmin(1)
    row = np.arange(len(points))
    v, w = best_v[row, f], best_w[row, f]
    return f, np.stack([1 - v - w, v, w], 1)


def finer(triangles, most):
    """Triangles cut until no side is longer (metres in their first two values); an edge is cut alike on both its sides."""
    triangles = list(triangles)
    for _ in range(6):
        out = []
        for t in triangles:
            m = [None if np.linalg.norm(t[q, :2] - t[(q + 1) % 3, :2]) <= most else (t[q] + t[(q + 1) % 3]) / 2 for q in range(3)]
            cuts = sum(x is not None for x in m)
            if cuts == 3:
                parts = [[t[0], m[0], m[2]], [m[0], t[1], m[1]], [m[2], m[1], t[2]], m]
            elif cuts:
                q = [(x is not None) == (cuts == 1) for x in m].index(True)
                a, b, c = t[q], t[(q + 1) % 3], t[(q + 2) % 3]
                if cuts == 1:
                    parts = [[a, m[q], c], [m[q], b, c]]
                else:
                    on_b, on_c = m[(q + 1) % 3], m[(q + 2) % 3]
                    parts = [[on_c, on_b, c], [a, b, on_b], [a, on_b, on_c]]
            else:
                parts = [t]
            out += [np.array(x) for x in parts]
        if len(out) == len(triangles):
            break
        triangles = out
    return np.array(triangles)


def side_places(at, places, z, height, triangles, material):
    """Walls get a strip of their own instead of the outline's colour pulled down; triangles come in pairs."""
    at = at.copy()
    first_row, rows = STRIPS[material]
    begun = {}
    for a, b in zip(triangles[::2], triangles[1::2]):
        i = np.r_[a, b]
        if not (height[i] < 0).any():
            continue
        low = i[height[i] < 0]
        start = places[low[0]]
        far = max((places[j] - start for j in low), key=np.linalg.norm)
        length = np.linalg.norm(far)
        way = far / max(length, 1e-9)
        u = begun.get(tuple(np.rint(start * 1e4).astype(int)), 0.0)
        for j in i:
            at[j] = u + ((places[j] - start) @ way) * 1000 * PER_MM, first_row + min((z[i].max() - z[j]) * 1000 * PER_MM, rows - 1)
        begun[tuple(np.rint((start + far) * 1e4).astype(int))] = u + length * 1000 * PER_MM
    return at


class Cloth:
    """One part of the suit. places: the console's vertices as he stands; rest, normals: as the mesh has them, normals
    outwards; triangles: the part's, without its loose pouches."""

    def __init__(self, places, rest, normals, uv, triangles):
        self.places, self.triangles = places, triangles
        self.welded = np.unique(np.rint(rest * 1e5).astype(int), axis=0, return_inverse=True)[1].ravel()
        faces = lambda v: np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0])  # noqa: E731
        self.corners = places[triangles]
        self.faces = faces(self.corners)
        self.faces *= np.sign(np.einsum("ij,ij->i", faces(rest[triangles]), normals[triangles].sum(1)))[:, None]
        smooth = np.zeros((self.welded.max() + 1, 3))
        for k in range(3):
            np.add.at(smooth, self.welded[triangles[:, k]], self.faces)
        self.normals = unit(smooth)[self.welded]
        at = uv[triangles]
        self.at = (at - np.floor(at.mean(1))[:, None]) * WIDE
        self.e1, self.e2 = self.at[:, 1] - self.at[:, 0], self.at[:, 2] - self.at[:, 0]
        det = self.e1[:, 0] * self.e2[:, 1] - self.e1[:, 1] * self.e2[:, 0]
        self.painted = np.nonzero(abs(det) > 1e-3)[0]
        self.det = np.where(abs(det) > 1e-3, det, 1)
        self.pieces = []  # the stiff ones: axes, outwards, extent along them, middle
        self.last = None  # the last piece's place and scale, for one that lies on it
        self.removed, self.shaded = [], []  # of the picture: what comes off it, what stands on it

    def shares(self, f, q):
        d = q - self.at[f, 0]
        b = (d[..., 0] * self.e2[f, 1] - d[..., 1] * self.e2[f, 0]) / self.det[f]
        c = (self.e1[f, 0] * d[..., 1] - self.e1[f, 1] * d[..., 0]) / self.det[f]
        return np.stack([1 - b - c, b, c], -1)

    def find(self, q):
        """Every spot of the cloth with this place of the picture: triangle, shares, place, how far round the picture."""
        out = []
        for turn in (-WIDE, 0, WIDE):
            b = self.shares(self.painted, np.array(q, float) + [turn, 0])
            for i in np.nonzero(b.min(1) > -1e-4)[0]:
                x = b[i] @ self.corners[self.painted[i]]
                if all(np.linalg.norm(x - o[2]) > 0.004 for o in out):
                    out.append((self.painted[i], b[i], x, turn))
        return out

    def near(self, q, x):
        return min(self.find(q), key=lambda o: np.linalg.norm(o[2] - x), default=None)

    def heights(self, points, ways, far=0.045):
        """How high the cloth nearest to each point stands over it that way; nan where there is none."""
        a = self.corners[:, 0]
        e1, e2 = self.corners[:, 1] - a, self.corners[:, 2] - a
        out = np.full(len(points), np.nan)
        for i, (x, way) in enumerate(zip(points, ways)):
            h = np.cross(way, e2)
            det = (e1 * h).sum(1)
            there = abs(det) > 1e-12
            by = 1 / np.where(there, det, 1)
            s = x - a
            u = (s * h).sum(1) * by
            q = np.cross(s, e1)
            v = (q @ way) * by
            t = (e2 * q).sum(1) * by
            t = t[there & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6) & (abs(t) < far) & (self.faces @ way > 0)]
            if len(t):
                out[i] = t[abs(t).argmin()]
        return out

    # --- stiff pieces ---------------------------------------------------------------------------------------------

    def piece(self, gear, shape, lift=0, clean=True, material="metal", size=1, about=(0, 0), drape=False, on_last=False, up=0):
        """Lays a shape (shapes.py) wherever its place of the picture is on the cloth. lift: millimetres higher; clean: what
        is painted there comes off, and it is shaded; size, about: smaller, towards that place; drape: bent round the limb; on_last: it lies on
        the piece before it, `up` places higher than its paint."""
        s = np.array([[list(q) + [h] + list(tilt) for q, h, tilt in t] for t in shape])
        low, high = s[:, :, :2].reshape(-1, 2).min(0), s[:, :, :2].reshape(-1, 2).max(0)
        c, r = (low + high) / 2, (high - low) / 2
        grid = [(u, v) for u in (-1, 0, 1) for v in (-1, 0, 1)]
        for _, _, x, turn in self.find(c):
            spots = [self.near(c + [turn, 0] + r * g * 0.92, x) for g in np.array(grid)]
            there = [i for i, y in enumerate(spots) if y and np.linalg.norm(y[2] - x) < 0.0016 * np.linalg.norm(r) + 0.02]
            if len(there) < 6:
                continue
            u = np.array([grid[i] + (1,) for i in there], float)
            ax, ay, origin = np.linalg.lstsq(u, np.array([spots[i][2] for i in there]), rcond=None)[0]  # the nearest flat patch
            out = unit(np.sum([spots[i][1] @ self.normals[self.triangles[spots[i][0]]] for i in there], 0))
            out = unit(unit(np.cross(ax, ay)) * np.sign(np.cross(ax, ay) @ out))
            scale = np.linalg.norm(ax) / (0.92 * r[0]), np.linalg.norm(ay) / (0.92 * r[1])
            total, rest = unit(unit(ax) + unit(ay)), unit(unit(ax) - unit(ay))
            ax, ay = unit(total + rest), unit(total - rest)  # square again, the skew shared between both ways
            middle = c
            if on_last:
                origin, ax, ay, out, scale, middle, top = self.last
            v = s.reshape(-1, 5)
            place = np.array(about) + (v[:, :2] - about) * size - [0, up]
            flat = np.c_[(place[:, 0] - middle[0]) * scale[0], (place[:, 1] - middle[1]) * scale[1]]
            feet = origin + ax * (u[:, :1] * r[0] * scale[0]) + ay * (u[:, 1:2] * r[1] * scale[1])
            h = self.heights(np.vstack([feet, [origin]]), np.repeat(out[None], len(feet) + 1, 0))
            h = h[~np.isnan(h)]
            if not on_last:
                top = np.percentile(h, 80) if len(h) else 0
            self.last = origin, ax, ay, out, scale, middle, top
            deep = max((h.min() if len(h) else 0) - 0.005, top + lift * 0.001 - 0.004)
            z = np.where(v[:, 2] < 0, np.minimum(deep, top - 0.003), top + (v[:, 2] + lift) * 0.001)
            t = np.arange(len(v)).reshape(-1, 3)
            at = side_places(v[:, :2], flat, z, v[:, 2], t, material)
            d = finer(np.c_[flat, v[:, 2], z, v[:, 3:5], at][t], 0.03).reshape(-1, 8)
            base = origin + ax * d[:, :1] + ay * d[:, 1:2]
            if drape:
                z, n = self.draped(d, base, flat, origin, ax, ay, out, lift)
            else:
                z, n = d[:, 3], unit(out + ax * d[:, 4:5] + ay * d[:, 5:6])
            stiff = -1
            if material != "cloth":
                stiff = len(self.pieces)
                self.pieces.append((ax, ay, out, d[:, :2].min(0), d[:, :2].max(0), origin))
            gear.add(base + out * z[:, None], n, d[:, 6:8], np.arange(len(d)).reshape(-1, 3), stiff)
        if clean:
            self.removed.append(s[:, :, :2])
            self.shaded.append(np.array(about) + (s[:, :, :2] - about) * size)

    def draped(self, d, base, flat, origin, ax, ay, out, lift):
        """Heights and normals of a piece that lies round the limb: on the even curve that fits the cloth below."""
        g = np.array([(u, v) for u in np.linspace(-1, 1, 9) for v in np.linspace(-1, 1, 9)]) * flat.max(0) * 1.05
        h = self.heights(origin + ax * g[:, :1] + ay * g[:, 1:], np.repeat(out[None], len(g), 0), 0.09)
        there = ~np.isnan(h)

        def terms(x):
            return np.c_[np.ones(len(x)), x, x[:, 0] ** 2, x[:, 0] * x[:, 1], x[:, 1] ** 2] / [1, 1, 1, 0.05, 0.05, 0.05]

        k = np.linalg.lstsq(terms(g[there]), h[there], rcond=None)[0]
        lay = terms(d[:, :2]) @ k + np.percentile(h[there] - terms(g[there]) @ k, 92)
        own = self.heights(base, np.repeat(out[None], len(d), 0), 0.09)
        own = np.where(np.isnan(own), lay, own)
        x, y = d[:, 0], d[:, 1]
        slope_x = k[1] + 2 * k[3] / 0.05 * x + k[4] / 0.05 * y
        slope_y = k[2] + k[4] / 0.05 * x + 2 * k[5] / 0.05 * y
        z = np.where(d[:, 2] < 0, np.minimum(own, lay) - 0.006, lay + (d[:, 2] + lift) * 0.001)
        return z, unit(out - ax * slope_x[:, None] - ay * slope_y[:, None] + ax * d[:, 4:5] + ay * d[:, 5:6])

    # --- straps ---------------------------------------------------------------------------------------------------

    def stretches(self, line):
        """The parts of a line of the picture on each triangle: place at both ends, then (triangle, shares and places of the
        picture at both ends)."""
        out = []
        for turn in (-WIDE, 0, WIDE):
            a, b = (np.array(p, float) + [turn, 0] for p in line)
            for f in self.painted:
                sa, sb = self.shares(f, a), self.shares(f, b)
                d = sb - sa
                low, high = 0.0, 1.0
                for i in range(3):
                    if abs(d[i]) < 1e-12:
                        low = 2 if sa[i] < 0 else low
                    elif d[i] > 0:
                        low = max(low, -sa[i] / d[i])
                    else:
                        high = min(high, -sa[i] / d[i])
                if high - low <= 1e-5:
                    continue
                s = f, sa + d * low, sa + d * high, a + (b - a) * low, a + (b - a) * high
                p, q = s[1] @ self.corners[f], s[2] @ self.corners[f]
                # not the same stretch once more, a turn of the picture further
                if np.linalg.norm(q - p) > 2e-4 and not any(np.linalg.norm(p + q - o[0] - o[1]) < 1e-3 for o in out):
                    out.append((p, q, s))
        return out

    def chains(self, line):
        """Those stretches joined end to end."""
        left = self.stretches(line)
        while left:
            chain = [left.pop(0)]
            for onward in (True, False):
                while left:
                    end = chain[-1][1] if onward else chain[0][0]
                    j = min(range(len(left)), key=lambda i: min(np.linalg.norm(left[i][0] - end), np.linalg.norm(left[i][1] - end)))
                    p, q, s = left[j]
                    d1, d2 = np.linalg.norm(p - end), np.linalg.norm(q - end)
                    if min(d1, d2) > 0.004:
                        break
                    left.pop(j)
                    if (d1 > d2) == onward:
                        p, q, s = q, p, (s[0], s[2], s[1], s[4], s[3])
                    chain.insert(len(chain) if onward else 0, (p, q, s))
            yield chain

    def strap(self, gear, line, width, height, lift=0, clear=0, face=None):
        """A band of one width along a line of the picture, over the body's folds. clear: how wide the paint comes off; face:
        its own paint in the gear's picture (make_suit.STRAPS)."""
        for chain in self.chains(line):
            along = np.r_[0, np.cumsum([np.linalg.norm(q - p) for p, q, _ in chain])]
            if along[-1] < 0.05:
                continue
            closed = np.linalg.norm(chain[-1][1] - chain[0][0]) < 0.004 and along[-1] > 0.3
            steps = np.linspace(0, along[-1], max(3, int(along[-1] / 0.013) + 1))
            self.band(gear, chain, along, steps, closed, width, height, lift, face)
        a, b = (np.array(p, float) for p in line)
        t = unit(b - a)
        for half, to in ((width / 2, self.shaded), (max(clear, width) / 2, self.removed)):
            m = np.array([-t[1], t[0]]) * half
            to.append(np.array([[a + m, b + m, b - m], [a + m, b - m, a - m]]))

    def band(self, gear, chain, along, steps, closed, width, height, lift, face):
        rows = []
        for x in steps:
            i = min(np.searchsorted(along, x, "right") - 1, len(chain) - 1)
            f, s0, s1, at0, at1 = chain[i][2]
            t = (x - along[i]) / (along[i + 1] - along[i])
            b = s0 * (1 - t) + s1 * t
            rows.append((f, b @ self.corners[f], unit(b @ self.normals[self.triangles[f]]), at0 * (1 - t) + at1 * t))
        x, n = np.array([r[1] for r in rows]), np.array([r[2] for r in rows])
        for _ in range(3):
            for line in (x, n):
                z = line.copy()
                z[1:-1] = 0.25 * line[:-2] + 0.5 * line[1:-1] + 0.25 * line[2:]
                if closed:
                    z[0] = z[-1] = 0.25 * line[-2] + 0.5 * line[0] + 0.25 * line[1]
                line[:] = z
        n, way = unit(n), np.gradient(x, axis=0)
        if closed:
            way[0] = way[-1] = x[1] - x[-2]
        way = unit(way)
        n = unit(n - way * (n * way).sum(1, keepdims=True))
        across = np.cross(way, n)
        step = []  # the picture's for one along the width
        for (f, *_), b in zip(rows, across):
            c = self.corners[f]
            metres = np.linalg.lstsq(np.c_[self.e1[f], self.e2[f]].T, np.array([c[1] - c[0], c[2] - c[0]]), rcond=None)[0]
            step.append(b @ np.linalg.pinv(metres))
        step = np.array(step)
        half = width / 2 * np.median(1 / np.linalg.norm(step, axis=1))
        h = np.array([np.clip(self.heights(x + across * half * q, n, 0.03), -1, 0.014) for q in (-0.9, -0.45, 0, 0.45, 0.9)])
        up = np.clip(np.nanpercentile(h, 60, 0), 0, None)
        up = np.maximum(np.maximum(up, np.r_[up[0], up[:-1]]), np.r_[up[1:], up[-1]])
        up = np.convolve(np.r_[up[0], up, up[-1]], [0.25, 0.5, 0.25], "valid")
        if closed:
            up[0] = up[-1] = max(up[0], up[-1])
        # its section: side, height (None under the cloth), tilt; the edges twice, for the sides and for the face
        section = [(1, None, 1.6), (1, .6, 1.2), (.9, 1, .25), (.45, 1, .08), (0, 1, 0), (-.45, 1, -.08), (-.9, 1, -.25), (-1, .6, -1.2),
                   (-1, None, -1.6)]
        twice = [0, 1, 1, 2, 3, 4, 5, 6, 7, 7, 8]
        web, web_rows = STRIPS["web"]
        face_y, face_height, face_x, axis, start, wraps = face
        side = np.sign(np.median(unit(step)[:, 1 - axis]))
        made, before = [], None
        for i, r in enumerate(rows):
            o = np.array([[half * q, up[i] - .004 if h is None else up[i] + (height * h + lift) * .001] for q, h, _ in section])
            places = x[i] + across[i] * o[:, :1] + n[i] * o[:, 1:]
            normals = unit(np.array([n[i] + across[i] * tilt for _, _, tilt in section]))
            u = steps[i] * 1000 * PER_MM  # its sides: webbing, to scale
            if closed:
                u = steps[i] / along[-1] * WIDE * max(1, round(along[-1] * 1000 * PER_MM / WIDE))
            v = r[3][axis] - start  # its face: the suit's own paint of this strap, copied free of metal
            if wraps and i:
                v += WIDE * round((before - v) / WIDE)
            before = v
            deep = [min(np.linalg.norm(o[a] - o[a + 1]) * 1000 * PER_MM, web_rows - 1) for a in (0, 7)]
            painted = [[face_x + v, face_y + face_height / 2 + side * q * (face_height / 2 - 1)] for q in (1, .9, .45, 0, -.45, -.9, -1)]
            at = np.array([[u, web + deep[0]], [u, web], *painted, [u, web], [u, web + deep[1]]])
            made.append((len(gear.v), at[2:9]))
            gear.add(places[twice], normals[twice], at, [])
        for i in range(len(steps) - 1):
            a, b = made[i][0], made[i + 1][0]
            if abs(made[i + 1][1] - made[i][1]).max() > 140:  # the picture turns back here: this stretch goes on from the first row
                on = np.array(gear.uv[b:b + 11])
                on[2:9] = np.array(gear.uv[a + 2:a + 9]) + [(steps[i + 1] - steps[i]) * 1000 / WIDE, 0]
                again = len(gear.v)
                gear.add(np.array(gear.v[b:b + 11]), np.array(gear.n[b:b + 11]), on * WIDE, [])
                b = again
            for p in (0, 2, 3, 4, 5, 6, 7, 9):
                gear.t += [(a + p, b + p, b + p + 1), (a + p, b + p + 1, a + p + 1)]
        if not closed:
            for a in (made[0][0], made[-1][0]):
                gear.t += [(a + 2, a + 3 + q, a + 4 + q) for q in range(5)] + [(a, a + 1, a + 9), (a, a + 9, a + 10)]

    # --- what carries them ----------------------------------------------------------------------------------------

    def carriers(self, points, stiff):
        """For each point what carries it, and how much: its stiff piece, or the nearest triangle and close to a crease the
        one across it. Two at most, as a vertex holds."""
        edges = {}
        edge = lambda f, k: tuple(sorted(int(self.welded[self.triangles[f, (k + s) % 3]]) for s in (1, 2)))  # noqa: E731
        for f in range(len(self.triangles)):
            for k in range(3):
                edges.setdefault(edge(f, k), []).append(f)
        c = self.corners
        flat = unit(np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]))
        out = []
        for first in range(0, len(points), 500):
            for i, (f, b) in enumerate(zip(*nearest(points[first:first + 500], c)), first):
                if stiff[i] >= 0:
                    out.append({("stiff", int(stiff[i])): 1.0})
                    continue
                w = {}
                for k in range(3):  # corner k is across from the edge of the other two
                    p, q, own = c[f, (k + 1) % 3], c[f, (k + 2) % 3], c[f, k]
                    away = b[k] * np.linalg.norm(np.cross(p - own, q - own)) / np.linalg.norm(p - q)
                    others = [g for g in edges[edge(f, k)] if g != f]
                    if len(others) == 1 and away < SOFT and abs(flat[others[0]] @ flat[f]) > 0.2:
                        w[("triangle", int(others[0]))] = 0.5 * (1 - away / SOFT)
                w[("triangle", int(f))] = 1 - sum(w.values())
                a = sorted(w.items(), key=lambda y: -y[1])
                third = a[2][1] if len(a) > 2 else 0
                a = [(k, x - third) for k, x in a[:2] if x - third > 1e-6] or a[:1]
                total = sum(x for _, x in a)
                out.append({k: x / total for k, x in a})
        return out

    def bone(self, kind, which):
        """As carried.block has it."""
        if kind == "triangle":
            return kind, self.triangles[which]
        ax, ay, out, low, high, origin = self.pieces[which]
        m, r = (low + high) / 2, (high - low) / 2
        f, shares = nearest(np.array([origin + ax * (m[0] + u * r[0]) + ay * (m[1] + v * r[1]) for u, v in AROUND]), self.corners)
        return kind, dict(corners=self.triangles[f], shares=shares, side=float(np.sign(np.cross(ax, ay) @ out)))
