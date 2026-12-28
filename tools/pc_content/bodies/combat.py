"""Kiko's x-ray body for the console's leather outfit. Her party body stands exactly as this outfit does and wears the
same; the legs from mid calf down are the PC figure's, brought to where the outfit's stand."""
import numpy as np
from PIL import Image

import characters
import models
from .mesh import Body, Box, parts, pictures
from .repair import Fix, mix, paint, skin, smooth, soft


def worn(p, c):
    """Bone shares for the party body's points from this outfit's own surface at the same place (its bones are numbered
    another way)."""
    S = []
    M = []
    K = []
    gs = [g for g in range(len(c.T)) if c.slot[g] != 65535 and len(c.T[g])]
    n_ = 8
    for g in gs:
        t = c.T[g]
        for i in range(n_ + 1):
            for j in range(n_ + 1 - i):
                w = np.array([i, j, n_ - i - j]) / n_
                S.append((c.P[t] * w[None, :, None]).sum(1))
                M.append((c.N[t] * w[None, :, None]).sum(1))
                K += [(q, w) for q in t]
    S, M = np.vstack(S).astype('f4'), np.vstack(M).astype('f4')
    at_ = {}
    far = []
    for g in (6, 8, 9, 11):
        for v in np.unique(p.T[g]):
            at_.setdefault(tuple(np.rint(p.P[v] * 100000.0)), []).append(int(v))
    for vs in at_.values():
        P = p.P[vs[0]]
        N = p.N[vs].mean(0)
        N /= max(np.linalg.norm(N), 1e-09)
        r = np.linalg.norm(S - P.astype('f4'), axis=1) + 0.012 * (1 - M @ N.astype('f4'))
        r[S[:, 0] * P[0] < -0.0001] += 0.05
        k = r.argmin()
        far.append(np.linalg.norm(S[k] - P))
        p.V[vs, 7] = mix([(c.V[q, 7], w) for q, w in zip(*K[k]) if w > 0])
    far = np.array(far) * 1000


