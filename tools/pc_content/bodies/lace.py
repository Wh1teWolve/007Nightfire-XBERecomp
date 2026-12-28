"""The painting on Zoe's lace top brought to her new shape: the shadow under the bust slides to its real edge (only the
picture's places move, nothing is repainted there), the edge under the arm runs in one round line."""
import numpy as np
from PIL import Image, ImageFilter

from .repair import finer


ARM = np.array([[0.117, 0.378, 0.057], [0.119, 0.363, 0.049], [0.119, 0.35, 0.043], [0.119, 0.344, 0.036], [0.119, 0.34, 0.029],
                [0.118, 0.337, 0.023], [0.117, 0.334, 0.017], [0.116, 0.3325, 0.011], [0.115, 0.3313, 0.005],
                [0.113, 0.3305, -0.001], [0.11, 0.33, -0.006], [0.107, 0.3298, -0.011], [0.105, 0.33, -0.016],
                [0.102, 0.3315, -0.022], [0.1, 0.3335, -0.027], [0.098, 0.336, -0.032], [0.096, 0.339, -0.038],
                [0.094, 0.343, -0.043], [0.092, 0.348, -0.049], [0.091, 0.355, -0.055], [0.088, 0.368, -0.06]])
sm = lambda q: (lambda q: q * q * (3 - 2 * q))(np.clip(q, 0, 1))


def blur(a, s):
    r = int(3 * s) + 1
    k = np.exp(-np.arange(-r, r + 1) ** 2 / 2 / s ** 2)
    k /= k.sum()
    for ax in (0, 1):
        a = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r, 'edge'), k, 'valid'), ax, a)
    return a


def places(b, k, near):
    H = b.art[k].shape[0]
    W = np.full((H, H, 3), np.nan)
    best = np.full((H, H), -9.0)
    for g, t in enumerate(b.T):
        if b.gt[g] != k or not len(t):
            continue
        for q in t:
            P = b.P[q]
            if not near(P):
                continue
            u = b.U[q].copy()
            u -= np.floor(u.mean(0))
            u = u * H - 0.5
            x0, y0 = np.maximum(np.floor(u.min(0) - 3), 0).astype(int)
            x1, y1 = np.minimum(np.ceil(u.max(0) + 4), H).astype(int)
            d = (u[1, 1] - u[2, 1]) * (u[0, 0] - u[2, 0]) + (u[2, 0] - u[1, 0]) * (u[0, 1] - u[2, 1])
            if abs(d) < 1e-06 or x1 <= x0 or y1 <= y0:
                continue
            X, Y = np.meshgrid(np.arange(x0, x1), np.arange(y0, y1))
            A = ((u[1, 1] - u[2, 1]) * (X - u[2, 0]) + (u[2, 0] - u[1, 0]) * (Y - u[2, 1])) / d
            B = ((u[2, 1] - u[0, 1]) * (X - u[2, 0]) + (u[0, 0] - u[2, 0]) * (Y - u[2, 1])) / d
            C = 1 - A - B
            l = np.array([np.linalg.norm(u[2] - u[1]), np.linalg.norm(u[0] - u[2]), np.linalg.norm(u[1] - u[0])])
            h = abs(d) / l
            m = np.minimum(np.minimum(A * h[0], B * h[1]), C * h[2])
            s = best[y0:y1, x0:x1]
            ok = (m > -2.5) & (m > s)
            p = A[..., None] * P[0] + B[..., None] * P[1] + C[..., None] * P[2]
            p[..., 0] = np.abs(p[..., 0])
            W[y0:y1, x0:x1][ok] = p[ok]
            s[ok] = np.minimum(m, 0)[ok]
    return W


def line(p, L):
    """Distance to the line, and the nearest place of it."""
    best = np.full(len(p), 9.0)
    at = np.zeros_like(p)
    f = np.zeros(len(p))
    for i in range(len(L) - 1):
        a, e = L[i], L[i + 1] - L[i]
        t = np.clip((p - a) @ e / (e @ e), 0, 1)
        q = a + t[:, None] * e
        d = np.linalg.norm(p - q, axis=1)
        m = d < best
        best[m] = d[m]
        at[m] = q[m]
        f[m] = i + t[m]
    return (best, at, f)
