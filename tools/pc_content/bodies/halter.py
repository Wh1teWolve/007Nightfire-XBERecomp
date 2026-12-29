"""The servant's bra straps painted anew: five pixels wide in the PC's picture, they are broad and blocky. Even lines
along the same way over the body, measured on it, in a picture four times as fine. The cups keep
their lace; their ragged edges are redrawn as even curves, and what was painted of them on her ribs is skin again."""
import numpy as np
from PIL import Image, ImageDraw

from .lace import line, places
from .repair import smooth

SIZE = 1024
# where the straps run, for her left side (the picture is the same for both): |x|, y, z and half the width there
NECK = np.array([[.0635, .4000, .0830, .0034], [.0615, .4115, .0750, .0034], [.0598, .4220, .0675, .0034], [.0586, .4310, .0605, .0034],
                 [.0575, .4400, .0535, .0033], [.0566, .4500, .0465, .0026],
                 [.0565, .4600, .0390, .0025], [.0567, .4690, .0290, .0025], [.0560, .4775, .0180, .0025], [.0540, .4855, .0095, .0025],
                 [.0512, .4930, .0060, .0025], [.0470, .5010, .0010, .0025], [.0410, .5085, -.0065, .0025], [.0330, .5145, -.0155, .0025],
                 [.0203, .5155, -.0215, .0025], [.0100, .5145, -.0260, .0026], [.0000, .5135, -.0275, .0030]])
BAND = np.array([[.1080, .2850, .0880, .0042], [.1090, .2850, .0790, .0040], [.1105, .2848, .0720, .0038], [.1100, .2843, .0620, .0036], [.1093, .2838, .0530, .0034], [.1088, .2832, .0430, .0036], [.1089, .2848, .0330, .0033],
                 [.1086, .2870, .0240, .0033], [.1074, .2888, .0141, .0032], [.1049, .2895, .0055, .0032], [.1010, .2898, -.0050, .0032],
                 [.0951, .2898, -.0178, .0032], [.0862, .2896, -.0347, .0032], [.0640, .2893, -.0410, .0032], [.0450, .2890, -.0446, .0032],
                 [.0240, .2887, -.0477, .0032], [.0000, .2885, -.0480, .0034]])
UPPER = np.array([[.0010, .5125, -.0275, .0016], [.0040, .4980, -.0350, .0014], [.0052, .4800, -.0440, .0014], [.0050, .4620, -.0530, .0014],
                  [.0058, .4470, -.0610, .0014]])
LOWER = np.array([[.0010, .2880, -.0470, .0016], [.0042, .2760, -.0440, .0014], [.0054, .2600, -.0402, .0014], [.0050, .2450, -.0371, .0014],
                  [.0060, .2330, -.0340, .0014]])
MIDDLE = np.array([[.0280, .2675, .1245, .0038], [.0200, .2665, .1262, .0036], [.0100, .2655, .1275, .0034], [.0000, .2655, .1280, .0034]])
KNOTS = np.array([[0, .5130, -.0275], [0, .2885, -.0475]])
DARK, FULL, PALE = np.array([92., 38, 38]), np.array([134., 60, 60]), np.array([158., 82, 82])
CUP = np.array([120., 50, 45])

# the cup's edges in the finer picture, from the strap down to the band at her side, under it, and to the middle
OUTER = [(690, 140), (684, 155), (674, 172), (663, 190), (653, 208), (644, 226), (635, 243), (625, 259), (614, 274), (606, 288), (598, 301),
         (590, 314), (584, 327), (580, 340), (576, 353), (570, 367), (560, 380), (543, 391)]
LOWER_EDGE = [(543, 400), (557, 411), (576, 419), (596, 425), (617, 429), (633, 431), (654, 432), (680, 432), (704, 431), (730, 429), (752, 427),
              (774, 428)]
INNER = [(695, 140), (697, 158), (701, 180), (706, 200), (711, 222), (715, 246), (719, 270), (725, 294), (731, 318), (738, 342), (746, 362),
         (755, 382), (764, 402), (770, 417), (774, 428)]


