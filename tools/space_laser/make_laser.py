"""The station's laser in Equinox: its light as pictures of our own, on black, for src/game/space_laser.cpp to add up.

    python tools/space_laser/make_laser.py

Writes src/data/space_laser.pcg. The first picture is the beam's, along it from left to right without a seam: its glow, its
body with a white middle, and threads of light in it; the second is the light at its ends. Needs numpy and Pillow."""
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [os.path.join(REPO, "tools", "chart_table")]
from make_table import record  # noqa: E402

W, H = 1024, 512
GLOW, BODY, THREADS = (0, 128), (128, 256), (256, 512)      # rows, as space_laser.cpp has them
rng = np.random.default_rng(12)


def noise(across, along, power=1.0):
    """Smooth, without a seam along the beam: waves with so many turns along it and across."""
    x, y = np.meshgrid(np.arange(W) / W * 2 * np.pi, np.linspace(0, 2 * np.pi, across[1]))
    out = np.zeros_like(x)
    for _ in range(46):
        k, m = rng.integers(along[0], along[1] + 1) * rng.choice((-1, 1)), rng.uniform(-across[0], across[0])
        out += rng.normal() * np.cos(k * x + m * y + rng.uniform(0, 2 * np.pi)) / abs(k) ** power
    return out / out.std()


def beam():
    rgb = np.zeros((H, W, 3))
    v = np.linspace(-1, 1, 128)[:, None, None]
    edge = np.clip((1 - np.abs(v)) / .18, 0, 1)
    rgb[slice(*GLOW)] = (np.exp(-np.abs(v) * 4.2) * edge) * np.array([4, 74, 104.]) + np.exp(-(v / .16) ** 2) * np.array([6, 60, 70.])
    pulse = 1 + .10 * noise((0, 128), (1, 5), .5)[:1, :, None]
    body = np.exp(-(v / .50) ** 4) * np.array([0, 118, 150.]) + np.exp(-(v / .30) ** 2) * np.array([70, 100, 92.]) + np.exp(-(v / .13) ** 2) * np.array([170, 60, 40.])
    rgb[slice(*BODY)] = body * edge * pulse
    v = np.linspace(-1, 1, 256)[:, None]
    # threads: where a field of waves goes through nought, thin and long
    a, b = noise((5, 256), (1, 9), .6), noise((9, 256), (3, 16), .5)
    threads = np.exp(-(a / .10) ** 2) + .6 * np.exp(-(b / .07) ** 2)
    threads *= np.clip(.55 + .35 * noise((3, 256), (2, 7), .5), 0, 1.6) * np.clip(1 - np.abs(v) ** 3, 0, 1) * np.clip((1 - np.abs(v)) / .12, 0, 1)
    rgb[slice(*THREADS)] = np.clip(threads, 0, 1.5)[..., None] * np.array([40, 128, 138.])
    for low, high in (GLOW, BODY, THREADS): rgb[low:low + 3] = rgb[high - 3:high] = 0
    return rgb


def flare():
    y, x = np.mgrid[0:256, 0:256] / 127.5 - 1
    r = np.hypot(x, y)
    light = np.exp(-(r / .13) ** 2)[..., None] * np.array([200, 190, 180.]) + np.exp(-r * 5)[..., None] * np.array([20, 130, 170.])
    turn = np.arctan2(y, x)
    rays = sum(w * np.clip(np.cos(turn - a), 0, 1) ** p for a, p, w in ((.35, 260, 1), (.35 + np.pi, 260, 1), (1.62, 420, .6), (1.62 + np.pi, 420, .6), (2.6, 700, .4), (2.6 + np.pi, 700, .4)))
    light += (rays * np.exp(-r * 4.5))[..., None] * np.array([30, 100, 120.])
    return light * np.clip((1 - r) / .3, 0, 1)[..., None]


def picture(rgb):
    return Image.fromarray(np.clip(rgb + rng.uniform(-.5, .5, rgb.shape) * (rgb > 1), 0, 255).round().astype(np.uint8))


def main():
    # what space_laser.cpp draws has places of its own: the quads only carry the pictures
    p = np.array([[(0, 0, 0), (1, 0, 0), (1, 1, 0)], [(0, 0, 0), (1, 1, 0), (0, 1, 0)]], float)
    data = b"SLB1"
    for rgb in (beam(), flare()):
        im = picture(rgb)
        data += record(p, np.tile((0., 0, 1), (2, 3, 1)), p[..., :2], np.full((2, 3, 3), 128.), im)[0]
        if "--show" in sys.argv: im.save(os.path.join(REPO, ".local", "laser%d.png" % im.size[0]))
    with open(os.path.join(REPO, "src", "data", "space_laser.pcg"), "wb") as f: f.write(data)


if __name__ == "__main__":
    main()
