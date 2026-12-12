"""Routes for the computer's players on Ravine, a map of the game's own that has none: maps/ravine.nav.

    python tools/pc_maps/ravine.py PACKAGE ravine.nav

PACKAGE is the level's file as the game unpacks it, the one whose last entry is the map 0100016e.
"""
import collections
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ground
import xboxmap as xb

MAP = b"0100016e"
ROOM, STILL, START, PICKUP, ITEM = 0xc047, 0x8019, 0x25, 0xf0, 0x26
APART = 3.6   # metres between route points where there is room
REACH = 6.5   # and to what each is joined to
STEP = 4.0


def last_map(b):
    head, count = struct.unpack_from("<II", b)
    at = head + 0x20
    for i in range(count):
        size, = struct.unpack_from("<I", b, 0x20 + 14 * i)
        if i == count - 1:
            assert b[0x25 + 14 * i:0x2d + 14 * i] == MAP, "not Ravine"
            return b[at:at + size]
        at += size


def solid(m, o):
    """A collision chunk's triangles and their normals."""
    _, nodes, count, blocks = struct.unpack_from("<I3H", m, o + 4)
    p = o + 0x20
    data = np.frombuffer(m, "<i2", blocks * 32, p)
    t = p + blocks * 64
    rows = np.frombuffer(m, "<u2", count * 4, t + 48 * nodes).reshape(-1, 4)
    tris, normals = [], []
    for a in range(t, t + 48 * nodes, 48):
        left, first = struct.unpack_from("<2h", m, a + 12)
        end, block = struct.unpack_from("<hH", m, a + 28)
        *centre, scale = struct.unpack_from("<4f", m, a + 32)
        if left >= 0:
            continue
        b = data[block * 32:]
        for q in rows[first:end]:
            tris.append([b[j:j + 3] * scale + centre for j in q[:3]])
            normals.append(b[q[3]:q[3] + 3] * xb.PLANE)
    return np.array(tris), np.array(normals)


def main(package, out):
    m = last_map(open(package, "rb").read())
    solids, things, model = collections.defaultdict(list), [], 0
    for o, kind, size in xb.walk(m):
        if kind == 0x2e:
            solids[model].append(solid(m, o))
        elif kind == 0x0d:  # a model's solids come before it
            model += 1
        elif kind == 0x1a:
            p = o + 4
            while p + 76 <= o + size:
                which, what = struct.unpack_from("<H6xI", m, p)
                things.append((which, what, np.array(struct.unpack_from("<3f", m, p + 12))))
                p += 76 + 8 * struct.unpack_from("<I", m, p + 72)[0]
    tris, normals = [], []
    for which, what, at in things:
        if what in (ROOM, STILL):
            for t, n in solids.get(which, ()):
                tris.append(t + at)
                normals.append(n)
    places = lambda kind: [p for _, what, p in things if what == kind]
    starts = [p - [0, 1, 0] for p in places(START)]
    g = ground.Ground(np.concatenate(tris), np.concatenate(normals), starts + places(PICKUP))
    part = g.regions()
    inside = lambda p, reach: (c := g.near(p, reach)) is not None and part[c] == 0 and c
    wanted = [c for c in [inside(p, 0.6) for p in starts] + [inside(p, 1.2) for p in places(PICKUP) + places(ITEM)] if c]
    print(len([1 for p in starts if inside(p, 0.6)]), "of", len(starts), "starts have a way to everywhere")

    # open ground first, then what is left of the narrow places
    cells = sorted((c for c in part if part[c] == 0), key=lambda c: (g.tight(c), c))
    marks, held = [], collections.defaultdict(list)

    def free(p, apart):
        k = np.floor(p / APART).astype(int)
        return all(np.linalg.norm(p - q) >= apart for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1)
                   for q in held.get((k[0] + x, k[1] + y, k[2] + z), ()))

    for c, apart in [(c, 1.0) for c in wanted] + [(c, APART) for c in cells]:
        p = g.middle(c)
        if free(p, apart):
            marks.append(c)
            held[tuple(np.floor(p / APART).astype(int))].append(p)

    points, number, links = [], {}, set()

    def join(way):
        ids = []
        for c in g.corners(way, STEP):
            if c not in number:
                number[c] = len(points)
                points.append(g.middle(c) + [0, 0.08, 0])
            ids.append(number[c])
        links.update((min(i, j), max(i, j)) for i, j in zip(ids, ids[1:]) if i != j)

    at = np.array([g.middle(c) for c in marks])
    for i, c in enumerate(marks):
        far = np.linalg.norm(at - at[i], axis=1)
        for j in np.argsort(far)[1:7]:
            if j > i and far[j] < REACH or far[j] < REACH and i not in np.argsort(np.linalg.norm(at - at[j], axis=1))[1:7]:
                way = g.route(c, {marks[j]}, far[j] * 1.4 + 0.5)
                if way:
                    join(way)
    for c in marks:  # what is still apart
        group = collections.defaultdict(set)
        for i, j in links:
            group[i].add(j)
            group[j].add(i)
        seen, todo = {number.get(c)}, [number.get(c)]
        while todo:
            new = group[todo.pop()] - seen
            seen |= new
            todo += new
        rest = {n for n, i in number.items() if i not in seen}
        if rest:
            way = g.route(c, rest, 1000)
            if way:
                join(way)
    links = sorted(links)
    corners, walls = g.outline()
    print(len(points), "route points,", len(links), "links,", len(corners), "corners,", len(walls), "lines round it")
    chunk = xb.paths(points, links, corners, walls)
    pad = -len(chunk) % 64  # what follows keeps its place in memory
    chunk = xb.chunk(0x05, chunk[4:] + b"\xff" * pad)
    open(out, "wb").write(struct.pack("<4s3I", b"NFRV", 1, len(m), len(chunk)) + chunk)
    return g, part, points, links, corners, walls


if __name__ == "__main__":
    main(*sys.argv[1:])
