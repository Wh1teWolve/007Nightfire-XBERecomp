"""The fuel drum that stands in for the PC version's red barrels, and the burst one it leaves: our own, first made for
OPERATION: GOLDENEYE (its silent_tide_barrel.py), snow and all. fuel_drum.npz has both shapes, metres about the
middle of their foot, y up, 128ths of light for each corner; fuel_drum.png and fuel_wreck.png their paint."""
import os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
PICTURES = {"fuel_drum": os.path.join(HERE, "fuel_drum.png"), "fuel_wreck": os.path.join(HERE, "fuel_wreck.png")}
WIDE, HIGH = 0.89, 1.46  # the drum's; the wreck is of the same
BRIGHTER = {"drum": 1.0, "wreck": 1.7}  # the wreck's burnt paint was lost in a dark corner
_shapes = np.load(os.path.join(HERE, "fuel_drum.npz"))


def upright(size):
    """Whether a barrel of this size (x, y, z) stands, as the drum does."""
    return abs(size[0] - size[2]) < 0.15 * max(size[0], size[2]) and size[1] > 1.1 * max(size[0], size[2])


def turns(places):
    """How far (radians) each drum at these places is turned: by chance, the same for every player, but away from what
    those near it show. The paint goes round it three times, so a third of a turn on it looks as before."""
    chance, third, near, turned = np.random.RandomState(7), 2 * np.pi / 3, 4.0, []
    for i, p in enumerate(places):
        by = [turned[j] for j in range(i) if np.linalg.norm(p - places[j]) < near]
        unlike = lambda a: min([abs((a - b + third / 2) % third - third / 2) for b in by], default=0)
        turned.append(max(chance.uniform(0, 2 * np.pi, 8 if by else 1), key=unlike))
    return turned


def fitted(which, size, turned):
    """The corners, normals (outward), places in the picture, light and triangles of "drum" or "wreck", as large as the
    barrel it stands in for and turned (radians) about its middle."""
    pos, nrm, uv, shade, tris = (_shapes[f"{which}_{k}"].astype(float if k != "tris" else int) for k in ("pos", "nrm", "uv", "shade", "tris"))
    c, s = np.cos(turned), np.sin(turned)
    about = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
    across, up = (size[0] + size[2]) / 2 / WIDE, size[1] / HIGH
    nrm = nrm @ about.T / [across, up, across]
    return pos @ about.T * [across, up, across], nrm / np.linalg.norm(nrm, axis=1, keepdims=True), uv, shade, tris


def light(pos, nrm, shade, old_pos, old_nrm, old_col):
    """Each corner's colour: that of the barrel's own corners that face the same way at about its height."""
    same = np.clip(nrm @ old_nrm.T, 0, 1) ** 3 + 0.02
    near = np.exp(-np.abs(pos[:, None, 1] - old_pos[None, :, 1]) / 0.3)
    w = same * near
    c = (w @ old_col[:, :3].astype(float)) / w.sum(1, keepdims=True) * shade[:, None] ** 0.7
    return np.c_[np.clip(np.rint(c), 0, 255), np.full(len(pos), 255)].astype(int)


def wreck_walls(size):
    """What is solid of the wreck: its wall up to where it tore, eight sided."""
    a = np.arange(9) * np.pi / 4 + np.pi / 8
    r, high = (size[0] + size[2]) / 4, size[1] * 0.62
    ring = np.c_[np.cos(a) * r, np.zeros(9), np.sin(a) * r]
    up = np.array([0, high, 0])
    t, n = [], []
    for p, q in zip(ring[:-1], ring[1:]):
        out = (p + q) / np.linalg.norm(p + q)
        t += [[p, q, q + up], [p, q + up, p + up], [up, p + up, q + up]]
        n += [out, out, [0, 1.0, 0]]
    return np.array(t), np.array(n)
