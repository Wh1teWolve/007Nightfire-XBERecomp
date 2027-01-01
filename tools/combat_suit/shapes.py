"""Shapes for the suit's pieces, drawn over its picture: triangles of (place in 1024ths of it, height in millimetres, tilt)."""

import numpy as np

A = np.array


def _out(p, closed=True):
    """outward normals at a loop's corners, long enough to keep a mitred edge parallel"""
    a = np.roll(p, 1, 0)
    b = np.roll(p, -1, 0)
    f = lambda v: v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-9)
    t1, t2 = f(p - a), f(b - p)
    area = 0.5 * np.sum(p[:, 0] * b[:, 1] - b[:, 0] * p[:, 1])
    s = 1 if area > 0 else -1
    n1, n2 = (np.c_[t[:, 1], -t[:, 0]] * s for t in (t1, t2))
    m = f(n1 + n2)
    return m / np.maximum((m * n1).sum(1, keepdims=True), 0.5)


def fillet(p, r, seg=2):
    p = A(p, float)
    o = []
    for i in range(len(p)):
        a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]
        u, v = a - b, c - b
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        d = min(r, lu * 0.45, lv * 0.45)
        s, e = b + u / lu * d, b + v / lv * d
        for t in np.linspace(0, 1, seg + 1):
            o.append((1 - t) ** 2 * s + 2 * t * (1 - t) * b + t * t * e)
    return A(o)


UP = np.zeros(2)


def pad(p, H, bevel=5, crown=0, r=6):
    """a filled outline: walls, a rounded edge and a top, fuller in the middle by crown"""
    p = fillet(p, r)
    n = _out(p)
    c = p.mean(0)
    m = n / np.linalg.norm(n, axis=1, keepdims=True)
    C = [(p + n * 1, -1.5, m * 3), (p, 0.6 * H, m * 1.4), (p - n * bevel, H, m * (0.15 + 0.03 * crown))]
    if crown:
        q = p - n * bevel
        C.append((q + (c - q) * 0.4, H + 0.7 * crown, m * 0.04))
    o = []
    k = len(p)
    for (a, ha, na), (b, hb, nb) in zip(C, C[1:]):
        for i in range(k):
            j = (i + 1) % k
            o += [
                [(a[i], ha, na[i]), (a[j], ha, na[j]), (b[j], hb, nb[j])],
                [(a[i], ha, na[i]), (b[j], hb, nb[j]), (b[i], hb, nb[i])],
            ]
    a, ha, na = C[-1]
    for i in range(k):
        j = (i + 1) % k
        o.append([(a[i], ha, na[i]), (a[j], ha, na[j]), (c, ha + 0.3 * crown, UP)])
    return o


def rect(x0, y0, x1, y1, *a, **k):
    return pad([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], *a, **k)


def slab(x0, y0, x1, y1, H, b=8, crown=0, step=16):
    """a pocket: an even grid with rounded edges, so that it bends anywhere, and walls down into the cloth"""

    def line(a, c):
        n = max(2, int(round((c - a - 2 * b) / step)))
        return A([a, a + 0.35 * b, a + b] + list(np.linspace(a + b, c - b, n + 1)[1:-1]) + [c - b, c - 0.35 * b, c])

    X, Y = line(x0, x1), line(y0, y1)
    rise = lambda v, a, c: np.interp(np.minimum(v - a, c - v), [0, 0.35 * b, b], [0.62, 0.88, 1])
    tilt = lambda v, a, c: np.where(v - a < b * 0.9, -1, np.where(c - v < b * 0.9, 1, 0)) * np.interp(
        np.minimum(v - a, c - v), [0, 0.35 * b, b], [1.6, 0.8, 0.12]
    )
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2

    def at(i, j):
        x, y = X[i], Y[j]
        u, v = (x - cx) / (x1 - cx), (y - cy) / (y1 - cy)
        q = A([x, y], float)
        if abs(u) > 0.999 and abs(v) > 0.999:
            q -= [np.sign(u) * b * 0.3, np.sign(v) * b * 0.3]
        return (
            q,
            H * min(rise(x, x0, x1), rise(y, y0, y1)) + crown * (1 - u * u) * (1 - v * v),
            A([tilt(x, x0, x1) + u * crown * 0.03, tilt(y, y0, y1) + v * crown * 0.03]),
        )

    G = [[at(i, j) for j in range(len(Y))] for i in range(len(X))]
    o = []
    for i in range(len(X) - 1):
        for j in range(len(Y) - 1):
            a, b_, c, d = G[i][j], G[i + 1][j], G[i + 1][j + 1], G[i][j + 1]
            o += [[a, b_, c], [a, c, d]]
    ring = (
        [G[i][0] for i in range(len(X))]
        + [G[-1][j] for j in range(1, len(Y))]
        + [G[i][-1] for i in range(len(X) - 2, -1, -1)]
        + [G[0][j] for j in range(len(Y) - 2, 0, -1)]
    )
    foot = lambda p: (p[0] + un2(p[0] - [cx, cy], x1 - cx, y1 - cy) * 1.5, -1.5, p[2] / (np.linalg.norm(p[2]) + 1e-9) * 3)
    w = lambda p: (p[0], p[1], p[2] / (np.linalg.norm(p[2]) + 1e-9) * 3)
    for p, q in zip(ring, ring[1:] + ring[:1]):
        o += [[foot(p), foot(q), w(q)], [foot(p), w(q), w(p)]]
    return o


