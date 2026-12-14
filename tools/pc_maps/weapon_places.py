"""Which weapon spots of the multiplayer maps one can walk to: src/game/weapon_places.h.

    python tools/pc_maps/weapon_places.py LEVELS MAPS ravine.nav > src/game/weapon_places.h

LEVELS is a folder with the console's levels as the game unpacks them (07000023.bin to 07000029.bin and 0700004b.bin),
MAPS the one with the converted maps. A spot counts when the computer players' routes pass by it, in the part of the map
the players start in: what takes a jump, a ladder or the grapple does not. Run again when a map is converted anew.
"""
import collections
import os
import struct
import sys

import numpy as np

CONSOLE = ["23", "24", "25", "26", "27", "28", "29", "4b"]
PC = "casino caviar romania power japan jungle tower office island maint austria knox".split()  # as in pc_maps.cpp
START, PICKUP = 0x25, 0xf0
FEW, WANTED = 11, 14  # a map with fewer spots to walk to gets some of ours, up to so many


def walk(m, o):
    while o + 4 <= len(m):
        head, = struct.unpack_from("<I", m, o)
        size = head & 0xffffff
        if not size:
            break
        yield o, head >> 24, size
        o += size


def things(m, start):
    for o, kind, size in walk(m, start):
        p = o + 4
        while kind == 0x1a and p + 76 <= o + size:
            n, = struct.unpack_from("<I", m, p + 72)
            yield (struct.unpack_from("<I", m, p + 8)[0] & 0xffff, np.array(struct.unpack_from("<3f", m, p + 12)),
                   dict(struct.unpack_from("<iI", m, p + 76 + 8 * i) for i in range(n)))
            p += 76 + 8 * n


def load(levels, maps, name):
    if name in PC:
        return open(os.path.join(maps, name + ".bin"), "rb").read()[16:], 4
    b = open(os.path.join(levels, "070000" + name + ".bin"), "rb").read()
    head, count = struct.unpack_from("<II", b)
    for at in (head, head + 0x20):
        for i in range(count):
            size, kind = struct.unpack_from("<IB", b, 0x20 + 14 * i)
            m = b[at:at + size]
            at += size
            for start in (0x24, 4) if kind == 1 else ():
                try:
                    if any(k == PICKUP for k, _, _ in things(m, start)):
                        return m, start
                except struct.error:
                    pass
    sys.exit("no map in " + name)


def nets(m, start, routes):
    """The routes and the lines round the floor: points and links of each."""
    raw = routes or next(m[o + 4:o + size] for o, kind, size in walk(m, start) if kind == 5)
    out, p = {}, 8
    for _ in range(struct.unpack_from("<I", raw, 4)[0]):
        flags, count, more = struct.unpack_from("<I32xII", raw, p + 0x80)
        node, link = (64, 16) if flags & 2 else (32, 20)
        p += 0x80 + 44 + more
        points = np.array([struct.unpack_from("<3f", raw, p + i * node + 16) for i in range(count)])
        p += count * node
        n, = struct.unpack_from("<I", raw, p)
        p += 4
        out["routes" if flags & 2 else "walls"] = points, [struct.unpack_from("<HH", raw, p + i * link + 8) for i in range(n)]
        p += n * link
    return out


def places(m, start, routes, aside):
    net = nets(m, start, routes)
    points, links = net["routes"]
    part = list(range(len(points)))

    def top(a):
        while part[a] != a:
            a = part[a]
        return a

    for a, b in links:
        part[top(a)] = top(b)
    part = np.array([top(i) for i in range(len(points))])
    starts = [p - [0, 1.1, 0] for k, p, _ in things(m, start) if k == START]
    begun = collections.Counter(part[np.linalg.norm(points - p, axis=1).argmin()] for p in starts)
    size = collections.Counter(part)
    home = [k for k, n in begun.items() if n >= max(3, len(starts) * 0.15) and size[k] * 8 > len(points)]
    used = np.isin(part, home)
    spots = []
    for kind, p, traits in things(m, start):
        if kind == PICKUP and 7 <= traits.get(0, 0) <= 11:
            d = p - points
            spots.append((p, bool((used & (np.hypot(d[:, 0], d[:, 2]) < aside) & (d[:, 1] > -1.2) & (d[:, 1] < 1.3)).any())))
    easy, more = sum(w for _, w in spots), []
    if easy < FEW:
        ends, lines = net["walls"]
        a, b = (np.array([ends[l[i]] for l in lines]) for i in (0, 1))

        def room(p):
            along, to = (b - a)[:, [0, 2]], (p - a)[:, [0, 2]]
            t = np.clip((to * along).sum(1) / np.maximum((along * along).sum(1), 1e-9), 0, 1)
            return np.hypot(*(to - along * t[:, None]).T)[np.abs(a[:, 1] - p[1]) < 2].min(initial=99)

        free, taken = [p for p, u in zip(points, used) if u and 0.7 < room(p) < 2.5], [p for p, _ in spots]
        while easy + len(more) < WANTED:
            p = max(free, key=lambda q: min(np.linalg.norm(q - t) for t in taken))
            more.append(p + [0, 0.02, 0])
            taken.append(p)
    return len(spots), sum(1 << i for i, (_, w) in enumerate(spots) if w), more


def main(levels, maps, ravine):
    print("""#pragma once
#include <array>
#include <cstdint>
#include <vector>

// The spots for a set's weapons in each multiplayer map, in the level's order: which of them one can walk to, a bit each,
// and where a map with too few has more for a set of six. Made by tools/pc_maps/weapon_places.py.
namespace game {

struct LevelPlaces {
    uint32_t level;  // or the number of a converted map (pc_maps.h)
    uint32_t count, walk;
    std::vector<std::array<float, 3>> more;
};

inline const LevelPlaces* PlacesOf(uint32_t level, uint32_t pc_map) {
    static const LevelPlaces all[] = {""")
    for name in CONSOLE + PC:
        routes = open(ravine, "rb").read()[20:] if name == "4b" else None
        count, easy, more = places(*load(levels, maps, name), routes, 3.0 if name in PC else 5.5)
        what = str(PC.index(name) + 1) if name in PC else "0x070000" + name.upper()
        spots = ", ".join("{%.2ff, %.2ff, %.2ff}" % tuple(p) for p in more)
        print(f"        {{{what}, {count}, {easy:#x}, {{{spots}}}}},{'  // ' + name if name in PC else ''}")
    print("""    };
    constexpr uint32_t kBorrowed = 0x07000026;  // the level a converted map takes the place of
    uint32_t wanted = level == kBorrowed && pc_map ? pc_map : level;
    for (const LevelPlaces& l : all)
        if (l.level == wanted) return &l;
    return nullptr;
}

}  // namespace game""")


if __name__ == "__main__":
    main(*sys.argv[1:])
