"""Makes the muzzle flashes of SHARP MUZZLE FLASHES out of your copy of the game: its own pictures, eight times as
large, with torn flames in place of the blurred or blocky rims. Their colours, shapes and brightness stay the game's.

    python tools/hd_textures/flashes.py [--assets assets] [--out resources/textures/flashes]

The game looks for them in textures\\flashes in resources.
"""
import argparse
import os
import re

import numpy as np
from PIL import Image

import textures

SCALE = 8
TONE = (0.7, 0.95, 1.4)  # how much the red, green and blue of the flames fall off from the white middle

# name: where the flame comes from and the way it goes (x, y of 0 to 1; None: out from that point), how torn it is, and
# whether it is fire
FLASHES = {
    "Ruger_Muzz_back2": ((0.50, 0.50), None, 1.0, True),
    "Ruger_Muzz_back3": ((0.50, 0.50), None, 1.0, True),
    "Ruger_Muzz_side_longer": ((0.05, 0.25), (1.0, 0.0), 0.8, True),
    "muz_quad2": ((0.90, 0.92), (-0.72, -0.69), 1.0, True),
    "Laser_muz_1base": ((0.50, 0.47), None, 0.5, False),
    "Laser_muz_side1": ((0.20, 0.25), (1.0, 0.0), 0.5, False),
}


def smooth(a, sigma):
    """Gaussian blur of a height x width x channels picture, its rim held."""
    n = int(sigma * 3) + 1
    k = np.exp(-np.arange(-n, n + 1) ** 2 / (2 * sigma * sigma))
    k /= k.sum()
    for axis in (0, 1):
        pad = [(n, n) if i == axis else (0, 0) for i in range(a.ndim)]
        b = np.pad(a, pad, "edge")
        a = np.apply_along_axis(lambda v: np.convolve(v, k, "valid"), axis, b)
    return a


def enlarged(a, w, h, how=Image.BICUBIC):
    return np.stack([np.array(Image.fromarray(a[..., c].astype(np.float32), "F").resize((w, h), how))
                     for c in range(a.shape[2])], -1)


def noise(rng, x, y, across=None):
    """Smooth noise of -1 to 1 at any x, y; across: the count x comes round after."""
    grid = rng.uniform(-1, 1, (256, 256))
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - x0, y - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    wrap = across or 256
    at = lambda i, j: grid[(y0 + j) % 256, (x0 + i) % wrap]
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy


def layers(rng, x, y, count, across=None):
    total, size = 0, 1.0
    for i in range(count):
        total = total + noise(rng, x * 2 ** i, y * 2 ** i, across and across * 2 ** i) * size
        size *= 0.55
    return total


def sampled(a, x, y):
    """a at texel places x, y, between its texels."""
    h, w = a.shape[:2]
    x, y = np.clip(x, 0, w - 1.001), np.clip(y, 0, h - 1.001)
    x0, y0 = x.astype(int), y.astype(int)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    return ((a[y0, x0] * (1 - fx) + a[y0, x0 + 1] * fx) * (1 - fy) +
            (a[y0 + 1, x0] * (1 - fx) + a[y0 + 1, x0 + 1] * fx) * fy)


def torn(px, start, way, strength, warm, seed):
    """The picture enlarged, its flames drawn out along the way they go."""
    h, w = px.shape[:2]
    rng = np.random.default_rng(seed)
    first = px.astype(np.float32)
    big_w, big_h = w * SCALE, h * SCALE
    base = smooth(enlarged(first, big_w, big_h), SCALE * 0.55)
    base = np.clip(base, 0, 255)
    light = base[..., :3].max(-1) / 255
    # the game adds several of these up, and all but the faintest rim comes out white: a hotter middle, warmer flames
    base[..., :3] *= light[..., None] ** np.array(TONE if warm else (TONE[0],) * 3)
    y, x = np.mgrid[0:big_h, 0:big_w].astype(np.float32) / SCALE  # in the game's texels
    dx, dy = x - start[0] * w, y - start[1] * h
    if way is None:
        far = np.hypot(dx, dy) + 1e-3
        along, out_x, out_y = far, dx / far, dy / far
        # the angle in places of noise that come round, so the flames have no seam
        side, across = (np.arctan2(dy, dx) / (2 * np.pi) + 0.5) * 22, 22
    else:
        along = dx * way[0] + dy * way[1]
        out_x, out_y = np.full_like(dx, way[0]), np.full_like(dy, way[1])
        side, across = (dy * way[0] - dx * way[1]) / 2.4 + 100, None
        along = along + 40
    tongues = layers(rng, side, along / 11, 3, across)  # long along the flame, thin across it
    curls = layers(rng, x / 4.5, y / 4.5, 4)
    curls2 = layers(rng, x / 4.5 + 31, y / 4.5 + 17, 4)
    rim = np.clip(0.9 - light, 0, 1) * np.clip(light * 12, 0, 1)  # neither the white middle nor the dark round it
    reach = strength * rim * SCALE
    pull = tongues * 3.2 * reach
    out = sampled(base, x * SCALE - out_x * pull + curls * 1.1 * reach, y * SCALE - out_y * pull + curls2 * 1.1 * reach)
    # wisps: thin bright threads and gaps between them
    thread = 1 - np.abs(layers(rng, side * 1.5 + curls * 0.6, along / 9, 2, across and across * 3 // 2)) * 1.4
    lit = out[..., :3].max(-1) / 255
    part = np.clip(0.9 - lit, 0, 1) * np.clip(lit * 8, 0, 1) * strength
    out[..., :3] *= (1 + thread * 0.6 * part)[..., None]
    # over wide areas it is as bright as the game's
    wide = SCALE * 2.2
    had, has = smooth(base, wide), smooth(out, wide)
    out *= np.clip((had + 1.5) / (has + 1.5), 0.6, 1.6)
    # nothing where the game has nothing, so the sprite's edge never shows
    out[..., :3] *= np.clip(smooth(base, SCALE)[..., :3].max(-1) / 5, 0, 1)[..., None]
    if px[..., 3].min() == 255:
        out[..., 3] = 255
    return np.rint(np.clip(out, 0, 255)).astype(np.uint8)


def write_dds(path, rgba):
    """BGRA, its smaller levels left to the game, which makes them."""
    h, w = rgba.shape[:2]
    head = np.zeros(32, np.uint32)
    head[0] = int.from_bytes(b"DDS ", "little")
    head[1:6] = 124, 0x100F, h, w, w * 4
    head[19:27] = 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000
    head[27] = 0x1000
    with open(path, "wb") as f:
        f.write(head.tobytes() + rgba[..., [2, 1, 0, 3]].tobytes())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(textures.REPO, "assets"))
    ap.add_argument("--out", default=os.path.join(textures.REPO, "resources", "textures", "flashes"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    made = set()
    for found in textures.on_foot(args.assets, None):
        name = found[5]
        if name not in FLASHES:
            continue
        t = textures.Texture(*found)
        if t.key in made:
            continue
        made.add(t.key)
        picture = torn(textures.picture(t), *FLASHES[name], seed=sum(name.encode()))
        write_dds(os.path.join(args.out, re.sub(r"\W", "_", name) + "_" + t.stem + ".dds"), picture)
    print(len(made), "flashes in", args.out)


if __name__ == "__main__":
    main()
