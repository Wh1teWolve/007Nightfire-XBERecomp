"""Turns the finely built models of prop_kit.py and make_dish_wreck.py into ones as plain as the game's own surroundings: a
simple mesh, on which what the fine one has of paint, light and small parts is seen as a soft picture.
"""
import heapq
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

import baked_light
import make_dish_wreck as wreck
import make_weapons as weapons
import prop_kit as kit
from make_dish_wreck import unit

AXES = np.concatenate([np.eye(3), -np.eye(3)])


class Cloud:
    """The fine model's surface as points with a normal and a colour, found by place and by where they face."""
    def __init__(self, p, n, c):
        self.p, self.n, self.c, self.found = p, n, c, {}

    def cells(self, size):
        if size not in self.found:
            keys, colours = [], []
            for a, way in enumerate(AXES):
                on = self.n @ way > .42
                keys.append(self.key(self.p[on], size, a))
                colours.append(self.c[on])
            keys, at = np.unique(np.concatenate(keys), return_inverse=True)
            colours, many = np.concatenate(colours), np.bincount(at)
            self.found[size] = keys, np.stack([np.bincount(at, colours[:, i]) / many for i in range(3)], -1)
        return self.found[size]

    @staticmethod
    def key(p, size, axis):
        i = np.floor((p + 4) / size).astype(np.int64)
        return ((i[:, 0] * 4096 + i[:, 1]) * 4096 + i[:, 2]) * 8 + axis

    def seen(self, p, n, reach):
        """The colour first met on the way in along the normal, from as far out as reach."""
        out, left = np.zeros((len(p), 3)), np.arange(len(p))
        facing = (n @ AXES.T).argmax(1)
        for size, more in ((.007, 1), (.014, 1.2), (.045, 1.6), (.12, 2.5)):
            keys, colours = self.cells(size)
            for s in np.arange(1, -1.01, -.16 if size < .04 else -.4):
                q = p[left] + n[left] * (reach[left] * more * s)[:, None]
                k = self.key(q, size, facing[left])
                i = np.minimum(np.searchsorted(keys, k), len(keys) - 1)
                hit = keys[i] == k
                out[left[hit]] = colours[i[hit]]
                left = left[~hit]
                if not len(left):
                    return out, left
        return out, left


def paint(patches, side, cloud, soft=.25, **how):
    """Places for the patches, and their picture from the cloud. A patch's reach is how far out of it small parts are looked for."""
    for q in patches:
        q.setdefault("reach", .03)
    kit.pack(patches, side)
    fine = [dict(q, dots=q["dots"] * 2) for q in patches]
    held, seen = kit.bake(fine, side * 2)
    number = held[:, 9].round().astype(int)
    c, lost = cloud.seen(held[:, :3], unit(held[:, 3:6]), np.array([q["reach"] for q in patches])[number])
    if len(lost):       # the back of something torn: as its other side
        c[lost], still = cloud.seen(held[lost, :3], unit(-held[lost, 3:6]), np.array([q["reach"] for q in patches])[number[lost]])
        lost = lost[still]
    ok = np.ones(len(c), bool)
    ok[lost] = False
    whole, weight = np.zeros((side * 2, side * 2, 3)), np.zeros((side * 2, side * 2))
    whole[seen], weight[seen] = c * ok[:, None], ok
    small = lambda a: a.reshape((side, 2, side, 2) + a.shape[2:]).sum((1, 3))
    of = np.full((side * 2, side * 2), -1)
    of[seen] = number
    whole, weight, of = small(whole), small(weight), of.reshape(side, 2, side, 2).max((1, 3))
    image = whole / np.maximum(weight, 1)[..., None]
    total, sums = image * (weight > 0)[..., None], (weight > 0).astype(float)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):       # a little softer, each place by itself
        same = (np.roll(of, (dy, dx), (0, 1)) == of) & (np.roll(weight, (dy, dx), (0, 1)) > 0) & (weight > 0)
        total += np.roll(image, (dy, dx), (0, 1)) * (same * soft * .5)[..., None]
        sums += same * soft * .5
    image = total / np.maximum(sums, 1e-9)[..., None]
    p, n = np.concatenate([q["p"] for q in patches]), unit(np.concatenate([q["n"] for q in patches]))
    uv = np.concatenate([q["dots"] for q in patches]) / side
    print(f"{(weight > 0).mean():.0%} of the picture used, {len(lost)} dots not found")
    return p, n, uv, spread(np.clip(image, 0, .74), weight > 0), kit.lit(patches, **how)


