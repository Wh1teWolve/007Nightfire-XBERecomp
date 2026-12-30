"""What make_dish.py and make_bomb_site.py build with: solids with bevels, lofts, plates and cables, each with a flat place of
its own in one picture, and the paint of that picture. A material is a dict; a patch may have a function that paints on it by
its own coordinates, in metres from its middle. Lengths are metres, y is up.
"""
import contextlib

import numpy as np

import baked_light
import fine_dxt1
import make_dish_wreck as wreck
import make_grapple_gun as tool
import make_weapons as weapons
from make_dish_wreck import bar, box_section, cells, curve, ears, mix, noise, rough, round_section, sheet, turn, unit, wild  # noqa: F401

BRIGHT = 1.35   # of the fine models' paint, before baked_light.py
GRID, LOW, CELLS = .018, np.array([-2.1, 0., -2.1]), (234, 128, 234)


def soften(p, degrees):
    """Normals that go smoothly over the edges flatter than this."""
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    u = unit(f)
    _, at = np.unique(p.reshape(-1, 3).round(5), axis=0, return_inverse=True)
    at = at.ravel()
    order = np.argsort(at, kind="stable")
    least = np.cos(np.radians(degrees))
    n = np.zeros((len(at), 3))
    for g in np.split(order, np.flatnonzero(np.diff(at[order])) + 1):
        t = g // 3
        n[g] = ((u[t] @ u[t].T) > least).astype(float) @ f[t]
    return unit(n).reshape(-1, 3, 3)