def build(n, party, figure):
    """N's file, from that of her PARTY body and the PC FIGURE's."""
    p = Body(party)
    u = Body(figure)
    c = Box(n)
    b = object.__new__(Fix)
    b.n = n
    b.file = u.file
    b.nv = c.nv
    b.V = c.V.copy()
    (b.P, b.N, b.U) = parts(b.V)
    b.dirty = set()
    (b.T, b.e, b.slot, b.gt, tex, b.pics) = ([], [], [], [], [], [])

    def group(e, slot, gt, t):
        b.e.append(bytes(e))
        b.slot.append(slot)
        b.gt.append(gt)
        b.T.append(np.array(t, int).reshape(-1, 3))

    def picture(px, raw=None):
        h, w = px.shape[:2]
        b.pics.append(px)
        tex.append((w, h, raw if raw is not None else characters.dxt1(Image.fromarray(px[..., :3]))))
        return len(tex) - 1
    # vertices of another body

    def bring(m, t):
        v, i = np.unique(t, return_inverse=True)
        k = len(b.V)
        b.V = np.vstack([b.V, m.V[v]])
        (b.P, b.N, b.U) = parts(b.V)
        return (i.reshape(-1, 3) + k, v, k)
    worn(p, c)
    top = lambda g: len(c.T[g]) and c.slot[g] != 65535 and (c.P[c.T[g]][..., 1].min() > 0.27)
    names = [g for g in range(len(c.T)) if top(g) and (c.slot[g] < 4 or c.P[c.T[g]][..., 1].max() > 0.57)]
    q = pictures('kiko_party')
    solid = u.e[3]
    own = {g: (p.file.pictures[p.gt[g]], p.pics[p.gt[g]]) for g in (6, 8)}
    B = picture(own[6][1], own[6][0][2])
    L = picture(own[8][1], own[8][0][2])
    A = picture(q[7])
    H = picture(q[9])
    for g, k in ((6, B), (8, L), (9, A), (11, H)):
        t = p.T[g]
        if g == 6:
            t = t[p.P[t][..., 1].max(1) > -0.6]
        i, _, _ = bring(p, t)
        group(solid, 0, k, i)
    # her calves and shoes
    t3 = u.T[3][u.P[u.T[3]][..., 1].max(1) < -0.55]
    key = lambda m, i: tuple(np.rint(m.U[i] * 1000).astype(int))
    at_ = {}
    for g in (6, 8):
        for i in np.unique(p.T[g]):
            at_.setdefault((g,) + key(p, i), []).append(int(i))
    S = []
    E_ = []
    fixed = {}
    for gu, gp in ((3, 6), (4, 8)):
        for i in np.unique(u.T[gu]):
            for j in at_.get((gp,) + key(u, i), []):
                if u.P[i, 1] < -0.3 and p.P[j, 0] * u.P[i, 0] > 0:
                    S.append(u.P[i])
                    E_.append(p.P[j] - u.P[i])
                    fixed[int(i), gu] = j
    S, E_ = np.array(S), np.array(E_)
    lo = S[:, 1] < -0.55
    S, E_ = S[lo], E_[lo]
    ring = {tuple(np.rint(u.P[i] * 100000.0)): j for ((i, g), j) in fixed.items() if -0.68 < u.P[i, 1] < -0.58}
    F = []
    for gu, t in ((3, t3), (6, u.T[6])):
        i, v, k = bring(u, t)
        F.append((gu, i, v, k))
    W = np.concatenate([np.arange(k, k + len(v)) for _, _, v, k in F])
    src = np.concatenate([v for _, _, v, _ in F])
    P = u.P[src].copy()
    Q = P.copy()
    sole = lambda y: float(smooth((-0.88 - y) / 0.1))
    foot = lambda s: np.array([s * 0.04, 0, 0.016])
    ws = u.V[src, 7].copy()
    for a in range(len(P)):
        s = np.sign(P[a, 0])
        m = S[:, 0] * s > 0
        d = np.linalg.norm(S[m] - P[a], axis=1)
        w = 1 / (d + 0.004) ** 3
        e = (w[:, None] * E_[m]).sum(0) / w.sum()
        r = sole(P[a, 1])
        Q[a] = P[a] + e * (1 - r) + foot(s) * r
        j = ring.get(tuple(np.rint(P[a] * 100000.0)))
        if j is not None:
            Q[a] = p.P[j]
            ws[a] = p.V[j, 7]
    b.put(W, P=Q)
    b.V[W, 7] = ws
    for gu, i, v, k in F:
        group(solid, 0, -1, i)
    g3, g6 = len(b.T) - 2, len(b.T) - 1
    f3, f6 = picture(u.pics[u.gt[3]], u.file.pictures[u.gt[3]][2]), picture(u.pics[u.gt[6]], u.file.pictures[u.gt[6]][2])
    (b.gt[g3], b.gt[g6]) = (f3, f6)
    b.file.use = 0
    b.tex = tex
    b.art = {k: x[..., :3].astype(float) for k, x in enumerate(b.pics)}
    # one skin tone where her calves begin
    J = [v for a, v in enumerate(W) if tuple(np.rint(P[a] * 100000.0)) in ring]
    bp = {}
    for g in (len(b.T) - 5, len(b.T) - 6):
        for i in np.unique(b.T[g]):
            bp.setdefault(tuple(np.rint(b.P[i] * 10000.0)), (b.gt[g], i))
    r = []
    for v in J:
        h = bp.get(tuple(np.rint(b.P[v] * 10000.0)))
        if h:
            r.append(np.clip(soft(b.art[h[0]], b.U[h[1]]), 1, 255) / np.clip(soft(b.art[f3], b.U[v]), 1, 255))
    G = np.mean(r, 0)
    for k in (f3, f6):
        m = skin(b.art[k])[..., None]
        b.art[k] = np.clip(b.art[k] * (1 + (G - 1) * m), 0, 255)
        b.dirty.add(k)
    # what is left differs around the leg: both sides meet in the middle, place by place
    for again in range(4):
        W_ = {}
        G_ = {}
        for v in J:
            h = bp.get(tuple(np.rint(b.P[v] * 10000.0)))
            if not h:
                continue
            x, y = np.clip(soft(b.art[h[0]], b.U[h[1]]), 1, 255), np.clip(soft(b.art[f3], b.U[v]), 1, 255)
            t = (x + y) / 2
            for k, g_ in ((h[0], t / x), (f3, t / y)):
                W_.setdefault(k, []).append(b.P[v])
                G_.setdefault(k, []).append(np.clip(g_, 0.75, 1.33))
            b.put([v], N=b.N[h[1]])
        for k in W_:
            paint(b, k, np.array(W_[k]), np.array(G_[k]), 0.07)
    # the game takes a console group's picture by its place in the list: head and hair stay in their own places, ours in
    # between
    L_ = list(zip(b.e, b.slot, b.gt, b.T))
    n_ = max(names) + 1
    free = [g for g in range(n_) if g not in names]
    assert len(free) >= len(L_)
    (b.e, b.slot, b.gt, b.T) = [list(x) for x in zip(*[(bytes(c.e[g]), c.slot[g], -1,
                                                        c.T[g] if g in names else np.zeros((0, 3), int)) for g in range(n_)])]
    for (g, (e, sl, t_, T_)) in zip(free, L_):
        (b.e[g], b.slot[g], b.gt[g], b.T[g]) = (e, sl, t_, T_)
    return b.packed()