def spread(a, seen):
    """The empty places filled with what is nearest."""
    levels = [(a * seen[..., None], seen.astype(float))]
    while len(levels[-1][1]) > 1:
        c, w = (v.reshape(len(v) // 2, 2, len(v) // 2, 2, -1).sum((1, 3)) for v in levels[-1])
        w = w[..., 0]
        levels.append((c / np.maximum(w, 1e-9)[..., None], (w > 0).astype(float)))
    out = levels[-1][0]
    for c, w in levels[-2::-1]:
        out = np.where(w[..., None] > 0, c, out.repeat(2, 0).repeat(2, 1))
    return Image.fromarray((np.clip(out, 0, 1) * 255).round().astype("u1"))


def straight(way, off):
    """Fewer points along a line, none of those left out farther from it than this."""
    way = np.asarray(way, float)
    if len(way) < 3:
        return way
    a, b = way[0], way[-1]
    d = b - a
    t = np.clip((way - a) @ d / max(d @ d, 1e-12), 0, 1)
    far = np.linalg.norm(way - a - t[:, None] * d, axis=1)
    i = int(far.argmax())
    if far[i] < off:
        return way[[0, -1]] if np.linalg.norm(d) > 1e-6 else way
    return np.concatenate([straight(way[:i + 1], off)[:-1], straight(way[i:], off)])


# ---- fewer triangles ----

def fewer(triangles, wanted, least=.05):
    """Edges fall together, those first that change the shape least. Loose parts smaller than least are left out."""
    points, at = np.unique(triangles.reshape(-1, 3).round(4), axis=0, return_inverse=True)
    faces = at.reshape(-1, 3)
    faces = faces[(faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 0] != faces[:, 2])]
    part = np.arange(len(points))
    while True:
        low = part[faces].min(1)
        new = part.copy()
        for k in range(3):
            np.minimum.at(new, faces[:, k], low)
        if (new == part).all():
            break
        part = new
    small = set()
    for g in np.unique(part[faces[:, 0]]):
        q = points[part == g]
        if np.linalg.norm(np.ptp(q, axis=0)) < least:
            small.add(g)
    faces = faces[~np.isin(part[faces[:, 0]], list(small))]
    p = [tuple(v) for v in points]
    f = [tuple(t) for t in faces.tolist()]
    alive, of, q = [True] * len(f), [set() for _ in p], [np.zeros((4, 4)) for _ in p]
    edges = {}
    normal = lambda a, b, c: ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                              (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    for i, t in enumerate(f):
        n = np.array(normal(*(p[v] for v in t)))
        size = np.linalg.norm(n)
        if size > 1e-12:
            plane = np.append(n / size, -(n / size) @ p[t[0]])
            for v in t:
                q[v] += np.outer(plane, plane) * size
        for v in t:
            of[v].add(i)
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            edges.setdefault((min(a, b), max(a, b)), []).append(i)
    for (a, b), its in edges.items():       # an open edge holds its place
        if len(its) == 1:
            n = np.cross(np.subtract(p[b], p[a]), normal(*(p[v] for v in f[its[0]])))
            size = np.linalg.norm(n)
            if size > 1e-14:
                plane = np.append(n / size, -(n / size) @ p[a])
                k = np.outer(plane, plane) * np.sum(np.subtract(p[a], p[b]) ** 2) * 3
                q[a] += k
                q[b] += k
    age = [0] * len(p)

    def cost(a, b):
        k = q[a] + q[b]
        best = None
        tries = [p[a], p[b], tuple((x + y) / 2 for x, y in zip(p[a], p[b]))]
        for v in tries:
            h = np.array(v + (1.,))
            c = float(h @ k @ h)
            if best is None or c < best[0]:
                best = c, v
        return best[0] + 1e-7 * sum((x - y) ** 2 for x, y in zip(p[a], p[b])), a, b, age[a], age[b], best[1]

    heap = [cost(a, b) for a, b in edges]
    heapq.heapify(heap)
    left = len(f)
    while left > wanted and heap:
        _, a, b, i, j, v = heapq.heappop(heap)
        if age[a] != i or age[b] != j or age[a] < 0 or age[b] < 0:
            continue
        shared = of[a] & of[b]
        if not shared or len(shared) > 2:
            continue
        turned = False
        for t in (of[a] | of[b]) - shared:
            old = [p[x] for x in f[t]]
            new = [v if x in (a, b) else p[x] for x in f[t]]
            m, n = normal(*old), normal(*new)
            mm, nn = sum(x * x for x in m), sum(x * x for x in n)
            if nn < 1e-14 or sum(x * y for x, y in zip(m, n)) < .35 * (mm * nn) ** .5:
                turned = True
                break
        if turned:
            continue
        for t in shared:
            alive[t] = False
            left -= 1
            for x in f[t]:
                of[x].discard(t)
        for t in list(of[b]):
            f[t] = tuple(a if x == b else x for x in f[t])
            of[a].add(t)
        of[b] = set()
        p[a], q[a] = v, q[a] + q[b]
        age[a] += 1
        age[b] = -1
        for x in {x for t in of[a] for x in f[t]} - {a}:
            heapq.heappush(heap, cost(min(a, x), max(a, x)))
    return np.array([[p[x] for x in t] for t, on in zip(f, alive) if on])


def both_sides(triangles, bars=None):
    """With a second side for those whose back can be seen from outside, where thinning has left something open."""
    many = len(triangles)
    n = unit(np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0]))
    walls = triangles if bars is None else np.concatenate([triangles, bars])
    a, e, f = walls[:, 0], walls[:, 1] - walls[:, 0], walls[:, 2] - walls[:, 0]
    ways = baked_light.ways_of(56)
    ways = ways[ways[:, 1] > -.12]
    spots = np.array([(1, 1, 1), (4, 1, 1), (1, 4, 1), (1, 1, 4)]) / np.array([3, 6, 6, 6])[:, None]

    def out(way):
        """Which of the triangles are seen from behind along this way."""
        h = np.cross(way, f)
        det = (e * h).sum(1)
        ok = np.abs(det) > 1e-10
        det = np.where(ok, det, 1)
        seen = np.zeros(many, bool)
        for spot in spots:
            left = np.flatnonzero((n @ way < -.12) & ~seen)
            for some in np.array_split(left, len(left) // 300 + 1):
                s = np.einsum("k,ikj->ij", spot, triangles[some])[:, None] + way * 1e-4 - a
                u = (s * h).sum(-1) / det
                q = np.cross(s, e)
                v, far = (q @ way) / det, (q * f).sum(-1) / det
                hit = ok & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001) & (far > 0)
                seen[some] |= ~hit.any(1)
        return seen

    with ThreadPoolExecutor(6) as pool:
        seen = np.any(list(pool.map(out, ways)), 0)
    print(f"{seen.sum()} triangles have two sides")
    return np.concatenate([triangles, triangles[seen][:, ::-1]])


