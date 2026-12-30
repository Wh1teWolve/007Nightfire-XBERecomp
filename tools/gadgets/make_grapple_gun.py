"""Makes the grapple gun that stands in for the game's grapple phone: a model of our own, after the one Bond carries on
the dam in GoldenEye.

    python tools/gadgets/make_grapple_gun.py [--out FILE]

It writes src/data/grapple.pcg, which the build copies beside the exe as models/grapple.pcg (src/game/pc_guns.cpp reads
it as it does the other guns of its kind): the gun, its picture, the hand that holds it and its movements.

Centimetres in the gun's own space, x to its left, y up and z ahead, the origin at the top of the grip.
"""
import argparse
import heapq
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [os.path.join(REPO, "tools", "xray"), os.path.join(REPO, "tools", "knife")]
import make_xray  # noqa: E402
from make_knife import pack_normals  # noqa: E402

WIDE, HIGH = 2048, 1024     # of the picture
GUN = .0086                 # the view's metres to one of its centimetres
HAND = .45                  # the size of the console's hands before the eyes, as the other guns of this kind have them
ROLES = "idle", "walk", "walk", "fire", "reload", "reload", "draw", "holster", "start", "end", "reel"
RATE = 30.
FINE, DRAWN = 60., .75      # frames a second as it is drawn, and how long that takes

# what it is made of: its colour, how rough, how much it shines, how readily its edges wear, and what shows there
PAINTS = {
    "slate": ((43, 45, 50), .11, .38, .75, (124, 127, 133)), "grip": ((31, 32, 35), .13, .18, .25, (72, 74, 78)),
    "black": ((42, 43, 47), .10, .55, .7, (138, 140, 144)), "scope": ((36, 37, 40), .08, .60, .45, (120, 122, 126)),
    "alloy": ((102, 100, 95), .06, .35, .5, (178, 176, 169)), "dish": ((122, 117, 109), .06, .30, .4, (176, 172, 164)),
    "bright": ((172, 172, 170), .06, .50, .4, (226, 226, 224)), "cord": ((44, 44, 46), .10, .15, 0., (90, 90, 90)),
    "glass": ((26, 34, 58), .02, .0, 0., (60, 60, 60)), "dark": ((16, 16, 18), .08, .1, 0., (60, 60, 60)),
}


def soft(d, w):
    """1 inside an edge, 0 outside it."""
    return np.clip(.5 - d / w, 0, 1)


def blur(a, n):
    for axis in 0, 1:
        p = [(0, 0)] * a.ndim
        p[axis] = (n + 1, n)
        c = np.cumsum(np.pad(a, p, mode="edge"), axis)
        size = a.shape[axis]
        a = (np.take(c, range(2 * n + 1, 2 * n + 1 + size), axis) - np.take(c, range(size), axis)) / (2 * n + 1)
    return a


def noise(p, scale, seed):
    """Smooth noise in space, from -1 to 1."""
    table = np.random.default_rng(seed).uniform(-1, 1, (32, 32, 32))
    q = p / scale + 100
    i = np.floor(q).astype(int)
    f = q - i
    f = f * f * (3 - 2 * f)
    out = 0
    for k in range(8):
        o = np.array([k & 1, k >> 1 & 1, k >> 2])
        j = (i + o) % 32
        out = out + table[j[..., 0], j[..., 1], j[..., 2]] * np.prod(np.where(o, f, 1 - f), -1)
    return out


class Piece:
    """One piece's part of the picture as it is painted: where in space each of its dots lies, in centimetres."""
    def __init__(self, chart, w, h):
        self.chart, self.size = chart, (w, h)
        pos, nor, got = np.zeros((h, w, 3)), np.zeros((h, w, 3)), np.zeros((h, w), bool)
        for tri, uv, n in zip(chart["points"], chart["uvs"], chart["normals"]):
            q = uv * (w, h)
            (x0, y0), (x1, y1) = np.floor(q.min(0) - .5).astype(int).clip(0), np.ceil(q.max(0) + .5).astype(int)
            x1, y1 = min(x1, w), min(y1, h)
            if x1 <= x0 or y1 <= y0:
                continue
            area = (q[1, 0] - q[0, 0]) * (q[2, 1] - q[0, 1]) - (q[1, 1] - q[0, 1]) * (q[2, 0] - q[0, 0])
            if abs(area) < 1e-6:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
            b = ((gx - q[0, 0]) * (q[2, 1] - q[0, 1]) - (gy - q[0, 1]) * (q[2, 0] - q[0, 0])) / area
            c = ((q[1, 0] - q[0, 0]) * (gy - q[0, 1]) - (q[1, 1] - q[0, 1]) * (gx - q[0, 0])) / area
            a = 1 - b - c
            m = (np.minimum(np.minimum(a, b), c) > -.02) & ~got[y0:y1, x0:x1]
            k = np.stack([a[m], b[m], c[m]], 1)
            pos[y0:y1, x0:x1][m], nor[y0:y1, x0:x1][m] = k @ tri, k @ n
            got[y0:y1, x0:x1] |= m
        if not got.any():
            pos[:], nor[:], got[:] = chart["points"][0].mean(0), chart["normals"][0].mean(0), True
        while not got.all():  # what lies outside takes after its neighbours
            for axis, by in ((0, 1), (0, -1), (1, 1), (1, -1)):
                g, p, n = (np.roll(x, by, axis) for x in (got, pos, nor))
                m = g & ~got
                pos[m], nor[m] = p[m], n[m]
                got |= m
        self.p, self.n = pos, nor / np.maximum(np.linalg.norm(nor, axis=2, keepdims=True), 1e-9)
        self.x, self.y, self.z = np.moveaxis(pos, 2, 0)
        self.u, self.v = np.meshgrid((np.arange(w) + .5) / w, (np.arange(h) + .5) / h)
        colour, self.rough, self.shine, self.worn, self.bare = PAINTS[chart["mat"]]
        self.col = np.ones((h, w, 1)) * np.array(colour, float)
        self.h, self.dark, self.wear = np.zeros((h, w)), np.ones((h, w)), np.zeros((h, w))

    def tint(self, m, colour):
        self.col += (np.array(colour, float) - self.col) * m[..., None]

    def groove(self, d, wide=.05, deep=.03):
        """A cut along d = 0."""
        k = np.exp(-(d / wide) ** 2)
        self.h -= deep * k
        self.dark *= 1 - .55 * k

    def sunk(self, d, deep=.05, wide=.06, shade=.12):
        """All inside d = 0 lies lower."""
        self.h -= deep * soft(d, wide)
        self.dark *= 1 - .5 * np.exp(-(np.minimum(d + .05, 0) / .14) ** 2) * soft(d, .05) - shade * soft(d, wide)
        self.wear = np.maximum(self.wear, .5 * np.exp(-((d - .05) / .05) ** 2))

    def screw(self, a, b, r=.24, colour=(96, 96, 94), slot=.7):
        d = np.hypot(a, b)
        self.dark *= 1 - .7 * np.exp(-((d - r * 1.12) / (r * .2)) ** 2)
        m = soft(d - r, .04)
        self.tint(m, colour)
        self.h += m * .05 * np.sqrt(np.clip(1 - (d / r) ** 2, 0, 1))
        cut = np.abs(a * np.sin(slot) + b * np.cos(slot))
        self.dark *= 1 - .85 * soft(cut - r * .15, .03) * soft(d - r * .82, .04)

    def paint(self, open_to):
        c = self.chart
        if c["paint"]:
            c["paint"](self)
        if c["edge"]:
            d = c["edge"](self)
            self.wear = np.maximum(self.wear, np.exp(-(np.maximum(d, 0) / .07) ** 2))
        fine = noise(self.p, .07, 1)
        mid, big = noise(self.p, .55, 2), noise(self.p, 2.6, 3)
        streak = noise(self.p * (1, 1, .10), .09, 4)
        brushed = c["mat"] in ("alloy", "bright", "dish")
        tone = 1 + self.rough * (.55 * fine + .55 * mid + .8 * big + (.9 if brushed else .25) * streak)
        # the lie of the surface, with what is cut into it, under a light from above
        du, dv = np.gradient(self.p, axis=1), np.gradient(self.p, axis=0)
        h = self.h + (.0009 * fine if not brushed else .0006 * streak)
        gu, gv = np.gradient(h, axis=1), np.gradient(h, axis=0)
        lu, lv = (np.maximum((d * d).sum(2), 3e-5) for d in (du, dv))
        n = self.n - np.clip(gu / lu, -40, 40)[..., None] * du - np.clip(gv / lv, -40, 40)[..., None] * dv
        n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
        out = np.sign(self.n[..., :1])
        light, half = np.array([.30, .92, .25]), np.array([.62, .74, -.26])
        n_ = np.concatenate([n[..., :1] * out, n[..., 1:]], 2)
        if c["bone"] == DRUM and c["mat"] != "dish":  # lit all round as it is where one sees it, for it turns
            way = self.p[..., 1:] - REEL
            way /= np.maximum(np.linalg.norm(way, axis=2, keepdims=True), 1e-9)
            up, on = (n[..., 1:] * way).sum(2), n[..., 2] * way[..., 0] - n[..., 1] * way[..., 1]
            n_[..., 1], n_[..., 2] = (up + on) * .7071, (on - up) * .7071
        lit = .80 + .34 * (n_ @ (light / np.linalg.norm(light)))
        gleam = np.clip(n_ @ (half / np.linalg.norm(half)), 0, 1) ** 14
        shut = .30 + .78 * open_to ** .8
        img = self.col * (tone * lit * shut * self.dark)[..., None]
        img += (gleam * self.shine * 62 * open_to * self.dark * (1 + .25 * mid + .2 * fine))[..., None] * (1, 1, 1.02)
        # worn to the metal at its edges, in chips and scuffs, and rubbed lighter about them
        chips = soft(.62 - self.wear * self.worn - .30 * mid - .22 * fine - .12 * big, .10)
        img += (np.array(self.bare) * (lit * shut * .95)[..., None] - img) * (chips * .85)[..., None]
        img *= (1 + .30 * self.wear * (1 - chips) * self.worn)[..., None]
        scratch = soft(.86 - noise(self.p @ turn((1, 0, 0), 31) * (1, 1, .06), .05, 5) - .12 * big, .06) * .16
        return img * (1 + scratch * (self.shine > .1))[..., None]


