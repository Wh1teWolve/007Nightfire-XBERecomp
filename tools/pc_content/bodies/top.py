"""Dominique's x-ray body from the waist up: her blue dress model's own piece, collar, arms and all, with its own picture.
The bra sits exactly where the blue top was; below it is the body's own belly, the straps are the dress's own, round the
neck, and a thin band goes round the back."""
import numpy as np
from PIL import Image, ImageFilter

from .limbs import bodygroups, level_clip, unit
from .mesh import Box, TURN, pictures
from .repair import finer, loops, ring, smooth
from .torso import Chart, H_, W_, Y0, Y1, bil, curve, fill, light_skin, sheet, shrink, sm, spread, widen


CUTW = 0.165
R = 8
# the fold under the cups, one even line from the middle to the side, the same for both halves: degrees round her, height
UNDER = [(0, 0.2995), (4, 0.2992), (8, 0.2965), (12, 0.2907), (16, 0.2843), (20, 0.2795), (24, 0.2765), (28, 0.2749),
         (32, 0.2743), (36, 0.2741), (40, 0.2743), (44, 0.275), (48, 0.2762), (52, 0.2781), (56, 0.2808), (60, 0.2844),
         (64, 0.2889), (68, 0.2935), (71, 0.2968), (74, 0.2988), (78, 0.2998), (84, 0.3)]
# the thin band behind, on the sheet
BAND = [(990, 552), (1030, 538), (1060, 528), (1110, 514), (1200, 495), (1300, 480), (1400, 472), (1536, 468)]
img = lambda m: Image.fromarray((np.clip(m, 0, 1) * 255).astype(np.uint8))
arr = lambda i: np.array(i).astype(float) / 255


def alike(b, ts):
    """The left half wears the right half's places in the picture."""
    Ux = lambda q: b.U[q] - np.floor(b.U[q].mean(0))
    key = lambda P, s: tuple(sorted((tuple(np.rint(v * [s, 1, 1] * 400)) for v in P)))
    X = b.P[ts]
    near = np.abs(X[..., 0]).max(1) < 0.19
    right = {}
    for q in ts[near]:
        if b.P[q][:, 0].mean() > 0:
            right.setdefault(key(b.P[q], 1), []).append(q)
    out = ts.copy()
    for i in np.nonzero(near)[0]:
        q = ts[i]
        if b.P[q][:, 0].mean() >= 0:
            continue
        best = None
        for c in right.get(key(b.P[q], -1), []):
            d = np.linalg.norm(b.P[c][None] * [-1, 1, 1] - b.P[q][:, None], axis=2)
            j = d.argmin(1)
            if d.min(1).max() < 0.004 and len(set(j)) == 3:
                u = Ux(c)[j]
                e = np.abs(u - Ux(q)).max()
                if best is None or e < best[0]:
                    best = e, u
        if best and best[0] > 0.003:
            out[i] = b.add(b.P[q], b.N[q], best[1], b.V[q, 7], b.V[q[0], 4])
    return out


