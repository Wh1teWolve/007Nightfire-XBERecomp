"""The women's own feet and shoes in the x-ray view, the leg joined to them point for point."""
import numpy as np

from .mesh import Box, SLOTS, TURN, parts, pictures
from .repair import clip, loops, mix, paint, ring, skin, smooth, soft


CUT = 0.785


def own_feet(b):
    c = Box(b.n)
    lent = b.n == 'business_b'
    assert np.abs(c.P - b.P[:len(c.P)]).max() < 1e-06
    nm = lambda g: SLOTS[b.n][c.slot[g]].lower() if c.slot[g] < len(SLOTS[b.n]) else ''
    src = [g for g in range(len(c.T)) if any((k in nm(g) for k in ('feet', 'shoe')))]

    def free(g):
        """The part of the body that sat in that place moves to an unused one."""
        if len(b.T[g]):
            e = [k for k in range(len(b.T)) if not len(b.T[k]) and k not in src and (b.slot[k] != 65535)][0]
            o = [k for k in range(len(b.T)) if b.gt[k] >= 0 and k != g and len(b.T[k])][0]
            b.gt[e] = b.gt[g]
            b.T[e] = b.T[g]
            b.e[e] = bytes(bytearray(b.e[e])[:2]) + b.e[o][2:]
        b.gt[g] = -1
        b.T[g] = b.T[g][:0]
    # trousers and boots: the other businesswoman's bare feet, same figure, their picture in this body's own file
    if lent:
        a = Box('business_a')
        q = [k for k in range(len(a.T)) if a.slot[k] < len(SLOTS['business_a']) and 'feet' in SLOTS['business_a'][a.slot[k]]][0]
        v = np.unique(a.T[q])
        k0 = len(b.V)
        b.V = np.vstack([b.V, a.V[v]])
        (b.P, b.N, b.U) = parts(b.V)
        low = min((c.P[t][..., 1].min() for k, t in enumerate(c.T) if len(t) and c.slot[k] != 65535))
        P = b.P[k0:].copy()
        f = (low + 0.87) / (P[:, 1].min() + 0.87)
        d = P[:, 1] < -0.87
        P[d, 1] = -0.87 + (P[d, 1] + 0.87) * f
        b.put(np.arange(k0, len(b.V)), P=P)
        F = np.searchsorted(v, a.T[q]) + k0
        F_pic = pictures('business_a')[a.slot[q]][..., :3].astype(float)
        g = [k for k in range(len(b.T)) if not len(b.T[k]) and b.slot[k] != 65535][0]
        o = [k for k in range(len(b.T)) if b.gt[k] >= 0 and len(b.T[k])][0]
        b.e[g] = bytes(bytearray(b.e[g])[:2]) + b.e[o][2:]
    elif src:
        g = src[0]
        F = c.T[g]
        free(g)
        for k in [k for k in range(len(c.T)) if 'platform' in nm(k)]:
            free(k)
            b.T[k] = c.T[k]
    else:
        # her feet are in the picture of her arms and legs: the part of the body that sat in that place moves to an unused
        # one
        g = [k for k in range(len(c.T)) if 'arms_n_legs' in nm(k)][0]
        F = c.T[g]
        F = F[c.P[F][..., 1].max(1) < -0.8565]
        if len(b.T[g]):
            e = [k for k in range(len(b.T)) if not len(b.T[k])][0]
            o = [k for k in range(len(b.T)) if b.gt[k] >= 0 and k != g and len(b.T[k])][0]
            b.gt[e] = b.gt[g]
            b.T[e] = b.T[g]
            b.gt[g] = -1
            b.e[e] = bytes(bytearray(b.e[e])[:2]) + b.e[o][2:]
    ga = max((k for k in range(len(b.T)) if b.gt[k] >= 0 and len(b.T[k])),
             key=lambda k: (b.P[b.T[k]][..., 1].max(1) < -0.6).sum())
    b.T[g] = F
    t = b.T[ga]
    X = b.P[:, [1, 0, 2]].copy()
    y = b.P[t][..., 1]
    low = y.min(1) < -CUT
    n0 = len(b.V)
    t0 = t[(y.max(1) > -CUT) & (y.min(1) < -CUT)]
    new = clip(b, t[low], np.c_[np.minimum(X[:, 0], 0), X[:, 1:]], b.N.copy(), b.U.copy(), b.V.copy(), CUT, False)
    v = np.arange(n0, len(b.V))
    b.put(v, P=b.P[v][:, [1, 0, 2]])
    keep = [t[~low], new]
    Q = b.P[t0]
    du = []
    # how far the picture runs down the leg
    for q, u in zip(Q, b.U[t0]):
        E_ = np.c_[q[1] - q[0], q[2] - q[0]]
        a = np.linalg.lstsq(E_, np.array([0, 1.0, 0]), rcond=None)[0]
        r = E_ @ a
        if r[1] > 0.6:
            du.append((a[0] * (u[1] - u[0]) + a[1] * (u[2] - u[0])) / r[1])
    assert len(du) > 6
    du = np.median(du, 0) * 0.35
    T = []
    rv = []
    hv = np.unique(F)
    for s in (1, -1):
        P = b.P
        ed = [(int(q[i]), int(q[(i + 1) % 3])) for q in new for i in range(3) if q[i] >= n0 and q[(i + 1) % 3] >= n0 and
              (P[q[i], 0] * s > 0) and (abs(P[q[i], 1] + CUT) < 1e-05) and (abs(P[q[(i + 1) % 3], 1] + CUT) < 1e-05) and
              (np.linalg.norm(P[q[i]] - P[q[(i + 1) % 3]]) > 1e-05)]
        H = [l for l in loops(b, [F]) if P[l, 0].mean() * s > 0 and P[l, 1].max() > -0.875]
        assert len(H) == 1, [(len(l), P[l].mean(0)) for l in loops(b, [F])]
        H = [int(hv[np.linalg.norm(P[hv] - P[q], axis=1).argmin()]) for q in H[0]]
        pts = np.unique(np.array(ed))
        cA = (P[pts].min(0) + P[pts].max(0)) / 2
        cH = P[H].mean(0)
        ang = lambda p, m: np.arctan2(p[..., 0] - m[0], p[..., 2] - m[2])
        aH = ang(P[H], cH)
        o = np.argsort(aH)
        H = [H[i] for i in o]
        aH = aH[o]
        PH, NH = P[H] - cH, b.N[H]
        # the cut's stretches in order, each with its own places in the picture
        E = []
        for i, j in ed:
            a, d = ang(P[i], cA), ang(P[j], cA)
            d = a + (d - a + np.pi) % TURN - np.pi
            if d < a:
                i, j, a, d = j, i, d, a
            E.append((a, d, i, j))
        E.sort()
        tot = sum((e[1] - e[0] for e in E))
        assert abs(tot - TURN) < 0.001, (b.n, s, tot, len(E))
        a0 = E[0][0]

        def spot(e, f, k):
            """A point of the strip: along stretch e at f, k of the way down."""
            a = e[0] + (e[1] - e[0]) * f
            pa = P[e[2]] * (1 - f) + P[e[3]] * f - cA
            na = b.N[e[2]] * (1 - f) + b.N[e[3]] * f
            ph = ring(aH, PH, [a])[0]
            nh = ring(aH, NH, [a])[0]
            m = k ** 1.3 if k < 1 else 1
            p = cA + (cH - cA) * k + pa * (1 - m) + ph * m
            u = b.U[e[2]] * (1 - f) + (b.U[e[3]] + 0) * f + du * (p[1] + CUT)
            near = int(np.argmin(np.abs(np.angle(np.exp(1j * (aH - a))))))
            z = float(smooth(k))
            w = mix([(b.V[e[2], 7], (1 - f) * (1 - z)), (b.V[e[3], 7], f * (1 - z)), (b.V[H[near], 7], z)])
            return (p, na * (1 - k) + nh * k, u, w, b.V[e[2], 4])
        e_last = []
        for e in E:
            K = 0.3, 0.6, 0.85
            R = [[e[2], e[3]]] + [[b.add(*spot(e, f, k))[0] for f in (0, 1)] for k in K]
            e_last.append(R[-1])
            rv += R[-1]
            for r, q in zip(R, R[1:]):
                T += [(r[0], r[1], q[0]), (r[1], q[1], q[0])]
        n = len(E)
        m = len(H)
        h0 = int(np.argmin((aH - a0) % TURN))
        ha = [a0 + (aH[(h0 + i) % m] - a0) % TURN + TURN * (i // m) for i in range(m + 1)]
        ea = [e[0] for e in E] + [E[0][0] + TURN]
        i = j = 0

        def edge(q, x):
            """The foot's point Q as the leg's picture has it from the stretch X."""
            x %= n
            e = E[x]
            f = float(np.clip(((aH[q] - e[0] + np.pi) % TURN - np.pi) / (e[1] - e[0]), -0.5, 1.5))
            u = b.U[e[2]] * (1 - f) + b.U[e[3]] * f + du * (b.P[H[q], 1] + CUT)
            return b.add(b.P[H[q]], b.N[H[q]], u, b.V[H[q], 7], b.V[e[2], 4])[0]
        # only the foot's own points: nothing between them that could open
        while i < n or j < m:
            if j >= m or (i < n and ea[i] + (ea[i + 1] - ea[i]) * 0.5 <= ha[j] + (ha[j + 1] - ha[j]) * 0.5):
                T.append((e_last[i][0], e_last[i][1], edge((h0 + j) % m, i)))
                i += 1
            else:
                T.append((e_last[i % n][0], edge((h0 + j + 1) % m, i), edge((h0 + j) % m, i)))
                j += 1
    T = np.array(T, int)
    f = np.cross(b.P[T[:, 1]] - b.P[T[:, 0]], b.P[T[:, 2]] - b.P[T[:, 0]])
    ok = np.linalg.norm(f, axis=1) > 1e-10
    T, f = T[ok], f[ok]
    bad = (f * b.N[T].sum(1)).sum(1) < 0
    T[bad] = T[bad][:, [0, 2, 1]]
    b.T[ga] = np.vstack(keep + [T])
    k = b.gt[ga]
    hp = F_pic if lent else pictures(b.n)[b.slot[g]][..., :3].astype(float)
    W = np.array([[i, j, 8 - i - j] for i in range(9) for j in range(9 - i)]) / 8
    ps = np.einsum('wk,tkc->twc', W, b.P[F]).reshape(-1, 3)
    cs = soft(hp, np.einsum('wk,tkc->twc', W, b.U[F]).reshape(-1, 2))
    q = (skin(cs) > 0.75) & (ps[:, 1] > -0.915)
    ps, cs = ps[q], cs[q]
    rv = np.array(rv)
    # and in her own skin colour
    if lent:
        h_ = soft(b.art[k], b.U[rv]).mean(0) / cs.mean(0)
        f = skin(hp)[..., None]
        hp = np.clip(hp * (1 + (h_ - 1) * f), 0, 255)
        cs = np.clip(cs * h_, 0, 255)
        w_ = len(b.tex)
        assert w_ == len(b.art)
        b.tex.append((hp.shape[1], hp.shape[0], b''))
        b.art[w_] = hp
        b.dirty.add(w_)
        b.gt[g] = w_
    # the leg's end takes the foot's own skin colour round the ring, point by point
    for again in range(2):
        have = soft(b.art[k], b.U[rv])
        r = np.exp(-((b.P[rv][:, None] - ps[None]) ** 2).sum(2) / 0.02 ** 2 / 2) + 1e-09
        want = r @ cs / r.sum(1)[:, None]
        r = np.exp(-((b.P[rv][:, None] - b.P[rv][None]) ** 2).sum(2) / 0.02 ** 2 / 2)
        have = r @ have / r.sum(1)[:, None]
        gain = np.clip(want / have, 0.7, 1.4)
        paint(b, k, b.P[rv], gain, 0.25)
