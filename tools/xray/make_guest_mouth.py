"""Gives the PC version's guest at The Exchange's party (src/game/xray.cpp) the speech of the woman she stands in for.

    python tools/xray/make_guest_mouth.py LEVEL OFFSET BODY

LEVEL is the console's party level as it lies in memory and OFFSET where that woman's mesh is in it, BODY the guest's
file (xray\\partygirl02.pc.xrm). It writes src/game/guest_mouth.h: for each vertex of the guest's face the triangle of the
console's it lies by, once nose, lips and chin of the two are at the same heights. The faces' shapes themselves
stay on the player's disc.
"""
import heapq
import os
import struct
import sys

import numpy as np

HEAD, VERTEX = 0x60, 32


def strips(indices, groups):
    out, p = [], 0
    for count in groups:
        s = indices[p:p + count + 2]
        p += count + 2
        for i in range(len(s) - 2):
            a, b, c = s[i:i + 3]
            if a != b and b != c and a != c:
                out.append((a, b, c) if i % 2 == 0 else (b, a, c))
    return np.array(out)


def read(b, only=None):
    vertices, indices, groups = struct.unpack_from("<3I", b, 8)
    p = np.frombuffer(b, "<f4", vertices * 8, HEAD).reshape(vertices, 8)[:, :3].astype(float)
    # the lists that follow lie a few bytes on, the more or less as the level was loaded
    for at in range(HEAD + vertices * VERTEX, HEAD + vertices * VERTEX + 8):
        i = np.frombuffer(b, "<u2", indices, at).astype(int)
        for table in range(at + indices * 2, at + indices * 2 + 8):
            counts = [struct.unpack_from("<I", b, table + k * 12 + 4)[0] for k in range(groups)]
            if i.max() < vertices and sum(c + 2 for c in counts) == indices:
                return p, strips(i, counts[:only]), struct.unpack_from("<2I", b, 0x24)
    raise ValueError("not a mesh")


def outline(p, t):
    """Of the face where x is 0: how far ahead it is at each height."""
    ys = np.arange(.44, .70, .001)
    z = np.full(len(ys), -1e9)
    for q in p[t]:
        if q[:, 0].min() > 0 or q[:, 0].max() < 0 or q[:, 1].max() < .44:
            continue
        s = []
        for a, b in zip(q, np.roll(q, -1, 0)):
            if a[0] == 0 and b[0] == 0:
                s += [a, b]
            elif a[0] * b[0] <= 0 and a[0] != b[0]:
                s.append(a + (b - a) * (a[0] / (a[0] - b[0])))
        if len(s) < 2:
            continue
        a, b = min(s, key=lambda v: v[1]), max(s, key=lambda v: v[1])
        k = (ys >= a[1]) & (ys <= b[1])
        z[k] = np.maximum(z[k], a[2] + (b[2] - a[2]) * (ys[k] - a[1]) / max(b[1] - a[1], 1e-9))
    return ys, z


def marks(p, t):
    """Heights of the nose's tip, the crease of the lips and the chin, and how far ahead they are."""
    y, z = outline(p, t)
    nose = best = max((k for k in range(2, len(y) - 2) if z[k] > -1 and .55 < y[k] < .63), key=lambda k: z[k])
    turns, back = [], True
    for k in range(nose, 0, -1):
        if z[k] < -1 or len(turns) == 4:
            break
        if (z[k] < z[best]) == back and z[k] != z[best]:
            best = k
        elif abs(z[k] - z[best]) > .0009:
            turns.append(best)
            best, back = k, not back
    crease = turns[2]
    chin = next(k for k in range(crease, 0, -1) if z[k - 1] < z[k] - .012)
    return y[[nose, crease, chin]], z[[nose, crease, chin]]


def sides(p, t, m):
    """Over 0 for what is nearer to the nose along the skin, under it for the chin's: the lips part between them."""
    _, w = np.unique((p * 20000).round().astype(int), axis=0, return_inverse=True)
    w = w.ravel()
    n = w.max() + 1
    pos = np.zeros((n, 3))
    pos[w] = p
    by = [set() for _ in range(n)]
    for a, b, c in w[t]:
        by[a] |= {b, c}
        by[b] |= {a, c}
        by[c] |= {a, b}

    def way(y):
        k = np.argmin(np.where([len(x) > 0 for x in by], (pos[:, 1] - y) ** 2 + pos[:, 0] ** 2 + (pos[:, 2] - pos[:, 2].max()) ** 2 * .3, 9))
        d = np.full(n, 9.)
        d[k] = 0
        h = [(0., k)]
        while h:
            e, i = heapq.heappop(h)
            if e > d[i]:
                continue
            for j in by[i]:
                f = e + np.linalg.norm(pos[i] - pos[j])
                if f < d[j]:
                    d[j] = f
                    heapq.heappush(h, (f, j))
        return d
    return (way(m[2]) / (m[1] - m[2]) - way(m[0]) / (m[0] - m[1]))[w]


