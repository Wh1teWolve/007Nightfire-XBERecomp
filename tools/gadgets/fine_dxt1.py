"""DXT1 for the pictures of our own weapons: dark, near grey and seen from close by, where the usual way to choose a block's two
colours leaves a cast of green, brown or violet in each. Here the two are moved step by step while the block comes nearer to the
picture, and what a whole block is off by counts more than what single dots are."""
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

TOP = np.array([31, 63, 31])
BLOCKS = 16384      # at a time, small enough for the processor's own memory


def wide(c):
    """The colours of 5, 6 and 5 bits as the graphics card reads them."""
    c = c.astype("f4")
    return np.stack([np.floor(c[..., 0] * 8 + c[..., 0] // 4), np.floor(c[..., 1] * 4 + c[..., 1] // 16), np.floor(c[..., 2] * 8 + c[..., 2] // 4)], -1)


def fit(px, ends):
    """How far off each block is with these two, and which of the four colours each dot takes."""
    a, b = wide(ends[:, 0]), wide(ends[:, 1])
    pal = np.stack([a, b, (2 * a + b) / 3, (a + 2 * b) / 3], 1)
    # |dot - colour| squared, without the dots' own part, which is the same for all
    off = (pal * pal).sum(-1)[:, None] - 2 * np.matmul(px, pal.transpose(0, 2, 1))
    pick = off.argmin(-1)
    got = np.take_along_axis(pal, pick[..., None], 1)
    return np.take_along_axis(off, pick[..., None], -1)[..., 0].sum(1) + 24 * ((got.mean(1) - px.mean(1)) ** 2).sum(-1), pick


def encode(px):
    mean = px.mean(1, keepdims=True)
    d = px - mean
    cov = np.matmul(d.transpose(0, 2, 1), d)
    axis = np.ones((len(px), 3), "f4")
    for _ in range(8):
        axis = np.einsum("nij,nj->ni", cov, axis)
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-9
    t = np.einsum("nki,ni->nk", d, axis)
    ends = np.stack([mean[:, 0] + axis * t.max(1, keepdims=True), mean[:, 0] + axis * t.min(1, keepdims=True)], 1)
    ends = np.clip(np.round(ends * TOP / 255), 0, TOP).astype("i4")
    best, pick = fit(px, ends)
    for _ in range(3):
        for end in (0, 1):
            for channel in (0, 1, 2):
                for step in (1, -1):
                    tried = ends.copy()
                    tried[:, end, channel] = np.clip(tried[:, end, channel] + step, 0, TOP[channel])
                    off, its = fit(px, tried)
                    k = off < best - 1e-3
                    ends[k], best[k], pick[k] = tried[k], off[k], its[k]
    whole = ends[..., 0] << 11 | ends[..., 1] << 5 | ends[..., 2]
    turned = whole[:, 0] < whole[:, 1]      # the greater one first, or the block has a clear colour
    whole[turned] = whole[turned][:, ::-1]
    pick[turned] ^= 1
    pick[whole[:, 0] == whole[:, 1]] = 0
    out = np.zeros(len(px), [("a", "<u2"), ("b", "<u2"), ("i", "<u4")])
    out["a"], out["b"] = whole[:, 0], whole[:, 1]
    out["i"] = (pick.astype("u4") << (2 * np.arange(16, dtype="u4"))).sum(1)
    return out.tobytes()


def dxt1(rgb):
    h, w, _ = rgb.shape
    rgb = np.pad(rgb, ((0, max(0, 4 - h)), (0, max(0, 4 - w)), (0, 0)), mode="edge").astype("f4")
    h, w = len(rgb) // 4, rgb.shape[1] // 4
    px = rgb.reshape(h, 4, w, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)
    with ThreadPoolExecutor(6) as pool:
        return b"".join(pool.map(encode, (px[i:i + BLOCKS] for i in range(0, len(px), BLOCKS))))


def levels(image):
    """Every size of the picture, its own down to 1x1."""
    data, image = b"", image.convert("RGB")
    while True:
        data += dxt1(np.asarray(image))
        if image.size == (1, 1):
            return data
        image = image.resize([max(v // 2, 1) for v in image.size], Image.LANCZOS)
