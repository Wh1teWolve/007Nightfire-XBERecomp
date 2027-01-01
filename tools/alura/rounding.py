"""Every triangle of the console's mesh cut into sixteen, the new points lifted onto the curve that the corners' own normals
describe (PN triangles). Corners keep their places in the picture, and nothing gets thinner or much fuller than it was."""
import numpy as np

from surface import ramp, unit

CUTS = 4  # each edge into
HEAD, LIMBS, TORSO, BOOTS, HANDS = range(5)  # the mesh's groups
INWARD, OUTWARD, MOST = 0.35, 0.8, 0.009  # how much of a dip and of a swell over the flat triangle stays, and its most in metres
CHEST, FOREARM, SHIN, SHOULDER = 1.6, 0.25, 0.35, 0.3  # how much of the swell these take
RING = 0.2  # of the chest's two highest points' height over those round them: how much these are raised


class Fine:
    """The finer mesh. grid: each console triangle's points; weights: their share of its three corners."""

    def __init__(self, console):
        places, normals, self.curve, self.swell = _corners(console)
        self.steps = [(i, j) for i in range(CUTS + 1) for j in range(CUTS + 1 - i)]
        self.weights = np.array([[CUTS - i - j, i, j] for i, j in self.steps]) / CUTS
        points, turned = self._lifted(console.faces, places, normals)
        self.grid = self._numbered(console)
        spots, size = self.grid.ravel(), self.grid.max() + 1
        self.places, self.normals, self.uv = np.zeros((size, 3)), np.zeros((size, 3)), np.zeros((size, 2))
        self.places[spots], self.normals[spots] = points.reshape(-1, 3), turned.reshape(-1, 3)
        by = np.broadcast_to(self.weights, (len(self.grid), *self.weights.shape)).reshape(-1, 3)
        self.uv[spots] = (console.uv[np.repeat(console.triangles, len(self.steps), 0)] * by[:, :, None]).sum(1)
        self._strips()

    def _lifted(self, f, places, normals):
        p1, p2, p3 = (places[f[:, k]] for k in range(3))
        n1, n2, n3 = (normals[f[:, k]] for k in range(3))
        c1, c2, c3 = (self.curve[f[:, k]][:, None] for k in range(3))

        def edge(a, b, n, c):
            return (2 * a + b - c * ((b - a) * n).sum(1, keepdims=True) * n) / 3

        def middle(a, b, na, nb):
            d = b - a
            return unit(na + nb - 2 * (d * (na + nb)).sum(1, keepdims=True) / ((d * d).sum(1, keepdims=True) + 1e-12) * d)
        b210, b120, b021 = edge(p1, p2, n1, c1), edge(p2, p1, n2, c2), edge(p2, p3, n2, c2)
        b012, b102, b201 = edge(p3, p2, n3, c3), edge(p3, p1, n3, c3), edge(p1, p3, n1, c1)
        rim = (b210 + b120 + b021 + b012 + b102 + b201) / 6
        b111 = rim + (rim - (p1 + p2 + p3) / 3) / 2
        n110, n011, n101 = middle(p1, p2, n1, n2), middle(p2, p3, n2, n3), middle(p3, p1, n3, n1)
        u, v, w = (self.weights[:, k][:, None, None] for k in range(3))
        points = (p1 * u**3 + p2 * v**3 + p3 * w**3 + 3 * b210 * u * u * v + 3 * b120 * u * v * v + 3 * b201 * u * u * w
                  + 3 * b021 * v * v * w + 3 * b102 * u * w * w + 3 * b012 * v * w * w + 6 * b111 * u * v * w)
        turned = unit(n1 * u * u + n2 * v * v + n3 * w * w + 2 * n110 * u * v + 2 * n011 * v * w + 2 * n101 * u * w)
        # the console's normals point into the body
        flat = p1 * u + p2 * v + p3 * w
        points = points + (1 - INWARD) * np.minimum(((points - flat) * -turned).sum(2, keepdims=True), 0) * turned
        out = np.maximum(((points - flat) * -turned).sum(2, keepdims=True), 0)
        most = (self.swell[f[:, 0]][:, None] * u + self.swell[f[:, 1]][:, None] * v + self.swell[f[:, 2]][:, None] * w) * MOST
        points = points + (out - most * np.tanh(OUTWARD * out / MOST)) * turned
        return points.transpose(1, 0, 2), turned.transpose(1, 0, 2)

    def _numbered(self, console):
        """A vertex for each point: the console's first, by their own numbers, then one for each spot of an edge between the same
        two of them, and those inside a triangle."""
        rows = []
        for fi, corners in enumerate(console.triangles):
            for weights in np.rint(self.weights * CUTS).astype(int):
                key = sorted((int(c), int(k)) for c, k in zip(corners, weights) if k)
                rows.append([x for pair in key + [(-1, 0)] * (3 - len(key)) for x in pair] + [fi if len(key) == 3 else -1])
        keys, back = np.unique(np.array(rows), axis=0, return_inverse=True)
        corner, count = keys[:, 2] < 0, len(console.places)
        assert set(keys[corner, 0]) == set(range(count))
        number = np.where(corner, keys[:, 0], 0)
        number[~corner] = count + np.arange((~corner).sum())
        return number[back.ravel()].reshape(len(console.triangles), -1)

    def _strips(self):
        at, tris, self.strips = {s: k for k, s in enumerate(self.steps)}, [], []
        for fi, grid in enumerate(self.grid):
            for i in range(CUTS):
                a = [int(grid[at[i, j]]) for j in range(CUTS + 1 - i)]
                b = [int(grid[at[i + 1, j]]) for j in range(CUTS - i)]
                row = []
                for j in range(CUTS - i):
                    row += [a[j], b[j]]
                    tris.append((a[j], b[j], a[j + 1]))
                    if j < CUTS - i - 1:
                        tris.append((a[j + 1], b[j], b[j + 1]))
                self.strips.append((fi, row + [a[-1]]))
        self.triangles, self.of = np.array(tris), np.repeat(np.arange(len(self.grid)), CUTS * CUTS)

    def drawn(self, instead):
        """The triangles and strips with some points drawn as others: (triangles, the console's triangle of each, strips)."""
        t, of = instead[self.triangles], self.of
        real = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])
        t, of = t[real], of[real]
        turned = np.array([np.roll(x, -int(np.argmin(x))) for x in t])
        once = np.sort(np.unique(turned, axis=0, return_index=True)[1])
        return t[once], of[once], [(fi, [int(instead[i]) for i in s]) for fi, s in self.strips]