def charts(triangles, flat=.62, soft=40, reach=.02):
    """Patches of triangles that hang together and face nearly one way, each laid flat."""
    n = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
    size = np.linalg.norm(n, axis=1)
    keep = size > 1e-9
    triangles, n, size = triangles[keep], n[keep], size[keep]
    u = n / size[:, None]
    normals = kit.soften(triangles, soft)
    _, at = np.unique(triangles.reshape(-1, 3).round(5), axis=0, return_inverse=True)
    at = at.reshape(-1, 3)
    beside = {}
    for i, t in enumerate(at):
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            beside.setdefault((min(a, b), max(a, b)), []).append(i)
    near = [set() for _ in at]
    for its in beside.values():
        for i in its:
            near[i].update(its)
    free, out = np.ones(len(at), bool), []
    for seed in np.argsort(-size):
        if not free[seed]:
            continue
        free[seed] = False
        group, border, way = [seed], list(near[seed]), n[seed].copy()
        while border:
            i = border.pop()
            if free[i] and u[i] @ way > flat * np.linalg.norm(way) and u[i] @ u[seed] > flat - .1:
                free[i] = False
                group.append(i)
                way += n[i]
                border += near[i]
        z = unit(way)
        x = unit(np.cross((0, 1, 0), z)) if abs(z[1]) < .9 else np.array([1., 0, 0])
        x = unit(x - z * (x @ z))
        p = triangles[group]
        out.append(dict(p=p, n=normals[group], flat=np.stack([p @ x, p @ np.cross(z, x)], -1), kind=0, rest=np.zeros_like(p), edge=np.zeros(p.shape[:2]), dense=1., paint=None, reach=reach))
    return out


def by_sight(patches, filled):
    """What is hardly seen gets a small place."""
    for q in patches:
        q["dense"] = q["dense"] * np.clip(.4 + 1.4 * kit.sky_of(filled, q["p"].mean(1), unit(q["n"].mean(1)), 20).max(), .4, 1)


def plain(patches, wanted, around=None, least=.05):
    """Of a wreck: its bars, which its script has already made plain, and the rest in fewer triangles."""
    bars = [q for q in patches if q.get("bar")]
    rest = np.concatenate([q["p"] for q in patches if not q.get("bar")])
    many = sum(len(q["p"]) for q in bars)
    out = charts(both_sides(fewer(rest, wanted - many, least), np.concatenate([q["p"] for q in bars])))
    for q in bars:
        q["reach"] = .012
    print(f"{many} triangles of bars, {sum(len(q['p']) for q in out)} others in {len(out)} charts")
    out += bars
    filled = kit.filled_cells(np.concatenate([q["p"] for q in out] + ([around] if around is not None else [])))
    by_sight(out, filled)
    return out
