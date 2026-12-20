"""Draws a gun's model the way the dossier's own pictures show theirs: seen from behind its left side with its muzzle
up and away, in perspective, lit from above, with its pictures sampled smoothly and drawn many times finer than shown.

A model here is places (the gun's length along -x, up along +y, its left side towards +z), smooth normals pointing
out of it, uvs, triangles, the number of each one's picture, and the pictures as float RGB arrays by number.
"""
from dataclasses import dataclass, field

import numpy as np
from PIL import Image


@dataclass
class Model:
    places: np.ndarray
    normals: np.ndarray
    uvs: np.ndarray
    tris: np.ndarray
    material: np.ndarray
    pictures: dict = field(default_factory=dict)
    shine: dict = field(default_factory=dict)  # by picture: how much it gleams, 0..1 (metal 1)


@dataclass
class Camera:
    """Where the eye is: turned this far round behind the gun's left side, this far above it, the picture turned so
    the muzzle rises, and this far away for the perspective (in the gun's lengths)."""
    turn: float = 38.0
    above: float = 16.0
    rise: float = 28.0
    away: float = 2.2
    fill: float = 0.62  # of the dial's width, the longest side the gun takes
    centre: tuple = (0.0, 0.0)  # of the gun's middle on the dial, in its halves
    turned: np.ndarray = None  # a turn of its own (side_on), in place of the three above
    diagonal: bool = False  # fill measures the corner-to-corner length of its box, not its longest side


def side_on(back, up, tip=12.0):
    """The turn the dossier's added guns were first drawn with: the gun turned this far to show its back, tipped a little
    to be seen from above, and turned in the picture so its muzzle rises."""
    b, t, r = np.radians([back, tip, up])
    turn = np.array([[np.cos(b), 0, -np.sin(b)], [0, 1, 0], [np.sin(b), 0, np.cos(b)]])
    tipped = np.array([[1, 0, 0], [0, np.cos(t), -np.sin(t)], [0, np.sin(t), np.cos(t)]])
    rise = np.array([[np.cos(r), np.sin(r), 0], [-np.sin(r), np.cos(r), 0], [0, 0, 1]])
    return rise @ tipped @ turn


def rotation(camera):
    if camera.turned is not None:
        return camera.turned
    t, a, r = np.radians([camera.turn, camera.above, camera.rise])
    turn = np.array([[np.cos(t), 0, np.sin(t)], [0, 1, 0], [-np.sin(t), 0, np.cos(t)]])
    above = np.array([[1, 0, 0], [0, np.cos(a), -np.sin(a)], [0, np.sin(a), np.cos(a)]])
    rise = np.array([[np.cos(r), -np.sin(r), 0], [np.sin(r), np.cos(r), 0], [0, 0, 1]])
    return rise @ above @ turn


def bilinear(image, uv):
    h, w = image.shape[:2]
    x = (uv[:, 0] % 1) * w - 0.5
    y = (uv[:, 1] % 1) * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    at = lambda yy, xx: image[yy % h, xx % w]
    return ((at(y0, x0) * (1 - fx) + at(y0, x0 + 1) * fx) * (1 - fy) +
            (at(y0 + 1, x0) * (1 - fx) + at(y0 + 1, x0 + 1) * fx) * fy)


