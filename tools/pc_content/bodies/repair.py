"""The repairs every body shares: the neck, the wrists, the skin's tone, seams and slits, and the body's shape and bone
weights after the outfit it stands under."""
import numpy as np
from PIL import Image, ImageDraw

import models
from .mesh import Body, Box, TURN, boundary, parts, pictures


def packn(n):
    return models.pack_normals(np.atleast_2d(n))


class Fix(Body):
    """A body being repaired: T can change, vertices are added at the end; art holds the pictures to paint on, dirty the
    numbers of those that were."""

    def __init__(self, name, data, zoe=None):
        super().__init__(data)
        self.n, self.zoe = name, name in ("zoe_party", "dominique_party")
        self.T, self.tex = [t.copy() for t in self.T], list(self.file.pictures)
        if zoe:
            self.graft(Body(zoe))
        self.art, self.dirty = {k: p[..., :3].astype(float) for k, p in enumerate(self.pics)}, set()

    def graft(self, z):
        """The red dress of the library scene is Zoe too: her own body in place of the party girl's. The skeleton and the
        head are the same."""
        k = self.nv - z.nv
        self.V = np.vstack([self.V[:self.nv], z.V[z.nv:]])
        self.P, self.N, self.U = parts(self.V)
        self.T[6], self.T[8], self.T[12] = z.T[7] + k, z.T[6] + k, self.T[12][:0]
        self.gt[6], self.gt[8], self.gt[12] = z.gt[7], z.gt[6], -1
        self.tex, self.pics = list(z.file.pictures), z.pics

    def add(self, P, N, U, w, c):
        """New vertices; returns their numbers."""
        P, N, U = np.atleast_2d(P), np.atleast_2d(N), np.atleast_2d(U)
        r = np.zeros((len(P), 8), np.uint32)
        r[:, :3] = P.astype("f4").view(np.uint32)
        r[:, 3], r[:, 4] = packn(N), c
        r[:, 5:7] = U.astype("f4").view(np.uint32)
        r[:, 7] = w
        i = len(self.V)
        self.V = np.vstack([self.V, r])
        self.P, self.N, self.U = parts(self.V)
        return np.arange(i, i + len(r))

    def put(self, i, P=None, N=None, U=None, w=None):
        if P is not None:
            self.V[i, :3] = np.atleast_2d(P).astype("f4").view(np.uint32)
        if N is not None:
            self.V[i, 3] = packn(N)
        if U is not None:
            self.V[i, 5:7] = np.atleast_2d(U).astype("f4").view(np.uint32)
        if w is not None:
            self.V[i, 7] = w
        self.P, self.N, self.U = parts(self.V)

    def wind(self, ts):
        """A strip whose triangles all run the same way round, turned as a whole: one turned by itself would be a hole in the
        game."""
        ts = np.array(ts, int).reshape(-1, 3)
        f = np.cross(self.P[ts[:, 1]] - self.P[ts[:, 0]], self.P[ts[:, 2]] - self.P[ts[:, 0]])
        g = (f * self.N[ts].sum(1)).sum()
        return (ts if g > 0 else ts[:, [0, 2, 1]])[np.linalg.norm(f, axis=1) > 1e-10]

    def packed(self):
        """The body as a file."""
        from characters import dxt1

        groups = [(e, models.strip_of([tuple(map(int, q)) for q in t]) if len(t) else [0, 0, 0]) for e, t in zip(self.e, self.T)]
        for k in self.dirty:
            h, w = self.art[k].shape[:2]
            self.tex[k] = w, h, dxt1(Image.fromarray(np.clip(self.art[k], 0, 255).round().astype(np.uint8)))
        self.file.gt, self.file.pictures = self.gt, self.tex
        return self.file.packed(self.V, groups)


def smooth(q):
    q = np.clip(q, 0, 1)
    return q * q * (3 - 2 * q)


def at(px, uv):
    h, w = px.shape[:2]
    return px[(uv[..., 1] % 1 * h).astype(int) % h, (uv[..., 0] % 1 * w).astype(int) % w]