class Kit:
    def __init__(self):
        self.all, self.kinds, self.turned, self.by = [], [], np.eye(3), np.zeros(3)
        self.bend = None

    def material(self, base, vary=.16, gloss=.06, tight=8, wear=.25, bare=(92, 90, 86), dirt=.35, soot=0.):
        self.kinds.append(dict(base=np.array(base, float), vary=vary, gloss=gloss, tight=tight, wear=wear, bare=np.array(bare, float), dirt=dirt, soot=soot))
        return len(self.kinds) - 1

    @contextlib.contextmanager
    def at(self, by=(0, 0, 0), t=None, bend=None):
        """What is built within lies there. bend moves its points once they are in place."""
        old = self.turned, self.by, self.bend
        self.by = self.by + self.turned @ np.asarray(by, float)
        if t is not None:
            self.turned = self.turned @ t
        self.bend = bend or self.bend
        yield self
        self.turned, self.by, self.bend = old

    def place(self, p):
        q = np.asarray(p, float) @ self.turned.T + self.by
        return self.bend(q) if self.bend else q

    def add(self, p, n, flat, kind, rest=None, edge=None, dense=1., paint=None, soft=None):
        p = np.asarray(p, float)
        if not len(p):
            return
        good = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-9
        p, flat = p[good], np.asarray(flat, float)[good]
        w = self.place(p)
        if n is None or self.bend:
            n = soften(w, 35 if soft is None else soft)
        else:
            n = np.asarray(n, float)[good] @ self.turned.T
        middle = (flat.reshape(-1, 2).min(0) + flat.reshape(-1, 2).max(0)) / 2
        rest = np.concatenate([flat - middle, np.zeros(flat.shape[:2] + (1,))], -1) if rest is None else np.asarray(rest, float)[good]
        self.all.append(dict(p=w, n=n, flat=flat.copy(), kind=kind, rest=rest, edge=np.zeros(p.shape[:2]) if edge is None else np.asarray(edge, float)[good],
                             dense=dense, paint=paint))

    # ---- solids ----

    def box(self, middle, half, kind, bevel=.006, skip="", paint=None, dense=1., t=None):
        """Its sides are named x X y Y z Z, the small ones to -. paint: a function for each side that has one."""
        h, b = np.asarray(half, float), min(bevel, .45 * min(half))
        paint = paint or {}
        with self.at(middle, t):
            for name, axis, s in (("y", 1, -1), ("Y", 1, 1), ("z", 2, -1), ("Z", 2, 1), ("x", 0, -1), ("X", 0, 1)):
                if name in skip:
                    continue
                n = np.zeros(3)
                n[axis] = s
                up = np.array([0, 0, -s]) if axis == 1 else np.array([0, 1, 0])
                right = np.cross(up, n)
                hr, hu, hn = abs(right @ h), abs(up @ h), h[axis]
                corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
                q = [right * x * (hr - b) + up * y * (hu - b) + n * hn for x, y in corners]
                f = [(x * (hr - b), y * (hu - b)) for x, y in corners]
                m = [n] * 4
                e = [0.] * 4
                tris = [(0, 1, 2), (0, 2, 3)]
                if b > 0:
                    wide = b * 1.42
                    sides = [0, 1, 2, 3] if axis == 1 else ([1, 3] if axis == 2 else [])
                    ends = {}
                    for k in sides:
                        a, c = k, (k + 1) % 4
                        way = [-up, right, up, -right][k]
                        far = [(0, -wide), (wide, 0), (0, wide), (-wide, 0)][k]
                        i = len(q)
                        for v in (a, c):
                            q.append(q[v] + way * b - n * b)
                            f.append((f[v][0] + far[0], f[v][1] + far[1]))
                            m.append(way)
                            e.append(1.)
                        tris += [(a, i, i + 1), (a, i + 1, c)]
                        ends[k] = i, i + 1
                    if axis == 1:
                        for k in range(4):
                            tris.append((k, ends[(k - 1) % 4][1], ends[k][0]))
                tris = np.array(tris)
                self.add(np.array(q)[tris], np.array(m, float)[tris], np.array(f)[tris], kind, edge=np.array(e)[tris], dense=dense, paint=paint.get(name))

    def loft(self, rings, kind, caps=(True, True), soft=35, parts=1, dense=1., paint=None, cap_paint=None, edge=None):
        """Between outlines of as many points. parts: how many places its side has in the picture."""
        r = np.asarray(rings, float)
        many, m = r.shape[:2]
        around = np.r_[0, np.linalg.norm(np.roll(r, -1, 1) - r, axis=2).max(0).cumsum()]
        up = np.r_[0, np.linalg.norm(np.diff(r, axis=0), axis=2).mean(1).cumsum()]
        p, f, side, e = [], [], [], []
        edge = np.zeros(many) if edge is None else np.asarray(edge, float)
        for j in range(m):
            for i in range(many - 1):
                k = (j + 1) % m
                p += [(r[i, j], r[i, k], r[i + 1, k]), (r[i, j], r[i + 1, k], r[i + 1, j])]
                f += [((around[j], up[i]), (around[j + 1], up[i]), (around[j + 1], up[i + 1])), ((around[j], up[i]), (around[j + 1], up[i + 1]), (around[j], up[i + 1]))]
                e += [(edge[i], edge[i], edge[i + 1]), (edge[i], edge[i + 1], edge[i + 1])]
                side += [j * parts // m] * 2
        for end, s in ((0, -1), (-1, 1)):
            for j in range(1, m - 1):
                p.append((r[end, 0], r[end, j], r[end, j + 1])[::s])
                side.append(1000 + s)
        p, side = np.array(p), np.array(side)
        c = p.mean((0, 1))
        if (np.cross(p[:, 1] - c, p[:, 2] - c) * (p[:, 0] - c)).sum() < 0:
            p = p[:, ::-1]
            f = [v[::-1] for v in f]
            e = [v[::-1] for v in e]
        n = soften(p, soft)
        for k in range(parts):
            on = np.flatnonzero(side == k)
            self.add(p[on], n[on], np.array(f)[on], kind, edge=np.array(e)[on], dense=dense, paint=paint, soft=soft)
        for end, wanted in ((-1, caps[0]), (1, caps[1])):
            if wanted:
                on = side == 1000 + end
                q, z = p[on], unit(np.cross(p[on][:, 1] - p[on][:, 0], p[on][:, 2] - p[on][:, 0]).sum(0))
                a = unit(np.cross((0, 1, 0), z)) if abs(z[1]) < .9 else np.array([1., 0, 0])
                self.add(q, n[on], np.stack([(q - q.mean((0, 1))) @ a, (q - q.mean((0, 1))) @ np.cross(z, a)], -1), kind, dense=dense, paint=cap_paint, soft=soft)

    def lathe(self, profile, sides, kind, by=(0, 0, 0), t=None, **more):
        """Radii and heights about y."""
        a = np.arange(sides) * 2 * np.pi / sides + np.pi / sides
        with self.at(by, t):
            self.loft([np.stack([r * np.cos(a), np.full(sides, y), -r * np.sin(a)], -1) for r, y in profile], kind, **more)

    def rod(self, a, b, radius, kind, sides=8, bevel=0., **more):
        a, b = np.asarray(a, float), np.asarray(b, float)
        y = unit(b - a)
        x = unit(np.cross(y, (.3, .2, 1) if abs(y[2]) < .9 else (1, 0, 0)))
        long = np.linalg.norm(b - a)
        profile = [(radius, 0), (radius, long)] if not bevel else [(radius - bevel, 0), (radius, bevel), (radius, long - bevel), (radius - bevel, long)]
        self.lathe(profile, sides, kind, a, np.stack([x, y, np.cross(x, y)], 1), **more)

    def slab(self, outline, deep, kind, bevel=.006, dense=1., paint=None):
        """An outline in x and y, anticlockwise, of this thickness about z = 0."""
        o = np.asarray(outline, float)
        a, b = unit(o - np.roll(o, 1, 0)), unit(np.roll(o, -1, 0) - o)
        na, nb = np.c_[a[:, 1], -a[:, 0]], np.c_[b[:, 1], -b[:, 0]]
        inner = o - (na + nb) / (1 + (na * nb).sum(1))[:, None] * bevel
        ring = lambda q, z: np.c_[q, np.full(len(q), z)]
        h = deep / 2
        self.loft([ring(inner, -h), ring(o, -h + bevel), ring(o, h - bevel), ring(inner, h)], kind, (False, False), 50, dense=dense, edge=(0, 1, 1, 0))
        for s in (-1, 1):
            q = ring(inner, s * h)
            n = np.array([0., 0, s])
            t = ears(q if s > 0 else q[::-1], n)
            t = t if s > 0 else len(q) - 1 - t
            self.add(q[t], np.tile(n, (len(t), 3, 1)), (inner * (s, 1))[t], kind, dense=dense, paint=paint)

    def cable(self, points, radius, kind, n=4, sides=6, dense=.8):
        with self.at():
            bar(self, curve(points, n), round_section(radius, sides), kind, dense, ())


def rounded(cx, cz, hx, hz, r, steps=3, y=0.):
    """An outline level at y."""
    out = []
    for x, z, a in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for d in np.radians(a + np.linspace(0, 90, steps + 1)):
            out.append((cx + x * (hx - r) + r * np.cos(d), y, cz + z * (hz - r) + r * np.sin(d)))
    return np.array(out)


# ---- painting by a patch's own coordinates ----

def box_off(q, x, y, hx, hy, r=0.):
    """How far each point is outside a rectangle, less than 0 within."""
    d = np.abs(q[:, :2] - (x, y)) - (hx - r, hy - r)
    return np.linalg.norm(np.maximum(d, 0), axis=1) + np.minimum(d.max(1), 0) - r


def ring_off(q, x, y, r):
    return np.hypot(q[:, 0] - x, q[:, 1] - y) - r


def within(d, soft=.003):
    return np.clip(.5 - d / soft, 0, 1)


def line(d, wide, soft=.003):
    return within(np.abs(d) - wide / 2, soft)


def dark(c, by):
    return c * (1 - np.clip(by, 0, 1))[:, None]


def screws(c, q, places, r=.006):
    for x, y in places:
        d = ring_off(q, x, y, r)
        c = dark(c, .45 * within(np.abs(d) - .002))
        c = dark(c, .3 * within(box_off(q, x, y, r * .7, .0012)))
    return c


def scratches(c, q, seed, many, size, to, strength=.5):
    r = np.random.default_rng(seed)
    low, high = q[:, :2].min(0), q[:, :2].max(0)
    for _ in range(many):
        a = r.uniform(low, high)
        t = r.uniform(0, np.pi)
        way = np.array([np.cos(t), np.sin(t)])
        d = q[:, :2] - a
        along, off = d @ way, d @ np.array([-way[1], way[0]])
        on = within(np.abs(off + .1 * along ** 2 / size) - .0008, .003) * np.clip(1.2 - np.abs(along) / size * 2, 0, 1)
        c = mix(c, to, on * strength)
    return c


# ---- the picture ----

def pack(patches, side):
    """A place for each patch, all as large as they fit."""
    own = [i for i, q in enumerate(patches) if "like" not in q and "same" not in q]
    boxes = {}
    ways = np.radians(np.arange(0, 90, 6))
    for i in own:
        q = patches[i]
        f = q["flat"].reshape(-1, 2)
        a = [(np.ptp(f @ np.array([[np.cos(t), -np.sin(t)], [np.sin(t), np.cos(t)]]), axis=0).prod(), t) for t in ways]
        t = min(a)[1]
        g = q["flat"] @ np.array([[np.cos(t), -np.sin(t)], [np.sin(t), np.cos(t)]])
        g = g - g.min((0, 1))
        if g[..., 0].max() < g[..., 1].max():
            g = np.stack([g[..., 1].max() - g[..., 1], g[..., 0]], -1)
        q["laid"] = g
        boxes[i] = g.max((0, 1)) * q["dense"]

    def fits(scale):
        sizes = {i: np.ceil(np.maximum(b * scale, 1.5)).astype(int) + 5 for i, b in boxes.items()}
        tops, places = np.zeros(side, int), {}
        for i in sorted(sizes, key=lambda i: (-sizes[i][1], -sizes[i][0])):
            w, h = sizes[i]
            if w > side:
                return None
            at = np.lib.stride_tricks.sliding_window_view(tops, w).max(1)
            x = int(at.argmin())
            if at[x] + h > side:
                return None
            places[i] = np.array([x + 2.5, at[x] + 2.5])
            tops[x:x + w] = at[x] + h
        return places

    low, high = 20., 900.
    for _ in range(11):
        middle = (low + high) / 2
        low, high = (middle, high) if fits(middle) else (low, middle)
    places = fits(low)
    for i in own:
        patches[i]["dots"] = patches[i]["laid"] * patches[i]["dense"] * low + places[i]
    for q in patches:
        if "same" in q:
            q["dots"] = patches[q["same"]]["dots"].copy()
    for q in patches:
        if "like" in q:
            of = patches[q["like"]]
            known = {tuple(np.round(p, 6)): d for p, d in zip(of["p"].reshape(-1, 3), of["dots"].reshape(-1, 2))}
            d = np.array([known.get(tuple(np.round(v, 6)), (np.nan, np.nan)) for v in q["p"].reshape(-1, 3)]).reshape(-1, 3, 2)
            half = len(d) // 2
            d[:half, 2] = d[:half, 1]
            d[half:, 1], d[half:, 2] = d[:half, 1], d[half:, 0]
            q["dots"] = d
    print(f"{low:.0f} dots a metre, {len(own)} places")


def bake(patches, side):
    more = "tint" in patches[0]
    held, seen = np.zeros((side, side, 14 if more else 11), "f4"), np.zeros((side, side), bool)
    for grown in (.75, 0):
        for number, q in enumerate(patches):
            if "like" in q or "same" in q:
                continue
            what = np.concatenate([q["p"], q["n"], q["rest"], np.full(q["p"].shape[:2] + (1,), number), q["edge"][..., None]] + ([q["tint"]] if more else []), -1)
            for d, w in zip(q["dots"], what):
                x0, y0 = np.maximum(np.floor(d.min(0) - 1), 0).astype(int)
                x1, y1 = np.minimum(np.ceil(d.max(0) + 1), side).astype(int)
                x, y = np.arange(x0, x1)[None] + .5 - d[0, 0], np.arange(y0, y1)[:, None] + .5 - d[0, 1]
                a, b = d[1] - d[0], d[2] - d[0]
                area = a[0] * b[1] - a[1] * b[0]
                if abs(area) < 1e-6:
                    continue
                v, u = (x * b[1] - y * b[0]) / area, (a[0] * y - a[1] * x) / area
                g = [grown * np.hypot(*e) / abs(area) for e in (b, a, d[2] - d[1])]
                inside = (v >= -g[0]) & (u >= -g[1]) & (1 - u - v >= -g[2])
                v, u = v[inside], u[inside]
                held[y0:y1, x0:x1][inside] = w[0] + v[:, None] * (w[1] - w[0]) + u[:, None] * (w[2] - w[0])
                seen[y0:y1, x0:x1][inside] = True
    return held[seen].astype(float), seen


def filled_cells(triangles):
    out = np.zeros(CELLS, bool)
    size = np.linalg.norm(np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0]), axis=1) / 2
    many = np.clip(size / GRID ** 2 * 4, 4, 9000).astype(int)
    r = np.random.default_rng(1)
    k = np.repeat(np.arange(len(triangles)), many)
    u = r.random((len(k), 2))
    u[u.sum(1) > 1] = 1 - u[u.sum(1) > 1]
    t = triangles[k]
    i = ((t[:, 0] + u[:, :1] * (t[:, 1] - t[:, 0]) + u[:, 1:] * (t[:, 2] - t[:, 0]) - LOW) / GRID).astype(int)
    i = i[((i >= 0) & (i < CELLS)).all(1)]
    out[tuple(i.T)] = True
    return out


