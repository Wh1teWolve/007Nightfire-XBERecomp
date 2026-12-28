"""Dominique's x-ray body with her blue dress's own bare arms, legs, feet and sandals, on all three of her outfits."""
import numpy as np

from .mesh import Box, TURN, parts, pictures
from .repair import loops, mix, paint, ring, smooth, soft


ARM = 0.146
CUT = -0.3


def cloud(c, want, n=9):
    """Points all over an outfit's surface: place, light direction, and the corners' shares."""
    S = []
    M = []
    K = []
    F = []
    for g, t in enumerate(c.T):
        if not len(t) or c.slot[g] == 65535:
            continue
        t = t[want(c.P[t], g)]
        if not len(t):
            continue
        for i in range(n):
            for j in range(n - i):
                w = np.array([i, j, n - 1 - i - j]) / (n - 1)
                S.append((c.P[t] * w[None, :, None]).sum(1))
                M.append((c.N[t] * w[None, :, None]).sum(1))
                K.append(t)
                F.append(np.tile(w, (len(t), 1)))
    S, M, K, F = map(np.vstack, (S, M, K, F))
    return (S, M / np.maximum(np.linalg.norm(M, axis=1, keepdims=True), 1e-09), K, F)


def near(S, M, p, N, by=0.03):
    o = []
    for i in range(0, len(p), 64):
        r = np.linalg.norm(S[None] - p[i:i + 64, None], axis=2) + by * (1 - N[i:i + 64] @ M.T)
        o.append(r.argmin(1))
    return np.concatenate(o)
unit = lambda N: N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-09)


def take_weights(b, v, far=0.05):
    """Bone shares as her own outfit has them at the same place; points at one place stay alike."""
    c = Box(b.n)
    lo, hi = b.P[v].min(0) - 0.06, b.P[v].max(0) + 0.06
    S, M, K, F = cloud(c, lambda P, g: ((P.max(1) > lo) & (P.min(1) < hi)).all(1))
    key = {}
    for i in v:
        key.setdefault(tuple(np.rint(b.P[i] * 100000.0)), []).append(int(i))
    ks = list(key.values())
    p = np.array([b.P[k[0]] for k in ks])
    N = unit(np.array([b.N[k].mean(0) for k in ks]))
    q = near(S, M, p, N)
    for k, j in zip(ks, q):
        b.put(k, w=mix([(c.V[x, 7], w) for x, w in zip(K[j], F[j]) if w > 0]))


def level_clip(b, tri, at, below):
    """Triangles cut at the height AT."""
    X, N, U, V = b.P.copy(), b.N.copy(), b.U.copy(), b.V.copy()
    made = {}
    new = []

    def mid(i, j):
        k = min(i, j), max(i, j)
        if k not in made:
            i, j = k
            p, q = X[i], X[j]
            f = (at - p[1]) / (q[1] - p[1])
            L = lambda A: A[i] * (1 - f) + A[j] * f
            P = L(X)
            P[1] = at
            made[k] = int(b.add(P, L(N), L(U), mix([(V[i, 7], 1 - f), (V[j, 7], f)]), V[i, 4])[0])
        return made[k]
    for t in tri:
        inn = [(X[i, 1] <= at) == below for i in t]
        poly = []
        for k in range(3):
            i, j = int(t[k]), int(t[(k + 1) % 3])
            if inn[k]:
                poly.append(i)
            if inn[k] != inn[(k + 1) % 3]:
                poly.append(mid(i, j))
        for k in range(1, len(poly) - 1):
            new.append((poly[0], poly[k], poly[k + 1]))
    return np.array(new, int).reshape(-1, 3)