def on_body(b, L):
    """The line, in short steps, laid on the body's skin."""
    at = np.linspace(0, len(L) - 1, (len(L) - 1) * 6 + 1)
    L = np.stack([np.interp(at, np.arange(len(L)), L[:, i]) for i in range(4)], 1)
    for _ in range(3):  # its corners rounded
        L[1:-1] = (L[:-2] + 2 * L[1:-1] + L[2:]) / 4
    t = np.vstack([b.T[g] for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])])
    A, B, C = (b.P[t[:, i]] for i in range(3))
    n = np.cross(B - A, C - A)
    size = np.linalg.norm(n, axis=1)
    A, B, C, n = A[size > 1e-10], B[size > 1e-10], C[size > 1e-10], (n / np.maximum(size, 1e-12)[:, None])[size > 1e-10]
    for i, p in enumerate(L[:, :3]):
        q = p - ((p - A) * n).sum(1)[:, None] * n
        inside = np.ones(len(A), bool)
        for E, F in ((A, B), (B, C), (C, A)):
            inside &= (np.cross(F - E, q - E) * n).sum(1) > -1e-9
        far = np.where(inside, np.linalg.norm(q - p, axis=1), 9)
        if far.min() < 0.015:
            L[i, :3] = q[far.argmin()]
    return L


def lace_red(a, side):
    """The cloth and its blurred rim. At her side not the brown of the shadows there, which is as dark but has less blue to
    its green."""
    g, b = a[..., 1] / np.maximum(a[..., 0], 1), a[..., 2] / np.maximum(a[..., 1], 1)
    return np.where(side, (g < 0.60) | ((g < 0.72) & (b > 0.79)), g < 0.715)


def filled(a, gone, ok):
    """What is ok of the picture where the old straps or edges were, coarse to fine."""
    ok = (ok & ~gone).astype(float)
    steps = [(a * ok[..., None], ok)]
    while steps[-1][1].shape[0] > 8:
        q, u = steps[-1]
        n = len(u) // 2
        steps.append((q.reshape(n, 2, n, 2, 3).sum((1, 3)), u.reshape(n, 2, n, 2).sum((1, 3))))
    c = steps[-1][0] / np.maximum(steps[-1][1], 1e-9)[..., None]
    for q, u in steps[-2::-1]:
        c = np.stack([np.asarray(Image.fromarray(c[..., i].astype("f4")).resize(u.shape[::-1], Image.BILINEAR)) for i in range(3)], 2)
        c = np.where(u[..., None] > 0, q / np.maximum(u, 1e-9)[..., None], c)
    return np.where(gone[..., None], c, a)


def grown(m, by):
    for _ in range(by):
        m = m | np.roll(m, 1, 0) | np.roll(m, -1, 0) | np.roll(m, 1, 1) | np.roll(m, -1, 1)
    return m


def curve(L):
    L = np.array(L, float)
    at = np.linspace(0, len(L) - 1, (len(L) - 1) * 12 + 1)
    c = np.stack([np.interp(at, np.arange(len(L)), L[:, i]) for i in (0, 1)], 1)
    for _ in range(60):
        c[1:-1] = (c[:-2] + 2 * c[1:-1] + c[2:]) / 4
    return c


def blur(a, part, s=1.8):
    r = int(3 * s) + 1
    k = np.exp(-np.arange(-r, r + 1) ** 2 / 2 / s ** 2)
    k /= k.sum()
    q = a[part]
    for axis in (0, 1):
        q = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r, "edge"), k, "valid"), axis, q)
    return q


def within():
    """how much of each texel lies between the cup's edges"""
    outer, low, inner = curve(OUTER), curve(LOWER_EDGE), curve(INNER)
    fine = 4
    im = Image.new("L", (SIZE * fine, SIZE * fine))
    ring = np.vstack([outer, low, inner[::-1]])
    ImageDraw.Draw(im).polygon([tuple(p) for p in (ring + 0.5) * fine], fill=255)
    return np.asarray(im.resize((SIZE, SIZE), Image.BOX)).astype(float) / 255