def sky_of(filled, p, n, rays=26, far=.55, steps=16):
    """How much of the sky each point sees, 0 to 1."""
    k = np.arange(rays) + .5
    h, a = 1 - 2 * k / rays, k * 2.399963
    ways = np.stack([np.sqrt(1 - h * h) * np.cos(a), h, np.sqrt(1 - h * h) * np.sin(a)], -1)
    flat, top = filled.ravel(), np.array(CELLS)
    got, whole = np.zeros(len(p)), np.zeros(len(p))
    at = GRID * 1.45 + (far - GRID) * (np.arange(steps) / steps) ** 1.5
    for w in ways:
        up = n @ w
        on = np.flatnonzero(up > .1)
        weight = up[on] * (.55 + .45 * w[1])
        clear, left, base = np.ones(len(on)), np.arange(len(on)), p[on] + n[on] * GRID * .7
        for s in at:
            q = base[left] + w * s
            i = ((q - LOW) / GRID).astype(int)
            np.clip(i, 0, top - 1, out=i)
            hit = (q[:, 1] < 0) | flat[(i[:, 0] * CELLS[1] + i[:, 1]) * CELLS[2] + i[:, 2]]
            clear[left[hit]] = .55 * s / far
            left = left[~hit]
        got[on] += clear * weight
        whole[on] += weight
    return got / np.maximum(whole, 1e-6)