MOVE = np.array([-0.004, -0.014, -0.026])
MID = np.array([0.113, 0.302, 0.072])


def slide(b):
    """The net and its shadow slid down and back over her side: each point takes the picture's place from where the picture
    was."""
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    new = {}
    for g in gs:
        t = b.T[g]
        c = b.P[t].mean(1)
        t = t[(np.abs(c - [0, 0.3, 0.07]) < [0.17, 0.1, 0.1]).all(1)]
        if not len(t):
            continue
        A, B, C = (b.P[t[:, i]] for i in range(3))
        Ua, Ub, Uc = (b.U[t[:, i]] for i in range(3))
        e0, e1 = B - A, C - A
        d00, d01, d11 = (e0 * e0).sum(1), (e0 * e1).sum(1), (e1 * e1).sum(1)
        den = np.maximum(d00 * d11 - d01 ** 2, 1e-16)
        for v in np.unique(t):
            p = b.P[v]
            s = 1 if p[0] > 0 else -1
            q = p * [s, 1, 1]
            r = (q - MID) / [0.05, 0.046, 0.05]
            w = np.exp(-(r ** 2).sum() * 1.1) * sm((q[0] - 0.055) / 0.035)
            arm = line(q[None], ARM)[0][0]
            w *= sm((arm - 0.004) / 0.016)
            if w < 0.01:
                continue
            x = p - MOVE * [s, 1, 1] * w
            e2 = x - A
            d20, d21 = (e2 * e0).sum(1), (e2 * e1).sum(1)
            y = (d11 * d20 - d01 * d21) / den
            z = (d00 * d21 - d01 * d20) / den
            y, z = np.clip(y, 0, 1), np.clip(z, 0, 1)
            o = np.maximum(y + z, 1)
            y, z = y / o, z / o
            h = A + y[:, None] * e0 + z[:, None] * e1
            i = np.linalg.norm(h - x, axis=1).argmin()
            u = Ua[i] * (1 - y[i] - z[i]) + Ub[i] * y[i] + Uc[i] * z[i]
            new[v] = u
    v = np.array(sorted(new))
    U = np.array([new[i] for i in v])
    b.put(v, U=U)
CREASE = np.array([[0.119, 0.341, 0.055], [0.119, 0.333, 0.055], [0.119, 0.325, 0.055], [0.118, 0.317, 0.056],
                   [0.118, 0.31, 0.058], [0.115, 0.302, 0.062], [0.113, 0.294, 0.0665], [0.111, 0.287, 0.0745],
                   [0.1095, 0.2825, 0.083], [0.107, 0.2785, 0.091], [0.1015, 0.2765, 0.099], [0.0945, 0.2742, 0.105],
                   [0.0853, 0.2719, 0.1113], [0.0689, 0.2706, 0.1158], [0.0525, 0.271, 0.1201], [0.0446, 0.2722, 0.1203],
                   [0.036, 0.2745, 0.1215], [0.028, 0.278, 0.1235]])