def setup(b):
    """The body's two groups moved out of the way of the legs' and shoes' own; on the jacket the dress's parts and pictures
    are brought along."""
    d = Box('dominique')
    pic = pictures('dominique')
    body = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    b.own = {}
    if b.n == 'dominique_jacket':
        k = b.k0 = len(b.V)
        b.V = np.vstack([b.V, d.V])
        (b.P, b.N, b.U) = parts(b.V)
        T = [t + k for t in d.T]
        free = [g for g in range(len(b.T)) if b.gt[g] < 0 and (not len(b.T[g]))]
        arm, leg, shoe = free[:3]
        for g in (arm, leg, shoe):
            b.e[g] = bytes(bytearray(b.e[g])[:2]) + b.e[body[0]][2:]
    else:
        T = d.T
        c = Box(b.n)
        assert b.n == 'dominique' or all((len(c.T[i]) == len(d.T[j]) for i, j in ((10, 8), (11, 9))))
        T = [t for t in c.T]
        leg, shoe = body
        free = [g for g in range(len(b.T)) if b.gt[g] < 0 and (not len(b.T[g])) and (b.slot[g] != 4)][:2]
        arm = [g for g in range(len(b.T)) if b.slot[g] == 4][0]
        for o, g in zip(body, free):
            b.e[g] = bytes(bytearray(b.e[g])[:2]) + b.e[o][2:]
            b.gt[g] = b.gt[o]
            b.T[g] = b.T[o]
            b.gt[o] = -1
            b.T[o] = b.T[o][:0]
    arms = np.vstack([t for g, t in enumerate(T) if len(t) and (d.slot[g] if b.n != 'dominique_b' else c.slot[g]) == 4])
    legs = [t for t in T if len(t) == 264][0]
    shoes = [t for t in T if len(t) == 160][0]
    b.src = dict(arm=(arm, arms, pic[4]), leg=(leg, legs, pic[7]), shoe=(shoe, shoes, pic[8]))
    b.jk = b.n == 'dominique_jacket'


def bodygroups(b):
    return [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]