def soft(px, uv):
    h, w = px.shape[:2]
    return np.mean([at(px, uv + np.array([i / w, j / h])) for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)


def skin(c):
    return np.clip((c[..., 0] - c[..., 2]) / 45 - 0.3, 0, 1) * np.clip((c[..., 0] - 70) / 40, 0, 1)


def loops(b, ts):
    return [l for l in boundary(b.P, [tuple(q) for t in ts for q in t]) if len(l) > 3]


def ring(ang, val, q, per=0):
    q = np.asarray(q)
    k = np.floor((q - ang[0]) / TURN)
    q = q - k * TURN
    a = np.r_[ang, ang[0] + TURN]
    v = np.vstack([val, val[0] + per])
    return np.stack([np.interp(q, a, v[:, c]) for c in range(val.shape[1])], 1) + k[:, None] * per


def bonepairs(v):
    v = int(v)
    return [(v & 255, (v >> 16) / 65535), (v >> 8 & 255, 1 - (v >> 16) / 65535)]


def mix(parts_):
    """Weights of several vertices, their two strongest bones."""
    d = {}
    for v, k in parts_:
        for q, w in bonepairs(v):
            d[q] = d.get(q, 0) + w * k
    o = sorted(d.items(), key=lambda q: -q[1])[:2] + [(3, 0)]
    a, b = o[0], o[1]
    w = a[1] / max(a[1] + b[1], 1e-09)
    return int(round(w * 65535)) << 16 | b[0] << 8 | a[0]


def sleeve(b, side, upto, hx, cut_lo=0.3, name=''):
    """The arm cut back to a whole ring no further than UPTO, then rings from there onto the exact edge of what the hand side
    ends in (a loop beyond HX): same places, same weights, so it can't open."""
    X = b.P
    body = [g for g in range(len(b.T)) if b.gt[g] >= 0]
    hand = [g for g in range(len(b.T)) if b.gt[g] < 0 and b.slot[g] != 65535 and len(b.T[g]) and
            ((X[b.T[g]][..., 0] * side).max() > 0.6)]
    ga = max(body, key=lambda g: sum((X[b.T[g]][..., 0] * side).min(1) > 0.3))
    t = b.T[ga]
    hi = (X[t][..., 0] * side).max(1)
    best = None
    for c in np.unique(np.round(hi[(hi > cut_lo) & (hi <= upto)], 3))[::-1]:
        k = t[hi <= c + 0.0005]
        l = [q for q in loops(b, [k]) if (X[q, 0] * side).min() > cut_lo * 0.8]
        if len(l) == 1 and np.ptp(X[l[0], 0]) < (0.01 if hx < 0.5 else 0.08):
            best = c, k, l[0]
            break
    assert best, ('no ring', b.n, side)
    c, keep, A = best
    Hs = [l for l in loops(b, [b.T[g][(X[b.T[g]][..., 0] * side).min(1) > hx - 0.02] for g in hand]) if (X[l, 0] * side).min() >
          hx - 0.03 and np.ptp(X[l, 0]) < 0.05]
    assert len(Hs) >= 1, ('no edge', b.n)
    H = min(Hs, key=lambda l: (X[l, 0] * side).mean())
    own = np.unique(keep)
    hv = np.unique(np.concatenate([b.T[g].ravel() for g in hand]))
    A = [int(own[np.linalg.norm(X[own] - X[v], axis=1).argmin()]) for v in A]
    H = [int(hv[np.linalg.norm(X[hv] - X[v], axis=1).argmin()]) for v in H]

    def order(l):
        m = X[l].mean(0)
        a = np.arctan2(X[l, 1] - m[1], X[l, 2] - m[2])
        o = np.argsort(a)
        return ([l[i] for i in o], a[o], m)
    A, aA, cA = order(A)
    H, aH, cH = order(H)
    gone = t[hi > c + 0.0005]
    old = np.unique(gone) if len(gone) else np.array([v for v in b.lost if X[v, 0] * side > 0])
    vA = b.U[A].copy()
    d = np.diff(np.vstack([vA, vA[:1]]), axis=0)
    d -= np.rint(d)
    ro = int(np.argmax(np.ptp(vA, axis=0)))
    turn = int(round(d[:, ro].sum()))
    per = np.zeros(2)
    per[ro] = turn
    vA = vA[0] + np.vstack([[0, 0], np.cumsum(d[:-1], 0)])
    al = 1 - ro
    near = [old[np.linalg.norm(X[old] - X[h], axis=1).argmin()] for h in H]
    uH = np.median(b.U[near, al] - np.rint(b.U[near, al] - vA[:, al].mean()))
    m_ = np.r_[old, A].astype(int)
    m_ = m_[(X[m_, 0] * side > 0.44) & (X[m_, 0] * side < (0.56 if ((X[m_, 0] * side > 0.44) & (X[m_, 0] * side < 0.56)).any()
                                                           else 0.66))]
    mass = {}
    for v in m_:
        for q_, z_ in bonepairs(b.V[v, 7]):
            mass[q_] = mass.get(q_, 0) + z_
    # past the elbow every new point follows the forearm
    fore = 65535 << 16 | 3 << 8 | max(mass, key=mass.get) if hx > 0.5 else None
    far = np.linalg.norm(cH - cA)
    start = aA[0]
    COLS = 14
    angs = start + np.arange(COLS + 1) * TURN / COLS
    col = b.V[A[0], 4]
    NA, NH = b.N[A].copy(), b.N[H].copy()
    PA, PH = X[A].copy(), X[H].copy()
    WA, WH = b.V[A, 7].copy(), b.V[H, 7].copy()
    rows = []
    cl = lambda l: list(l) + [l[0]]
    rows.append((b.add(PA[cl(range(len(A)))], NA[cl(range(len(A)))], np.vstack([vA, vA[0] + per]), WA[cl(range(len(A)))], col),
                 np.r_[aA, aA[0] + TURN]))
    pick = lambda a, q: int(np.argmin(np.abs(np.angle(np.exp(1j * (a - q))))))
    for s in [0.3, 0.55, 0.75, 0.9] if far > 0.06 else [0.5]:
        q = 1 - (1 - s) ** 1.35
        P = cA + (cH - cA) * s + ring(aA, PA - cA, angs) * (1 - q) + ring(aH, PH - cH, angs) * q
        N = ring(aA, NA, angs) * (1 - s) + ring(aH, NH, angs) * s
        uv = ring(aA, vA, angs, per)
        uv[:, al] = uv[:, al] * (1 - s) + uH * s
        z = float(smooth(1 - far * (1 - s) / 0.05))
        Wb = [fore if fore is not None else WA[pick(aA, a)] for a in angs]
        w = np.array([mix([(q_, 1 - z), (WH[pick(aH, a)], z)]) for q_, a in zip(Wb, angs)], np.uint64).astype(np.uint32)
        (P[-1], N[-1], w[-1]) = (P[0], N[0], w[0])
        rows.append((b.add(P, N, uv, w, col), angs))
    k = int(np.argmin((aH - start) % TURN))
    o = list(range(k, len(H))) + list(range(k))
    ah = start + (aH[o] - start) % TURN
    aa = np.r_[ah, ah[0] + TURN]
    uv = ring(aA, vA, aa, per)
    uv[:, al] = uH
    o = cl(o)
    rows.append((b.add(PH[o], NH[o], uv, WH[o], col), aa))
    B = []
    for ((p, pa), (q, qa)) in zip(rows, rows[1:]):
        i = j = 0
        while i < len(p) - 1 or j < len(q) - 1:
            if j >= len(q) - 1 or (i < len(p) - 1 and pa[i + 1] <= qa[j + 1]):
                B.append((p[i], p[i + 1], q[j]))
                i += 1
            else:
                B.append((p[i], q[j + 1], q[j]))
                j += 1
    b.T[ga] = np.vstack([keep, b.wind(B)])
    return (ga, rows[-1][0], np.array(H)[o])
# metres from the middle: the body's arm goes to ARM, the outfit's own bare arm and glove from a little further; it is eased
# from INNER on
ARM, INNER = 0.27, 0.15


def clip(b, tri, X, N, U, V, at, outer):
    """Triangles cut at |x|=AT, the outer or the inner side kept; new points are added to b."""
    new = []
    made = {}
    ax = np.abs(X[:, 0])

    def mid(i, j):
        k = min(i, j), max(i, j)
        if k not in made:
            i, j = k
            f = (at - ax[i]) / (ax[j] - ax[i])
            L_ = lambda A: A[i] * (1 - f) + A[j] * f
            made[k] = int(b.add(L_(X), L_(N), L_(U), mix([(V[i, 7], 1 - f), (V[j, 7], f)]), V[i, 4])[0])
        return made[k]
    for t in tri:
        inn = [(ax[i] >= at) == outer for i in t]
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


def gloves(b):
    """The outfit's own long gloves with the bare arm they sit on: the console arm from the upper arm out."""
    c = Box(b.n)
    gs = [g for g in range(len(c.T)) if c.slot[g] == 4]
    tri = np.vstack([c.T[g] for g in gs])
    X = c.P
    tri = tri[(np.abs(X[tri][..., 0]).max(1) > ARM) & (X[tri][..., 1].min(1) > 0.3)]
    new = clip(b, tri, X, c.N, c.U, c.V, ARM + 0.005, True)
    b.lost = []
    for g in range(len(b.T)):
        if b.gt[g] >= 0 and len(b.T[g]):
            X = b.P.copy()
            t = b.T[g]
            arm = (X[t][..., 1].min(1) > 0.25) & (np.abs(X[t][..., 0]).max(1) > ARM)
            if arm.any():
                b.lost += [v for v in np.unique(t[arm]) if abs(X[v, 0]) > ARM + 0.02]
                b.T[g] = np.vstack([t[~arm], clip(b, t[arm], X, b.N.copy(), b.U.copy(), b.V.copy(), ARM, False)])
    assert (c.V == b.V[:len(c.V)]).all()
    if b.n == 'zoe_party':
        g = 6
        b.gt[9] = b.gt[6]
        b.T[9] = b.T[6]
        b.gt[6] = -1
        b.e[9] = bytes(bytearray(b.e[9])[:2]) + b.e[7][2:]
    else:
        g = 7
    assert b.slot[g] == 4 and b.gt[g] < 0
    b.T[g] = new


def cuff(b, name):
    """The body's upper arm eased into the outfit's own arm over its last twelve centimetres, and joined to it point for
    point."""
    g = [g for g in range(len(b.T)) if b.slot[g] == 4 and b.gt[g] < 0 and len(b.T[g])][0]
    body = [k for k in range(len(b.T)) if b.gt[k] >= 0 and len(b.T[k])]
    pic4 = pictures(name)[4][..., :3].astype(float)
    out = []
    W = np.unique(b.T[g])
    XW = b.P[W].copy()
    for s in (1, -1):
        X = b.P
        lp = lambda ts, x: [l for l in loops(b, ts) if np.abs(X[l, 0] * s - x).max() < 0.001]
        A = lp([b.T[k] for k in body], ARM)
        H = lp([b.T[g]], ARM + 0.005)
        assert len(A) == 1 and len(H) == 1, (len(A), len(H))

        def order(l):
            m = X[l].mean(0)
            a = np.arctan2(X[l, 1] - m[1], X[l, 2] - m[2])
            o = np.argsort(a)
            return ([l[i] for i in o], a[o], m)

        def at_(v, pool):
            return int(pool[np.linalg.norm(X[pool] - X[v], axis=1).argmin()])
        pb = np.unique(np.concatenate([b.T[k].ravel() for k in body]))
        A = [at_(v, pb) for v in A[0]]
        H = [at_(v, W) for v in H[0]]
        A, aA, cA = order(A)
        H, aH, cH = order(H)
        PA, PH, NH = X[A] - cA, X[H] - cH, b.N[H].copy()
        cA[0] = cH[0] = 0
        PA[:, 0] = PH[:, 0] = 0
        v = pb[(X[pb, 0] * s > INNER) & (X[pb, 1] > 0.25)]
        k = smooth((X[v, 0] * s - INNER) / (ARM - INNER))
        q = np.arctan2(X[v, 1] - cA[1], X[v, 2] - cA[2])
        d = cH + ring(aH, PH, q) - (cA + ring(aA, PA, q))
        d[:, 0] = 0
        P = X[v] + d * k[:, None]
        N = b.N[v] * (1 - k[:, None]) + ring(aH, NH, q) * k[:, None]
        b.put(v, P=P, N=N / np.linalg.norm(N, axis=1, keepdims=True))
        f = X[v, 0] * s > (INNER + ARM) / 2
        b.put(v[f], w=b.V[W[np.linalg.norm(XW[None] - P[f][:, None], axis=2).argmin(1)], 7])
        # the outfit arm's picture places along each stretch of its edge
        X = b.P
        A, aA, _ = order(A)
        seg = []
        for i in range(len(H)):
            p0, p1 = X[H[i]], X[H[(i + 1) % len(H)]]
            best = None
            for t in b.T[g]:
                w = [[u for u in t if np.linalg.norm(X[u] - p) < 0.0001] for p in (p0, p1)]
                if all(w):
                    best = b.U[w[0][0]].copy(), b.U[w[1][0]].copy()
            seg.append(best)
        assert all((q is not None for q in seg))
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
        b.T[g] = np.vstack([b.T[g], b.wind(T)])
        for k in body:
            e = [(v, a) for v, a in zip(A, aA) for v in np.nonzero((np.abs(b.P - b.P[v]) < 1e-05).all(1))[0] if
                 (b.T[k] == v).any()]
            if e:
                want = np.array([soft(pic4, uv(a, a)) for _, a in e])
                have = soft(b.art[b.gt[k]], b.U[[v for v, _ in e]])
                out.append((b.gt[k], b.P[[v for v, _ in e]], np.clip(want / np.maximum(have, 1), 0.75, 1.3)))
    for k in sorted({q[0] for q in out}):
        r = [q for q in out if q[0] == k]
        paint(b, k, np.vstack([q[1] for q in r]), np.vstack([q[2] for q in r]), 0.12)


def neckparts(b):
    X = b.P
    hv = np.unique(np.concatenate([t[(X[t][..., 1].min(1) > 0.3) & (np.abs(X[t][..., 0]).max(1) < 0.3)].ravel() for (g, t) in
                                   enumerate(b.T) if b.gt[g] < 0 and b.slot[g] != 65535 and len(t)]))
    hs = {}
    zc = X[hv][(X[hv, 1] < 0.54) & (np.abs(X[hv, 0]) < 0.06), 2].mean()
    # of points in one place, the outer skin's (these normals point inward)
    for v in sorted(hv, key=lambda v: -(X[v] - [0, 0, zc])[[0, 2]] @ b.N[v][[0, 2]]):
        hs[tuple(np.rint(X[v] * 100000.0))] = int(v)
    g = max((g for g in range(len(b.T)) if b.gt[g] >= 0), key=lambda g:
            sum((tuple(np.rint(X[v] * 100000.0)) in hs and X[v, 1] > 0.4 and (abs(X[v, 0]) < 0.12) for v in np.unique(b.T[g]))))
    t = b.T[g]
    top = [int(v) for v in np.unique(t) if tuple(np.rint(X[v] * 100000.0)) in hs and X[v, 1] > 0.4 and (abs(X[v, 0]) < 0.12)]
    band = np.isin(t, top).any(1)
    low = [int(v) for v in np.unique(t[band]) if v not in top]
    return (g, top, low, band, hs)


def neck(b, shape=True, own=False):
    """The strip between the head's edge and the body's collar made anew: the collar brought in line under the head's edge
    where it stood out over it, the strip wearing the collar's own picture there."""
    g, top, low, band, hs = neckparts(b)
    X = b.P
    b.T[g] = b.T[g][~band]
    cy = X[top].mean(0)
    H = [hs[tuple(np.rint(X[v] * 100000.0))] for v in top]
    out = np.array([(X[v] - cy)[[0, 2]] @ b.N[h][[0, 2]] for v, h in zip(top, H)])
    sg = np.sign(out.sum())
    hN = b.N[H]
    near = (np.linalg.norm(X[top][:, None] - X[top][None], axis=2) < 0.008) & (hN @ hN.T < -0.3)
    # not the points of the shell inside, which turn the other way
    H = [h for h, o, q in zip(H, out, near) if not (q.any() and o * sg < 0)]
    gone = [v for v, x, q in zip(top, out, near) if q.any() and x * sg < 0]
    # a scrap of the shell inside, showing through the neck's side
    if gone:
        k_ = [np.nonzero((np.abs(X - X[v]) < 1e-05).all(1))[0] for v in gone]
        e_ = np.concatenate(k_)
        for k in range(len(b.T)):
            if b.gt[k] < 0 and b.slot[k] != 65535 and len(b.T[k]):
                q = b.T[k]
                m = np.isin(q, e_).any(1) & (((X[q].mean(1) - cy) * b.N[q].mean(1))[:, [0, 2]].sum(1) * sg <
                                             0) & (np.ptp(X[q][..., 1], 1) < 0.02)
                if m.any():
                    b.T[k] = q[~m]
    if own:
        r = {}
        for k in range(len(b.T)):
            if b.gt[k] < 0 and b.slot[k] == 0 and len(b.T[k]):
                t = b.T[k].copy()
                w = [int(v) for v in np.unique(t) if X[v, 1] < 0.52 and X[v, 2] > 0.03 and (abs(X[v, 0]) < 0.03)]
                for v in w:
                    f = smooth((0.52 - X[v, 1]) / 0.02) * 0.9
                    m_ = np.array([-X[v, 0] * 14, -0.22, -1.0])
                    m_ /= np.linalg.norm(m_)
                    q = b.N[v] * (1 - f) + m_ * f
                    r[v] = int(b.add(b.P[v], q / np.linalg.norm(q), b.U[v], b.V[v, 7], b.V[v, 4])[0])
                b.T[k] = np.array([[r.get(int(v), int(v)) for v in q] for q in t])
        X = b.P
        H = [r.get(int(h), h) for h in H]
    ang = lambda I: np.arctan2(X[I][:, 0] - cy[0], X[I][:, 2] - cy[2])
    H = np.array(H)[np.argsort(ang(H))]
    aH = ang(H)
    HP, HN = X[H].copy(), b.N[H].copy()
    gs = [k for k in range(len(b.T)) if b.gt[k] >= 0 and len(b.T[k])]
    al = np.vstack([b.T[k] for k in gs])
    body = np.unique(al)
    places = []
    for v in low:
        if not any((np.abs(X[v] - X[p[0]]).max() < 0.00015 for p in places)):
            places.append(body[(np.abs(X[body] - X[v]) < 0.00015).all(1)])
    assert all((len(p) for p in places))
    places = sorted(places, key=lambda p: ang(p[:1])[0])
    ring_ = np.concatenate(places)
    moved = 0
    tgt = []
    for p in places:
        q = np.setdiff1d(np.unique(al[np.isin(al, p).any(1)]), ring_)
        q = q[X[q, 1] < X[p[0], 1] + 0.01]
        if not len(q):
            tgt.append(X[p[0]].copy())
            continue
        h = ring(aH, HP, ang(p[:1]))[0]
        M = X[q].mean(0) - h
        far = np.linalg.norm(M)
        M /= far
        v = X[p[0]] - h
        a = v @ M
        lat = v - a * M
        n = np.linalg.norm(lat)
        tgt.append(h + M * np.clip(a, min(0.007, 0.4 * far), max(0.5 * far, 0.007)) + lat * min(1, 0.004 / max(n, 1e-09)))
        # never a ledge beside the neck's edge, nor a step back under it
        t = tgt[-1]
        rd = (h - cy) * [1, 0, 1]
        rd /= np.linalg.norm(rd)
        r = (t - h) @ rd
        if r < -0.002:
            t = t + rd * (-0.002 - r)
            r = -0.002
        t[1] = min(t[1], h[1] - 0.7 * max(r, 0) - (0.006 if r < 0.004 else 0.001))
        tgt[-1] = t
    # the collar's middle right at the tip of the throat, not folded up behind it
    if own:
        for p, t in zip(places, tgt):
            if abs(X[p[0], 0]) < 0.002 and X[p[0], 2] > cy[2]:
                t[:] = [0, 0.4527, 0.0535]
        for p, t in zip(places, tgt):
            b.put(p, P=np.repeat(t[None], len(p), 0))
        X = b.P
    if shape:
        old = np.array([X[p[0]] for p in places])
        mv = np.array(tgt) - old
        near_ = np.setdiff1d(body[X[body, 1] > 0.3], ring_)
        dd = np.linalg.norm(X[near_][:, None] - old[None], axis=2)
        e = 1 / (dd ** 2 + 0.0001) ** 1.5
        b.put(near_, P=X[near_] + e @ mv / e.sum(1)[:, None] * smooth(1 - dd.min(1) / 0.08)[:, None] * 0.85)
        for p, q in zip(places, tgt):
            moved = max(moved, np.linalg.norm(q - X[p[0]]))
            b.put(p, P=np.repeat(q[None], len(p), 0))
    X = b.P
    pl = np.array([p[0] for p in places])
    aB = ang(pl)
    o = np.argsort(aB)
    places = [places[i] for i in o]
    pl = pl[o]
    aB = aB[o]
    T = []
    i = j = 0
    nH, nB = len(H), len(pl)
    j0 = int(np.argmin((aB - aH[0]) % TURN))
    rel = lambda a: (a - aH[0]) % TURN
    hb = [(k, rel(aH[k % nH]) + TURN * (k // nH)) for k in range(nH + 1)]
    bb = [((j0 + k) % nB, rel(aB[(j0 + k) % nB]) + TURN * (k // nB)) for k in range(nB + 1)]
    while i < nH or j < nB:
        if j >= nB or (i < nH and hb[i + 1][1] <= bb[j + 1][1]):
            T.append((('h', i % nH), ('h', (i + 1) % nH), ('b', bb[j][0])))
            i += 1
        else:
            T.append((('h', i % nH), ('b', bb[j + 1][0]), ('b', bb[j][0])))
            j += 1
    pt = lambda q: HP[q[1]] if q[0] == 'h' else b.P[pl[q[1]]]
    way = 0
    for t in T:
        p_ = [pt(q) for q in t]
        r = sum(p_) / 3 - cy
        r[1] = 0
        way += np.cross(p_[1] - p_[0], p_[2] - p_[0]) @ (r / max(np.linalg.norm(r), 1e-09) + [0, 0.6, 0]) * sg
    # collar place, group: a spot of skin in that group's picture, a little in from the edge
    wear = {}
    cand = []
    for n, p in enumerate(places):
        for k in gs:
            for r in [r for r in p if (b.T[k] == r).any()][:1]:
                q = np.setdiff1d(np.unique(b.T[k][(b.T[k] == r).any(1)]), ring_)
                for z in (0.06, 0.15, 0.3, 0.5):
                    u = b.U[r] + z * (b.U[q].mean(0) - b.U[r]) if len(q) else b.U[r]
                    c = soft(b.art[b.gt[k]], u[None])[0]
                    if skin(c) > 0.55:
                        cand.append((n, k, u, c))
    md = np.median([c for (*_, c) in cand], 0)
    # not a strap's shade
    for n, k, u, c in cand:
        if (n, k) not in wear and np.abs(c / md - 1).max() < 0.08:
            wear[n, k] = u
    assert wear, b.n
    made = {}
    new = {k: [] for k in gs}
    fn = [np.zeros(3) for _ in places]
    for q in al:
        for n, p in enumerate(places):
            if np.isin(q, p).any():
                fn[n] += np.cross(X[q[1]] - X[q[0]], X[q[2]] - X[q[0]])
    for n, p in enumerate(places):
        h = ring(aH, HN, aB[n:n + 1])[0]
        q = fn[n] / np.linalg.norm(fn[n]) * 0.6 + h / np.linalg.norm(h) * 0.4
        b.put(p, N=np.repeat(q[None], len(p), 0))
    # a strap lies right under the strip: a small picture of its own, the head's colour all the way round
    if own:
        k = [k for k in range(len(b.T)) if b.gt[k] < 0 and (not len(b.T[k]))][0]
        b.gt[k] = len(b.art)
        b.e[k] = bytes(bytearray(b.e[k])[:2]) + b.e[gs[-1]][2:]
        ok, col = headcol(b, b.n, H)
        md_ = np.median(col, 0)
        col = np.clip(col, md_ * 0.95, md_ * 1.05)
        q = -np.pi + (np.arange(64) + 0.5) * TURN / 64
        row = ring(aH[ok], col, q)
        b.art[b.gt[k]] = np.repeat(row[None], 16, 0)
        b.tex = b.tex + [(64, 16, b'')]
        b.dirty.add(b.gt[k])
        w = []
        for t in T:
            a = np.array([aH[i] if q == 'h' else aB[i] for q, i in t])
            a = a[0] + np.angle(np.exp(1j * (a - a[0])))
            v = [int(H[i] if q == 'h' else pl[i]) for q, i in t]
            w.append([int(b.add(b.P[j], b.N[j], [(z + np.pi) / TURN, 0.5], b.V[j, 7], b.V[pl[0], 4])[0]) for j, z in zip(v, a)])
        W = []
        for a, c, e in w:
            f = np.cross(b.P[c] - b.P[a], b.P[e] - b.P[a])
            r = (b.P[a] + b.P[c] + b.P[e]) / 3 - cy
            r[1] = 0
            r = r / max(np.linalg.norm(r), 1e-09) + [0, 0.6, 0]
            if np.linalg.norm(f) > 1e-10:
                W.append((a, c, e) if way > 0 else (a, e, c))
        bits = []
        # the bit of throat between the strip and the chest wears it too
        for kk in gs:
            q = b.T[kk]
            c = b.P[q]
            m = (np.abs(c[..., 0]).max(1) < 0.012) & (c[..., 1].min(1) > 0.445) & (c[..., 2].min(1) > 0.03)
            if m.any():
                W += [[int(b.add(b.P[j], np.array([-14 * b.P[j, 0], -0.25, -1.0]) / np.linalg.norm([14 * b.P[j, 0], 0.25, 1.0]),
                                 [0.5, 0.5], b.V[j, 7], b.V[j, 4])[0]) for j in t] for t in q[m]]
                b.T[kk] = q[~m]
                bits += [j for t in W[-int(m.sum()):] for j in t]
        # the very tip of the throat: a dark spot in the head's picture
        for kk in range(len(b.T)):
            if b.gt[kk] < 0 and b.slot[kk] == 0 and len(b.T[kk]):
                q = b.T[kk]
                c = b.P[q]
                m = (np.abs(c[..., 0]).max(1) < 0.02) & (c[..., 1].max(1) < 0.487) & (c[..., 2].min(1) > 0.03)
                W += [[int(b.add(b.P[j], b.N[j], [0.5, 0.5], b.V[j, 7], b.V[pl[0], 4])[0]) for j in t] for t in q[m]]
                b.T[kk] = q[~m]
        b.T[k] = np.array(W)
        pts = np.array([b.P[pl[n]] for n, _ in wear])
        for z in range(2):
            G = np.array([ring(aH[ok], col, aB[n:n + 1])[0] / soft(b.art[b.gt[kk]], u[None])[0] for ((n, kk), u) in wear.items()])
            for kk in {b.gt[q] for q in gs}:
                paint(b, kk, pts, np.clip(G, 0.8, 1.25), 0.14)
        side = []
        for kk in gs:
            q = b.T[kk]
            c = b.P[q].mean(1)
            m = (np.abs(c[:, 0]) > 0.008) & (np.abs(c[:, 0]) < 0.03) & (c[:, 1] > 0.44) & (c[:, 1] < 0.485) & (c[:, 2] > 0.03)
            if m.any():
                side.append(soft(b.art[b.gt[kk]], b.U[q[m]].mean(1)))
        if side and bits:
            b.art[b.gt[k]][8:] = np.median(np.vstack(side), 0)
            b.art[b.gt[k]][:8] = b.art[b.gt[k]][0]
            b.put(np.array(bits), U=np.repeat([[0.5, 0.8]], len(bits), 0))
            n_ = np.setdiff1d(np.unique(b.T[k]), bits)
            u = b.U[n_].copy()
            u[:, 1] = 0.22
            b.put(n_, U=u)
        b.neckinfo = None
        return
    rp = np.array([b.P[p[0]] for p in places])
    nb = np.setdiff1d(body[b.P[body, 1] > 0.36], ring_)
    dd = np.linalg.norm(b.P[nb][:, None] - rp[None], axis=2)
    nb, dd = nb[dd.min(1) < 0.07], dd[dd.min(1) < 0.07]
    q = np.arctan2(b.P[nb][:, 0] - cy[0], b.P[nb][:, 2] - cy[2])
    k_ = smooth(1 - dd.min(1) / 0.07)[:, None] * 0.6
    hn = ring(aH, HN, q)
    hn /= np.linalg.norm(hn, axis=1, keepdims=True)
    nn = b.N[nb] * (1 - k_) + hn * k_
    b.put(nb, N=nn / np.linalg.norm(nn, axis=1, keepdims=True))
    for n, p in enumerate(places):
        h = ring(aH, HN, aB[n:n + 1])[0]
        q = b.N[p[0]] * 0.45 + h / np.linalg.norm(h) * 0.55
        b.put(p, N=np.repeat((q / np.linalg.norm(q))[None], len(p), 0))

    def vert(kind, i, k, n):
        if (kind, i, k, n) not in made:
            v = int(H[i] if kind == 'h' else pl[i])
            made[kind, i, k, n] = int(b.add(b.P[v], b.N[v], wear[n, k], b.V[v, 7], b.V[pl[0], 4])[0])
        return made[kind, i, k, n]
    for t in T:
        B = [i for q, i in t if q == 'b']
        k = max(sorted({k for _, k in wear}), key=lambda k:
                (sum(((n, k) in wear for n in B)), sum((kk == k for _, kk in wear))))
        w = sorted((n for n, kk in wear if kk == k), key=lambda n: np.linalg.norm(b.P[pl[n]] - b.P[pl[B[0]]]))
        new[k].append([vert(q, i, k, i if q == 'b' and (i, k) in wear else
                            min(w, key=lambda n: np.linalg.norm(b.P[pl[n]] - (HP[i] if q == 'h' else b.P[pl[i]])))) for (q, i) in
                            t])
    for k in gs:
        if new[k]:
            w = []
            for a, c, e in new[k]:
                f = np.cross(b.P[c] - b.P[a], b.P[e] - b.P[a])
                r = (b.P[a] + b.P[c] + b.P[e]) / 3 - cy
                r[1] = 0
                r = r / max(np.linalg.norm(r), 1e-09) + [0, 0.6, 0]
                if np.linalg.norm(f) > 1e-10:
                    w.append((a, c, e) if way > 0 else (a, e, c))
            b.T[k] = np.vstack([b.T[k], w])
    b.neckinfo = (H, aH, cy, {k: np.array(sorted({v for q in new[k] for v in q})) for k in gs if new[k]})


def paint(b, k, where, gains, fade, head=None):
    """Picture K gains colour: GAINS at the places WHERE, lost over FADE metres; skin only, and only what no other part
    wears."""
    art = b.art[k]
    h, w = art.shape[:2]
    num = np.zeros((h, w, 3))
    den = np.zeros((h, w))
    oth = np.zeros((h, w), bool)
    for g in range(len(b.T)):
        if b.gt[g] != k:
            continue
        for q in b.T[g]:
            uv = b.U[q] * [w, h] - 0.5
            lo = np.floor(uv.min(0) - 1).astype(int)
            hi = np.ceil(uv.max(0) + 1).astype(int)
            x, y = np.meshgrid(np.arange(lo[0], hi[0] + 1), np.arange(lo[1], hi[1] + 1))
            M = np.vstack([uv.T, np.ones(3)])
            D_ = abs(np.linalg.det(M))
            if D_ < 1e-09:
                continue
            B = np.einsum('ij,jkl->ikl', np.linalg.inv(M), np.stack([x, y, np.ones_like(x)]).astype(float))
            L_ = max(np.linalg.norm(uv - np.roll(uv, 1, 0), axis=1))
            m = B.min(0) > -1.5 / max(D_ / L_, 1.5)
            if not m.any():
                continue
            B = np.clip(B[:, m], 0, 1)
            B /= B.sum(0)
            p = B.T @ b.P[q]
            d2 = ((p[:, None] - where[None]) ** 2).sum(-1)
            d = np.sqrt(d2.min(1))
            s = smooth(1 - d / fade)
            yy, xx = y[m] % h, x[m] % w
            if s.max() <= 0:
                oth[yy, xx] = True
                continue
            e = 1 / (d2 + 3e-05) ** 1.5
            r = e @ gains / e.sum(1)[:, None]
            np.add.at(num, (yy, xx), 1 + (r - 1) * s[:, None])
            np.add.at(den, (yy, xx), 1)
    hit = den > 0
    f = np.where(hit[..., None], num / np.maximum(den, 1)[..., None], 1)
    f[hit & oth] = 1 + (f[hit & oth] - 1) * 0.5
    f = 1 + (f - 1) * skin(art)[..., None]
    b.art[k] = np.clip(art * f, 0, 255)
    b.dirty.add(k)
    return (hit & oth).sum() / max(hit.sum(), 1)


def headcol(b, name, H=None):
    """The head picture's colour at its lower edge."""
    if H is None:
        g, top, low, band, hs = neckparts(b)
        H = top
    pc = pictures(name)[0][..., :3].astype(float)
    ht = np.vstack([b.T[q] for q in range(len(b.T)) if b.gt[q] < 0 and b.slot[q] == 0 and len(b.T[q])])
    col = []
    for v in H:
        s_ = [i for i in np.nonzero((np.abs(b.P - b.P[v]) < 1e-05).all(1))[0] if (ht == i).any()]
        col.append(soft(pc, b.U[s_[0]]) if s_ else [np.nan] * 3)
    col = np.array(col)
    ok = ~np.isnan(col[:, 0])
    return (ok, col[ok])


def necktone(b, name, again=2):
    """The body's skin takes the head's colour at its edge, and loses it over ten centimetres."""
    if not b.neckinfo:
        return
    H, aH, cy, bands = b.neckinfo
    ok, col = headcol(b, name, H)
    md = np.median(col, 0)
    col = np.clip(col, md * 0.88, md * 1.12)
    for r in range(again):
        G = []
        W = []
        for k, v in bands.items():
            q = np.arctan2(b.P[v][:, 0] - cy[0], b.P[v][:, 2] - cy[2])
            g_ = np.clip(ring(aH[ok], col, q) / np.maximum(soft(b.art[b.gt[k]], b.U[v]), 1), 0.8, 1.25)
            G.append(g_)
            W.append(b.P[v])
            paint(b, b.gt[k], b.P[v], g_, 0.14)
        for k in sorted({b.gt[k] for k in range(len(b.T)) if b.gt[k] >= 0 and len(b.T[k])} - {b.gt[k] for k in bands}):
            paint(b, k, np.vstack(W), np.vstack(G), 0.14)


def wristtone(b, name, ga, ringv, handv):
    hp = pictures(name)[b.slot[[g for g in range(len(b.T)) if b.gt[g] < 0 and np.isin(handv, b.T[g]).any()][0]]][...,
            :3].astype(float)
    k = b.gt[ga]
    g_ = np.clip(soft(hp, b.U[handv]) / np.maximum(soft(b.art[k], b.U[ringv]), 1), 0.65, 1.5)
    return (k, b.P[ringv], g_)


def whole(b, name):
    """The red dress's x-ray body was coloured after another face: her own neck's."""
    want = np.median(headcol(b, name)[1], 0) * [1, 0.99, 1.04]
    have = []
    for k in range(len(b.T)):
        if b.gt[k] >= 0 and len(b.T[k]):
            t = b.T[k]
            c = soft(b.art[b.gt[k]], b.U[t].mean(1))
            c = c[(skin(c) > 0.6) & (c.max(1) > 140) & (b.P[t][..., 1].mean(1) > -0.05)]
            if len(c):
                have.append(c)
    have = np.median(np.vstack(have), 0)
    f = want / have
    for k in b.art:
        b.art[k] = np.clip(b.art[k] * (1 + (f - 1) * skin(b.art[k])[..., None]), 0, 255)
        b.dirty.add(k)


def slits(b):
    """Holes of up to six edges in the body's own skin."""
    al = [g for g in range(len(b.T)) if len(b.T[g]) and b.slot[g] != 65535]
    for l in boundary(b.P * 20, [tuple(q) for g in al for q in b.T[g]]):
        if not 3 <= len(l) <= 6 or b.P[l][:, 1].max() > 0.47 or np.abs(b.P[l][:, 0]).max() > 0.6 or (np.abs(b.P[l][:, 0]).min() <
                0.1):
            continue
        same = lambda v: np.nonzero((np.abs(b.P - b.P[v]) < 1e-05).all(1))[0]
        g = sorted([g for g in al if b.gt[g] >= 0], key=lambda g: -sum((np.isin(b.T[g], same(v)).any() for v in l)))
        vs = np.unique(b.T[g[0]])
        q = [int(vs[np.linalg.norm(b.P[vs] - b.P[v], axis=1).argmin()]) for v in l]
        if np.linalg.norm(b.P[q] - b.P[l], axis=1).max() > 0.02:
            continue
        q = [a if np.linalg.norm(b.P[a] - b.P[v]) < 0.0001 else int(b.add(b.P[v], b.N[v], b.U[a], b.V[v, 7], b.V[a, 4])[0]) for
             (a, v) in zip(q, l)]
        es = {(tuple(np.rint(b.P[t_[i]] * 20000.0)), tuple(np.rint(b.P[t_[(i + 1) % 3]] * 20000.0))) for g_ in al for t_ in
              b.T[g_] for i in range(3)}
        pk = [tuple(np.rint(b.P[v] * 20000.0)) for v in q]
        if sum(((pk[i], pk[(i + 1) % len(q)]) in es for i in range(len(q)))) > len(q) / 2:
            q = q[::-1]
        b.T[g[0]] = np.vstack([b.T[g[0]], np.array([(q[0], q[i], q[i + 1]) for i in range(1, len(q) - 1)])])


def soles(b):
    """Zoe's soles brought down flat on the ground."""
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g]) and (b.P[b.T[g]][..., 1].min() < -0.95)]
    for g in gs:
        v = np.unique(b.T[g])
        X = b.P
        G = X[v, 1].min()
        # the front of the foot turned down about the ball until its sole lies on the ground, nothing squeezed; the instep
        # follows as on the other sandals
        v = v[X[v, 1] < -0.84]
        z, y = X[v, 2], X[v, 1]
        toe = v[(z > 0.015) & ((y < -0.925) | (z > 0.09))]
        mid = v[(z > -0.01) & (z < 0.03) & (y < -0.86) & (y > -0.91)]
        a = np.arctan2(0.042, 0.0955)
        c, q = np.cos(a), np.sin(a)
        P = X[toe].copy()
        dy, dz = P[:, 1] + 0.962, P[:, 2] - 0.023
        P[:, 1] = G + dy * c - dz * q
        P[:, 2] = 0.023 + dy * q + dz * c
        N = b.N[toe].copy()
        (N[:, 1], N[:, 2]) = (b.N[toe, 1] * c - b.N[toe, 2] * q, b.N[toe, 1] * q + b.N[toe, 2] * c)
        # the strap over the foot keeps the height it has on the other sandals
        z0, y0 = X[toe, 2], X[toe, 1]
        P[(z0 > 0.038) & (z0 < 0.058) & (y0 > -0.945), 1] += 0.013
        P[:, 1] = np.maximum(P[:, 1], G)
        b.put(toe, P=P, N=N)
        P = b.P[mid].copy()
        P[:, 1] -= 0.007
        b.put(mid, P=P)


def legs(b):
    """The darker band right under the garter (a stocking's top edge) in the leg's own colour; lace and garter stay."""
    if b.n in ('business_b', 'partygirl02'):
        return
    for g, t in enumerate(b.T):
        if b.gt[g] < 0 or not len(t):
            continue
        c = b.P[t]
        k = (c[..., 1].max(1) < -0.14) & (c[..., 1].min(1) > -0.75) & (np.abs(c[..., 0]).max(1) < 0.3)
        if k.sum() < 20:
            continue
        a = b.art[b.gt[g]]
        h, w = a.shape[:2]
        u = b.U[t[k]].reshape(-1, 2)[:, 0] % 1
        r0, r1 = (84, 101) if b.n[:7] == 'servant' else (82, 96) if b.zoe else (10, 20) if b.n[:4] == 'kiko' else (87, 98)
        if b.n[:4] == 'kiko':
            x0, x1 = 0, w
        else:
            x0, x1 = int(u.min() * w) - 1, w
        ref = a[r1 + 2:r1 + 10, x0:x1].mean(0)
        med = lambda q: np.median(q[skin(q) > 0.5], 0)
        mid = (r0 + r1) // 2 + (2 if b.n[:4] == 'kiko' or b.zoe else 0)
        was = med(a[mid, x0:x1]).round()
        o = a.copy()
        L = was.sum()
        # the leg's own rows from right below, mirrored; on the servant, bare leg above too, one runs into the other
        for y in range(r0 - 1, r1 + 2):
            new = o[min(2 * (r1 + 2) - y, h - 1), x0:x1]
            if b.n[:7] == 'servant':
                f = (r1 + 2 - y) / (r1 - r0 + 4)
                new = new * (1 - f) + o[r0 - 5:r0 - 1, x0:x1].mean(0) * f
            q = o[y, x0:x1]
            lit = np.clip((q.sum(1) / L - 0.5) / 0.35, 0, 1)[:, None]
            if y < r0 + 1 and b.n[:7] != 'servant':
                lit = lit * (q.sum(1) < ref.sum(1) * 0.93)[:, None]
            a[y, x0:x1] = q * (1 - lit) + new * lit
        b.dirty.add(b.gt[g])
BACK = 0.022


def fit(b):
    """The body's shape brought to the outfit's own: each point goes the way the outfit's surface is from there, evened out
    over its neighbourhood so the painted clothing keeps its form; nothing below the hips but what is needed to run out
    softly."""
    c = Box(b.n)
    S = []
    SN = []
    for g, t in enumerate(c.T):
        if c.slot[g] not in ((4, 6) if b.n == 'dominique_party' else (4, 5)) or not len(t):
            continue
        p, q = c.P[t], c.N[t]
        k = (p[..., 1].max(1) > -0.25) & (np.abs(p[..., 0]).min(1) < 0.32)
        p, q = p[k], q[k]
        for i in range(9):
            for j in range(9 - i):
                w = np.array([i, j, 8 - i - j]) / 8
                S.append((p * w[None, :, None]).sum(1))
                SN.append((q * w[None, :, None]).sum(1))
    S, SN = np.vstack(S), np.vstack(SN)
    SN /= np.maximum(np.linalg.norm(SN, axis=1, keepdims=True), 1e-09)
    v = np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]))
    v = v[(b.P[v, 1] > -0.3) & (np.abs(b.P[v, 0]) < 0.34)]
    X = b.P[v].copy()
    X0 = X.copy()
    N = b.N[v] / np.linalg.norm(b.N[v], axis=1, keepdims=True)
    D0 = np.linalg.norm(X0[:, None] - X0[None], axis=2)
    for sg in (0.12, 0.1, 0.08, 0.07, 0.06, 0.05, 0.045, 0.04, 0.04):
        d = np.zeros_like(X)
        w = np.zeros(len(X))
        for i in range(len(X)):
            r = np.linalg.norm(S - X[i], axis=1) + 0.03 * (1 - SN @ N[i])
            k = r.argmin()
            a = SN[k] @ N[i]
            e = S[k] - X[i]
            d[i] = SN[k] * (e @ SN[k]) if a > 0.4 else 0
            w[i] = max(a - 0.4, 0) * (np.linalg.norm(e) < 0.07)
        K = np.exp(-(D0 / sg) ** 2 / 2) * w[None]
        X += K @ d / np.maximum(K.sum(1), 1e-06)[:, None]
    top = np.isin(v, neckparts(b)[1])
    hold = 1 - smooth((0.035 - np.linalg.norm(X0[:, None] - X0[None, top], axis=2).min(1)) / 0.035)
    up = smooth((X0[:, 1] - 0.1) / 0.14)
    run = up * (1 - smooth((np.abs(X0[:, 0]) - 0.2) / 0.12))
    X = X0 + (X - X0) * (run * hold)[:, None]
    # hips and legs keep their shape, only brought forward under the back
    X[:, 2] += BACK * (1 - up)
    b.put(v, P=X)
    lo = np.setdiff1d(np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])])), v)
    lo = lo[b.P[lo, 1] < 0]
    P = b.P[lo].copy()
    P[:, 2] += BACK
    b.put(lo, P=P)