def draw(model, camera, side, fine=8):
    """The gun alone on a square of side texels: (RGB image, coverage mask)."""
    big = side * fine
    turn = rotation(camera)
    p = (model.places - (model.places.min(0) + model.places.max(0)) / 2) @ turn.T
    n = None if model.normals is None else model.normals @ turn.T
    length = np.ptp(model.places, 0).max()
    p /= length
    eye = camera.away or 1e6  # none: seen from afar, without perspective
    scale_z = eye / (eye - p[:, 2])  # towards the eye is +z
    sx, sy = p[:, 0] * scale_z, p[:, 1] * scale_z
    span = np.hypot(np.ptp(sx), np.ptp(sy)) if camera.diagonal else max(np.ptp(sx), np.ptp(sy))
    k = camera.fill * big / span
    x = (sx - (sx.min() + sx.max()) / 2) * k + big / 2 * (1 + camera.centre[0])
    y = big / 2 * (1 - camera.centre[1]) - (sy - (sy.min() + sy.max()) / 2) * k
    z = p[:, 2]

    colours = np.zeros((big, big, 3))
    depth = np.full((big, big), -np.inf)
    key = np.array([-0.45, 0.8, 0.55])
    key /= np.linalg.norm(key)
    fill_light = np.array([0.7, -0.1, 0.7])
    fill_light /= np.linalg.norm(fill_light)
    for t, m in zip(model.tris, model.material):
        xs, ys = x[t], y[t]
        area = (xs[1] - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (ys[1] - ys[0])
        if abs(area) < 1e-9:
            continue
        x0, x1 = max(int(xs.min()), 0), min(int(np.ceil(xs.max())) + 1, big)
        y0, y1 = max(int(ys.min()), 0), min(int(np.ceil(ys.max())) + 1, big)
        if x0 >= x1 or y0 >= y1:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        w1 = ((gx - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (gy - ys[0])) / area
        w2 = ((xs[1] - xs[0]) * (gy - ys[0]) - (gx - xs[0]) * (ys[1] - ys[0])) / area
        w = np.stack([1 - w1 - w2, w1, w2], -1)
        # perspective-correct weights
        inv = w / (eye - z[t])
        w_true = inv / inv.sum(-1, keepdims=True)
        near = w_true @ z[t]
        on = (w.min(-1) >= -1e-7) & (near > depth[y0:y1, x0:x1])
        if not on.any():
            continue
        wt = w_true[on]
        picture = model.pictures[m]
        texel = bilinear(picture, wt @ model.uvs[t])
        face = np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])
        normal = np.tile(face, (len(wt), 1)) if n is None else wt @ n[t]
        normal /= np.linalg.norm(normal, axis=1, keepdims=True) + 1e-9
        if face @ normal.mean(0) < 0:  # seen from inside: its other face
            normal = -normal
        if normal.mean(0)[2] < 0:
            normal = -normal
        diffuse = np.clip(normal @ key, 0, 1)
        soft = np.clip(normal @ fill_light, 0, 1)
        half = key + np.array([0, 0, 1.0])
        half /= np.linalg.norm(half)
        gleam = np.clip(normal @ half, 0, 1) ** 40 * model.shine.get(m, 0.5)
        rim = (1 - np.clip(normal[:, 2], 0, 1)) ** 3 * 0.35
        lit = (texel * 1.1 + 10) * (0.5 + 0.95 * diffuse + 0.35 * soft)[:, None] + (gleam * 200 + rim * 60)[:, None]
        colours[y0:y1, x0:x1][on] = lit
        depth[y0:y1, x0:x1][on] = near[on]
    covered = (depth > -np.inf).astype(float)
    small = lambda a: np.asarray(Image.fromarray(a.astype(np.float32), "F").resize((side, side), Image.BOX))
    mask = small(covered)
    rgb = np.stack([small(colours[..., c] * covered) for c in range(3)], -1) / np.maximum(mask, 1e-4)[..., None]
    return np.clip(rgb, 0, 255), mask


def smooth_normals(places, tris):
    """Normals for a model that has none: each corner's faces', weighed by their size, where corners share a place."""
    weld = np.unique(places.round(5), axis=0, return_inverse=True)[1].ravel()
    t = np.asarray(tris)
    face = np.cross(places[t[:, 1]] - places[t[:, 0]], places[t[:, 2]] - places[t[:, 0]])
    total = np.zeros((weld.max() + 1, 3))
    for k in range(3):
        np.add.at(total, weld[t[:, k]], face)
    n = total[weld]
    return n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)