def _corners(console):
    """The corners' places and normals, how far each one's edges are curved, and how much they swell."""
    from shares import mended
    flat, normals = console.mean(console.places), unit(console.mean(console.normals))
    x, y, z = flat.T
    across, f = np.abs(x), console.faces
    places, moved, edges = flat.copy(), np.zeros(console.count, bool), console.neighbours()
    for i in np.nonzero(console.in_group(TORSO) & (z > 0.15) & (y > 0.3) & (y < 0.37))[0]:
        ring = edges[edges[:, 0] == i, 1]
        places[ring] -= normals[ring] * abs(((flat[ring].mean(0) - flat[i]) * normals[i]).sum()) * RING
        moved[i] = moved[ring] = True
    turned = np.where(moved[:, None], unit(normals + console.normals_of(places) - console.normals_of(flat)), normals)

    # a triangle across a joint swells less, as it has to bend
    d = mended(console)[console.triangles]
    apart = np.max([0.5 * np.abs(d[:, a] - d[:, b]).sum(1) for a, b in ((0, 1), (1, 2), (2, 0))], 0)
    less = 1 - 0.7 * apart
    less[moved[f].all(1)] = 1
    joint = np.ones(console.count)
    for k in range(3):
        np.minimum.at(joint, f[:, k], less)
    swell = np.ones(console.count) * (1 - (1 - FOREARM) * ramp(0.38, 0.44, across) * (1 - ramp(0.66, 0.70, across)) * (y > 0.3))
    swell = swell * (1 - (1 - SHIN) * (1 - ramp(-0.56, -0.50, y)) * ramp(-0.93, -0.89, y) * (across < 0.3))
    swell[moved] = CHEST

    # edges that the console shades as sharp stay sharp on boots, hands and hair; the face isn't curved
    facing, sharp = unit(np.cross(flat[f[:, 1]] - flat[f[:, 0]], flat[f[:, 2]] - flat[f[:, 0]])), np.zeros(console.count)
    for k in range(3):
        np.maximum.at(sharp, f[:, k], np.degrees(np.arccos(np.clip((facing * normals[f[:, k]]).sum(1), -1, 1))))
    soft = console.in_group(LIMBS) | console.in_group(TORSO)
    boots, hands, head = console.in_group(BOOTS), console.in_group(HANDS) & ~soft, console.in_group(HEAD) & ~soft
    face = ramp(-0.03, 0.02, z) * ramp(0.495, 0.525, y) * (1 - ramp(0.675, 0.705, y))
    curve = np.ones(console.count)
    curve[boots] = (1 - ramp(36, 56, sharp))[boots]
    curve[hands] = (0.55 * (1 - ramp(50, 80, sharp)))[hands]
    curve[head] = ((1 - ramp(40, 65, sharp)) * (1 - face))[head]
    curve = curve * (1 - (1 - SHOULDER) * ramp(0.11, 0.14, across) * (1 - ramp(0.22, 0.32, across)) * ramp(0.37, 0.40, y))
    return places, turned, curve, swell * joint
