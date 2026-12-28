"""Dominique's torso on a sheet of its own, once round her from the middle of the back, height up; and masks and outlines
to paint it with."""
import numpy as np
from PIL import Image, ImageFilter


Y0, Y1, ZC, W_, H_ = 0.1, 0.52, 0.02, 1536, 1024
sm = lambda q: (lambda q: q * q * (3 - 2 * q))(np.clip(q, 0, 1))


def sheet(P):
    P = np.atleast_2d(P)
    return np.stack([np.arctan2(P[:, 0], 0.075 * np.tanh((P[:, 2] - ZC) / 0.045)) / np.pi / 2 + 0.5, (Y1 - P[:, 1]) / (Y1 - Y0)],
                    1)


def bil(a, u):
    h, w = a.shape[:2]
    x, y = u[:, 0] % 1 * w - 0.5, u[:, 1] % 1 * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    g = lambda i, j: a[np.clip(j, 0, h - 1), np.clip(i, 0, w - 1)]
    return (g(x0, y0) * (1 - fx) + g(x0 + 1, y0) * fx) * (1 - fy) + (g(x0, y0 + 1) * (1 - fx) + g(x0 + 1, y0 + 1) * fx) * fy


def spread(tri, W, H, vals, pad=0):
    """For each triangle on the sheet: its texels and their shares."""
    for k, u in enumerate(tri):
        p = u * [W, H] - 0.5
        x0, y0 = np.maximum(np.floor(p.min(0) - pad), 0).astype(int)
        x1, y1 = np.minimum(np.ceil(p.max(0) + pad + 1), [W, H]).astype(int)
        d = (p[1, 1] - p[2, 1]) * (p[0, 0] - p[2, 0]) + (p[2, 0] - p[1, 0]) * (p[0, 1] - p[2, 1])
        if abs(d) < 1e-06 or x1 <= x0 or y1 <= y0:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1), np.arange(y0, y1))
        A = ((p[1, 1] - p[2, 1]) * (X - p[2, 0]) + (p[2, 0] - p[1, 0]) * (Y - p[2, 1])) / d
        B = ((p[2, 1] - p[0, 1]) * (X - p[2, 0]) + (p[0, 0] - p[2, 0]) * (Y - p[2, 1])) / d
        C = 1 - A - B
        l = np.array([np.linalg.norm(p[2] - p[1]), np.linalg.norm(p[0] - p[2]), np.linalg.norm(p[1] - p[0])])
        h = abs(d) / l
        yield (k, (slice(y0, y1), slice(x0, x1)), A, B, C, np.minimum(np.minimum(A * h[0], B * h[1]), C * h[2]))