def openness(places, facing, points):
    """How much of what is before each place is clear of the gun itself, 0 to 1."""
    r = np.random.default_rng(7)
    e1, e2 = points[:, 1] - points[:, 0], points[:, 2] - points[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1) / 2
    count = np.ceil(area / .004).astype(int)
    t = np.repeat(np.arange(len(points)), count)
    a, b = r.uniform(size=(2, len(t)))
    over = a + b > 1
    a[over], b[over] = 1 - a[over], 1 - b[over]
    cloud = points[t, 0] + a[:, None] * e1[t] + b[:, None] * e2[t]
    ways = 128
    i = np.arange(ways) + .5
    y, turn_ = 1 - 2 * i / ways, np.pi * (1 + 5 ** .5) * i
    dirs = np.c_[np.sqrt(1 - y * y) * np.cos(turn_), y, np.sqrt(1 - y * y) * np.sin(turn_)]
    cell, side = .13, 480
    seen = np.zeros(len(places))
    weight = np.full(len(places), 1e-6)
    middle = (points.reshape(-1, 3).min(0) + points.reshape(-1, 3).max(0)) / 2
    for d in dirs:
        u = np.cross(d, (0, 1, 0) if abs(d[1]) < .9 else (1, 0, 0))
        u /= np.linalg.norm(u)
        v = np.cross(d, u)
        far = np.full((side, side), -1e9)
        q = cloud - middle
        np.maximum.at(far, (((q @ v) / cell + side / 2).astype(int).clip(0, side - 1), ((q @ u) / cell + side / 2).astype(int).clip(0, side - 1)), q @ d)
        cos = facing @ d
        m = np.flatnonzero(cos > .05)
        q = places[m] + facing[m] * .16 - middle
        clear = far[((q @ v) / cell + side / 2).astype(int).clip(0, side - 1), ((q @ u) / cell + side / 2).astype(int).clip(0, side - 1)] < q @ d + .22
        w = cos[m] * (1.25 + d[1])  # more of the light is from above
        seen[m] += w * clear
        weight[m] += w
    return seen / weight