def relax(b):
    """The picture's places evened out under the bust, where they were pinched and cut."""
    t = np.concatenate([b.T[g] for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])])
    c = np.abs(b.P[t].mean(1))
    t = t[(c[:, 0] > 0.02) & (c[:, 0] < 0.15) & (c[:, 1] > 0.1) & (c[:, 1] < 0.36) & (b.P[t].mean(1)[:, 2] > 0.0)]
    v = np.unique(t)
    key = {}
    w_ = np.array([key.setdefault(tuple(np.rint(b.P[i] * 100000.0)), len(key)) for i in v])
    at_ = dict(zip(v, w_))
    n = len(key)
    X = np.zeros((n, 3))
    X[w_] = b.P[v]
    U0 = np.zeros((n, 2))
    m = np.zeros(n)
    np.add.at(U0, w_, b.U[v])
    np.add.at(m, w_, 1)
    U0 /= m[:, None]
    q = np.abs(X[:, 0])
    w = sm((q - 0.052) / 0.018) * sm((0.128 - q) / 0.014) * sm((X[:, 1] - 0.216) / 0.03) * (1 -
            sm((X[:, 1] - 0.268) / 0.03)) * sm((X[:, 2] - 0.04) / 0.03)
    e = np.unique(np.sort(np.array([[at_[a], at_[d]] for r in t for a, d in ((r[0], r[1]), (r[1], r[2]), (r[2], r[0]))]), 1),
                  axis=0)
    e = e[e[:, 0] != e[:, 1]]
    k = 1 / np.maximum(np.linalg.norm(X[e[:, 0]] - X[e[:, 1]], axis=1), 0.001)
    U = U0.copy()
    K = np.zeros(n)
    np.add.at(K, e[:, 0], k)
    np.add.at(K, e[:, 1], k)
    for _ in range(14):
        S = np.zeros((n, 2))
        np.add.at(S, e[:, 0], k[:, None] * U[e[:, 1]])
        np.add.at(S, e[:, 1], k[:, None] * U[e[:, 0]])
        A = 0.5 * U + 0.5 * S / K[:, None]
        U = U0 * (1 - w[:, None]) + A * w[:, None] if _ < 1 else U + (A - U) * w[:, None]
    f = sm(w[w_] / 0.3)[:, None]
    b.put(v, U=b.U[v] * (1 - f) + U[w_] * f)


class Skin:
    """The picture's place at any point of her side."""

    def __init__(s, b):
        t = np.concatenate([b.T[g] for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])])
        c = b.P[t].mean(1)
        t = t[(np.abs(c - [0, 0.3, 0.07]) < [0.17, 0.11, 0.11]).all(1)]
        s.t = t
        s.A = b.P[t[:, 0]].copy()
        s.e0 = b.P[t[:, 1]] - s.A
        s.e1 = b.P[t[:, 2]] - s.A
        s.U = b.U[t].copy()
        (s.a, s.b, s.c) = ((s.e0 ** 2).sum(1), (s.e0 * s.e1).sum(1), (s.e1 ** 2).sum(1))
        s.d = np.maximum(s.a * s.c - s.b ** 2, 1e-16)
        n = np.cross(s.e0, s.e1)
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        s.n = n * np.sign((n * b.N[t].sum(1)).sum(1))[:, None]

    def at(s, x):
        e = x - s.A
        p, q = (e * s.e0).sum(1), (e * s.e1).sum(1)
        y = np.clip((s.c * p - s.b * q) / s.d, 0, 1)
        z = np.clip((s.a * q - s.b * p) / s.d, 0, 1)
        o = np.maximum(y + z, 1)
        y, z = y / o, z / o
        h = s.A + y[:, None] * s.e0 + z[:, None] * s.e1
        i = np.linalg.norm(h - x, axis=1).argmin()
        return (s.U[i, 0] * (1 - y[i] - z[i]) + s.U[i, 1] * y[i] + s.U[i, 2] * z[i], s.n[i], h[i])