def wear(b):
    """Dominique: chest, waist and back brought to the shape of her blue dress, the legs to the dress's own bare legs, the
    feet carried along; hips and rear stay."""
    c = Box('dominique')
    S = []
    M = []
    L = []
    for g, t in enumerate(c.T):
        if c.slot[g] not in (4, 7, 8) or not len(t):
            continue
        p, q = c.P[t], c.N[t]
        leg = c.slot[g] != 4
        k = p[..., 1].max(1) < -0.02 if leg else (p[..., 1].max(1) > -0.02) & (np.abs(p[..., 0]).min(1) < 0.32)
        k &= p[..., 1].min(1) > -0.92
        p, q = p[k], q[k]
        for i in range(9):
            for j in range(9 - i):
                w = np.array([i, j, 8 - i - j]) / 8
                S.append((p * w[None, :, None]).sum(1))
                M.append((q * w[None, :, None]).sum(1))
                L.append(np.full(len(p), leg))
    S, M, L = np.vstack(S), np.vstack(M), np.concatenate(L)
    M /= np.maximum(np.linalg.norm(M, axis=1, keepdims=True), 1e-09)
    allv = np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]))
    top = neckparts(b)[1]
    Z = b.P.copy()
    for part in ('top', 'l', 'r'):
        if part == 'top':
            v = allv[(b.P[allv, 1] > -0.02) & (np.abs(b.P[allv, 0]) < 0.34)]
            s = ~L
        else:
            q = 1 if part == 'l' else -1
            v = allv[(b.P[allv, 1] < -0.1) & (b.P[allv, 1] > -0.9) & (b.P[allv, 0] * q > 0.004)]
            s = L & (S[:, 0] * q > 0)
        A, B = S[s], M[s]
        X = b.P[v].copy()
        X0 = X.copy()
        N = b.N[v] / np.linalg.norm(b.N[v], axis=1, keepdims=True)
        D0 = ((X0[:, None] - X0[None]) ** 2).sum(2)
        for sg in (0.1, 0.08, 0.06, 0.05, 0.042, 0.036, 0.03, 0.026, 0.022, 0.02):
            d = np.zeros_like(X)
            w = np.zeros(len(X))
            for i in range(len(X)):
                r = np.linalg.norm(A - X[i], axis=1) + 0.03 * (1 - B @ N[i])
                k = r.argmin()
                a = B[k] @ N[i]
                e = A[k] - X[i]
                d[i] = B[k] * (e @ B[k]) if part == 'top' else e
                w[i] = max(a - 0.35, 0) * (np.linalg.norm(e) < 0.08)
            K = np.exp(-D0 / sg ** 2 / 2) * w[None]
            X += K @ d / np.maximum(K.sum(1), 1e-06)[:, None]
        D = X - X0
        if part == 'top':
            hold = 1 - smooth((0.035 - np.linalg.norm(X0[:, None] - X0[None, np.isin(v, top)], axis=2).min(1)) / 0.035)
            D *= (hold * smooth((X0[:, 1] - 0.05) / 0.12) * (1 - smooth((np.abs(X0[:, 0]) - 0.2) / 0.12)))[:, None]
        else:
            ank = (X0[:, 1] < -0.76) & (X0[:, 1] > -0.84)
            foot = D[ank].mean(0) * [1, 0, 1]
            f = smooth((-0.76 - X0[:, 1]) / 0.07)[:, None]
            D = (D * (1 - f) + foot * f) * smooth((-0.12 - X0[:, 1]) / 0.16)[:, None]
            lo = allv[(b.P[allv, 1] <= -0.9) & (b.P[allv, 0] * q > 0.004)]
            Z[lo] += foot
        Z[v] += D
    # both halves alike, as the original's are: the mean of a place and of its opposite one
    O = b.P[allv]
    Q = Z[allv].copy()
    m = np.array([-1, 1, 1])
    for i, v in enumerate(allv):
        d = np.linalg.norm(O * m - O[i], axis=1)
        k = d <= max(d.min() + 0.0001, 0)
        if d.min() < 0.0015:
            e = Q - O
            Z[v] = O[i] + (e[np.linalg.norm(O - O[i], axis=1) < 0.0001].mean(0) + (e[k] * m).mean(0)) / 2
    # light follows the new shape only as far as the shape turned
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    n0 = face_normals(b, gs, allv)
    b.put(allv, P=Z[allv])
    n1 = face_normals(b, gs, allv)
    N = b.N[allv] / np.maximum(np.linalg.norm(b.N[allv], axis=1, keepdims=True), 1e-09)
    N = N + (n1 - n0) * 0.8
    b.put(allv, N=N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-09))