# ---- shapes ----
class Shape:
    def __init__(self):
        self.charts, self.points, self.uvs, self.bones, self.normals, self.of = [], [], [], [], [], []

    def add(self, points, uvs, mat, size, bone=0, crease=42, paint=None, edge=None, share=None, detail=1.):
        """Triangles of one piece, turned smooth where they meet at less than the crease. Their uvs are 0 to 1 over a
        part of the picture of its own, size centimetres wide and high, or over that of an earlier piece."""
        points, uvs = np.asarray(points, float).reshape(-1, 3, 3), np.asarray(uvs, float).reshape(-1, 3, 2).clip(0, 1)
        cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
        length = np.linalg.norm(cross, axis=1)
        keep = length > 1e-7
        points, uvs, cross, length = points[keep], uvs[keep], cross[keep], length[keep]
        flat = cross / length[:, None]
        normals = np.repeat(flat[:, None], 3, 1)
        key = {}
        for t in range(len(points)):
            for c in range(3):
                key.setdefault(tuple(points[t, c].round(4)), []).append((t, c))
        limit = np.cos(np.radians(crease))
        for users in key.values():
            for t, c in users:
                normals[t, c] = sum(cross[o] for o, _ in users if flat[o] @ flat[t] > limit)
        normals /= np.maximum(np.linalg.norm(normals, axis=2, keepdims=True), 1e-9)
        if share is None:
            share = len(self.charts)
            self.charts.append(dict(mat=mat, size=size, paint=paint, edge=edge, detail=detail, bone=bone, points=points, uvs=uvs, normals=normals))
        self.points.append(points), self.uvs.append(uvs), self.normals.append(normals)
        self.bones.append(np.full(len(points), bone)), self.of.append(share)
        return share

    def loft(self, rings, mat, fold=True, **kw):
        """A skin over rings of as many points each, the first of a ring its lowest. Folded, both sides share a picture."""
        rings = np.asarray(rings, float)
        n = rings.shape[1]
        step = np.linalg.norm(np.diff(rings, axis=0), axis=2).max(1)
        run = np.r_[0, np.cumsum(step)]
        round_ = np.linalg.norm(rings - np.roll(rings, -1, 1), axis=2).sum(1).max()
        long = run[-1]
        run /= long
        t = np.arange(n + 1) / n
        if fold:
            t = 1 - np.abs(1 - 2 * t)
        sharp = []  # where along it an edge stands out
        for i in range(1, len(rings) - 1):
            a, b = rings[i] - rings[i - 1], rings[i + 1] - rings[i]
            a, b = (x / np.maximum(np.linalg.norm(x, axis=1, keepdims=True), 1e-9) for x in (a, b))
            out = rings[i] - rings[i].mean(0)
            if (a * b).sum(1).min() < .93 and ((a - b) * out).sum(1).mean() > 0:
                sharp.append(run[i] * long)
        tris, uvs = [], []
        for i in range(len(rings) - 1):
            for k in range(n):
                j = (k + 1) % n
                p = rings[i, k], rings[i, j], rings[i + 1, j], rings[i + 1, k]
                s = (run[i], t[k]), (run[i], t[k + 1]), (run[i + 1], t[k + 1]), (run[i + 1], t[k])
                for q in (0, 1, 2), (0, 2, 3):
                    tris.append([p[m] for m in q])
                    uvs.append([s[m] for m in q])
        if sharp and "edge" not in kw:
            kw["edge"] = lambda c: np.min([np.abs(c.u * long - e) for e in sharp], 0)
        return self.add(tris, uvs, mat, (long, round_ / (2 if fold else 1)), **kw)

    def lathe(self, profile, mat, at=(0, 0, 0), axis=(0, 0, 1), sides=36, square=1., tall=1., fold=None, **kw):
        """profile: along the axis and the radius, from its back to its front. square < 1 makes it boxier, tall higher."""
        axis = np.asarray(axis, float)
        down = np.array([0, -1., 0]) if abs(axis[1]) < .9 else np.array([0, 0, -1.])
        side = np.cross(axis, down)
        a = np.arange(sides) / sides * 2 * np.pi
        c, s = (np.sign(f) * np.abs(f) ** square for f in (np.cos(a).round(9), np.sin(a).round(9)))
        rings = [np.asarray(at) + axis * z + r * (c[:, None] * down * tall + s[:, None] * side) for z, r in np.asarray(profile, float)]
        return self.loft(rings, mat, fold=abs(axis[2]) > .9 if fold is None else fold, **kw)

    def face(self, r, mat, at, axis, sides=36, square=1., tall=1., **kw):
        """A round end, seen from where the axis points."""
        axis = np.asarray(axis, float)
        up = np.array([0, 1., 0]) if abs(axis[1]) < .9 else np.array([1., 0, 0])
        u = np.cross(up, axis)
        a = np.linspace(0, 2 * np.pi, sides + 1)
        c, s = (np.sign(f) * np.abs(f) ** square for f in (np.cos(a).round(9), np.sin(a).round(9)))
        rim = np.asarray(at) + r * (c[:, None] * u + s[:, None] * up * tall)
        st = np.c_[.5 + .5 * c, .5 - .5 * s]
        tris, uvs = [], []
        for k in range(sides):
            tris += [np.asarray(at, float), rim[k], rim[k + 1]]
            uvs += [(.5, .5), st[k], st[k + 1]]
        return self.add(tris, uvs, mat, (2 * r, 2 * r * tall), **kw)

    def slab(self, outline, half, mat, bevel=.12, middle=0., rim=None, paint=None, bone=0, detail=1., steps=2):
        """An outline in z and y, as thick as half each side of x = middle, its edges cut round."""
        o = np.asarray(outline, float)
        if np.sum(o[:, 0] * np.roll(o[:, 1], -1) - np.roll(o[:, 0], -1) * o[:, 1]) < 0:
            o = o[::-1]
        n = len(o)
        before, after = o - np.roll(o, 1, 0), np.roll(o, -1, 0) - o
        nb, na = (np.c_[-e[:, 1], e[:, 0]] / np.maximum(np.linalg.norm(e, axis=1), 1e-9)[:, None] for e in (before, after))
        into = nb + na
        into /= np.maximum((into * nb).sum(1), .35)[:, None]
        low, size = o.min(0), np.ptp(o, axis=0)
        rings = []
        for t in np.linspace(0, np.pi / 2, steps + 1):
            rings.append((o + into * bevel * (1 - np.cos(t)), half - bevel * (1 - np.sin(t))))

        def st(p):
            return np.c_[1 - (p - low)[:, 0] / size[0], 1 - (p - low)[:, 1] / size[1]]

        def edge(c):
            q = np.stack([c.z, c.y], -1)
            inner, best = rings[-1][0], np.full(c.z.shape, 9.)
            for a, b in zip(inner, np.roll(inner, -1, 0)):
                k = np.clip(((q - a) @ (b - a)) / max((b - a) @ (b - a), 1e-9), 0, 1)
                best = np.minimum(best, np.linalg.norm(q - a - k[..., None] * (b - a), axis=2))
            return best

        share = None
        for side in 1, -1:
            tris, uvs = [], []
            inner, x = rings[-1]
            p3, uv = np.c_[np.full(n, middle + side * x), inner[:, 1], inner[:, 0]], st(inner)
            for f in triangulate(inner):
                f = f[::-1] if side > 0 else f
                tris.append(p3[f]), uvs.append(uv[f])
            for (p, xp), (q, xq) in zip(rings, rings[1:]):
                a, b, ta, tb = np.c_[np.full(n, middle + side * xp), p[:, 1], p[:, 0]], np.c_[np.full(n, middle + side * xq), q[:, 1], q[:, 0]], st(p), st(q)
                for k in range(n):
                    j = (k + 1) % n
                    quad, t = [a[k], a[j], b[j], b[k]], [ta[k], ta[j], tb[j], tb[k]]
                    for f in ((0, 1, 2), (0, 2, 3)) if side < 0 else ((2, 1, 0), (3, 2, 0)):
                        tris.append([quad[i] for i in f]), uvs.append([t[i] for i in f])
            share = self.add(tris, uvs, mat, tuple(size), bone, 50, paint, edge, share, detail)
        run = np.r_[0, np.cumsum(np.linalg.norm(after, axis=1))]
        long, x = run[-1], rings[0][1]
        run /= long
        a, b = np.c_[np.full(n, middle + x), o[:, 1], o[:, 0]], np.c_[np.full(n, middle - x), o[:, 1], o[:, 0]]
        tris, uvs = [], []
        for k in range(n):
            j = (k + 1) % n
            q, t = [a[k], a[j], b[j], b[k]], [(run[k], 0), (run[k + 1], 0), (run[k + 1], 1), (run[k], 1)]
            for f in (0, 1, 2), (0, 2, 3):
                tris.append([q[i] for i in f]), uvs.append([t[i] for i in f])
        self.add(tris, uvs, rim or mat, (long, 2 * x), bone, 50, None, lambda c: x - np.abs(c.x - middle), None, detail)

    def box(self, low, high, mat, bevel=.08, **kw):
        (x0, y0, z0), (x1, y1, z1) = low, high
        self.slab([(z0, y0), (z1, y0), (z1, y1), (z0, y1)], (x1 - x0) / 2, mat, bevel, (x0 + x1) / 2, **kw)

    def rope(self, path, r, mat, sides=8, bone=0, **kw):
        path = np.asarray(path, float)
        way = np.gradient(path, axis=0)
        way /= np.linalg.norm(way, axis=1, keepdims=True)
        u = np.cross(way, (1, 0, 0))
        u /= np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-9)
        v = np.cross(way, u)
        a = np.arange(sides) / sides * 2 * np.pi
        rings = path[:, None] + r * (np.cos(a)[None, :, None] * u[:, None] + np.sin(a)[None, :, None] * v[:, None])
        self.loft(rings, mat, fold=False, bone=bone, crease=80, **kw)

    def pack(self, density):
        """A place for each part of the picture, tallest first, in rows; None if they do not all fit."""
        want = [[max(int(np.ceil(s * density * c["detail"])), 6) for s in c["size"]] for c in self.charts]
        turned = [h > w for w, h in want]
        order = sorted(range(len(want)), key=lambda i: -min(want[i]))
        x = y = row = 0
        out = [None] * len(want)
        for i in order:
            w, h = sorted(want[i], reverse=True)
            if w + 6 > WIDE:
                return None
            if x + w + 6 > WIDE:
                x, y, row = 0, y + row, 0
            out[i] = x + 3, y + 3, want[i][0], want[i][1], turned[i]
            x, row = x + w + 6, max(row, h + 6)
        return out if y + row <= HIGH else None

    def picture(self):
        """Paints every piece, and puts its uvs in its place."""
        low, high = 5., 200.
        for _ in range(24):
            mid = (low + high) / 2
            low, high = (mid, high) if self.pack(mid) else (low, mid)
        places = self.pack(low)
        # what turns is shaded by what turns with it alone, or the shade of the rest would go round on it
        solid, turning = (np.concatenate([p for p, b in zip(self.points, self.bones) if b[0] in of]) for of in ((0, DRUM), (DRUM,)))
        pieces = [Piece(c, w, h) for c, (_, _, w, h, _) in zip(self.charts, places)]
        places_, facing = (np.concatenate([getattr(p, k).reshape(-1, 3) for p in pieces]) for k in "pn")
        turns = np.concatenate([np.full(p.p.shape[0] * p.p.shape[1], p.chart["bone"] == DRUM) for p in pieces])
        clear = np.zeros(len(turns))
        for of, by in (~turns, solid), (turns, turning):
            clear[of] = openness(places_[of], facing[of], by)
        out, at = np.zeros((HIGH, WIDE, 3)), 0
        for piece, (x, y, w, h, turned) in zip(pieces, places):
            o = blur(clear[at:at + w * h].reshape(h, w), 2)
            at += w * h
            img = piece.paint(o)
            if turned:
                img, w, h = img.transpose(1, 0, 2), h, w
            out[y - 3:y + h + 3, x - 3:x + w + 3] = np.pad(img, ((3, 3), (3, 3), (0, 0)), mode="edge")
        uvs = []
        for uv, i in zip(self.uvs, self.of):
            x, y, w, h, turned = places[i]
            q = .5 + uv * (w - 1, h - 1)
            if self.charts[i]["mat"] == "glass":
                print("the glass, for src/d3d/glass.cpp:", *(round(k, 5) for k in ((x + w / 2) / WIDE, (y + h / 2) / HIGH, w / 2 / WIDE, h / 2 / HIGH)))
            uvs.append((q[..., ::-1] if turned else q) / (WIDE, HIGH) + np.array([x / WIDE, y / HIGH]))
        print(f"{len(places)} parts of the picture, {low:.0f} dots to a centimetre")
        return Image.fromarray(np.clip(out, 0, 255).astype("u1")), np.concatenate(uvs)

    def all(self):
        return tuple(np.concatenate(x) for x in (self.points, self.normals, self.bones))