def un2(d, a, b):
    return A([np.sign(d[0]) * (abs(d[0]) > 0.98 * a), np.sign(d[1]) * (abs(d[1]) > 0.98 * b)], float)


WIRE = [(1, -1.5, 3), (0.85, 0.62, 1.3), (0.3, 1, 0.25), (-0.3, 1, -0.25), (-0.85, 0.62, -1.3), (-1, -1.5, -3)]


def web(w, b=4):
    f = 1 - 2 * b / w
    return [(1, -1.5, 3), (0.97, 0.6, 1.3), (f, 1, 0.15), (-f, 1, -0.15), (-0.97, 0.6, -1.3), (-1, -1.5, -3)]


def run(path, w, H, closed=False, prof=None, r=8):
    """a strap or a ring's wire along a line"""
    p = fillet(path, r) if closed else A(path, float)
    prof = prof or WIRE
    if closed:
        n = _out(p)
    else:
        if len(p) > 2 and r:
            q = [p[0]]
            for i in range(1, len(p) - 1):
                a, b, c = p[i - 1], p[i], p[i + 1]
                u, v = a - b, c - b
                lu, lv = np.linalg.norm(u), np.linalg.norm(v)
                d = min(r, lu * 0.45, lv * 0.45)
                for t in (0, 0.5, 1):
                    q.append((1 - t) ** 2 * (b + u / lu * d) + 2 * t * (1 - t) * b + t * t * (b + v / lv * d))
            p = A(q + [p[-1]])
        t = np.diff(p, axis=0)
        t /= np.linalg.norm(t, axis=1, keepdims=True)
        t1 = np.vstack([t[:1], t])
        t2 = np.vstack([t, t[-1:]])
        m = t1 + t2
        m /= np.linalg.norm(m, axis=1, keepdims=True)
        n = np.c_[m[:, 1], -m[:, 0]]
        n /= np.maximum((n * np.c_[t1[:, 1], -t1[:, 0]]).sum(1, keepdims=True), 0.5)
    k = len(p)
    o = []
    m = n / np.linalg.norm(n, axis=1, keepdims=True)
    g = lambda i, q: (p[i] + n[i] * w / 2 * q[0], q[1] * H if q[1] > 0 else q[1], m[i] * q[2])
    for i in range(k if closed else k - 1):
        j = (i + 1) % k
        for a, b in zip(prof, prof[1:]):
            o += [[g(i, a), g(j, a), g(j, b)], [g(i, a), g(j, b), g(i, b)]]
    if not closed:  # the ends go down into the cloth
        for i, s in ((0, -1), (k - 1, 1)):
            t = (p[i] - p[i - s]) / np.linalg.norm(p[i] - p[i - s]) * 2
            for a, b in zip(prof[1:-1], prof[2:-1]):
                x, y = g(i, a), g(i, b)
                e = t / 2 * 3
                o += [[x[:2] + (e,), y[:2] + (e,), (y[0] + t, -1.5, e)], [x[:2] + (e,), (y[0] + t, -1.5, e), (x[0] + t, -1.5, e)]]
    return o


def strips(tr):
    """greedy strips, each starting on an even place"""
    edge = {}
    for i, t in enumerate(tr):
        for k in range(3):
            edge.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used = np.zeros(len(tr), bool)
    out = []

    def grow(i, k, mark):
        t = [int(x) for x in tr[i]]
        s = [t[k], t[(k + 1) % 3], t[(k + 2) % 3]]
        seen = [i]
        ss = {i}
        while True:
            a, b = s[-2], s[-1]
            e = (a, b) if len(s) % 2 == 0 else (b, a)
            n = next((j for j in edge.get(e, []) if not used[j] and j not in ss), None)
            if n is None:
                break
            c = [int(x) for x in tr[n] if x not in (a, b)]
            if len(c) != 1:
                break
            s.append(c[0])
            seen.append(n)
            ss.add(n)
        return s, seen

    for i in range(len(tr)):
        if used[i]:
            continue
        s, seen = max((grow(i, k, None) for k in range(3)), key=lambda r: len(r[1]))
        used[seen] = True
        out.append(s)
    return out