def finer(b, inside):
    """Every edge of the triangles INSIDE halved, and what lies beside split along, so no gap opens."""
    key = lambda i: tuple(np.rint(b.P[i] * 100000.0))
    ek = lambda i, j: tuple(sorted((key(i), key(j))))
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    E_ = {ek(q[i], q[(i + 1) % 3]) for g in gs for q in b.T[g] if inside(b.P[q], b.N[q]) for i in range(3)}
    for g in gs:
        mid = {}
        out = []
        new = []
        k = len(b.V)

        def m(i, j):
            a = min(i, j), max(i, j)
            if a not in mid:
                mid[a] = k + len(new)
                new.append(a)
            return mid[a]
        for q in b.T[g]:
            q = [int(x) for x in q]
            s = [ek(q[i], q[(i + 1) % 3]) in E_ for i in range(3)]
            c = sum(s)
            if c == 0:
                out.append(q)
                continue
            r = next((i for i in range(3) if c == 3 or (c == 1 and s[i]) or (c == 2 and s[i] and s[(i + 1) % 3])))
            x, y, z = q[r], q[(r + 1) % 3], q[(r + 2) % 3]
            if c == 1:
                a = m(x, y)
                out += [[x, a, z], [a, y, z]]
            elif c == 2:
                a, e = m(x, y), m(y, z)
                out += [[a, y, e], [x, a, e], [x, e, z]]
            else:
                a, e, h = m(x, y), m(y, z), m(z, x)
                out += [[x, a, h], [a, y, e], [h, e, z], [a, e, h]]
        if new:
            I = np.array(new)
            N = b.N[I].sum(1)
            N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-09)
            w = [mix([(b.V[i, 7], 0.5), (b.V[j, 7], 0.5)]) for i, j in new]
            b.add(b.P[I].mean(1), N, b.U[I].mean(1), np.array(w, np.uint32), b.V[I[0, 0], 4])
            b.T[g] = np.array(out)