def nearest(p, tri):
    """The point of each triangle nearest to p: how far off, squared, and what it has of the second and third corners."""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    dot = lambda u, v: (u * v).sum(-1)
    best = np.full(len(a), 9.)
    v, w = np.zeros(len(a)), np.zeros(len(a))

    def take(nv, nw, ok):
        q = a + (b - a) * nv[:, None] + (c - a) * nw[:, None]
        d = np.where(ok, dot(q - p, q - p), 9.)
        k = d < best
        best[k], v[k], w[k] = d[k], nv[k], nw[k]
    ab, ac, ap = b - a, c - a, p - a
    aa, bb, cc, ga, gb = dot(ab, ab), dot(ab, ac), dot(ac, ac), dot(ab, ap), dot(ac, ap)
    det = np.maximum(aa * cc - bb * bb, 1e-18)
    nv, nw = (cc * ga - bb * gb) / det, (aa * gb - bb * ga) / det
    take(nv, nw, (nv >= 0) & (nw >= 0) & (nv + nw <= 1))
    all_ = np.ones(len(a), bool)
    s = np.clip(ga / np.maximum(aa, 1e-12), 0, 1)
    take(s, s * 0, all_)
    s = np.clip(gb / np.maximum(cc, 1e-12), 0, 1)
    take(s * 0, s, all_)
    s = np.clip(dot(c - b, p - b) / np.maximum(dot(c - b, c - b), 1e-12), 0, 1)
    take(1 - s, s, all_)
    return best, v, w


def table(p, tp, shaped, q, tq):
    m, mz = marks(p, tp)
    n, nz = marks(q, tq)
    print("nose, lips and chin:", m.round(3), n.round(3))
    y = np.where(q[:, 1] > n[0], m[0] + q[:, 1] - n[0], np.where(q[:, 1] < n[2], m[2] + q[:, 1] - n[2], np.interp(q[:, 1], n[::-1], m[::-1])))
    x = np.c_[q[:, 0], y, q[:, 2] + np.interp(q[:, 1], n[::-1], (mz - nz)[::-1])]
    side, other = sides(q, tq, n), sides(p, tp, m)[tp].mean(1) > 0
    rows = []
    for h in np.flatnonzero((q[:, 1] > n[2] - .02) & (q[:, 1] < n[0] + .004) & (np.abs(q[:, 0]) < .09)):
        d, v, w = nearest(x[h], p[tp])
        if n[2] < q[h, 1] < n[0]:
            d = np.where(other == (side[h] > 0), d, 1.)
        k = d.argmin()
        part = np.clip(1 - (np.sqrt(d[k]) - .008) / .02, 0, 1) * np.clip((n[0] + .004 - q[h, 1]) / .012, 0, 1)
        share = part * np.array([1 - v[k] - w[k], v[k], w[k]]) * (tp[k] < shaped)
        share = (share * 1000).round().astype(int)
        if share.any():
            rows.append((h, *np.where(share, tp[k], 0), *share))
    return rows


def main():
    level = open(sys.argv[1], "rb").read()[int(sys.argv[2], 0):]
    body = open(sys.argv[3], "rb").read()[24:]
    p, tp, (_, shaped) = read(level, 4)
    q, tq, _ = read(body)
    rows = table(p, tp, shaped, q, tq)
    sums = q[[r[0] for r in rows]].sum(0)
    out = os.path.join(os.path.dirname(__file__), "..", "..", "src", "game", "guest_mouth.h")
    with open(out, "w", newline="\n") as f:
        f.write("#pragma once\n#include <cstdint>\n\n// Made by tools/xray/make_guest_mouth.py: how the face of the PC version's guest at the party follows the shapes of\n"
                "// the console's woman there. A vertex of hers, three of the other's and a thousandth part of each one's way.\nnamespace guest_mouth {\n\n"
                f"constexpr uint32_t kVertices = {len(q)}, kShaped = {shaped};  // hers, and the other's that have shapes\n"
                f"constexpr float kSum[3] = {{{sums[0]:.4f}f, {sums[1]:.4f}f, {sums[2]:.4f}f}};  // of the places of those below, to know her by\n"
                "struct Follows {\n    uint16_t vertex, of[3], part[3];\n} constexpr kFollows[] = {\n")
        for i in range(0, len(rows), 4):
            f.write("    " + " ".join("{%d, {%d, %d, %d}, {%d, %d, %d}}," % r for r in rows[i:i + 4]) + "\n")
        f.write("};\n\n}  // namespace guest_mouth\n")
    print(len(rows), "vertices")
    return rows


if __name__ == "__main__":
    main()
