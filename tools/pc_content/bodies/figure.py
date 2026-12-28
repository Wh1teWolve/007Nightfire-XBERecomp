"""A body brought to the shape of the woman's own dressed model; hips and rear stay."""
import numpy as np

from .mesh import Box, SLOTS
from .repair import face_normals, neckparts, smooth


def cloud(c, n, part):
    S = []
    M = []
    for g, t in enumerate(c.T):
        s = c.slot[g]
        nm = SLOTS[n][s].lower() if s < len(SLOTS[n]) else ''
        if not len(t) or not (s and s < len(SLOTS[n]) and ('leg' in nm if part == 'leg' else not
                                                        any((k in nm for k in ('head', 'face', 'lash', 'eye', 'tongue', 'hair',
                                                                               'hand', 'necklace', 'whisp', 'feet', 'shoe',
                                                                               'glasses', 'grey', 'black'))))):
            continue
        p, q = c.P[t], c.N[t]
        k = (p[..., 1].max(1) < -0.02) & (p[..., 1].min(1) > -0.92) if part == 'leg' else p[..., 1].max(1) > -0.02
        for i in range(8):
            for j in range(8 - i):
                w = np.array([i, j, 7 - i - j]) / 7
                S.append((p[k] * w[None, :, None]).sum(1))
                M.append((q[k] * w[None, :, None]).sum(1))
    S, M = np.vstack(S), np.vstack(M)
    return (S, M / np.maximum(np.linalg.norm(M, axis=1, keepdims=True), 1e-09))


def pull(X, N, A, B, sgs, along, reach=0.08):
    X = X.copy()
    X0 = X.copy()
    D0 = ((X0[:, None] - X0[None]) ** 2).sum(2)
    for sg in sgs:
        d = np.zeros_like(X)
        w = np.zeros(len(X))
        for i in range(len(X)):
            r = np.linalg.norm(A - X[i], axis=1) + 0.03 * (1 - B @ N[i])
            k = r.argmin()
            a = B[k] @ N[i]
            e = A[k] - X[i]
            d[i] = B[k] * (e @ B[k]) if along else e
            w[i] = max(a - 0.35, 0) * (np.linalg.norm(e) < reach)
        K = np.exp(-D0 / sg ** 2 / 2) * w[None]
        X += K @ d / np.maximum(K.sum(1), 1e-06)[:, None]
    return X - X0


def shape(b):
    n = b.n
    c = Box(n)
    gs = [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]
    allv = np.unique(np.concatenate([b.T[g].ravel() for g in gs]))
    top = neckparts(b)[1]
    Z = b.P.copy()
    un = lambda v: b.N[v] / np.maximum(np.linalg.norm(b.N[v], axis=1, keepdims=True), 1e-09)
    A, B = cloud(c, n, 'top')
    # the body under the cloth; the open collar stands off it, there the same figure's bare neck and shoulders
    if n in ('reporter', 'business_a', 'business_b'):
        A = A + B * 0.004
        k = (A[:, 1] > 0.43) & (np.abs(A[:, 0]) < 0.11)
        A2, B2 = cloud(Box('partygirl04'), 'partygirl04', 'top')
        q = (A2[:, 1] > 0.43) & (np.abs(A2[:, 0]) < 0.11)
        A, B = np.vstack([A[~k], A2[q]]), np.vstack([B[~k], B2[q]])
    ax = np.abs(b.P[:, 0])
    arm = smooth((ax - 0.145) / 0.07)
    v = allv[(b.P[allv, 1] > -0.02) & (ax[allv] < 0.3)]
    s = np.abs(A[:, 0]) < 0.34
    D = pull(b.P[v], un(v), A[s], B[s], (0.1, 0.08, 0.06, 0.05, 0.042, 0.036, 0.03, 0.026, 0.022, 0.02), True)
    hold = 1 - smooth((0.03 - np.linalg.norm(b.P[v][:, None] - b.P[top][None], axis=2).min(1)) / 0.03) if len(top) else 1
    D *= (hold * smooth((b.P[v, 1] - 0.05) / 0.12) * (1 - arm[v]))[:, None]
    Z[v] += D
    for q in (1, -1):
        v = allv[(b.P[allv, 0] * q > 0.12) & (b.P[allv, 1] > 0.2)]
        s = (A[:, 0] * q > 0.1) & (A[:, 1] > 0.25)
        D = pull(b.P[v], un(v), A[s], B[s], (0.08, 0.06, 0.05, 0.04, 0.034, 0.03, 0.026, 0.022), False, 0.06)
        D[:, 0] *= 0.3
        D *= arm[v][:, None]
        Z[v] += D
    # her long dress hides the legs: the same figure's bare ones
    m = {'partygirl01': 'partygirl04', 'business_b': 'business_a'}.get(n, n)
    A, B = cloud(Box(m), m, 'leg')
    for q in (1, -1):
        v = allv[(b.P[allv, 1] < -0.1) & (b.P[allv, 1] > -0.9) & (b.P[allv, 0] * q > 0.004)]
        s = A[:, 0] * q > 0
        D = pull(b.P[v], un(v), A[s], B[s], (0.1, 0.08, 0.06, 0.05, 0.042, 0.036, 0.03, 0.026), False)
        y = b.P[v, 1]
        k = (y < -0.76) & (y > -0.84)
        foot = D[k].mean(0) * [1, 0, 1]
        f = smooth((-0.76 - y) / 0.07)[:, None]
        D = (D * (1 - f) + foot * f) * smooth((-0.12 - y) / 0.3)[:, None]
        lo = allv[(b.P[allv, 1] <= -0.9) & (b.P[allv, 0] * q > 0.004)]
        Z[lo] += foot
        Z[v] += D
    # both halves alike
    O = b.P[allv]
    Q = Z[allv].copy()
    mi = np.array([-1, 1, 1])
    e = Q - O
    k = 0
    for i, v in enumerate(allv):
        d = np.linalg.norm(O * mi - O[i], axis=1)
        if d.min() < 0.0015:
            Z[v] = O[i] + (e[np.linalg.norm(O - O[i], axis=1) < 0.0001].mean(0) + (e[d <= d.min() + 0.0001] * mi).mean(0)) / 2
            k += 1
    n0 = face_normals(b, gs, allv)
    b.put(allv, P=Z[allv])
    n1 = face_normals(b, gs, allv)
    N = un(allv) + (n1 - n0) * 0.8
    b.put(allv, N=N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-09))