def triangulate(o):
    """Ears cut off an outline that runs anticlockwise."""
    left, out = list(range(len(o))), []

    def cross(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    while len(left) > 3:
        ears = []
        for i in range(len(left)):
            a, b, c = left[i - 1], left[i], left[(i + 1) % len(left)]
            if cross(o[a], o[b], o[c]) <= 1e-9:
                continue
            if any(cross(o[a], o[b], o[p]) > 1e-9 and cross(o[b], o[c], o[p]) > 1e-9 and cross(o[c], o[a], o[p]) > 1e-9
                   for p in left if p not in (a, b, c)):
                continue
            ears.append(((o[a] - o[c]) @ (o[a] - o[c]), i))
        i = min(ears)[1] if ears else int(np.argmin([abs(cross(o[left[k - 1]], o[left[k]], o[left[(k + 1) % len(left)]])) for k in range(len(left))]))
        out.append((left[i - 1], left[i], left[(i + 1) % len(left)]))
        left.pop(i)
    out.append(tuple(left[:3]))
    return np.array(out)


def rounded(points, radius, steps=4):
    """An outline with its corners cut round."""
    p, out = np.asarray(points, float), []
    for i in range(len(p)):
        a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]
        r = radius[i] if np.ndim(radius) else radius
        da, dc = (a - b) / np.linalg.norm(a - b), (c - b) / np.linalg.norm(c - b)
        r = min(r, np.linalg.norm(a - b) * .45, np.linalg.norm(c - b) * .45)
        for t in np.linspace(0, 1, steps + 1):
            out.append((1 - t) ** 2 * (b + da * r) + 2 * t * (1 - t) * b + t * t * (b + dc * r))
    return np.array(out)


BARREL = 2.1   # the barrel's line above the top of the grip
SIGHT = 9.0    # and the sight's
REEL = 4.9, -11.0  # the middle of the reel, up and ahead
MUZZLE = 20.4
LONGER, WIDER, SPREAD = 2.15, 1.9, 3.4  # the hook against the film's: its length, its shaft, its barbs
HOOK = 1       # the bone of the hook and what of the cord hangs from it
DRUM = 3       # and the reel's, which turns (2 is the left arm's)