def cups(a, side):
    """The cup's two long edges as even curves: the lace goes on out to them, and what stood out beyond them is skin."""
    edges = np.vstack([curve(OUTER), curve(LOWER_EDGE), curve(INNER)])
    cover = within()[..., None]
    y, x = np.mgrid[0:SIZE, 0:SIZE]
    far = np.full((SIZE, SIZE), 99.0)
    box = np.s_[120:480, 460:820]
    q = np.stack([x[box], y[box]], -1).reshape(-1, 2)
    far[box] = np.sqrt(((q[:, None] - edges[None]) ** 2).sum(-1).min(1)).reshape(far[box].shape)
    near = (far < 26) & (y > 146)
    red = a[..., 1] < 0.60 * a[..., 0]
    solid = ~grown(~red, 5)
    lace = filled(a, near & ~solid, red)
    skin = filled(a, near & grown(lace_red(a, side), 6), (a.sum(2) > 230) & ~lace_red(a, side))
    # the soft shadow that lay along the cup at her side goes with its edge
    d = np.full((SIZE, SIZE), 99.0)
    d[box] = np.sqrt(((q[:, None] - curve(OUTER)[None]) ** 2).sum(-1).min(1)).reshape(d[box].shape)
    shade = np.exp(-(d / 15) ** 2) * smooth((y - 268) / 75) * smooth((398 - y) / 12)
    a *= 1 - (shade * (1 - cover[..., 0]))[..., None] * np.array([0.20, 0.28, 0.36])
    skin *= 1 - shade[..., None] * np.array([0.20, 0.28, 0.36])
    hem = np.clip(1 - np.abs(far - 2.2) / 2.2, 0, 1)[..., None] * 0.16
    # the dark lace underneath is grain of single pixels
    calm = smooth((y - 380) / 25)[..., None] * cover
    part = np.s_[360:450, 520:810]
    lace[part] += (blur(lace, part) - lace[part]) * calm[part]
    a[part] += (blur(a, part) - a[part]) * calm[part]
    a[near] = (lace * (1 - hem) * cover + skin * (1 - cover))[near]


def straps(b):
    k = 1  # the picture with the bra
    small = np.clip(b.art[k], 0, 255).astype(np.uint8)
    b.art[k] = a = np.asarray(Image.fromarray(small).resize((SIZE, SIZE), Image.BICUBIC)).astype(float)
    W = places(b, k, lambda P: P[:, 1].min() > 0.08)
    worn = ~np.isnan(W[..., 0])
    X = np.where(worn[..., None], W, 9)
    x, y, z = X[..., 0], X[..., 1], X[..., 2]
    neck = worn & (y > 0.408) & (y < 0.6)
    back = worn & (y > 0.13) & (y < 0.45) & (z < 0.066) & ((z < -0.02) | (y < 0.31))
    P = X[worn]
    laid = [on_body(b, L) for L in (UPPER, LOWER, NECK, BAND, MIDDLE)]
    front = worn & (y > 0.2) & (y < 0.31) & (z > 0.04)  # what of the cup was painted on her ribs
    ring = within()
    off = (neck | back | front) & (ring < 0.02)
    side = worn & (x > 0.07) & (y > 0.278) & (z > -0.02)
    red = lace_red(a, side)
    a[:] = filled(a, grown(red & off, 9) & off, (a.sum(2) > np.where(side, 230, 300)) & ~red)
    cups(a, side)
    keep = ring[worn]  # the straps end at the cup's edge
    dark, cover, tint = np.zeros(len(P)), np.zeros(len(P)), np.zeros((len(P), 3))
    for L in laid:
        d, _, f = line(P, L[:, :3])
        half = np.interp(f, np.arange(len(L)), L[:, 3])
        wide = smooth((half - 0.0033) / 0.003)  # where it widens into the cup it has the cup's plain colour
        dark = np.maximum(dark, 0.22 * (1 - wide) * (1 - keep) * smooth(1 - (d - half) / 0.0028) * (d < half + 0.0028))
        c = np.clip((half - d) / 0.0006 + 0.5, 0, 1) * (1 - keep)
        r = np.clip(d / half, 0, 1)[:, None]
        own = np.where(r < 0.6, PALE + (FULL - PALE) * smooth(r / 0.6), FULL + (DARK - FULL) * smooth((r - 0.6) / 0.4))
        own = own * (1 - wide[:, None]) + CUP * wide[:, None]
        tint = tint * (1 - c[:, None]) + own * c[:, None]
        cover = np.maximum(cover, c)
    for p in KNOTS:
        d = np.sqrt(((P[:, :2] - p[:2]) / [0.0050, 0.0042]) ** 2 @ [1, 1]) + 9 * (P[:, 2] > 0)
        c = np.clip((1 - d) / 0.15 + 0.5, 0, 1)[:, None]
        tint = tint * (1 - c) + (PALE + (DARK - PALE) * smooth(d)[:, None]) * c
        cover = np.maximum(cover, c[:, 0])
    s = a[worn] * (1 - dark[:, None])
    c = cover[:, None]
    a[worn] = s * (1 - c) + tint / np.maximum(c, 1e-6) * c * (c > 0)
    np.clip(a, 0, 255, out=a)
    b.dirty.add(k)