def under(b):
    """Below and beside the bust, where straight ahead is the wrong way to measure: drawn onto the nearest of the dress's
    surface."""
    finer(b, lambda P, N: 0.19 < P[:, 1].mean() < 0.3 and 0.055 < np.abs(P[:, 0]).mean() < 0.135 and (P[:, 2].mean() > 0.02) and
          (max(np.linalg.norm(P - np.roll(P, 1, 0), axis=1)) > 0.016))
    c = Box(b.n)
    sl = (4, 6) if b.n == 'dominique_party' else (4, 5)
    S = []
    M = []
    for g in range(len(c.T)):
        if c.slot[g] not in sl or not len(c.T[g]):
            continue
        t = c.T[g]
        t = t[(c.P[t][..., 1].max(1) > 0.12) & (c.P[t][..., 1].min(1) < 0.36) & (c.P[t][..., 2].max(1) > -0.03)]
        X = c.P[t]
        n = np.cross(X[:, 1] - X[:, 0], X[:, 2] - X[:, 0])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        n *= np.sign((n * c.N[t].sum(1)).sum(1))[:, None]
        for i in range(17):
            for j in range(17 - i):
                S.append((X * (np.array([i, j, 16 - i - j]) / 16)[None, :, None]).sum(1))
                M.append(n)
    S, M = np.vstack(S).astype('f4'), np.vstack(M).astype('f4')
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    v = np.unique(np.concatenate([b.T[g].ravel() for g in gs]))
    v = v[(b.P[v, 1] > 0.13) & (b.P[v, 1] < 0.32) & (np.abs(b.P[v, 0]) > 0.03) & (np.abs(b.P[v, 0]) < 0.17) & (b.P[v, 2] > -0.02)]
    X0 = b.P[v].copy()
    for sg in (0.016, 0.013, 0.01, 0.008, 0.008):
        n = face_normals(b, gs, v)
        X = b.P[v].copy()
        d = np.zeros_like(X)
        for i in range(len(v)):
            r = np.linalg.norm(S - X[i], axis=1)
            k = (r + 0.02 * (1 - M @ n[i])).argmin()
            d[i] = (S[k] - X[i]) * (r[k] < 0.035)
        K = np.exp(-((X[:, None] - X[None]) ** 2).sum(-1) / 2 / sg ** 2)
        e = K @ d / K.sum(1)[:, None]
        w = smooth((X0[:, 1] - 0.14) / 0.05) * (1 - smooth((X0[:, 1] - 0.275) / 0.025)) * smooth((np.abs(X0[:, 0]) - 0.04) /
                0.03) * smooth((X0[:, 2] + 0.015) / 0.04)
        b.put(v, P=X + e * w[:, None])
    t = w[:, None]
    n = face_normals(b, gs, v, 0.009)
    N = b.N[v] / np.maximum(np.linalg.norm(b.N[v], axis=1, keepdims=True), 1e-09)
    N = N * (1 - t) + n * t
    b.put(v, N=N / np.linalg.norm(N, axis=1, keepdims=True))