def inside(c, z0, z1, y0, y1, r):
    """How far each dot is outside a box with round corners on the gun's side."""
    a, b = np.abs(c.z - (z0 + z1) / 2) - (z1 - z0) / 2 + r, np.abs(c.y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
    return np.hypot(np.maximum(a, 0), np.maximum(b, 0)) + np.minimum(np.maximum(a, b), 0) - r


# The outline of the grip from its top down: height, front, back, half its width
GRIP = ((.3, 3.5, -3.75, 1.35), (-.35, 3.25, -3.3, 1.42), (-1.1, 2.95, -2.72, 1.5), (-2.1, 2.52, -2.6, 1.58), (-3.4, 1.95, -2.98, 1.62),
        (-5.4, 1.02, -3.88, 1.6), (-7.6, 0., -4.92, 1.56), (-9.6, -.95, -5.85, 1.53), (-10.5, -1.4, -6.22, 1.5),
        (-10.95, -1.75, -6.2, 1.38), (-11.15, -2.2, -5.85, 1.1))


def paint_grip(c):
    y, front, back, _ = np.array(GRIP)[::-1].T
    f, b = np.interp(c.y, y, front), np.interp(c.y, y, back)
    across = (c.z - (f + b) / 2) / ((f - b) / 2)  # 1 at its front, -1 at its back
    row = (-c.y + c.z * .07 - 1.15) / .74
    k = np.round(row)
    near = (row - k) * .74
    ends = np.where(np.abs(k - 5) < 1.5, np.maximum(np.abs(across) - .66, .34 - np.abs(across)), np.abs(across) - .66) * 2.6
    on = (k >= 0) & (k <= 12)
    d = np.hypot(np.maximum(ends, 0), near)
    d = np.where(on, d, 9)
    c.h -= .07 * np.exp(-(d / .085) ** 2) - .035 * np.exp(-(np.where(on, np.hypot(np.maximum(ends, 0), near + .19), 9) / .11) ** 2)
    c.dark *= 1 - .62 * np.exp(-(d / .075) ** 2)
    c.wear = np.maximum(c.wear, .55 * np.exp(-(np.where(on, np.hypot(np.maximum(ends, 0), near - .13), 9) / .05) ** 2))
    side = np.abs(c.n[..., 0]) > .5
    z, y = c.z + 1.05, c.y + 4.85
    r = np.where(side, np.hypot(z, y), 9)
    c.sunk(r - .46, .05)
    c.screw(np.where(side, z, 9), y, .34, (52, 52, 52), .5)
    c.dark *= 1 - .8 * soft(r - .13, .04)


def paint_receiver(c):
    side = np.abs(c.n[..., 0]) > .3
    d = np.where(side, inside(c, 3.0, 7.6, 1.2, 2.72, .22), 9)
    c.tint(soft(d, .05), (24, 24, 27))
    c.sunk(d, .12, .05, .35)
    c.tint(soft(np.where(side, inside(c, 3.4, 7.2, 1.95, 2.2, .1), 9), .06), (62, 62, 66))
    slope = np.where(side, np.maximum(inside(c, -4.35, 1.1, .8, 2.02, .1), (c.z * .6 + c.y - 2.45) * .85), 9)
    c.tint(soft(slope, .05), (30, 30, 33))
    c.sunk(slope, .07, .05, .1)
    c.groove(np.where(side, c.y - 3.05, 9), .035, .02)
    for z, y in ((2.35, 1.95), (1.35, 2.3), (-4.45, 2.05), (8.75, 1.95)):
        c.screw(np.where(side, c.z - z, 9), c.y - y, .17, (104, 102, 96), z)
    for z in 8.95, -4.55:
        c.groove(c.z - z, .035, .02)


def paint_strip(c):
    d = inside(c, -6.6, 10.5, .29, .81, .25)
    c.sunk(d, .06, .07, .05)


def paint_frame(c):
    c.screw(c.z - 4.25, c.y + .85, .3, (70, 70, 74), 1.)
    c.screw(c.z - 5.35, c.y + .32, .15, (128, 126, 118), .3)
    c.screw(c.z - 3.6, c.y + 2.3, .13, (24, 24, 26), .3)


def paint_base(c):
    c.groove(c.y - 4.85, .05, .04)
    c.groove(c.y - 3.75, .035, .02)
    for z in 4.7, -3.2:
        c.screw(c.z - z, c.y - 4.3, .2, (46, 46, 48), .9)


def paint_ring(c):
    side = np.abs(c.n[..., 0]) > .6
    for y in SIGHT + 1, SIGHT - 1:
        c.screw(np.where(side, c.z - np.where(c.z > 0, 4.4, -2.8), 9), c.y - y, .2, (34, 34, 36), .4)
    c.groove(np.where(side, c.y - SIGHT, 9), .035, .03)


def rings_at(*places, wide=.045, deep=.035, knurl=None):
    def paint(c):
        for z in places:
            c.groove(c.z - z, wide, deep)
        if knurl:
            a, b = knurl
            turn_ = np.arctan2(c.x, c.y - BARREL) * 2.2
            k = np.cos((turn_ + c.z) * 26) * np.cos((turn_ - c.z) * 26)
            m = soft(np.maximum(a - c.z, c.z - b), .05)
            c.h += .012 * k * m
            c.dark *= 1 - .22 * m * (k < 0)
    return paint


def paint_tail(c):
    c.groove(c.z + 6.0, .05, .04)
    side = np.abs(c.n[..., 0]) > .5
    c.screw(np.where(side, c.z + 6.9, 9), c.y - 2.45, .17, (120, 118, 110), 1.2)
    c.screw(np.where(side, c.z + 8.1, 9), c.y - 1.55, .13, (128, 112, 70), .2)


HOLLOWS, HOLLOW, BOSS = 1.68, .64, .92  # of the reel's cover: how far out the five are, how wide, and the middle


def paint_dish(c):
    """The reel's cover, turned on a lathe: what its shape has not."""
    y, z = c.y - REEL[0], c.z - REEL[1]
    r, a = np.hypot(y, z), np.arctan2(y, z)
    c.dark *= 1 + .06 * np.cos(2 * (a - .8)) + .025 * np.sin(r * 60)
    for k in range(5):
        t = hollow_way(k)
        d = np.hypot(z - HOLLOWS * np.cos(t), y - HOLLOWS * np.sin(t))
        c.dark *= 1 - .30 * soft(d - HOLLOW * .86, .10)
        c.wear = np.maximum(c.wear, .75 * np.exp(-((d - HOLLOW - .05) / .04) ** 2))
    for at in BOSS * .93, .52:
        c.wear = np.maximum(c.wear, .8 * np.exp(-((r - at + .05) / .04) ** 2))
    c.dark *= 1 - .9 * soft(r - .11, .04)
    c.dark *= 1 - .5 * soft(2.38 - r, .08)


def paint_elbow(c):
    """The tube the reel is let into: a seam where it begins, and rubbed bright where the drum meets it."""
    c.groove(c.z + 8.05, .045, .035)
    r = np.where(np.abs(c.x) < 1.35, np.hypot(c.z - REEL[1], c.y - REEL[0]), 9)
    c.dark *= 1 - .45 * np.exp(-(np.maximum(r - 2.7, 0) / .16) ** 2)


def hollow_way(k):
    return np.pi * 1.5 + 2 * np.pi / 5 * k


def cover(s, side, at, share):
    """That cover: a plate with five cups sunk in it, and a stepped boss standing out in the middle."""
    tris, wide, n = [], 2.47, 22

    def put(z, y, out):
        return np.stack([at + side * out, REEL[0] + y, REEL[1] + z], -1)

    def skin(rings):
        for a, b in zip(rings, rings[1:]):
            for i in range(len(a) - 1):
                tris.extend([a[i], a[i + 1], b[i + 1], a[i], b[i + 1], b[i]])
    for k in range(5):
        t, half = hollow_way(k), np.pi / 5
        corners = []
        for r in BOSS, wide:  # the angles its fifth's corners are seen at from the cup's middle, so that they are met
            corners.append(np.arctan2(r * np.sin(half), r * np.cos(half) - HOLLOWS))
        a = np.sort(np.r_[np.linspace(0, 2 * np.pi, n + 1), corners, 2 * np.pi - np.array(corners)])
        ways = np.c_[np.cos(a), np.sin(a)]
        reach = []
        for u, v in ways:  # to the edge of the fifth: the boss, the rim, or the line to the next
            far = [np.sqrt(wide ** 2 - (HOLLOWS * v) ** 2) - HOLLOWS * u]
            inside_ = BOSS ** 2 - (HOLLOWS * v) ** 2
            if u < 0 and inside_ > 0:
                far.append(-HOLLOWS * u - np.sqrt(inside_))
            down = abs(v) * np.cos(half) - u * np.sin(half)
            if down > 1e-9:
                far.append(HOLLOWS * np.sin(half) / down)
            reach.append(min(far))
        rings = []
        for r, out in ((np.array(reach), 0.), (HOLLOW + .05, 0.), (HOLLOW, -.035), (HOLLOW * .93, -.30), (HOLLOW * .84, -.40), (HOLLOW * .62, -.43), (0., -.43)):
            p, q = HOLLOWS + ways[:, 0] * r, ways[:, 1] * r
            rings.append(put(p * np.cos(t) - q * np.sin(t), p * np.sin(t) + q * np.cos(t), np.full(len(a), out)))
        skin(rings)
    a = np.linspace(0, 2 * np.pi, 29)
    skin([put(r * np.cos(a), r * np.sin(a), np.full(len(a), out)) for r, out in
          ((BOSS, 0.), (BOSS * .97, .26), (BOSS * .90, .32), (.60, .32), (.55, .27), (.52, .32), (.49, .50), (.43, .55), (.13, .55), (.10, .40), (0., .40))])
    p = np.array(tris).reshape(-1, 3, 3)
    n_ = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    if np.median(n_[:, 0]) * side < 0:
        p = p[:, ::-1]
    uv = np.stack([.5 - (p[..., 2] - REEL[1]) / wide / 2, .5 - (p[..., 1] - REEL[0]) / wide / 2], -1)
    return s.add(p, uv, "dish", (2 * wide, 2 * wide), crease=38, paint=paint_dish, share=share, detail=1.7, bone=DRUM)


def paint_drum(c):
    c.groove(np.abs(c.x) - .92, .045, .04)
    a = np.arctan2(c.y - REEL[0], c.z - REEL[1])
    m = soft(np.abs(c.x) - .72, .05)
    k = np.cos(a * 60)
    c.h += .02 * k * m
    c.dark *= 1 - .25 * m * (k < 0)


def paint_turret(c):
    y, z = c.y - SIGHT - .55, c.z - .5
    r, a = np.hypot(y, z), np.arctan2(y, z)
    c.groove(r - 1.12, .04, .04)
    c.groove(r - .72, .04, .03)
    marks = soft(np.abs(r - .93) - .08, .03) * (np.cos(a * 20) > .72)
    c.tint(marks * .85, (190, 140, 62))
    c.tint(soft(np.hypot(z, y) - .1, .04) * .8, (190, 140, 62))
    cut = soft(np.abs(z * .8 + y * .6) - .09, .04) * soft(r - .6, .05)
    c.dark *= 1 - .7 * cut


def paint_knob(c):
    a = np.arctan2(c.x, c.z - (.0 if c.y.mean() > 9 else .5))
    k = np.cos(a * 26)
    c.h += .03 * k
    c.dark *= 1 - .3 * (k < 0)


def paint_glass(c):
    x, y = c.x, c.y - SIGHT
    r = np.hypot(x, y)
    c.tint(np.clip(1 - np.hypot(x + .25, y - .3) / 1.1, 0, 1) * .8, (96, 60, 74))
    c.tint(np.exp(-(((np.abs(x) - .45) / .2) ** 2 + ((y - .5) / .12) ** 2)) * .8, (190, 205, 235))
    c.dark *= 1 - .7 * soft(1.02 - r, .1)


def paint_mouth(c):
    r = np.hypot(c.x, c.y - BARREL)
    c.groove(r - 1.0, .05, .05)
    c.dark *= 1 - .85 * soft(r - .52, .08)


def paint_cord(c):
    a = c.v * 2 * np.pi
    k = np.sin(a + c.u * 150) * np.sin(a - c.u * 150)
    c.dark *= 1 + .45 * k


def gun():
    s = Shape()
    slate = "slate"
    # the grip, raked back, round before and behind
    n = 36
    a = np.arange(n) / n * 2 * np.pi
    along, across = (np.sign(f) * np.abs(f) ** .72 for f in (np.cos(a).round(9), np.sin(a).round(9)))
    rings = [np.c_[-across * w, np.full(n, y), (f + b) / 2 + along * (f - b) / 2] for y, f, b, w in GRIP]
    s.loft(rings, "grip", paint=paint_grip, crease=60)
    end = rings[-1]
    s.add([(end.mean(0), end[k], end[(k + 1) % n]) for k in range(n)], [((.5, .5), (0, 0), (1, 0))] * n, "grip", (1., 1.))
    # the frame beneath the bright strip, and the trigger's guard, one piece with it
    hole = [(7.0 + 1.98 * np.cos(t), -2.12 + 1.78 * np.sin(t)) for t in np.linspace(np.radians(52), np.radians(-232), 25)]
    guard = [(8.22, .1), *hole, (5.78, .1), (1.2, .1), (1.2, -3.65), (2.3, -3.62), (3.5, -3.32), (4.5, -3.42), (5.4, -3.95), (6.3, -4.3), (7.3, -4.33),
             (8.3, -4.0), (9.0, -3.3), (9.3, -2.3), (9.35, .1)]
    s.slab(guard, .62, "black", .14, paint=paint_frame)
    s.box((-.62, -.62, 5.6), (.62, .1, 8.5), "black", .1)
    s.slab(rounded([(1.5, .1), (-3.4, .1), (-4.9, .1), (-5.2, -.35), (-3.6, -.6), (1.5, -.6)], .15, 2), .9, "black", .1, detail=.6)
    for z in 8.4, 10.4, -5.6, -6.6:  # what the strip is held by
        s.lathe([(-.02, .36), (.2, .36), (.28, .28)], "black", (0, .0, z), (0, -1, 0), 14, detail=.6)
        s.face(.28, "black", (0, -.28, z), (0, -1, 0), 14, detail=.6)
    s.slab(rounded([(6.35, -.4), (5.85, -1.05), (5.62, -1.9), (5.75, -2.75), (6.3, -3.4), (6.12, -3.62), (5.4, -3.05), (5.14, -2.0), (5.3, -1.0), (5.45, -.4)],
                   .22, 2), .36, "dish", .12)
    # the bright strip along it
    s.slab(rounded([(-7.4, .02), (11.35, .02), (11.35, 1.08), (-7.4, 1.08)], .14, 3), 1.62, "alloy", .13, paint=paint_strip)
    # the receiver: a round top, its slot with the bolt, and the tubes before and behind it
    s.lathe([(-4.7, 1.15), (-4.7, 1.45), (-4.6, 1.56), (9.1, 1.56), (9.2, 1.45), (9.2, 1.1)], slate, (0, BARREL, 0), sides=40, square=.78, paint=paint_receiver)
    for side in 1, -1:
        at = np.array([1.35 * side, 2.32, 7.0])
        s.lathe([(0, .3), (.55, .3), (.55, .5), (.62, .56), (.98, .56), (1.05, .5)], "black", at, (side, 0, 0), 22)
        s.face(.5, "black", at + (1.05 * side, 0, 0), (side, 0, 0), 22, edge=lambda c: .5 - np.hypot(c.z - 7.0, c.y - 2.32))
    s.lathe([(9.0, 1.34), (13.0, 1.34)], "black", (0, BARREL, 0), paint=rings_at(9.7, 12.2))
    s.lathe([(-7.75, 1.3), (-4.6, 1.3)], "black", (0, BARREL, 0), paint=paint_tail)
    # the flared collar at the muzzle
    s.lathe([(12.5, 1.36), (12.55, 1.62), (13.0, 1.66), (13.05, 1.5), (13.3, 1.5), (13.4, 1.9), (13.7, 2.1), (14.4, 2.22), (16.6, 2.3), (18.6, 2.22), (19.7, 2.06),
             (20.25, 1.9), (MUZZLE, 1.72), (MUZZLE, 1.32), (19.5, 1.2)], slate, (0, BARREL, 0), sides=44, crease=34,
            paint=rings_at(14.25, 14.45, 18.85))
    s.face(1.22, "black", (0, BARREL, 19.5), (0, 0, 1), paint=paint_mouth)
    # the reel: a deep cup across the gun, lying in one piece of tube: round below, square above, its top
    # hollowed after the drum and as wide
    n = 64
    a = np.arange(n) / n * 2 * np.pi
    body = []
    for z, wide, horn, slant in ((-7.65, 1.32, 0, 0), (-7.78, 1.42, 0, 0), (-8.02, 1.43, .02, 0), *((z, 1.43, .02, .57 * min(max((-9.5 - z) / 2, 0), 1)) for z in np.linspace(-8.35, -12.5, 26)),
                                 (-12.62, 1.38, .0, .57), (-12.7, 1.28, .0, .57)):
        square = min(max((-7.78 - z) / .7, 0), 1)
        wide -= .12 * square
        power = np.where(np.cos(a) < 0, .82 + (.10 - .82) * square, .82)
        across, up = (np.sign(f) * np.abs(f) ** power for f in (np.sin(a).round(9), -np.cos(a).round(9)))
        y = BARREL + up * (wide + (horn + .12 * square) * (up > 0))
        for _ in range(12):  # as high as the drum lets it be there
            at = z - slant * (y - BARREL)
            room = REEL[0] - np.sqrt(np.maximum(2.72 ** 2 - (at - REEL[1]) ** 2, 0))
            y = np.where(np.abs(at - REEL[1]) < 2.72, np.minimum(y, room), y)
        body.append(np.c_[-across * (wide - .21 * ease((-8.4 - z) / 2.6)), y, z - slant * (y - BARREL)])
    s.loft(body, "black", crease=36, paint=paint_elbow, detail=1.3,
           edge=lambda c: np.minimum(np.minimum(np.abs(c.z + 7.78), np.abs(c.z + .57 * (c.y - BARREL) + 12.65)), np.abs(np.hypot(c.z - REEL[1], c.y - REEL[0]) - 2.74)))
    end = body[-1]
    turned = [(.5 + p[0] / 4, .5 - (p[1] - BARREL) / 5) for p in end]
    s.add([(end.mean(0), end[k], end[(k + 1) % n]) for k in range(n)], [((.5, .5), turned[k], turned[(k + 1) % n]) for k in range(n)], "black", (4, 5), detail=.8)
    reel = np.array([0, *REEL])
    for ahead in -8.9, -11.8:
        for side in 1, -1:
            at = np.array([(1.28 - .21 * ease((-8.4 - ahead) / 2.6)) * side, 1.72, ahead])
            s.lathe([(0, .30), (.07, .30), (.13, .23)], "alloy", at, (side, 0, 0), 14, detail=.8)
            s.face(.23, "alloy", at + (.13 * side, 0, 0), (side, 0, 0), 14, detail=1.2, paint=lambda c, z=ahead: c.groove(c.z - z + (c.y - 1.72) * .6, .05, .06))
    s.lathe([(-1.0, 2.46), (-1.18, 2.5), (-1.23, 2.6), (-1.16, 2.7), (1.16, 2.7), (1.23, 2.6), (1.18, 2.5), (1.0, 2.46)], "black", reel, (1, 0, 0), 48,
            crease=34, paint=paint_drum, bone=DRUM)
    dish = None
    for side in 1, -1:
        dish = cover(s, side, 1.0 * side, dish)
    # the sight's base, and the two broad rings on it
    s.slab(rounded([(-4.1, 3.3), (5.6, 3.3), (5.6, 5.0), (5.45, 5.25), (-3.95, 5.25), (-4.1, 5.0)], .1, 2), 1.02, slate, .14, paint=paint_base)
    for z in 4.4, -2.8:
        s.lathe([(-.9, .9), (-.9, 1.78), (-.8, 1.9), (.8, 1.9), (.9, 1.78), (.9, .9)], slate, (0, SIGHT, z), sides=40, square=.92, tall=1.02, paint=paint_ring)
        s.box((-1.25, 5.1, z - .82), (1.25, SIGHT - 1.5, z + .82), slate, .12)
    # the sight: a plain tube, a housing with its drums, and a glass at each end
    s.lathe([(-7.3, 1.22), (-7.4, 1.32), (-7.35, 1.42), (-6.7, 1.42), (-6.65, 1.36), (6.9, 1.36), (6.98, 1.45), (7.4, 1.45), (7.45, 1.34), (7.35, 1.22)], "scope",
            (0, SIGHT, 0), sides=40, crease=34, paint=rings_at(-6.2, -4.6, 6.2))
    glass = None  # one picture for both, where src/d3d/glass.cpp has it mirror the room
    for z, way in (7.35, 1), (-7.3, -1):
        s.lathe([(0, 1.22), (-.45, 1.12)][::way], "dark", (0, SIGHT, z), (0, 0, 1), 40, detail=.5) if way > 0 else \
            s.lathe([(.45, 1.12), (0, 1.22)], "dark", (0, SIGHT, z), (0, 0, 1), 40, detail=.5)
        glass = s.face(1.13, "glass", (0, SIGHT, z - .45 * way), (0, 0, way), paint=paint_glass, detail=1.2, share=glass)
    s.lathe([(-1.75, 1.3), (-1.7, 1.58), (-1.55, 1.68), (2.2, 1.68), (2.35, 1.58), (2.4, 1.3)], "scope", (0, SIGHT + .1, 0), square=.7)
    for side in 1, -1:
        at = np.array([1.55 * side, SIGHT + .55, .5])
        s.lathe([(0, 1.36), (.42, 1.36), (.5, 1.28)], "scope", at, (side, 0, 0), 36)
        s.face(1.28, "scope", at + (.5 * side, 0, 0), (side, 0, 0), paint=paint_turret, detail=1.3)
    s.lathe([(0, .95), (.75, .95), (.85, .86)], "scope", (0, SIGHT + 1.7, 0), (0, 1, 0), 32, paint=paint_knob)
    s.face(.86, "scope", (0, SIGHT + 2.55, 0), (0, 1, 0), 32)
    s.lathe([(0, 1.0), (.55, 1.0), (.8, .8), (.88, .5)], "black", (0, SIGHT - 1.5, 1.1), (0, -1, 0), 24)
    s.face(.5, "black", (0, SIGHT - 2.38, 1.1), (0, -1, 0), 24)
    # the hook in the muzzle: a shaft, a point and four barbs, and the cord made fast to it
    # larger than the film's, whose barbs the collar would hide from the one who holds it
    def big(z, r, wider=WIDER):
        return MUZZLE + (z - MUZZLE) * LONGER, r * wider
    s.lathe([big(*p) for p in ((18.9, .3), (22.4, .3), (22.5, .44), (22.9, .44), (23.0, .3), (23.4, .3), (23.5, .36), (23.6, .3), (24.6, .3), (25.3, .22), (25.35, .27), (26.8, .02))],
            "bright", (0, BARREL, 0), sides=20, bone=HOOK, fold=False)
    flat = edge_ = None
    for k in range(4):
        a = np.pi / 4 + np.pi / 2 * k
        out, side = np.array([np.cos(a), np.sin(a), 0]), np.array([-np.sin(a), np.cos(a), 0])
        base = np.array([0, BARREL, 0])

        def at(r, z, w):
            return base + out * r + side * w + np.array([0, 0, z])
        edge = [big(z, r, wider)[::-1] for r, z, wider in ((.15, 24.6, WIDER), (.55, 23.5, SPREAD * .8), (1.25, 21.9, SPREAD), (.80, 22.4, SPREAD), (.25, 23.1, WIDER))]
        for w in .26, -.26:
            p = [at(r, z, w * (.35 if i == 2 else 1)) for i, (r, z) in enumerate(edge)]
            fan = [(0, i, i + 1) for i in range(1, 4)]
            # facing sideways, away from the barb's middle
            n = np.cross(p[1] - p[0], p[2] - p[0]) @ side
            for t in fan:
                t = t if n * w > 0 else t[::-1]
                flat = s.add([p[i] for i in t], [(.2 + .1 * i, .3 + .1 * (i % 2)) for i in t], "bright", (1., 1.), HOOK, share=flat)
        for i in range(5):
            j = (i + 1) % 5
            q = [at(*edge[i], w * (.35 if i == 2 else 1)) for w in (.26, -.26)] + [at(*edge[j], w * (.35 if j == 2 else 1)) for w in (-.26, .26)]
            n = np.cross(q[1] - q[0], q[2] - q[0])
            mid = np.mean([at(r, z, 0) for r, z in edge], 0)
            order = (0, 1, 2, 0, 2, 3) if n @ (np.mean(q, 0) - mid) > 0 else (2, 1, 0, 3, 2, 0)
            edge_ = s.add([q[k] for k in order], [((.1, .2, .3, .4)[k], .5) for k in order], "bright", (.6, .6), HOOK, share=edge_)
    # the cord: out of the muzzle beside the hook and up to its tail in a short loop
    t = np.linspace(0, 1, 20)[:, None]
    a, b, c, d = (np.array(p, float) for p in ((0, BARREL - .6, big(22.7, 0)[0]), (-.8, -5.0, 30.0), (-.6, -4.0, 21.3), (-.2, BARREL - .95, 19.5)))
    s.rope((1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d, .22, "cord", bone=HOOK, paint=paint_cord)
    return s


# ---- the hand ----
def turn(axis, degrees):
    axis = np.asarray(axis, float) / np.linalg.norm(axis)
    a = np.radians(degrees)
    x, y, z = axis
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * k + (1 - np.cos(a)) * k @ k


def onto(a, b):
    a, b = (np.asarray(v, float) / np.linalg.norm(v) for v in (a, b))
    axis = np.cross(a, b)
    return np.eye(3) if np.linalg.norm(axis) < 1e-6 else turn(axis, np.degrees(np.arccos(np.clip(a @ b, -1, 1))))


# The game's first-person arms: 37 bones, the root and 18 a side: upper arm, forearm, hand, three each of the middle,
# ring, small and first finger and of the thumb. Where each joint is from the one before it, in metres, the hand flat:
# the lengths a pose of it has to keep. A right hand's x is towards its palm, y to its thumb and z along its fingers.
FINGERS = {
    "middle": ((-.017, .019, .191), (.004, -.002, .062), (0, 0, .057)),
    "ring": ((-.010, -.025, .186), (.007, -.010, .059), (-.002, -.006, .043)),
    "small": ((-.001, -.070, .169), (-.002, -.012, .046), (-.002, -.010, .036)),
    "first": ((-.015, .067, .193), (.004, .011, .052), (-.002, .007, .046)),
    "thumb": ((0, .066, .070), (.013, .039, .044), (.022, .023, .048)),
}
# How it holds the gun, found by the distance of its skin from the grip, the trigger and all it must not be in: in the
# gun's own centimetres and degrees. The first part of a finger from flat, and to the side, then the other two from flat
HAND_AT, HAND_TILT = np.array([-1.9, -4.5, -10.4]), (7.5, -0.5, 0.1)
CURL = {"middle": (39.6, 5.9, 116.9, 183.6), "ring": (44.9, 6.7, 114.9, 186.5),
        "small": (42.6, 5.3, 102.3, 169.0), "first": (14.2, -12.8, 23.6, 61.2)}
THUMB = (-20.8, 11.9, -87.6), (8.0, 16.0)  # its root turned from flat, then its two hinges, which fold it round the grip
UPPER, FORE = .49, .638
ELBOW = -.10, -.03, -1.         # from the wrist, the forearm's way: nearly on from the hand, or the cuff parts from it
SHOULDER = -.1, .30, -1.

GUN_AT = np.array([-.098, -.085, .295])  # the top of the grip in the view, metres left, up and ahead
GUN_TURN = turn((0, 1, 0), 4) @ turn((1, 0, 0), -3)
HAND_TURN = GUN_TURN @ turn((1, 0, 0), HAND_TILT[0]) @ turn((0, 1, 0), HAND_TILT[1]) @ turn((0, 0, 1), HAND_TILT[2])
WRIST = GUN_AT + GUN_TURN @ HAND_AT * GUN


def joints():
    """Every arm bone at rest in the view, 3x4, x y z of its own scaled to the hands' size."""
    out = [None] * 37

    def put(i, r, p):
        out[i] = np.c_[r * HAND, p]

    put(0, np.eye(3), np.zeros(3))
    put(21, HAND_TURN, WRIST)
    way = np.asarray(ELBOW) / np.linalg.norm(ELBOW)
    elbow = WRIST + way * FORE * HAND
    put(20, onto((0, 0, 1), -way), elbow)
    back = np.asarray(SHOULDER) / np.linalg.norm(SHOULDER)
    put(19, onto((0, 0, 1), -back), elbow + back * UPPER * HAND)
    for first, name in zip((22, 25, 28, 31, 34), FINGERS):
        lengths = [np.array(v) for v in FINGERS[name]]
        at = lengths[0]
        for k in range(3):
            on = lengths[min(k + 1, 2)]  # to the next joint
            if name == "thumb":
                (x, y, z), bends = THUMB
                r = turn((1, 0, 0), x) @ turn((0, 1, 0), y) @ turn((0, 0, 1), z)
                for bend in bends[:k]:
                    r = r @ turn(np.cross(lengths[1], lengths[2]), bend)
            else:
                bend = CURL[name]
                fan = bend[1] if k == 0 else np.degrees(np.arctan2(on[1], on[2]))  # side by side
                r = turn((0, 1, 0), bend[(0, 2, 3)[k]]) @ turn((1, 0, 0), fan)
            put(first + k, HAND_TURN @ r, WRIST + HAND_TURN @ at * HAND)
            if k < 2:
                at = at + r @ lengths[k + 1]
    for i in range(1, 19):  # the free left arm is out of the view
        out[i] = np.c_[np.eye(3) * HAND, (.3, -.6, -.8)]
    return out


def gun_matrix():
    return GUN_TURN * GUN, GUN_AT


# ---- its movements: the hand and all in it go as one, bone 0; the hook, bone 1, is away while the game's own flies ----
def ease(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def move(turns, shift, about=WRIST):
    r = turn((1, 0, 0), turns[0]) @ turn((0, 1, 0), turns[1]) @ turn((0, 0, 1), turns[2])
    return np.c_[r, about + np.asarray(shift) - r @ about]


STILL = np.c_[np.eye(3), np.zeros(3)]
AWAY = np.c_[np.eye(3), (0, 0, -5.)]


def sequences():
    out = {}
    n = 81
    a = np.linspace(0, 2 * np.pi, n)
    out["idle"] = [(move((.35 * np.sin(x), .25 * np.sin(x), 0), (0, .0011 * np.sin(x), 0)),) * 2 for x in a]
    out["walk"] = out["start"] = out["end"] = out["reload"] = out["idle"]
    draw = []  # quickly up, past where it rests, and a shake or two until it does
    for t in np.arange(int(DRAWN * FINE) + 1) / FINE:
        k = np.exp(-9.5 * t) * (np.cos(17.5 * t) + 9.5 / 17.5 * np.sin(17.5 * t))
        shake = np.sin(38 * t) * np.exp(-6.5 * t) * ease(t / .12) * ease((DRAWN - t) / .15)
        k *= ease((DRAWN - t) / .1)
        draw.append((move((44 * k - 1.6 * shake, -14 * k + 1.2 * shake, 22 * k + 5 * shake), (-.02 * k, -.17 * k, -.05 * k)),) * 2)
    out["draw"] = draw
    out["holster"] = [(move((52 * k, -12 * k, 18 * k), (-.02 * k, -.21 * k, -.05 * k)),) * 2 for k in ease(np.linspace(0, 1, 18))]
    fire = []
    for f in range(20):  # it kicks as the hook leaves it, and settles; the hook is there again at the end
        k = (f / 2 if f < 2 else np.exp(-(f - 2) / 3.6)) * (1 - ease((f - 13) / 6))
        body = move((-7.5 * k, 1.2 * k, -2 * k), (0, .007 * k, -.024 * k))
        fire.append((body, AWAY if 0 < f < 19 else body))
    out["fire"] = fire
    # not one to be played: how the reel lies, and how once it has turned a little
    r, t = gun_matrix()
    round_ = r @ turn((1, 0, 0), 20) @ np.linalg.inv(r)
    middle = r @ (0, *REEL) + t
    out["reel"] = [(STILL, STILL, STILL), (STILL, STILL, np.c_[round_, middle - round_ @ middle])]
    return out


def strip_of(tris):
    """The triangles as one strip, each run of neighbours joined to the next by triangles without a surface. The
    winding is as given where a triangle starts at an even place, the other way round at an odd one."""
    edge = {}
    for i, t in enumerate(tris):
        for k in range(3):
            edge.setdefault((t[k], t[(k + 1) % 3]), []).append((i, t[(k + 2) % 3]))
    used, out = np.zeros(len(tris), bool), []

    def run(a, b, c, own):
        path, seen = [a, b, c], {own}
        while True:
            p, q = path[-2:]
            way = (p, q) if len(path) % 2 == 0 else (q, p)
            on = next(((i, r) for i, r in edge.get(way, ()) if not used[i] and i not in seen), None)
            if on is None:
                return path, seen
            seen.add(on[0])
            path.append(on[1])

    def free(i):
        t = tris[i]
        return sum(any(not used[j] for j, _ in edge.get((t[(k + 1) % 3], t[k]), ())) for k in range(3))

    # those with the fewest free neighbours first, else they are left alone at the end
    waiting = [(free(i), i) for i in range(len(tris))]
    heapq.heapify(waiting)
    while waiting:
        was, i = heapq.heappop(waiting)
        if used[i]:
            continue
        if (now := free(i)) != was:
            heapq.heappush(waiting, (now, i))
            continue
        t = tris[i]
        path, seen = max((run(*np.roll(t, -k), i) for k in range(3)), key=lambda r: len(r[0]))
        used[list(seen)] = True
        path = [int(v) for v in path]
        if out:
            if len(out) % 2 and len(path) % 2:
                path.reverse()  # it starts at an odd place then, as it must
                out += [out[-1], path[0]]
                out += path
                continue
            out += [out[-1], path[0]]
            if len(out) % 2:
                out.append(path[0])
        out += path
    return out


def record(points, normals, uvs, bones, image, encode=None, shade=None, tints=None):
    """A mesh as the game draws its own, one group, then its picture; and its vertices with their bones. shade: how light
    its vertices are, 0 to 255, by their normals; tints: the colour of each, 0 to 1; else white, for the level's own light to shade."""
    key = np.c_[points.reshape(-1, 3).round(6), normals.reshape(-1, 3).round(3), uvs.reshape(-1, 2).round(5), np.repeat(bones, 3)]
    if tints is not None:
        key = np.c_[key, (np.clip(tints.reshape(-1, 3), 0, 1) * 255).round()]
    table, at = np.unique(key, axis=0, return_inverse=True)
    tris = at.reshape(-1, 3)
    raw = np.zeros((len(table), 7), "<u4")
    raw[:, :3] = table[:, :3].astype("<f4").view("<u4")
    raw[:, 3], raw[:, 4] = pack_normals(-table[:, 3:6]), 0xFFFFFFFF  # the game's normals point into the mesh
    if shade:
        raw[:, 4] = np.clip(shade(table[:, 3:6]), 0, 255).astype("<u4") * 0x10101 | 0xFF000000
    if tints is not None:
        raw[:, 4] = table[:, 9:12].astype("<u4") @ np.array([1 << 16, 1 << 8, 1], "<u4") | 0xFF000000
    raw[:, 5:] = table[:, 6:8].astype("<f4").view("<u4")
    strip = strip_of(tris[:, [0, 2, 1]])  # and an even triangle of a strip faces along them
    if len(table) > 0xFFFF:  # a strip may be longer: its places are sixteen bits, not its length
        sys.exit("too many vertices")
    mesh = struct.pack("<8I", 0x0645584B, 0, len(table), len(strip), 1, 0, 0, 0).ljust(0x60, b"\0")
    mesh += raw.tobytes() + b"\0" + np.array(strip, "<u2").tobytes() + b"\0" * 3
    mesh += struct.pack("<HHII", 0, 0xFFFF, len(strip) - 2, 0x007B01E0)
    levels = (encode or make_xray.levels)(image)
    return struct.pack("<I", len(mesh)) + mesh + struct.pack("<I", 1) + struct.pack("<3I", *image.size, len(levels)) + levels, table


def icon(points, normals):
    """Side on, its muzzle to the right, shaded white on clear: 128x64 at four bits a pixel."""
    w, h, k = 128, 64, 8
    p = np.stack([points[..., 2], points[..., 1], -points[..., 0]], -1)
    n = np.stack([normals[..., 2], normals[..., 1], -normals[..., 0]], -1).mean(1)
    low, high = p.reshape(-1, 3)[:, :2].min(0), p.reshape(-1, 3)[:, :2].max(0)
    size = min((w - 6) / (high - low)[0], (h - 4) / (high - low)[1]) * k
    xy = (p[..., :2] - (low + high) / 2) * size * (1, -1) + (w * k / 2, h * k / 2)
    image = Image.new("L", (w * k, h * k), 0)
    d = ImageDraw.Draw(image)
    light = np.clip(n @ np.array([-.35, .6, .72]), 0, 1)
    for t in np.argsort(p[..., 2].mean(1)):
        if n[t, 2] > 0:
            d.polygon([tuple(q) for q in xy[t]], fill=int(255 * (.4 + .6 * light[t])))
    nib = np.clip(np.round(np.asarray(image.resize((w, h), Image.LANCZOS), float) / 17), 0, 15).astype(int).ravel()
    return (nib[::2] << 4 | nib[1::2]).astype("u1").tobytes()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data", "grapple.pcg"))
    ap.add_argument("--picture", help="also the picture by itself, a PNG")
    args = ap.parse_args()
    shape = gun()
    points, normals, bones = shape.all()
    image, uvs = shape.picture()
    if args.picture:
        image.save(args.picture)
    r, t = gun_matrix()
    turned = normals @ (r / GUN).T
    held, table = record(points @ r.T + t, turned, uvs, bones, image)
    out = b"PCG3" + held + struct.pack("<I", len(table))
    out += np.c_[table[:, :3], -table[:, 3:6], np.tile([1., 0, 0, 0], (len(table), 1))].astype("<f4").tobytes()
    out += np.repeat(table[:, 8:9].astype("u1"), 4, 1).tobytes()
    muzzle = r @ (0, BARREL, MUZZLE + .4) + t
    out += struct.pack("<I3f", 0, *muzzle) + struct.pack("<I3f", 0, *muzzle)
    parts = 4  # what the hand holds, the hook, the left arm, the reel
    out += struct.pack("<II", parts, len(ROLES))
    moves = sequences()
    for role in ROLES:
        frames = np.array([(*f[:2], STILL, f[-1] if len(f) > 2 else f[0]) for f in moves[role]])
        out += struct.pack("<If", len(frames), FINE if role == "draw" else RATE) + frames.astype("<f4").tobytes()
    # for others' hands and the ground: the console's metres, its grip where a pistol's is
    out += record((points + (0, 4, 1)) * .0145, normals, uvs, bones * 0, image.resize((WIDE // 2, HIGH // 2), Image.LANCZOS))[0]
    out += b"ARMS" + struct.pack("<II", 1, 37)
    for i, fit in enumerate(joints()):
        out += struct.pack("<I12f", 2 if 1 <= i <= 18 else 0, *fit.ravel())
    out += b"ICON" + icon(points, normals)
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(out)
    print(f"{len(points)} triangles, {len(table)} vertices, {len(out)} bytes: {args.out}")


if __name__ == "__main__":
    main()
