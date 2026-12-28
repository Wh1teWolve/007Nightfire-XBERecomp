"""The same consoles with about a quarter of the triangles, for where they are far away: kit.py's parts do with fewer sides,
and what is a pixel there is left out, while far.ON. To be imported before anything takes those parts out of kit."""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "control_room"))
import kit  # noqa: E402

ON = False


def n(near, far):
    return far if ON else near


class Body(kit.Body):
    """Plain metal lies on a face by where that is, so the near and the far one have the same grain there."""

    def lay(s, q, region, per):
        lo, hi = q.min(0), q.max(0)
        w, h = region[2] - region[0] - 4, region[3] - region[1] - 4
        k = min(per, w / max(hi[0] - lo[0], 1e-6), h / max(hi[1] - lo[1], 1e-6))
        size, m = (hi - lo) * k, (lo + hi) / 2
        t = .5 + .5 * np.sin([m[0] * 5.1 + m[1] * 2.3, m[1] * 6.7 - m[0] * 3.9])
        return (q - lo) * k + np.array([region[0] + 2 + t[0] * (w - size[0]), region[1] + 2 + t[1] * (h - size[1])])


_lathe, _slab, _rbox, _key, _screw, _vent = kit.lathe, kit.slab, kit.rbox, kit.key, kit.screw, kit.vent


def lathe(B, pl, c, profile, k, i=None, tint=1.0, fixed=None, start=0.0, box=None, tints=None):
    if ON:
        k = max(4, round(k * .5))
        if len(profile) > 2:    # its foot, its shoulder and its top
            j = max(range(1, len(profile)), key=lambda q: profile[q][0] + profile[q][1])
            last = len(profile) - 1
            keep = [0, last] if j == last or profile[j][0] < profile[last][0] * 1.15 else [0, j, last]
            tints = [tints[min(q, len(tints)) - 1] for q in keep[1:]] + [tints[-1]] if tints else None
            profile = [profile[q] for q in keep]
        if profile[0][0] < .010:     # no more than a dot
            r, h = profile[0][0], profile[-1][1]
            t = np.pi / 4 + np.arange(4) * np.pi / 2
            p = pl(np.c_[c[0] + r * np.cos(t), c[1] + r * np.sin(t)], h)
            return B.face(p, kit.plain(i) if box is None and i is not None else None, tint, fixed)
    _lathe(B, pl, c, profile, k, i, tint, fixed, start, box, tints)


def rbox(x0, y0, x1, y1, r=0.0, k=3):
    return _rbox(x0, y0, x1, y1, r, n(k, 1))


def slab(B, pl, poly, h, bevel=.004, z=0.0, tint=1.0, side=.8, uv=None, top=True, fixed=None):
    if not ON or h > .02:
        return _slab(B, pl, poly, h, bevel, z, tint, side, uv, top, fixed)
    a, c = pl(poly, z), pl(kit.inset(poly, bevel * .5), z + h)
    B.band(a, c, tint * (side + .97) / 2, uv)
    if top:
        B.face(c, uv, tint, fixed)
    return c


def key(B, pl, x, y, w, h, high, box, z=0.0, tint=1.0, fixed=None, lean=None):
    if not ON or high > .009:
        return _key(B, pl, x, y, w, h, high, box, z, tint, fixed, lean)
    r = x - w / 2, y - h / 2, x + w / 2, y + h / 2
    B.face(pl(_rbox(r[0] + .001, r[1] + .001, r[2] - .001, r[3] - .001), z + high), kit.picture(box, pl, r), tint, fixed)


def screw(B, pl, x, y, r=.006, z=0.0, tint=1.0):
    if not ON:
        _screw(B, pl, x, y, r, z, tint)


kit.lathe, kit.slab, kit.rbox, kit.key, kit.screw = lathe, slab, rbox, key, screw