def face_normals(b, gs, v, soft_=0):
    acc = {}
    for g in gs:
        for q in b.T[g]:
            fn = np.cross(b.P[q[1]] - b.P[q[0]], b.P[q[2]] - b.P[q[0]])
            fn = fn * np.sign(fn @ b.N[q].sum(0) or 1)
            for i in q:
                k = tuple(np.rint(b.P[i] * 100000.0))
                acc[k] = acc.get(k, 0) + fn
    if soft_:
        kk = list(acc)
        XP = np.array(kk) / 100000.0
        AN = np.array([acc[k] for k in kk])
        U = AN / np.maximum(np.linalg.norm(AN, axis=1, keepdims=True), 1e-12)
        o = []
        for i in v:
            d = ((XP - b.P[i]) ** 2).sum(1)
            w = np.exp(-d / 2 / soft_ ** 2) * np.clip(U @ U[d.argmin()] - 0.35, 0, 1)
            o.append((w[:, None] * AN).sum(0))
        o = np.array(o)
    else:
        o = np.array([acc[tuple(np.rint(b.P[i] * 100000.0))] for i in v])
    return o / np.maximum(np.linalg.norm(o, axis=1, keepdims=True), 1e-12)


def ray(T, x, y):
    """How far forward the triangles T reach at x, y."""
    a, b, c = T[:, 0, :2], T[:, 1, :2], T[:, 2, :2]
    d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
    k = np.abs(d) > 1e-12
    T = T[k]
    a, b, c, d = a[k], b[k], c[k], d[k]
    u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / d
    v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / d
    w = 1 - u - v
    m = (u >= 0) & (v >= 0) & (w >= 0)
    return (u[m] * T[m, 0, 2] + v[m] * T[m, 1, 2] + w[m] * T[m, 2, 2]).max() if m.any() else np.nan