def picture(b, ts):
    pic = pictures('dominique')[4][..., :3].astype(float)
    a = b
    N = 256 * R
    t = ts
    X = a.P[t]
    t = t[(np.abs(X[..., 0]).max(1) < 0.19) & (X[..., 1].max(1) > 0.05)]
    U = a.U[t] - np.floor(a.U[t].mean(1))[:, None]
    gs = bodygroups(b)
    c = Chart(b, gs)
    c.S = sheet(c.X)
    c.out = np.ptp(c.tri()[..., 0], axis=1) > 0.4
    old, _, bo = c.bake([b.art[b.gt[g]] for g in gs], 3)
    ok = (bo > -3) & (light_skin(old) > 0.75)
    ok = arr(shrink(img(ok), 4)) > 0
    belly = fill(old, ok.astype(float))
    lv = Y1 - np.arange(H_)[:, None] / H_ * (Y1 - Y0)
    lw = ((1 - sm((lv - 0.19) / 0.05)) * sm((lv - 0.148) / 0.012) * (bo > -3))[..., None]
    belly = belly * (1 - lw) + old * lw
    pos = np.full((N, N, 3), np.nan)
    best = np.full((N, N), -99.0)
    for k, sl, A, B, C, m in spread(U, N, N, None, 10):
        q = (m > -10) & (np.minimum(m, 0) > best[sl])
        if q.any():
            w = np.stack([A[q], B[q], C[q]], 1)
            r = pos[sl]
            r[q] = w @ a.P[t[k]]
            pos[sl] = r
            best[sl][q] = np.minimum(m[q], 0)
    mid = int(945 / 1024 * N)
    lo = int(63 / 1024 * N)
    has = np.isfinite(pos[..., 0])
    xs = np.arange(N)
    for i in xs[mid:]:
        j = 2 * mid - i
        q = ~has[:, i] & has[:, j] & (np.arange(N) < 0.6 * N)
        pos[q, i] = pos[q, j]
    for i in xs[:lo]:
        j = 2 * lo - i
        q = ~has[:, i] & has[:, j]
        pos[q, i] = pos[q, j]
    has = np.isfinite(pos[..., 0])
    p = pos[has]
    p[:, 0] = np.abs(p[:, 0])
    uv = sheet(p)
    uv[:, 0] = np.clip(uv[:, 0], 0, 1 - 0.6 / W_)
    Y = p[:, 1]
    hi = np.stack([np.array(Image.fromarray(pic[..., q].astype(np.uint8)).resize((N, N), Image.LANCZOS)).astype(float) for q in
                   range(3)], 2)
    # one where the dress's cloth is
    rb = np.array(Image.fromarray((hi[..., 0] - hi[..., 2] + 128).clip(0,
                                                                       255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(R *
                                                                       0.6))).astype(float) - 128
    blue = sm((30 - rb) / 8 + 0.5)
    line = (pos[..., 1] > 0.47) & (pos[..., 2] < 0.015) & (hi.mean(2) < 125)
    blue = np.maximum(blue, line)
    dk = arr(shrink(img((rb > 42) & (blue < 0.02)), R))
    own = fill(hi, dk)
    q = np.zeros((N, N))
    q[has] = 1

    def onto(v):
        o = np.zeros((N, N))
        o[has] = v
        return o
    x = uv[:, 0] * W_
    y = uv[:, 1] * H_
    tx = (np.broadcast_to(np.arange(N), (N, N))[has] + 0.5) / N * 1024
    tx = np.where(tx > 945, 1890 - tx, tx)
    g = curve(BAND)
    e = lambda d: sm(d / 2.4 + 0.5)
    c_ = curve(UNDER)
    low = e((Y - np.interp(np.degrees(np.arctan2(p[:, 0], p[:, 2] - 0.03)), c_[:, 0], c_[:, 1])) * 2440)
    cup = blue[has] * np.where(Y > 0.32, 1, low)
    half = np.interp(x, [1000, 1100, 1536], [12, 10, 9])
    band = e(half - np.abs(y - np.interp(x, g[:, 0], g[:, 1]))) * (x > 1000) * (Y < 0.36)
    m = np.maximum(cup, band)
    Mi = onto(m)
    thin = onto(((Y > 0.4) | (x > 1075)) * 1.0)
    Mi = np.where(thin > 0, arr(img(Mi).filter(ImageFilter.GaussianBlur(1.5))), arr(img(Mi).filter(ImageFilter.GaussianBlur(5))))
    nape = onto((Y > 0.47) * (p[:, 2] < 0.015) * 1.0) > 0
    Mi = np.where(nape, arr(widen(img(Mi), 4)), Mi)
    Mi = sm((Mi - 0.5) / 0.22 + 0.5)
    m = Mi[has]
    inner = arr(shrink(img(Mi), 7).filter(ImageFilter.GaussianBlur(1.6)))[has] * (x < 1130)
    nb = arr(img(1 - dk).filter(ImageFilter.GaussianBlur(26)))
    w = sm((nb[has] - 0.55) / 0.4)
    w = np.maximum(w, 1 - sm((Y - 0.175) / 0.075))
    B = bil(belly, uv)
    o_ = own[has]
    z = (w < 0.3) & (Y < 0.33) & (Y > 0.2) & (p[:, 2] < 0)
    gain = np.median(B[z], 0) / np.median(o_[z], 0)
    r = sm((Y - 0.18) / 0.14)[:, None]
    sk = o_ * gain ** (1 - r) * (1 - w[:, None]) + B * gain ** (-r) * w[:, None]
    L = bil(old, uv)
    l = L.mean(1, keepdims=True)
    dark = img(np.pad((old.mean(2) < 78) & (bo > -3), 0))
    dark = dark.filter(ImageFilter.MaxFilter(19)).filter(ImageFilter.MinFilter(23)).filter(ImageFilter.GaussianBlur(3))
    was = bil(arr(dark)[..., None], uv)
    ob = np.interp(x, [768, 800, 835, 850, 868, 918, 975, 1013, 1060, 1200], [528, 528, 535, 562, 582, 604, 608, 558, 550, 533])
    was = was * (1 - sm((y - ob + 14) / 7))[:, None]
    plain = np.array([5.0, 4, 4])
    lace = L * (0.42 + 0.72 * sm((l - 25) / 75)) * (1 - 0.34 * sm((l - 95) / 80))
    lace = lace * was + plain * (1 - was)
    worn = lace * inner[:, None] + plain * (1 - inner[:, None])
    res = sk * (1 - m[:, None]) + worn * m[:, None]
    out_ = hi.copy()
    out_[has] = res
    return out_.clip(0, 255)


def torso(b):
    d = Box('dominique')
    arm, ts, _ = b.src['arm']
    ts = alike(b, ts)
    art = picture(b, ts)
    b.top = art
    body = bodygroups(b)
    for g in body:
        b.T[g] = level_clip(b, b.T[g], CUTW, True)
    for _ in range(3):
        finer(b, lambda P, N: P[:, 1].max() > 0.1 and P[:, 1].max() <= CUTW + 0.0001 and
              (max(np.linalg.norm(P - np.roll(P, 1, 0), axis=1)) > 0.013))
    b.T[arm] = level_clip(b, ts, CUTW + 0.004, False)
    b.src['arm'] = (arm, b.T[arm], art)
    stitch(b, arm, body, CUTW, CUTW + 0.004, 0.05)
    if b.jk:
        collar(b, arm, d)


def stitch(b, gu, body, ya, yh, ease):
    """One ring of the body to one ring of the piece over it."""
    X = b.P
    lp = lambda ts_, y: [l for l in loops(b, ts_) if np.abs(X[l, 1] - y).max() < 0.001]
    A = lp([b.T[k] for k in body], ya)
    H = lp([b.T[gu]], yh)
    A, H = max(A, key=len), max(H, key=len)
    pb = np.unique(np.concatenate([b.T[k].ravel() for k in body]))
    W = np.unique(b.T[gu])

    def order(l, pool):
        l = [int(pool[np.linalg.norm(X[pool] - X[v], axis=1).argmin()]) for v in l]
        m = np.array([0, 0, 0.03])
        a = np.arctan2(X[l, 0] - m[0], X[l, 2] - m[2])
        o = np.argsort(a)
        return ([l[i] for i in o], a[o], m)
    A, aA, c = order(A, pb)
    H, aH, _ = order(H, W)
    PA, PH, NH = X[A] - c, X[H] - c, unit(b.N[H])
    PA[:, 1] = PH[:, 1] = 0
    v = pb[X[pb, 1] > ya - ease]
    k = smooth((X[v, 1] - ya + ease) / ease)[:, None]
    q = np.arctan2(X[v, 0] - c[0], X[v, 2] - c[2])
    D = ring(aH, PH, q) - ring(aA, PA, q)
    D[:, 1] = 0
    b.put(v, P=X[v] + D * k, N=unit(unit(b.N[v]) * (1 - k) + ring(aH, NH, q) * k))
    X = b.P
    seg = []
    for i in range(len(H)):
        best = None
        for t in b.T[gu]:
            w = [[u for u in t if np.linalg.norm(X[u] - X[h]) < 0.0001] for h in (H[i], H[(i + 1) % len(H)])]
            if all(w):
                best = b.U[w[0][0]].copy(), b.U[w[1][0]].copy(), b.U[t].mean(0) - b.U[w[0][0]]
        assert best is not None
        seg.append(best)
    a0 = aH[0]
    aHu = np.r_[aH, aH[0] + TURN]

    def uv(a, mid, down):
        m = a0 + (mid - a0) % TURN
        i = min(int(np.searchsorted(aHu, m, 'right')) - 1, len(H) - 1)
        x = a + TURN * np.rint((m - a) / TURN)
        f = np.clip((x - aHu[i]) / (aHu[i + 1] - aHu[i]), 0, 1)
        u = seg[i][0] * (1 - f) + seg[i][1] * f
        return u + np.array([0, 0.006 * down])
    T = []
    j0 = int(np.argmin((aA - a0) % TURN))
    ha = [aHu[i] - a0 for i in range(len(H) + 1)]
    ba = [(aA[(j0 + i) % len(A)] - a0) % TURN + TURN * (i // len(A)) for i in range(len(A) + 1)]
    i = j = 0
    Hq = lambda i: (H[i % len(H)], aH[i % len(H)], 0)
    Aq = lambda j: (A[(j0 + j) % len(A)], aA[(j0 + j) % len(A)], 1)
    while i < len(H) or j < len(A):
        if j >= len(A) or (i < len(H) and ha[i + 1] <= ba[j + 1]):
            t = [Hq(i), Hq(i + 1), Aq(j)]
            mid = a0 + (ha[i] + ha[i + 1]) / 2
            i += 1
        else:
            t = [Hq(i), Aq(j + 1), Aq(j)]
            mid = a0 + (ba[j] + ba[j + 1]) / 2
            j += 1
        T.append([int(b.add(b.P[u], b.N[u], uv(a, mid, dn), b.V[u, 7], b.V[H[0], 4])[0]) for u, a, dn in t])
    b.T[gu] = np.vstack([b.T[gu], b.wind(T)])


def collar(b, arm, d):
    """The jacket's head ends higher up: the dress model's strip of neck comes along."""
    k = b.k0
    X = b.P
    hg = [g for g in range(len(b.T)) if b.slot[g] == 0 and b.gt[g] < 0 and len(b.T[g])]
    hv = np.unique(np.vstack([b.T[g] for g in hg]))
    g = min(hg, key=lambda g: abs(len(b.T[g]) - 330))
    g0 = [q for q in range(len(d.T)) if d.slot[q] == 0 and len(d.T[q]) == 345][0]
    new = d.T[g0] + k
    v = np.unique(new)
    r = np.linalg.norm(X[hv][None] - X[v][:, None], axis=2)
    near = r.min(1) < 0.0015
    P = X[v].copy()
    P[near] = X[hv[r.argmin(1)[near]]]
    b.put(v, P=P)
    b.T[g] = new
    b.strip = v
