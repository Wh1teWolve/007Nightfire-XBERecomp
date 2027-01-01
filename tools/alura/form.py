"""Her form on the finer mesh, where the console's few corners show: the torso rounded, the legs' outline drawn anew, the face left
as the console draws it."""
import numpy as np

from rounding import CUTS, HEAD
from surface import Surface, ramp, smooth_line, unit

CELL, LEFT, LOW = 0.003, -0.18, 0.14  # of the height map of the torso's front
MIDDLE, FULL, TOP, HEM, HALF = 0.078, 0.317, 0.415, 0.256, 0.060  # the chest: its fullest point across and up, its ends, half its width
SEAT = [(-0.3, 0), (-0.12, 0), (-0.105, -0.003), (-0.09, -0.010), (-0.07, -0.019), (-0.04, -0.021), (0.0, -0.015), (0.05, -0.008), (0.10, 0)]
LEGS_TOP = -0.25
# the legs from the side, height and depth; None: as the console has it there
BACK = [(-0.86, None), (-0.81, -0.049), (-0.75, -0.055), (-0.69, -0.063), (-0.64, -0.0665), (-0.60, -0.0645), (-0.55, -0.0565),
        (-0.50, -0.0455), (-0.455, -0.0405), (-0.41, -0.047), (-0.36, -0.0545), (-0.31, None), (-0.25, None)]
FRONT = [(-0.86, None), (-0.82, None), (-0.76, 0.037), (-0.70, 0.0415), (-0.64, 0.047), (-0.58, 0.0525), (-0.53, 0.0610),
         (-0.49, 0.0745), (-0.46, 0.0780), (-0.43, 0.0808), (-0.40, 0.0850), (-0.34, 0.0935), (-0.28, None), (-0.25, None)]


def shaped(console, fine):
    """(places, normals, which point is drawn in place of each)"""
    places, normals = _torso(console, fine, fine.places, fine.normals)
    places, normals = _rounded_chest(fine, places, normals)
    instead, normals = _own_face(console, fine, normals)
    return *_legs(fine, places, normals), instead


def _around(a):
    return sum(np.roll(a, step, axis) for step in (1, -1) for axis in (0, 1))


def _heights(places):
    """The front of the torso as heights, its holes filled from beside them."""
    x, y, z = places.T
    wide, tall = int(0.36 / CELL) + 1, int(0.34 / CELL) + 1
    m = (z > 0.02) & (np.abs(x) < 0.18) & (y > LOW) & (y < LOW + 0.34)
    out = np.full((tall, wide), -np.inf)
    np.maximum.at(out, (np.rint((y[m] - LOW) / CELL).astype(int), np.rint((x[m] - LEFT) / CELL).astype(int)), z[m])
    known = np.isfinite(out)
    out[~known] = 0
    for _ in range(40):
        beside = _around(known.astype(int))
        fill = ~known & (beside > 0)
        out[fill] = _around(out * known)[fill] / beside[fill]
        known = known | fill
    for _ in range(2):
        out = (out * 4 + _around(out)) / 8
    return out


def _height_at(map_, x, y):
    a, b = np.clip((x - LEFT) / CELL, 0, map_.shape[1] - 1.001), np.clip((y - LOW) / CELL, 0, map_.shape[0] - 1.001)
    i, j = a.astype(int), b.astype(int)
    a, b = a - i, b - j
    return map_[j, i] * (1 - a) * (1 - b) + map_[j, i + 1] * a * (1 - b) + map_[j + 1, i] * (1 - a) * b + map_[j + 1, i + 1] * a * b


def _chest(x, y):
    """Whether a spot is on the chest, and its height there as a share of the fullest."""
    across, above = (np.abs(x) - MIDDLE) / HALF, y >= FULL
    along = np.where(above, (y - FULL) / (TOP - FULL), (FULL - y) / (FULL - HEM))
    width = np.sqrt(np.clip(1 - across * across, 0, 1))
    along = np.where(width > 1e-6, along / np.maximum(width, 1e-6), 9)
    on = (np.abs(across) < 1) & (along < 1)
    along = np.clip(along, 0, 1)
    return on, np.where(on, width * np.where(above, (1 - along**1.9)**0.9, (1 - along**2.0)**0.55), 0)