def bust(b):
    """The chest's front brought to the dress's own surface, as seen from straight ahead; the hollow between stays."""
    c = Box(b.n)
    sl = (4, 6) if b.n == 'dominique_party' else (4, 5)
    A = np.concatenate([c.P[c.T[g]] for g in range(len(c.T)) if c.slot[g] in sl and len(c.T[g])])
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    v = np.unique(np.concatenate([b.T[g].ravel() for g in gs]))
    lim = lambda x, a, z, w: smooth((x - a) / w) * smooth((z - x) / w)
    m = (b.P[v, 1] > 0.13) & (b.P[v, 1] < 0.45) & (np.abs(b.P[v, 0]) < 0.15) & (b.N[v, 2] *
            np.sign(b.N[v[b.P[v, 2] > 0.08], 2].mean()) > 0.05)
    v = v[m]
    top = [tuple(np.rint(b.P[i] * 100000.0)) for i in neckparts(b)[1]] if any((g < 0 for g in b.gt)) else []
    v = np.array([i for i in v if tuple(np.rint(b.P[i] * 100000.0)) not in top])
    gx, gy = np.meshgrid(np.arange(-0.14, 0.141, 0.005), np.arange(0.12, 0.46, 0.005))
    gx, gy = gx.ravel() + 1e-05, gy.ravel()
    S = np.array([ray(A, x, y) for x, y in zip(gx, gy)])
    # the dress has few points itself: its surface evened out where it is round
    S0 = S.copy()
    for i in np.nonzero(np.isfinite(S0) & (gy > 0.25) & (gy < 0.41) & (np.abs(gx) > 0.03) & (np.abs(gx) < 0.12))[0]:
        dx, dy = gx - gx[i], gy - gy[i]
        w_ = np.exp(-(dx ** 2 + dy ** 2) / 2 / 0.014 ** 2) * (np.sign(gx) == np.sign(gx[i]))
        q = np.isfinite(S0) & (w_ > 0.03) & (np.abs(np.nan_to_num(S0) - S0[i]) < 0.035)
        M_ = np.stack([np.ones(q.sum()), dx[q], dy[q], dx[q] ** 2, dy[q] ** 2, dx[q] * dy[q]], 1)
        S[i] += (np.linalg.lstsq(M_ * w_[q][:, None] ** 0.5, S0[q] * w_[q] ** 0.5, rcond=None)[0][0] -
                 S0[i]) * float(smooth((gy[i] - 0.25) / 0.035))
    # the outline from the side, drawn over the dress's: full above, evenly round in front and below
    Y_ = np.array([0.27, 0.28, 0.285, 0.29, 0.3, 0.31, 0.32, 0.33, 0.34, 0.35, 0.36, 0.37, 0.38, 0.39, 0.4, 0.41])
    Z_ = np.array([0.1255, 0.1315, 0.1365, 0.141, 0.1462, 0.1485, 0.1492, 0.148, 0.1442, 0.1382, 0.1306, 0.1208, 0.1108, 0.102,
                   0.094, 0.086])
    want = lambda y: np.interp(y, Y_, Z_)
    have = {float(y): np.nanmax(np.where((gy == y) & (np.abs(gx) < 0.13), S, np.nan)) for y in np.unique(gy)}
    for i in np.nonzero(np.isfinite(S) & (gy > 0.275) & (gy < 0.405))[0]:
        S[i] += (float(want(gy[i])) - have[float(gy[i])]) * float(np.exp(-((abs(gx[i]) - 0.066) / 0.034) ** 2 / 2) *
                                                                  smooth((gy[i] - 0.272) / 0.015) *
                                                                  (1 - smooth((gy[i] - 0.385) / 0.02)) *
                                                                  smooth(abs(gx[i]) / 0.05))
    front = 1 - smooth((np.abs(b.N[v, 0]) - 0.62) / 0.25)
    for sg in (0.022, 0.018, 0.014, 0.012, 0.01, 0.009, 0.009, 0.009):
        B = np.concatenate([b.P[b.T[g]] for g in gs])
        d = S - np.array([ray(B, x, y) for x, y in zip(gx, gy)])
        ok = np.isfinite(d) & (np.abs(d) < 0.035)
        X = b.P[v].copy()
        K = np.exp(-((X[:, None, 0] - gx[ok]) ** 2 + (X[:, None, 1] - gy[ok]) ** 2) / 2 / sg ** 2)
        e = K @ d[ok] / np.maximum(K.sum(1), 0.0001)
        w = lim(X[:, 1], 0.15, 0.44, 0.05) * (1 - smooth((np.abs(X[:, 0]) - 0.105) / 0.035))
        hollow = smooth((np.abs(X[:, 0]) - 0.004) / 0.022)
        w *= np.where(e > 0, np.maximum(hollow, smooth((0.27 - X[:, 1]) / 0.04)), 1)
        X[:, 2] += e * w * front
        b.put(v, P=X)
    # and lit as it now stands
    v2, inv = np.unique(np.rint(b.P[v] * 100000.0), axis=0, return_inverse=True)
    inv = inv.ravel()
    acc = {}
    for g in gs:
        for q in b.T[g]:
            fn = np.cross(b.P[q[1]] - b.P[q[0]], b.P[q[2]] - b.P[q[0]])
            fn = fn * np.sign(fn @ b.N[q].sum(0) or 1)
            for i in q:
                acc.setdefault(tuple(np.rint(b.P[i] * 100000.0)), np.zeros(3))
                acc[tuple(np.rint(b.P[i] * 100000.0))] += fn
    kk = list(acc)
    XP = np.array(kk) / 100000.0
    AN = np.array([acc[k] for k in kk])
    U_ = AN / np.maximum(np.linalg.norm(AN, axis=1, keepdims=True), 1e-12)
    acc2 = {}
    # evened out with its neighbours on the same slope, or every small facet would show in the light
    for i in v:
        d_ = ((XP - b.P[i]) ** 2).sum(1)
        q = d_ < 0.03 ** 2
        me = U_[np.argmin(d_)]
        w_ = np.exp(-d_[q] / 2 / 0.011 ** 2) * np.clip(U_[q] @ me - 0.35, 0, 1) * (np.sign(XP[q, 0]) * np.sign(b.P[i, 0]) >= 0)
        acc2[tuple(np.rint(b.P[i] * 100000.0))] = (w_[:, None] * AN[q]).sum(0)
    acc.update(acc2)
    for i in v:
        a = acc[tuple(np.rint(b.P[i] * 100000.0))]
        l = np.linalg.norm(a)
        t = float(lim(b.P[i, 1], 0.15, 0.44, 0.05) * (1 - smooth((abs(b.P[i, 0]) - 0.105) / 0.035)))
        if l > 1e-12:
            x = b.N[i] * (1 - t) + a / l * t
            b.put([i], N=x / np.linalg.norm(x))


def weights(b, low, high):
    """The outfit's own bone shares at the nearest place of its surface, so the body bends as the outfit does; between LOW
    and HIGH only."""
    c = Box(b.n)
    S = []
    K = []
    for g, t in enumerate(c.T):
        if c.slot[g] not in ((4, 6) if b.n == 'dominique_party' else (4, 5)) or not len(t):
            continue
        for i in range(9):
            for j in range(9 - i):
                w = np.array([i, j, 8 - i - j]) / 8
                S.append((c.P[t] * w[None, :, None]).sum(1))
                K += [(q, w) for q in t]
    S = np.vstack(S)
    keep = set() if high < 0 else {tuple(np.rint(b.P[v] * 100000.0)) for v in neckparts(b)[1]}
    v = np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]))
    v = v[(b.P[v, 1] > low) & (b.P[v, 1] < high) & (np.abs(b.P[v, 0]) < 0.34)]
    new = {}
    for i in v:
        p = tuple(np.rint(b.P[i] * 100000.0))
        if p in keep:
            continue
        r = np.linalg.norm(S - b.P[i], axis=1)
        k = r.argmin()
        if r[k] > 0.04:
            continue
        a = 1.0 if high < 0 else float(smooth((b.P[i, 1] - low) / 0.08))
        new[int(i)] = mix([(c.V[q, 7], w * a) for q, w in zip(*K[k])] + [(b.V[i, 7], 1 - a)])
    for i, w in new.items():
        b.put(i, w=w)


