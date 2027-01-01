"""Which bones each point goes with. The console's own shares, spread evenly over the new points, but for a few of its slips and
the waist and knees, which it bends within a few centimetres."""
import numpy as np

from surface import ramp

PELVIS, BELLY, RIBS, CHEST = 3, 30, 33, 48  # bones as the vertices store them
KNEE = (-0.445, -0.525)  # where thigh turns into shin


def most(shares, points):
    """The bone that most of these points go with."""
    assert points.any()
    return int(np.bincount(shares[points].argmax(1)).argmax())


def mended(console):
    """The console's shares without its slips."""
    s, (x, y, z) = console.shares.copy(), console.places.T

    def near(a, b, c=None):
        return (np.abs(x - a) < 0.003) & (np.abs(y - b) < 0.003) & (c is None or np.abs(z - c) < 0.003)
    # a point of each forearm hangs half on the hand, and stands out as a spike when that turns
    for side in (1, -1):
        out = x * side
        hand = most(console.shares, (out > 0.655) & (out < 0.668) & (y > 0.3))
        forearm = most(console.shares, (out > 0.52) & (out < 0.53) & (y > 0.3))
        point = (np.abs(out - 0.439) < 0.004) & (np.abs(y - 0.414) < 0.004) & (s[:, hand] > 0.2)
        assert point.any()
        upper = most(s, (out > 0.3) & (out < 0.32) & (y > 0.3))
        s[point] = 0
        s[point, forearm], s[point, upper] = 0.75, 0.25
    # one at the front of her left shoulder hangs on the right collarbone; its mirror goes with the upper arm
    point, arm = near(0.157, 0.425, 0.047), most(s, near(0.204, 0.421, 0.038))
    assert point.any()
    s[point] = 0
    s[point, arm] = 1
    # the chest goes with the ribs, not the stomach: its lower edge as its front, the line under it mostly
    chest = most(s, (np.abs(np.abs(x) - 0.080) < 0.003) & (np.abs(y - 0.333) < 0.003) & (z > 0.15))
    low = (z > 0.09) & (y > 0.26) & (y < 0.29) & (np.abs(x) < 0.105) & (s[:, chest] > 0.5)
    assert low.sum() >= 5
    s[low] = 0
    s[low, chest] = 1
    line = (z > 0.08) & (y > 0.185) & (y < 0.2) & (np.abs(x) < 0.08)
    waist = most(s, line)
    ribs = [b for b in np.nonzero(s[line].sum(0))[0] if b != waist][0]
    s[line] = 0
    s[line, waist], s[line, ribs] = 0.35, 1 - 0.35
    return s


def spread(console, fine, places):
    corners = mended(console)[console.triangles]
    shares = np.zeros((len(places), 256))
    shares[fine.grid.ravel()] = np.einsum("qk,fkb->fqb", fine.weights, corners).reshape(-1, 256)
    return _knees(console, places, _waist(places, shares))


def _waist(places, shares):
    """A place along the spine for each point, pelvis 0, belly 1, ribs 2, which climbs evenly from the hips to the ribs. It starts
    lower in front than at the back, as the shorts' waistline does."""
    s, (x, y, z) = shares.copy(), places.T
    trunk = s[:, (PELVIS, BELLY, RIBS)].sum(1) + s[:, CHEST]
    mine = (trunk > 0.9999) & (y > 0.065 - 0.05) & (y < 0.262) & (np.abs(x) < 0.2)
    was = s[:, BELLY] + 2 * (s[:, RIBS] + s[:, CHEST])
    keep = ramp(0.215, 0.262, y)
    spine = 2 * np.clip((y - 0.065 - -0.5 * z) / (0.28 - 0.065), 0, 1) * (1 - keep) + was * keep
    mine &= ~((s[:, CHEST] > 0) & (spine > 1.999))  # wholly the ribs': it keeps its share of the chest's
    spine = spine[mine]
    s[mine] = 0
    s[mine, PELVIS], s[mine, RIBS] = np.clip(1 - spine, 0, 1), np.clip(spine - 1, 0, 1)
    s[mine, BELLY] = 1 - s[mine, PELVIS] - s[mine, RIBS]
    return s


def _knees(console, places, shares):
    """Thigh and shin are two straight parts: the bend is short, shorter still in front, at the kneecap."""
    s, (x, y, z), (cx, cy, _) = shares.copy(), places.T, console.places.T
    top, end = KNEE
    for side in (1, -1):
        leg = (cx * side > 0) & (np.abs(cx) < 0.3)
        thigh = most(console.shares, leg & (cy > -0.27) & (cy < -0.25))
        shin = most(console.shares, leg & (cy > -0.70) & (cy < -0.66))
        mine = (x * side > 0) & (np.abs(x) < 0.3) & (y < -0.36) & (y > -0.70)
        half = (top - end) / 2 * (1 - 0.45 * ramp(0.0, 0.05, z[mine]))
        turned = ramp(0, 1, ((top + end) / 2 + half - y[mine]) / (2 * half))
        s[mine] = 0
        s[mine, thigh], s[mine, shin] = 1 - turned, turned
    return s


def stored(shares):
    """A vertex's word: two bones and the first's share. Where three meet, the third's share is taken off all of them, so that the
    second fades out as it nears the third instead of jumping from point to point."""
    s = np.clip(shares - np.sort(shares, 1)[:, -3:-2], 0, None)
    s = s / s.sum(1, keepdims=True)
    two, rows = np.argsort(-s, 1, kind="stable")[:, :2], np.arange(len(s))
    a, b = s[rows, two[:, 0]], s[rows, two[:, 1]]
    second = np.where(b < 1e-6, two[:, 0], two[:, 1])
    return two[:, 0].astype(np.uint32) | second.astype(np.uint32) << 8 | np.rint(a / (a + b) * 65535).astype(np.uint32) << 16