class Chart:
    """The torso's triangles with their places on the sheet; what the sheet folds between the breasts is evened out until it
    lies flat."""

    def __init__(s, b, gs, lo=0.09, keep=None):
        s.b = b
        s.t = []
        s.g = []
        for g in gs:
            t = b.T[g]
            c = b.P[t]
            k = (c.mean(1)[:, 1] > lo) & (np.abs(c).max(1)[:, 0] < 0.215)
            s.t.append(t[k])
            s.g.append(np.nonzero(k)[0])
        T = np.vstack(s.t)
        key = {}
        X = []
        rows = []
        # the middle of the back is the sheet's edge, both edges
        for q in T:
            m = b.P[q].mean(0)
            r = []
            for i in q:
                p = b.P[i]
                back = p[2] < ZC and abs(p[0]) < 0.0001
                kk = (int(round(p[0] * 10000.0)), int(round(p[1] * 10000.0)), int(round(p[2] * 10000.0)),
                      (1 if m[0] > 0 else -1) if back else 0)
                if kk not in key:
                    key[kk] = len(key)
                    X.append([p[0] if not back else 1e-07 * kk[3], p[1], p[2]])
                r.append(key[kk])
            rows.append(r)
        s.X = np.array(X, float)
        s.S = sheet(s.X)
        s.T = np.array(rows)
        s.of = np.concatenate([np.full(len(t), i) for i, t in enumerate(s.t)])
        n = np.cross(b.P[T[:, 1]] - b.P[T[:, 0]], b.P[T[:, 2]] - b.P[T[:, 0]])
        s.sgn = np.sign((n * b.N[T].sum(1)).sum(1))
        X = s.X
        front = (X[:, 1] > 0.2) & (X[:, 1] < 0.44) & (X[:, 2] > 0.05) & (np.abs(X[:, 0]) < 0.1)
        nb = [set() for _ in X]
        for q in s.T:
            for i in q:
                nb[i] |= set(q) - {i}
        for it in range(300):
            f = s.folded() & front[s.T].any(1)
            if not f.any():
                break
            v = set(s.T[f].ravel())
            S = s.S.copy()
            for i in v:
                if front[i]:
                    S[i] = s.S[i] * 0.6 + s.S[list(nb[i])].mean(0) * 0.4
            s.S = S
        wide = np.ptp(s.tri()[..., 0], axis=1) > 0.4
        s.out = s.folded() | (s.size() < 0.25) | wide

    def tri(s):
        return s.S[s.T]

    def folded(s):
        u = s.tri()
        c = np.cross(u[:, 1] - u[:, 0], u[:, 2] - u[:, 0]) * s.sgn
        return c * np.sign(np.median(c)) <= 0

    def size(s):
        u = s.tri() * [W_, H_] / 1000
        X = s.X[s.T]
        return np.abs(np.cross(u[:, 1] - u[:, 0], u[:, 2] -
                               u[:, 0])) / np.maximum(np.linalg.norm(np.cross(X[:, 1] - X[:, 0], X[:, 2] - X[:, 0]), axis=1),
                                                      1e-09)

    def bake(s, pics, pad=6):
        b = s.b
        T = np.vstack(s.t)
        img = np.zeros((H_, W_, 3))
        W = np.full((H_, W_, 3), np.nan)
        best = np.full((H_, W_), -99.0)
        k_ = np.nonzero(~s.out)[0]
        tr = s.tri()[k_]
        for k, sl, A, B, C, m in spread(tr, W_, H_, None, pad):
            q = T[k_[k]]
            ok = (m > -pad) & (np.minimum(m, 0) > best[sl])
            if not ok.any():
                continue
            uu = np.clip(np.stack([A[ok], B[ok], C[ok]], 1), 0, 1)
            uu /= uu.sum(1)[:, None]
            r = np.zeros(ok.shape + (3,))
            r[ok] = bil(pics[s.of[k_[k]]], uu @ b.U[q])
            img[sl][ok] = r[ok]
            r[ok] = uu @ s.X[s.T[k_[k]]]
            W[sl][ok] = r[ok]
            best[sl][ok] = np.minimum(m[ok], 0)
        return (img, W, best)
# the outline's sheet is drawn twice as fine
Z = 2


def curve(p, n=24):
    p = np.array(p, float)
    q = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    o = []
    for i in range(1, len(q) - 2):
        a, b, c, d = q[i - 1:i + 3]
        t = np.linspace(0, 1, n, endpoint=False)[:, None]
        o.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3))
    return np.vstack(o + [p[-1:]])


def soft_(im, r):
    return np.array(im.filter(ImageFilter.GaussianBlur(r))).astype(float)[..., None] / 255


def shrink(im, n):
    for _ in range(n):
        im = im.filter(ImageFilter.MinFilter(3))
    return im


def widen(im, n):
    for _ in range(n):
        im = im.filter(ImageFilter.MaxFilter(3))
    return im


def fill(a, m):
    """What the mask leaves out, filled from around it."""
    o = np.zeros_like(a)
    w = np.zeros(m.shape)
    for r in (2, 5, 12, 30, 70, 160):
        q = np.array(Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(float) / 255
        layers = [Image.fromarray((a[..., c] * m).clip(0, 255).astype(np.uint8)) for c in range(3)]
        blurred = [np.array(layer.filter(ImageFilter.GaussianBlur(r))).astype(float) for layer in layers]
        v = np.stack(blurred, 2) / np.maximum(q, 0.001)[..., None]
        k = (1 - w) * np.clip((q - 0.06) / 0.2, 0, 1)
        o += v * k[..., None]
        w += k
    o /= np.maximum(w, 0.001)[..., None]
    return a * m[..., None] + o * (1 - m[..., None])
light_skin = lambda c: np.clip((c[..., 0] - c[..., 2]) / 45 - 0.3, 0, 1) * np.clip((c[..., 0] - 110) / 45, 0, 1)
