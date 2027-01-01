"""What the shaping works with: the console's mesh with its points at one place counted as one, and a fine mesh as a surface that
can be evened out. Places in metres, Y up, Z forward."""
import numpy as np

import models
from characters import floats


def unit(a):
    return a / (np.linalg.norm(a, axis=-1, keepdims=True) + 1e-12)


def ramp(a, b, x):
    """0 up to a, 1 from b on, and an even climb between them."""
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def welded(places):
    """The number of each vertex's place, and one vertex of each place."""
    _, first, where = np.unique(np.rint(places * 20000).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    return where.ravel(), first


class Console:
    """The console's mesh: its triangles over all groups, and its vertices' whole bone shares."""

    def __init__(self, box):
        self.box, self.places, self.normals = box, box.places, models.unpack_normals(box.raw[:, 3])
        self.uv = floats(box.raw[:, 5:7])
        strips = [np.array(models.triangles(s)) for _, s in box.groups]
        self.triangles = np.concatenate(strips)
        self.group = np.repeat(np.arange(len(strips)), [len(t) for t in strips])
        self.where, _ = welded(self.places)
        self.count = self.where.max() + 1
        self.faces = self.where[self.triangles]  # by place
        bones = box.raw[:, 7]
        first, second, share = (bones & 255).astype(int), (bones >> 8 & 255).astype(int), (bones >> 16) / 65535
        self.shares, rows = np.zeros((len(self.places), 256)), np.arange(len(self.places))
        self.shares[rows, first] += share
        self.shares[rows, second] += 1 - share

    def mean(self, values):
        """The mean at each place."""
        out = np.zeros((self.count,) + values.shape[1:])
        np.add.at(out, self.where, values)
        return out / np.bincount(self.where)[:, None]

    def in_group(self, g):
        out = np.zeros(self.count, bool)
        out[np.unique(self.faces[self.group == g])] = True
        return out

    def neighbours(self):
        f = self.faces
        e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
        return np.unique(np.r_[e, e[:, ::-1]], axis=0)

    def normals_of(self, places):
        """The triangles' normals at each place, by their angles there."""
        f = self.faces
        flat, out = unit(np.cross(places[f[:, 1]] - places[f[:, 0]], places[f[:, 2]] - places[f[:, 0]])), np.zeros_like(places)
        for k in range(3):
            a, b = places[f[:, (k + 1) % 3]] - places[f[:, k]], places[f[:, (k + 2) % 3]] - places[f[:, k]]
            angle = np.arccos(np.clip((unit(a) * unit(b)).sum(1), -1, 1))
            np.add.at(out, f[:, k], flat * angle[:, None])
        return unit(out)


class Surface:
    """A mesh's places, each once, and the triangles between them."""

    PULL, BACK = 0.55, -0.57  # one after the other they take corners off and leave the size

    def __init__(self, places, triangles):
        self.where, self.first = welded(places)
        self.places = places[self.first]
        f = self.where[triangles]
        self.faces = f = f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 0] != f[:, 2])]
        e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
        self.a, self.b = np.unique(np.r_[e, e[:, ::-1]], axis=0).T
        self.each = 1 / np.maximum(np.bincount(self.a, minlength=len(self.places)), 1)[self.a]

    def around(self, values):
        """The mean of each place's neighbours."""
        return np.stack([np.bincount(self.a, self.each * v[self.b], len(self.places)) for v in values.T], 1)

    def normals(self, places):
        f, out = self.faces, np.zeros_like(places)
        n = np.cross(places[f[:, 1]] - places[f[:, 0]], places[f[:, 2]] - places[f[:, 0]])
        for k in range(3):
            np.add.at(out, f[:, k], n)
        return unit(out)

    def soft_normals(self, places):
        n = self.normals(places)
        for _ in range(4):
            n = unit(n + 0.6 * (self.around(n) - n))
        return n

    def evened(self, places, much, rounds):
        for _ in range(rounds):
            for k in (self.PULL, self.BACK):
                places = places + k * np.sqrt(much) * (self.around(places) - places)
        return places

    def shaded(self, normals, places, much):
        """The vertices' normals, turned to those of the new places by how much."""
        much, sign = much[self.where], np.sign((self.normals(self.places)[self.where] * normals).sum(1).mean())
        return unit(normals * (1 - much) + sign * self.soft_normals(places)[self.where] * much)


def smooth_line(x, y):
    """A line through points that never overshoots them (Fritsch and Carlson's), as a function."""
    x, y = np.array(x, float), np.array(y, float)
    h = np.diff(x)
    m = np.diff(y) / h
    slope = np.zeros(len(x))
    a, b = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
    same = np.sign(m[1:]) * np.sign(m[:-1]) > 0
    slope[1:-1][same] = 1 / ((a[same] / m[:-1][same] + b[same] / m[1:][same]) / (a + b)[same])

    def end(h0, h1, m0, m1):
        d = ((2 * h0 + h1) * m0 - h0 * m1) / (h0 + h1)
        if np.sign(d) != np.sign(m0):
            return 0.0
        return 3 * m0 if np.sign(m0) != np.sign(m1) and abs(d) > 3 * abs(m0) else d

    slope[0], slope[-1] = end(h[0], h[1], m[0], m[1]), end(h[-1], h[-2], m[-1], m[-2])

    def at(q):
        i = np.clip(np.searchsorted(x, q, "right") - 1, 0, len(h) - 1)
        t = (slope[i] + slope[i + 1] - 2 * m[i]) / h[i]
        s = q - x[i]
        return y[i] + s * (slope[i] + s * ((m[i] - slope[i]) / h[i] - t + s * t / h[i]))
    return at