def lower(b):
    """Her own legs from the middle of the thigh down, joined to the body point for point."""
    body = bodygroups(b)
    for g in body:
        b.T[g] = level_clip(b, b.T[g], CUT, False)
    gl, tl, pl = b.src['leg']
    gs, ts, _ = b.src['shoe']
    b.T[gl] = level_clip(b, tl, CUT - 0.004, True)
    b.T[gs] = ts[b.P[ts][..., 1].max(1) < -0.5]
    pic = pl[..., :3].astype(float)
    W = np.unique(b.T[gl])
    out = []
    for s in (1, -1):
        X = b.P
        lp = lambda ts_, y: [l for l in loops(b, ts_) if np.abs(X[l, 1] - y).max() < 0.001 and X[l, 0].mean() * s > 0]
        A = lp([b.T[k] for k in body], CUT)
        H = lp([b.T[gl]], CUT - 0.004)
        assert len(A) == 1 and len(H) == 1, (len(A), len(H))

        def order(l):
            m = X[l].mean(0)
            a = np.arctan2(X[l, 0] - m[0], X[l, 2] - m[2])
            o = np.argsort(a)
            return ([l[i] for i in o], a[o], m)
        at_ = lambda v, pool: int(pool[np.linalg.norm(X[pool] - X[v], axis=1).argmin()])
        pb = np.unique(np.concatenate([b.T[k].ravel() for k in body]))
        A, aA, cA = order([at_(v, pb) for v in A[0]])
        H, aH, cH = order([at_(v, W) for v in H[0]])
        PA, PH, NH = X[A] - cA, X[H] - cH, unit(b.N[H])
        cA[1] = cH[1] = 0
        PA[:, 1] = PH[:, 1] = 0
        v = pb[(X[pb, 0] * s > 0) & (X[pb, 1] < CUT + 0.1)]
        k = smooth((CUT + 0.1 - X[v, 1]) / 0.1)[:, None]
        q = np.arctan2(X[v, 0] - cA[0], X[v, 2] - cA[2])
        d = cH + ring(aH, PH, q) - (cA + ring(aA, PA, q))
        d[:, 1] = 0
        b.put(v, P=X[v] + d * k, N=unit(unit(b.N[v]) * (1 - k) + ring(aH, NH, q) * k))
        X = b.P
        A, aA, _ = order(A)
        seg = []
        for i in range(len(H)):
            p0, p1 = X[H[i]], X[H[(i + 1) % len(H)]]
            best = None
            for t in b.T[gl]:
                w = [[u for u in t if np.linalg.norm(X[u] - p) < 0.0001] for p in (p0, p1)]
                if all(w):
                    best = b.U[w[0][0]].copy(), b.U[w[1][0]].copy()
            assert best is not None
            seg.append(best)
        a0 = aH[0]
        aHu = np.r_[aH, aH[0] + TURN]

        def uv(a, mid):
            m = a0 + (mid - a0) % TURN
            i = min(int(np.searchsorted(aHu, m, 'right')) - 1, len(H) - 1)
            x = a + TURN * np.rint((m - a) / TURN)
            f = np.clip((x - aHu[i]) / (aHu[i + 1] - aHu[i]), 0, 1)
            return seg[i][0] * (1 - f) + seg[i][1] * f
        T = []
        j0 = int(np.argmin((aA - a0) % TURN))
        ha = [aHu[i] - a0 for i in range(len(H) + 1)]
        ba = [(aA[(j0 + i) % len(A)] - a0) % TURN + TURN * (i // len(A)) for i in range(len(A) + 1)]
        i = j = 0
        while i < len(H) or j < len(A):
            if j >= len(A) or (i < len(H) and ha[i + 1] <= ba[j + 1]):
                t = [(H[i], aH[i]), (H[(i + 1) % len(H)], aH[(i + 1) % len(H)]), (A[(j0 + j) % len(A)], aA[(j0 + j) % len(A)])]
                mid = a0 + (ha[i] + ha[i + 1]) / 2
                i += 1
            else:
                t = [(H[i % len(H)], aH[i % len(H)]), (A[(j0 + j + 1) % len(A)], aA[(j0 + j + 1) % len(A)]),
                     (A[(j0 + j) % len(A)], aA[(j0 + j) % len(A)])]
                mid = a0 + (ba[j] + ba[j + 1]) / 2
                j += 1
            T.append([int(b.add(b.P[u], b.N[u], uv(a, mid), b.V[u, 7], b.V[H[0], 4])[0]) for u, a in t])
        b.T[gl] = np.vstack([b.T[gl], b.wind(T)])
        for k in body:
            e = [(v_, a) for v, a in zip(A, aA) for v_ in np.nonzero((np.abs(b.P - b.P[v]) < 1e-05).all(1))[0] if
                 (b.T[k] == v_).any()]
            if e:
                want = np.array([soft(pic, uv(a, a)) for _, a in e])
                have = soft(b.art[b.gt[k]], b.U[[v_ for v_, _ in e]])
                out.append((b.gt[k], b.P[[v_ for v_, _ in e]], np.clip(want / np.maximum(have, 1), 0.75, 1.35)))
    for k in sorted({q[0] for q in out}):
        r = [q for q in out if q[0] == k]
        gn = np.vstack([q[2] for q in r])
        paint(b, k, np.vstack([q[1] for q in r]), gn, 0.13)


def wrists(b):
    """The jacket's hands sit three millimetres off the dress's: the arm's end goes to them."""
    if not b.jk:
        return
    g = b.src['arm'][0]
    h = [k for k in range(len(b.T)) if len(b.T[k]) == 302][0]
    W = np.unique(b.T[g])
    Hd = [v for l in loops(b, [b.T[h]]) for v in l if abs(b.P[v, 0]) < 0.69]
    Hd = np.array(Hd)
    for s in (1, -1):
        l = [l for l in loops(b, [b.T[g]]) if (b.P[l, 0] * s).min() > 0.6][0]
        hd = Hd[b.P[Hd, 0] * s > 0]
        P = b.P.copy()
        v = W[P[W, 0] * s > 0.5]
        U_ = np.unique(np.rint(P[hd] * 100000.0), axis=0, return_index=True)[1]
        hd = hd[U_]
        an = lambda q: np.arctan2(P[q, 1] - P[l, 1].mean(), P[q, 2] - P[l, 2].mean())
        lo = np.array(l)[np.argsort(an(l))]
        ho = hd[np.argsort(an(hd))]
        e_ = min((np.roll(ho, s_) for s_ in range(len(ho))),
                 key=lambda q: np.linalg.norm(P[q[:len(lo)]] - P[lo], axis=1).max()) if len(ho) == len(lo) else None
        e = [int(dict(zip(lo.tolist(), e_.tolist()))[i]) if e_ is not None else
             int(hd[np.linalg.norm(P[hd] - P[i], axis=1).argmin()]) for i in l]
        D = P[e] - P[l]
        r = np.linalg.norm(P[v][:, None] - P[l][None], axis=2)
        w = 1 / (r + 1e-05) ** 3
        k = smooth((P[v, 0] * s - 0.5) / (np.min(P[l, 0] * s) - 0.5))[:, None]
        Q = P[v] + w @ D / w.sum(1)[:, None] * k
        o = r.argmin(1)
        z = r.min(1) < 0.001
        Q[z] = P[e][o[z]]
        b.put(v, P=Q)


def finish(b):
    """Her upper body's new picture goes along in the file; on the jacket, whose own pictures are no skin, the dress's
    too."""
    for (q, (g, _, p)) in b.src.items():
        if not b.jk and q != 'arm':
            continue
        k = len(b.pics)
        b.pics = list(b.pics) + [p]
        b.art[k] = p[..., :3].astype(float)
        b.dirty.add(k)
        b.tex = b.tex + [(p.shape[1], p.shape[0], b'')]
        b.gt[g] = k