def crease(b, k):
    """The shadow's edge pulled onto the line of the crease: measured across the line all the way along, then the picture's
    places moved by that much."""
    seg = np.r_[0, np.cumsum(np.linalg.norm(np.diff(CREASE, axis=0), axis=1))]
    s_ = np.linspace(0, seg[-1], 60)
    L = np.stack([np.convolve(np.pad(np.interp(s_, seg, CREASE[:, c]), 4, 'reflect', reflect_type='odd'), np.ones(9) / 9, 'valid')
                  for c in range(3)], 1)
    lum = blur(b.art[k].mean(2), 2.5)
    H = lum.shape[0]
    off = np.arange(-0.022, 0.0341, 0.001)
    for go in range(3):
        S = Skin(b)
        T_ = np.gradient(L, axis=0)
        T_ /= np.linalg.norm(T_, axis=1, keepdims=True)
        O = np.zeros_like(L)
        R = np.zeros((len(L), len(off)))
        for i, p in enumerate(L):
            n = S.at(p)[1]
            o = np.cross(n, T_[i])
            o /= np.linalg.norm(o)
            o = o if (p + o * 0.01 - [0.08, 0.325, 0.1]) @ (p - [0.08, 0.325, 0.1]) > (p - [0.08, 0.325, 0.1]) @ (p -
                    [0.08, 0.325, 0.1]) else -o
            O[i] = o
            for j, d in enumerate(off):
                u = S.at(p + o * d)[0] % 1 * H - 0.5
                x, y = np.clip(np.rint(u).astype(int), 0, H - 1)
                R[i, j] = lum[y, x]
        R = np.stack([np.convolve(np.pad(R[:, j], 4, 'edge'), np.ones(9) / 9, 'valid') for j in range(len(off))], 1)
        E = np.zeros(len(L))
        for i in range(len(L)):
            r = R[i]
            m = r[:off.searchsorted(0.02)].argmin()
            hi = np.percentile(r[m:], 80)
            half = r[m] + 0.45 * (hi - r[m])
            q = np.nonzero(r[m:] > half)[0]
            E[i] = off[m + q[0]] if len(q) else off[-1]
        E = np.convolve(np.pad(E, 5, 'edge'), np.hanning(13)[1:-1] / np.hanning(13).sum(), 'valid')
        if go == 2:
            break
        # above, the shadow has no edge of its own to measure: it goes along with the part below
        lo = np.nonzero(L[:, 1] < 0.313)[0][0]
        up = np.arange(lo)
        E[:lo] = E[lo] * (0.35 + 0.65 * sm(up / lo))
        fr = np.nonzero(np.abs(L[:, 0]) > 0.066)[0][-1]
        E[fr:] = E[fr]
        f_ = np.linspace(0, 1, len(L))
        amp = E * sm((f_ + 0.05) / 0.12) * sm((1 - f_) / 0.16)
        new = {}
        for v in np.unique(S.t):
            p = b.P[v]
            s = 1 if p[0] > 0 else -1
            q = p * [s, 1, 1]
            d, at, f = line(q[None], L)
            d = d[0]
            if d > 0.045 or q[0] < 0.03:
                continue
            i0 = min(int(f[0]), len(L) - 2)
            r = f[0] - i0
            e = amp[i0] * (1 - r) + amp[i0 + 1] * r
            o = O[i0] * (1 - r) + O[i0 + 1] * r
            w = 1 - sm(d / 0.045)
            w *= sm((line(q[None], ARM)[0][0] - 0.005) / 0.026)
            if abs(e * w) < 0.0002:
                continue
            x = q + o * e * w
            new[v] = S.at(x * [s, 1, 1])[0]
        v = np.array(sorted(new))
        b.put(v, U=np.array([new[i] for i in v]))