def colour(kit, held, sky, soot=None):
    p, n, rest, number, edge = held[:, :3], unit(held[:, 3:6]), held[:, 6:9], np.round(held[:, 9]).astype(int), np.clip(held[:, 10], 0, 1)
    fine, mid, wide = rough(p, .016, 200, 2), rough(p, .09, 210), rough(p, .40, 220, 3)
    c, gloss = np.zeros((len(p), 3)), np.zeros(len(p))
    order = np.argsort(number, kind="stable")
    for k in np.split(order, np.flatnonzero(np.diff(number[order])) + 1):
        patch = kit.all[number[k[0]]]
        m = kit.kinds[patch["kind"]]
        a = m["base"] * (1 + m["vary"] * ((mid[k] - .5) * 1.1 + (wide[k] - .5) * .9 + (fine[k] - .5) * .5))[:, None]
        if m["wear"]:       # at the edges, in places
            a = mix(a, m["bare"], np.clip((edge[k] * .62 + rough(p[k], .05, 230, 3) * .8 - .92) * 5, 0, 1) * m["wear"])
        if patch["paint"]:
            a = patch["paint"](a, rest[k])
        a = mix(a, m["base"] * .30 + (14, 12, 10), m["dirt"] * np.clip((.62 - sky[k]) * 1.6 + (mid[k] - .5) * .9, 0, 1))
        c[k] = a
        gloss[k] = m["gloss"] * np.clip(n[k] @ unit((-.30, .80, .50)), 0, 1) ** m["tight"]
    if soot is not None:
        c, gloss = soot(kit, c, gloss, p, n, sky, number, mid, wide, fine, edge)
    # the light itself comes with the plain model; here only what a brush would leave: hollows darker, soft gloss from above
    return np.clip(c * (.62 + .38 * np.clip(sky * 1.5, 0, 1) + gloss * .35)[:, None] * BRIGHT, 8, 190)


