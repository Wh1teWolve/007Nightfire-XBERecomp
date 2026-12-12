"""BC7 compression, mode 6: one line of colours a 4x4 block, 16 steps along it, alpha included."""
import numpy as np

WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], np.int32)
NEAREST = np.abs(np.arange(65)[:, None] - WEIGHTS[None, :]).argmin(1).astype(np.uint8)  # a weight's closest step
MODE = 1 << 6
CHUNK = 1 << 16  # blocks at a time


def blocks_of(rgba):
    h, w = rgba.shape[:2]
    tall, wide = -h % 4, -w % 4
    if tall or wide:
        rgba = np.pad(rgba, ((0, tall), (0, wide), (0, 0)), "edge")
    h, w = rgba.shape[:2]
    return rgba.reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)


def axis_ends(px):
    """The ends of the line each block's colours lie along most, by a few power steps."""
    mean = px.mean(1, keepdims=True)
    d = px - mean
    cov = np.einsum("bik,bil->bkl", d, d)
    axis = px.max(1) - px.min(1) + 1e-3
    # a channel that falls while the widest one rises
    widest = axis.argmax(1)
    sign = np.sign(np.take_along_axis(cov, widest[:, None, None], 1)[:, 0])
    axis = axis * np.where(sign == 0, 1, sign)
    for _ in range(4):
        axis = np.einsum("bkl,bl->bk", cov, axis)
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-9
    t = np.einsum("bik,bk->bi", d, axis)
    return mean[:, 0] + t.min(1)[:, None] * axis, mean[:, 0] + t.max(1)[:, None] * axis


def quantized(end):
    """7 bits a channel and the low bit they share; opaque blocks keep alpha 255."""
    end = np.clip(end, 0, 255)
    best, bits, low = None, None, None
    for p in (0, 1):
        q = np.clip(np.rint((end - p) / 2), 0, 127).astype(np.int32)
        err = ((q * 2 + p - end) ** 2).sum(1) + (1e6 * (p == 0)) * (end[:, 3] > 254.5)
        if best is None:
            best, bits, low = err, q, np.zeros(len(end), np.int32)
        else:
            better = err < best
            bits = np.where(better[:, None], q, bits)
            low = np.where(better, p, low)
    return bits, low


def steps_for(px, a, b):
    d = (b - a).astype(np.float32)
    along = np.einsum("bik,bk->bi", px - a[:, None], d) / np.maximum((d * d).sum(1), 1e-6)[:, None]
    return NEAREST[np.clip(np.rint(along * 64), 0, 64).astype(np.int32)]


def refit(px, steps, a, b):
    """The ends that fit the steps best, by least squares."""
    w = WEIGHTS[steps].astype(np.float32) / 64
    v = 1 - w
    aa, bb, ab = (v * v).sum(1), (w * w).sum(1), (v * w).sum(1)
    det = aa * bb - ab * ab
    ok = det > 1e-3
    det = np.where(ok, det, 1)[:, None]
    pa, pb = np.einsum("bi,bik->bk", v, px), np.einsum("bi,bik->bk", w, px)
    na = (bb[:, None] * pa - ab[:, None] * pb) / det
    nb = (aa[:, None] * pb - ab[:, None] * pa) / det
    return np.where(ok[:, None], na, a), np.where(ok[:, None], nb, b)


def encode_blocks(blocks):
    px = blocks.astype(np.float32)
    a, b = axis_ends(px)
    a, b = refit(px, steps_for(px, a, b), a, b)
    qa, la = quantized(a)
    qb, lb = quantized(b)
    ra, rb = (qa * 2 + la[:, None]).astype(np.float32), (qb * 2 + lb[:, None]).astype(np.float32)
    steps = steps_for(px, ra, rb).astype(np.uint64)
    # the first texel's step has no top bit: the ends change places where it would need one
    turn = steps[:, 0] >= 8
    steps[turn] = 15 - steps[turn]
    qa[turn], qb[turn] = qb[turn].copy(), qa[turn].copy()
    la[turn], lb[turn] = lb[turn].copy(), la[turn].copy()
    low = np.full(len(px), MODE, np.uint64)
    at = 7
    for c in range(4):
        low |= qa[:, c].astype(np.uint64) << np.uint64(at)
        low |= qb[:, c].astype(np.uint64) << np.uint64(at + 7)
        at += 14
    low |= la.astype(np.uint64) << np.uint64(63)
    high = lb.astype(np.uint64) | steps[:, 0] << np.uint64(1)
    for i in range(1, 16):
        high |= steps[:, i] << np.uint64(4 * i)
    return np.stack([low, high], 1).astype("<u8").tobytes()


def encode(rgba):
    blocks = blocks_of(rgba)
    return b"".join(encode_blocks(blocks[i:i + CHUNK]) for i in range(0, len(blocks), CHUNK))