def bones_as_worn(b):
    """Bone shares of the upper body and arms as the character's own outfit has them at the same place; places and hips
    stay."""
    c = Box(b.n)
    S = []
    M = []
    K = []
    for g, t in enumerate(c.T):
        if c.slot[g] == 65535 or not len(t):
            continue
        t = t[(c.P[t][..., 1].max(1) < 0.52) & (c.P[t][..., 1].min(1) > 0)]
        for i in range(7):
            for j in range(7 - i):
                w = np.array([i, j, 6 - i - j]) / 6
                S.append((c.P[t] * w[None, :, None]).sum(1))
                M.append((c.N[t] * w[None, :, None]).sum(1))
                K += [(q, w) for q in t]
    S, M = np.vstack(S), np.vstack(M)
    key = lambda i: tuple(np.rint(b.P[i] * 100000.0))
    keep = {key(i) for g, t in enumerate(b.T) if b.gt[g] < 0 and len(t) for i in np.unique(t)}
    v = np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]))
    v = v[(b.P[v, 1] > 0.12) & (b.P[v, 1] < 0.5) & (np.abs(b.P[v, 0]) < 0.6)]
    own = {q for i in v for q, w in bonepairs(b.V[i, 7]) if w > 0.02}
    at_ = {}
    for i in v:
        at_.setdefault(key(i), []).append(int(i))
    for k, vs in at_.items():
        if k in keep:
            continue
        p = b.P[vs[0]]
        N = b.N[vs].mean(0)
        N /= max(np.linalg.norm(N), 1e-09)
        r = np.linalg.norm(S - p, axis=1)
        q = (r + 0.03 * (1 - M @ N)).argmin()
        if r[q] > 0.035 or M[q] @ N < 0.3:
            continue
        ps = [(c.V[x, 7], w) for x, w in zip(*K[q]) if w > 0]
        if any((z not in own for x, w in ps for z, y in bonepairs(x) if y > 0.02)):
            continue
        a = float(smooth((p[1] - 0.12) / 0.08) * (1 - smooth((abs(p[0]) - 0.5) / 0.1)))
        if b.P[vs[0], 1] > 0.46:
            a *= float(1 - smooth((p[1] - 0.47) / 0.03)) if not keep else 1
        w = mix([(x, y * a) for x, y in ps] + [(b.V[vs[0], 7], 1 - a)])
        b.put(vs, w=w)


def used(b, k):
    h, w = b.art[k].shape[:2]
    im = Image.new('L', (w * 4, h * 4))
    d = ImageDraw.Draw(im)
    for g, t in enumerate(b.T):
        if b.gt[g] == k:
            for q in t:
                u = b.U[q] - np.floor(b.U[q].mean(0))
                d.polygon([tuple(x) for x in u * [w * 4, h * 4]], fill=255)
    return (np.asarray(im).reshape(h, 4, w, 4).max((1, 3)) > 0, np.asarray(im).reshape(h, 4, w, 4).min((1, 3)) > 0)


@np.errstate(divide="ignore", invalid="ignore")
def seams(b):
    """Where two pieces of her pictures meet on bare skin: the paint outside each piece no longer runs in at its edge, both
    sides take one colour and one light."""
    ks = sorted({b.gt[g] for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])})
    for k in ks:
        a = b.art[k]
        some, full = used(b, k)
        ok = full.copy()
        a = a.copy()
        # outward from the pieces, a texel at a time
        for _ in range(7):
            num = np.zeros_like(a)
            den = np.zeros(ok.shape)
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    m = np.roll(ok, (dy, dx), (0, 1))
                    num += np.roll(a, (dy, dx), (0, 1)) * m[..., None]
                    den += m
            new = ~ok & (den > 0) & (~some | (_ == 0))
            a[new] = num[new] / den[new][:, None]
            ok |= new
        b.art[k] = a
        b.dirty.add(k)
    E = {}
    for g, t in enumerate(b.T):
        if b.gt[g] < 0:
            continue
        for q in t:
            for i in range(3):
                v, w = int(q[i]), int(q[(i + 1) % 3])
                pv, pw = [tuple(np.rint(b.P[x] * 10000.0).astype(int)) for x in (v, w)]
                if pv > pw:
                    v, w, pv, pw = w, v, pw, pv
                E.setdefault((pv, pw), []).append((b.gt[g], b.U[[v, w]], b.U[q].mean(0), b.P[[v, w]]))
    E = [l for l in E.values() if len(l) == 2 and (l[0][0] != l[1][0] or np.abs(l[0][1] - l[1][1]).max() > 0.002)]
    for r in range(4):
        W = {k: [] for k in ks}
        G = {k: [] for k in ks}
        for l in E:
            for f in np.linspace(0.08, 0.92, 7):
                p = l[0][3][0] * (1 - f) + l[0][3][1] * f
                c = []
                for k, u, m, _ in l:
                    x = u[0] * (1 - f) + u[1] * f
                    n_ = m - x
                    x = x + n_ / np.linalg.norm(n_ * b.art[k].shape[1]) * 1.0
                    c.append(soft(b.art[k], x))
                if p[1] < -0.9 or min((skin(x) for x in c)) < 0.75:
                    continue
                t = (c[0] + c[1]) / 2
                for ((k, *_), x) in zip(l, c):
                    W[k].append(p)
                    G[k].append(np.clip(t / np.maximum(x, 1), 0.8, 1.25))
        for k in ks:
            if W[k]:
                paint(b, k, np.array(W[k]), np.array(G[k]), 0.03)
    at_ = {}
    for i in np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if len(b.T[g]) and b.slot[g] != 65535])):
        at_.setdefault(tuple(np.rint(b.P[i] * 100000.0)), []).append(int(i))
    for vs in at_.values():
        own = [v for v in vs if v >= b.nv]
        if len(vs) > 1 and own and (abs(b.P[vs[0], 0]) < 0.3) and (b.P[vs[0], 1] > -0.85):
            N = b.N[vs]
            fixed = [v for v in vs if v < b.nv]
            n = b.N[fixed].mean(0) if fixed else N.mean(0)
            if np.linalg.norm(n) > 0.5 and (N @ n).min() > 0.3:
                b.put(own, N=np.repeat((n / np.linalg.norm(n))[None], len(own), 0))


def straps(b, half=0.0034):
    """Zoe's shoulder straps painted anew: one even line over the shoulder, measured on the body, in a picture four times as
    fine."""
    k = b.gt[neckparts(b)[0]]
    a = np.asarray(Image.fromarray(np.clip(b.art[k], 0, 255).astype(np.uint8)).resize((1024, 1024), Image.BICUBIC)).astype(float)
    H = 1024
    old = np.zeros((H, H), bool)
    for x0, x1, y0, y1 in ((308, 362, 38, 268), (612, 700, 0, 172)):
        old[y0:y1, x0:x1] = a[y0:y1, x0:x1].sum(2) < 400
    for _ in range(9):
        old = old | np.roll(old, 1, 0) | np.roll(old, -1, 0) | np.roll(old, 1, 1) | np.roll(old, -1, 1)
    old[268:] = False
    old[172:, 600:] = False
    # the skin around filled in, coarse to fine
    ok = (~old & (a.sum(2) > 330)).astype(float)
    f = a * ok[..., None]
    w = ok.copy()
    lv = [(f, w)]
    while lv[-1][0].shape[0] > 8:
        q, u = lv[-1]
        n = q.shape[0] // 2
        lv.append((q.reshape(n, 2, n, 2, 3).sum((1, 3)), u.reshape(n, 2, n, 2).sum((1, 3))))
    c = lv[-1][0] / np.maximum(lv[-1][1], 1e-09)[..., None]
    for q, u in lv[-2::-1]:
        n = q.shape[0]
        c = np.stack([np.asarray(Image.fromarray(c[..., i].astype('f4')).resize((n, n), Image.BILINEAR)) for i in range(3)], 2)
        c = np.where(u[..., None] > 0, q / np.maximum(u, 1e-09)[..., None], c)
    a = np.where(old[..., None], c, a)
    n = 0
    cov = np.zeros((H, H))
    for g, t in enumerate(b.T):
        if b.gt[g] != k or not len(t):
            continue
        for q in t:
            P = b.P[q]
            if P[:, 1].max() < 0.375 or np.abs(P[:, 0]).max() < 0.05 or np.abs(P[:, 0]).min() > 0.12:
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
            lens = np.array([np.linalg.norm(u[2] - u[1]), np.linalg.norm(u[0] - u[2]), np.linalg.norm(u[1] - u[0])])
            h = abs(d) / lens
            inn = (A > -2.5 / h[0]) & (B > -2.5 / h[1]) & (C > -2.5 / h[2])
            W = A[..., None] * P[0] + B[..., None] * P[1] + C[..., None] * P[2]
            back = P[:, 2].mean() < 0
            low = 0.366 if back else 0.428
            mid = 0.0745 + 0.0035 * np.clip((0.5 - W[..., 1]) / 0.11, 0, 1)
            e = np.clip((half + 0.0004 - np.abs(np.abs(W[..., 0]) - mid)) / 0.0008, 0, 1) * np.clip((W[..., 1] - low) / 0.002, 0,
                    1) * inn
            cov[y0:y1, x0:x1] = np.maximum(cov[y0:y1, x0:x1], e)
    b.art[k] = a * (1 - cov[..., None]) + np.array([9, 8, 9]) * cov[..., None]
    b.dirty.add(k)