def surface(kit, side, soot=None, around=None):
    """The fine model's places, normals and colours, 0 to 1. around: triangles that also keep light away."""
    patches = kit.all
    everything = np.concatenate([q["p"] for q in patches] + ([around] if around is not None else []))
    filled = filled_cells(everything)
    for q in patches:       # what is hardly seen gets a small place
        if "like" not in q and "same" not in q:
            q["dense"] = q["dense"] * np.clip(.35 + 1.5 * sky_of(filled, q["p"].mean(1), unit(q["n"].mean(1)), 20).max(), .35, 1)
    pack(patches, side)
    held, seen = bake(patches, side)
    # the sky by every second dot, which is smooth enough
    y, x = np.nonzero(seen)
    some = (x % 2 == 0) & (y % 2 == 0)
    few = np.full((side, side), np.nan)
    few[y[some], x[some]] = sky_of(filled, held[some, :3], unit(held[some, 3:6]))
    number = np.full((side, side), -1)
    number[seen] = held[:, 9].round()
    total, weight = np.zeros(len(y)), np.zeros(len(y))
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            b, a = np.clip(y + dy, 0, side - 1), np.clip(x + dx, 0, side - 1)
            ok = np.isfinite(few[b, a]) & (number[b, a] == number[y, x])
            total += np.where(ok, few[b, a], 0)
            weight += ok
    lost = weight == 0
    sky = total / np.maximum(weight, 1)
    if lost.any():
        sky[lost] = sky_of(filled, held[lost, :3], unit(held[lost, 3:6]))
    return held[:, :3], unit(held[:, 3:6]), colour(kit, held, sky, soot) / 255


def small(a):
    return a.reshape((len(a) // 2, 2, a.shape[1] // 2, 2) + a.shape[2:]).mean((1, 3))


def lit(patches, **how):
    """The corners' colours, which hold all the light there is: the picture is paint alone."""
    p, n = np.concatenate([q["p"] for q in patches]), unit(np.concatenate([q["n"] for q in patches]))
    return (baked_light.corners(p, n, **how) * 255).round().clip(2, 255) / 255


def write(path, magic, made):
    p, n, uv, look, tints = made
    data = magic + tool.record(p, n, uv, np.zeros(len(p), int), look, fine_dxt1.levels, tints=tints)[0]
    with open(path, "wb") as f:
        f.write(data)
    q = p.reshape(-1, 3)
    print(f"{len(p)} triangles, {len(data)} bytes, {q.min(0).round(2)} to {q.max(0).round(2)}, {np.hypot(q[:, 0], q[:, 2]).max():.2f} m from the middle: {path}")