def shade(b, k):
    a = b.art[k].copy()
    H = a.shape[0]
    W = places(b, k, lambda P: P[:, 1].max() > 0.2 and P[:, 1].min() < 0.42 and (np.abs(P[:, 0]).max() > 0.03) and
               (P[:, 2].max() > -0.09))
    has = np.isfinite(W[..., 0])
    yy, xx = np.nonzero(has)
    p = W[has]
    # clean net from her side, its own light and shade taken out
    lum = a.mean(2)
    side = has & (np.nan_to_num(W[..., 1]) > 0.225) & (np.nan_to_num(W[..., 1]) < 0.31) & (np.nan_to_num(W[..., 2]) >
            -0.03) & (np.nan_to_num(W[..., 2]) < 0.035)
    ys, xs = np.nonzero(side)
    M = np.array([a[side][:, c].mean() for c in range(3)])
    n0, n1 = side.astype(float), np.where(side[..., None], a, 0)
    low = np.stack([blur(n1[..., c], 11) for c in range(3)], 2) / np.maximum(blur(n0, 11), 0.001)[..., None]
    cx, cy = int(np.median(xs)), int(np.median(ys))
    sq = 0
    while side[max(cy - sq - 1, 0):cy + sq + 2, cx - sq - 1:cx + sq + 2].all():
        sq += 1
    w_ = sq * 2
    tile = (a / np.maximum(low, 8))[cy - sq:cy + sq, cx - sq:cx + sq]
    I = np.arange(H)
    fold = lambda i: np.where(i // w_ % 2 == 0, i % w_, w_ - 1 - i % w_)
    net = np.clip(tile[fold(I)][:, fold(I)], 0.25, 2.2) * M
    # the edge under the arm
    d, q, f = line(p, ARM)
    up = p[:, 1] - np.interp(-p[:, 2], -ARM[:, 2], ARM[:, 1])
    s = np.where(up > 0, d, -d)
    on = (p[:, 0] > 0.075) & (p[:, 2] < 0.06) & (p[:, 2] > -0.0615) & (p[:, 1] < 0.385) & (p[:, 1] > 0.305)
    skin_ = np.clip((a[..., 0] - a[..., 2]) / 45 - 0.3, 0, 1) * np.clip((a[..., 0] - 105) / 40, 0, 1)
    sk = np.zeros((H, H), bool)
    sk[yy, xx] = skin_[yy, xx] > 0.6
    sk = np.array(Image.fromarray((sk * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(9))) > 0
    z = np.zeros((H, H))
    z[yy, xx] = np.where(on, s, np.nan)
    z = np.where(has, z, np.nan)
    skinfill = np.stack([blur(np.where(sk, a[..., c], 0), 14) for c in range(3)], 2) / np.maximum(blur(sk.astype(float), 14),
            0.0001)[..., None]
    with np.errstate(invalid='ignore'):
        away = np.where(np.isfinite(z), z, 0)
        out = (away > 0) & (away < 0.02) & ~sk & np.isfinite(z)
        deep = np.where(np.nan_to_num(W[..., 2]) > -0.02, 0.022, 0.011)
        inn = (away < 0) & (away > -deep) & np.isfinite(z)
        # runs into the old edge at both ends
        e_ = np.zeros((H, H))
        e_[yy, xx] = sm((p[:, 2] + 0.0615) / 0.01) * sm((0.06 - p[:, 2]) / 0.006) * on
        oa = blur(out.astype(float), 1.2) * e_ * (away > 0)
        a = a * (1 - oa[..., None]) + skinfill * oa[..., None]
        ia = inn * sm((deep + away) / 0.005) * np.where(away > -0.011, 1, blur(sm((48 - lum) / 16), 1.5)) * e_
        a = a * (1 - ia[..., None]) + net * ia[..., None]
        ba = np.clip((0.0021 - np.abs(away)) / 0.0007, 0, 1) * e_ * np.isfinite(z)
        a = a * (1 - ba[..., None]) + np.array([10, 8, 8]) * ba[..., None]
    b.art[k] = np.clip(a, 0, 255)
    b.dirty.add(k)


def dress(b):
    finer(b, lambda P, N: 0.24 < P[:, 1].mean() < 0.36 and 0.03 < np.abs(P[:, 0]).mean() < 0.14 and (0.0 < P[:, 2].mean() < 0.13)
          and (max(np.linalg.norm(P - np.roll(P, 1, 0), axis=1)) > 0.012))
    [finer(b, lambda P, N: 0.17 < P[:, 1].mean() < 0.29 and 0.045 < np.abs(P[:, 0]).mean() < 0.13 and (P[:, 2].mean() > 0.04) and
           (max(np.linalg.norm(P - np.roll(P, 1, 0), axis=1)) > 0.011)) for _ in range(2)]
    slide(b)
    relax(b)
    k = max(b.art, key=lambda k: b.art[k].shape[0])
    crease(b, k)
    shade(b, k)