def _torso(console, fine, places, normals):
    """One curve for the chest, no further forward than the console's, and a rounder seat."""
    x, y, z = places.T
    heights = _heights(places)
    gy, gx = np.mgrid[0:heights.shape[0], 0:heights.shape[1]]
    on, _ = _chest(LEFT + gx * CELL, LOW + gy * CELL)
    ribs = heights.copy()
    for _ in range(4000):  # what is under it: as a skin stretched over its rim
        ribs[on] = ((np.roll(ribs, 1, 0) + np.roll(ribs, -1, 0) + np.roll(ribs, 1, 1) + np.roll(ribs, -1, 1)) / 4)[on]
    peak = _height_at(ribs, np.array([MIDDLE]), np.array([FULL]))[0]
    furthest = console.places[:, 2][np.abs(console.places[:, 1] - 0.333) < 0.01].max()
    tall = min((heights - ribs)[on].max(), furthest - peak)
    on, share = _chest(x, y)
    on = on & (z > 0.03)
    inside, forward = 1 - np.abs((np.abs(x[on]) - MIDDLE) / HALF), np.zeros(len(places))
    eased = np.where(np.abs(x[on]) < MIDDLE, ramp(0, 0.3, inside), ramp(0, 0.3 / 3, inside))
    forward[on] = (_height_at(ribs, x[on], y[on]) + tall * share[on] - z[on]) * eased
    forward *= ramp(0.03, 0.07, z) * ramp(0.15, 0.45, normals[:, 2] * np.sign(normals[on, 2].mean()))  # what faces forward alone

    height, seat = np.clip(y, SEAT[0][0], SEAT[-1][0]), np.array(SEAT).T
    seat = sum(np.interp(height + o, *seat) for o in np.linspace(-0.012, 0.012, 9)) / 9
    across = np.abs(x)
    forward += ramp(0.02, 0.05, -z) * (1 - ramp(0.11, 0.165, across)) * (0.65 + 0.35 * ramp(0.0, 0.035, across)) * seat

    # the game doesn't draw a triangle that turned over, so where one would, its corners move half as far
    t = fine.triangles
    corners = console.places[console.triangles]
    facing = np.repeat(unit(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])), CUTS * CUTS, 0)
    spot = np.unique(np.round(places * 1e5).astype(np.int64), axis=0, return_inverse=True)[1].ravel()

    def over(p):
        return (np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) * facing).sum(1) < 0

    def facing_of(p):
        n, out = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), np.zeros((spot.max() + 1, 3))
        for k in range(3):
            np.add.at(out, spot[t[:, k]], n)
        return unit(out)[spot]
    before = over(places)
    for _ in range(12):
        new = places + np.outer(forward, (0, 0, 1))
        wrong = over(new) & ~before
        if not wrong.any():
            break
        hit = np.zeros(spot.max() + 1, bool)
        hit[spot[t[wrong]].ravel()] = True
        forward[hit[spot]] *= 0.5
    new = places + np.outer(forward, (0, 0, 1))
    was, now, moved = facing_of(places), facing_of(new), np.abs(forward) > 1e-6
    sign, normals = np.sign((was * normals).sum(1, keepdims=True)), normals.copy()
    normals[moved] = unit(normals[moved] + sign[moved] * (now[moved] - was[moved]))
    return new, normals


def _rounded_chest(fine, places, normals):
    """The corners taken off the chest: along the surface's normal alone, so the picture stays where it is."""
    s = Surface(places, fine.triangles)
    x, y, z = s.places.T
    much = (ramp(0.215, 0.265, y) * (1 - ramp(0.395, 0.445, y)) * ramp(-0.01, 0.05, z) * (1 - ramp(0.15, 0.185, np.abs(x))))[:, None]
    even = s.evened(s.places, much, 20)
    n = s.soft_normals(even)
    new = s.places + ((even - s.places) * n).sum(1, keepdims=True) * n * (much > 0)
    return new[s.where], s.shaded(normals, new, much)


def _own_face(console, fine, normals):
    """The face is the console's own triangles: each added point is drawn as the nearest corner, on both sides of an edge."""
    middle = console.places[console.triangles].mean(1)
    face = (console.group == HEAD) & (middle[:, 2] > -0.01) & (middle[:, 1] < 0.70)
    zero = (fine.weights < 1e-9).sum(1)
    corner = np.array([int(np.argmax(fine.weights[:, k])) for k in range(3)])
    instead, edges = np.arange(len(normals)), set()

    def drawn_as_nearest(fi, points):
        order = np.argsort(np.argsort(console.faces[fi]))  # between two as near, the same one from both sides
        nearest = np.argmax(fine.weights[points] - 1e-6 * order, 1)
        instead[fine.grid[fi, points]] = fine.grid[fi, corner[nearest]]
    for fi in np.nonzero(face)[0]:
        drawn_as_nearest(fi, np.nonzero(zero == 0)[0])
        a, b, c = console.faces[fi]
        edges |= {frozenset((a, b)), frozenset((b, c)), frozenset((c, a))}
    for fi, places in enumerate(console.faces):
        for k in range(3):
            if frozenset(np.delete(places, k)) in edges:
                drawn_as_nearest(fi, np.nonzero((zero == 1) & (fine.weights[:, k] < 1e-9))[0])
    own, normals = np.unique(console.triangles[face]), normals.copy()
    normals[own] = console.normals[own]
    return instead, normals


def _legs(fine, places, normals):
    """Thigh and shin run straight to a clear knee, and the calf is fullest where a calf is."""
    s = Surface(places, fine.triangles)
    x, y, _ = s.places.T
    new, n = s.places.copy(), s.normals(s.places)
    much = ramp(-LEGS_TOP, -LEGS_TOP + 0.06, -y) * (1 - ramp(0.79, 0.845, -y)) * (np.abs(x) < 0.3)
    out = np.sign((n * s.places).sum(1).mean())
    heights = np.arange(-0.86, -0.245, 0.005)
    for side in (1, -1):
        mine, leg = (x * side > 0) & (much > 0), (np.abs(x) < 0.3) & (x * side > 0) & (y < -0.22)
        for line, back in ((BACK, True), (FRONT, False)):
            depths = [s.places[leg & (np.abs(y - h) < 0.022), 2] for h in heights]
            now = np.array([d.min() if back else d.max() for d in depths])
            now = np.convolve(np.pad(now, 2, "edge"), np.ones(5) / 5, "valid")
            wanted = smooth_line([h for h, _ in line], [np.interp(h, heights, now) if d is None else d for h, d in line])(heights)
            faces_it = np.clip((-1 if back else 1) * out * n[mine, 2], 0, 1)
            new[mine, 2] += np.interp(y[mine], heights, wanted - now) * faces_it * much[mine]
    much = much[:, None]
    new = s.evened(new, much, 5)
    new[:, 1] = y  # the picture doesn't slide along the leg
    shaded, still = s.shaded(normals, new, much), much[s.where][:, 0] == 0
    shaded[still], new = normals[still], new[s.where]
    new[still] = places[still]
    return new, shaded
