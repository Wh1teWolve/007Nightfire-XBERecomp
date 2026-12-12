"""Where a player can walk, worked out from what is solid, and the lines round it."""
import collections
import heapq
import numpy as np

CELL = 0.2     # metres
HIGH = 0.1     # height of a layer
BESIDE = 6.0, 4.0, 2.5, 1.5  # what a cell at an edge costs on a way, and those next to it
STEP = 0.5     # what a player walks up
JUMP = 0.75    # and what one jumps up: the game's jump rises 0.78
KNEE, HEAD = 0.55, 1.6
FLOOR = 0.7    # least upward part of a floor's normal


def samples(tris, spacing):
    """Points all over the triangles, with the triangle of each, a part at a time."""
    longest = np.linalg.norm(tris - np.roll(tris, 1, 1), axis=2).max(1)
    parts = np.maximum(np.ceil(longest / spacing), 1).astype(int)
    parts = np.where(parts > 8, (np.ceil(parts / 8) * 8).astype(int), parts)
    for n in np.unique(parts):
        u, v = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        k = u + v <= n
        u, v = u[k] / n, v[k] / n
        w = np.stack([1 - u - v, u, v], 1)
        for some in np.array_split(np.nonzero(parts == n)[0], max(1, (parts == n).sum() * len(w) // 2000000)):
            yield np.einsum("kc,tcd->tkd", w, tris[some]).reshape(-1, 3).astype(np.float32), np.repeat(some, len(w))


class Ground:
    def __init__(self, tris, normals, seeds):
        seeds = np.array(seeds)
        lo, hi = seeds.min(0) - [20, 4, 20], seeds.max(0) + [20, 8, 20]
        keep = ((tris.min(1) <= hi) & (tris.max(1) >= lo)).all(1)
        tris, normals = tris[keep], normals[keep]
        self.lo = np.maximum(tris.reshape(-1, 3).min(0), lo) - [CELL, 1, CELL]
        nx, ny, nz = ((np.minimum(tris.reshape(-1, 3).max(0), hi) - self.lo) / [CELL, HIGH, CELL]).astype(int) + [2, 25, 2]
        full = np.zeros((nx, nz, ny), bool)
        c, y = np.empty((0, 3), np.int32), np.empty(0, np.float32)  # where a floor is, and how high
        for pts, owner in samples(tris, CELL / 2):
            keep = ((pts <= hi) & (pts >= lo)).all(1)
            pts, owner = pts[keep], owner[keep]
            cell = ((pts - self.lo) / [CELL, HIGH, CELL]).astype(np.int32)
            full[cell[:, 0], cell[:, 2], cell[:, 1]] = True
            up = normals[owner, 1] > FLOOR
            c, y = np.concatenate([c, cell[up]]), np.concatenate([y, pts[up, 1]])
            if len(c):  # the highest of each cell's layer
                order = np.lexsort((-y, c[:, 1], c[:, 2], c[:, 0]))
                c, y = c[order], y[order]
                first = np.r_[True, (c[1:] != c[:-1]).any(1)]
                c, y = c[first], y[first]
        # a cell's width from a wall is too near
        near = full.copy()
        near[1:] |= full[:-1]
        near[:-1] |= full[1:]
        near[:, 1:] |= full[:, :-1]
        near[:, :-1] |= full[:, 1:]
        a, b = int(round(KNEE / HIGH)), int(round(HEAD / HIGH))
        # what has room over it
        room = np.zeros((nx, nz, ny + b + 1), np.int16)
        np.cumsum(near, 2, out=room[..., 1:ny + 1], dtype=np.int16)
        room[..., ny + 1:] = room[..., ny:ny + 1]
        free = room[c[:, 0], c[:, 2], c[:, 1] + b] == room[c[:, 0], c[:, 2], c[:, 1] + a]
        c, y = c[free], y[free]
        order = np.lexsort((-y, c[:, 2], c[:, 0]))
        self.floors = collections.defaultdict(list)  # (x, z): heights a player can stand at
        for i in order:
            x, l, z = c[i]
            have = self.floors[x, z]
            if have and have[-1] - y[i] < 0.3:
                continue
            have.append(float(y[i]))
        self.reached = self.fill(seeds)
        self.costs = {}

    def at(self, p):
        x, _, z = ((np.asarray(p) - self.lo) / [CELL, HIGH, CELL]).astype(int)
        return int(x), int(z)

    def level(self, x, z, y, reach=STEP):
        """The floor of a cell that is a step from y, or None."""
        best = min(self.floors.get((x, z), ()), key=lambda f: abs(f - y), default=None)
        return best if best is not None and abs(best - y) <= reach else None

    def fill(self, seeds):
        todo, seen = [], set()
        for p in seeds:
            x, z = self.at(p)
            for dx, dz in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0), (0, 2), (0, -2)):
                y = self.level(x + dx, z + dz, p[1], 0.6)
                if y is not None:
                    todo.append((x + dx, z + dz, y))
                    break
        seen.update(todo)
        while todo:
            x, z, y = todo.pop()
            for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                f = self.level(x + dx, z + dz, y)
                if f is not None and (x + dx, z + dz, f) not in seen:
                    seen.add((x + dx, z + dz, f))
                    todo.append((x + dx, z + dz, f))
        return seen

    def clear(self, a, b):
        """A player can walk straight from a to b."""
        n = int(np.linalg.norm(np.subtract(b, a)[[0, 2]]) / (CELL / 2)) + 1
        y = a[1]
        for i in range(n + 1):
            f = self.level(*self.at(a + (b - a) * i / n), y, 0.6)
            if f is None:
                return False
            y = f
        return abs(y - b[1]) < 0.6

    def got_to(self, begins, ladders):
        """Every cell a player gets to from these, walking, jumping, falling and on ladders (boxes)."""
        climbs = []
        for lo, hi in ladders:
            (x0, z0), (x1, z1) = self.at(lo - 1), self.at(hi + 1)
            climbs.append({(x, z, f) for x in range(x0, x1 + 1) for z in range(z0, z1 + 1) for f in self.floors.get((x, z), ()) if lo[1] - 1.5 <= f <= hi[1] + 1})
        seen = set(begins)
        todo, sides = list(seen), [(i, j) for i in range(-2, 3) for j in range(-2, 3)]
        while todo:
            x, z, y = c = todo.pop()
            for i, j in sides:
                for f in self.floors.get((x + i, z + j), ()):
                    if f - y <= JUMP and (n := (x + i, z + j, f)) not in seen:
                        seen.add(n)
                        todo.append(n)
            for climb in climbs:
                if c in climb:
                    todo += climb - seen
                    seen |= climb
                    climb.clear()
        return seen

    def near(self, p, reach=0.6):
        """The cell that can be reached next to a point: (x, z, height), or None."""
        x, z = self.at(p)
        for dx, dz in sorted(((i, j) for i in range(-2, 3) for j in range(-2, 3)), key=lambda d: d[0] ** 2 + d[1] ** 2):
            y = self.level(x + dx, z + dz, p[1], reach)
            if y is not None and (x + dx, z + dz, y) in self.reached:
                return x + dx, z + dz, y
        return None

    def middle(self, c):
        return np.array([self.lo[0] + (c[0] + 0.5) * CELL, c[2], self.lo[2] + (c[1] + 0.5) * CELL])

    def regions(self):
        """The parts one can walk all over, up and down: {cell: number}, 0 the largest."""
        found, parts = {}, []
        for s in self.reached:
            if s in found:
                continue
            found[s] = len(parts)
            todo, size = [s], 0
            while todo:
                c = todo.pop()
                size += 1
                for n, _ in self.next_to(c):
                    if n not in found:
                        found[n] = len(parts)
                        todo.append(n)
            parts.append(size)
        order = {i: k for k, i in enumerate(sorted(range(len(parts)), key=lambda i: -parts[i]))}
        return {c: order[i] for c, i in found.items()}

    def next_to(self, c):
        x, z, y = c
        side = {}
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            f = self.level(x + dx, z + dz, y)
            if f is not None and (x + dx, z + dz, f) in self.reached and self.level(x, z, f) == y:
                side[dx, dz] = f
                yield (x + dx, z + dz, f), 1.0
        for dx, dz in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
            if (dx, 0) in side and (0, dz) in side:
                f = self.level(x + dx, z + dz, side[dx, 0])
                if f is not None and f == self.level(x + dx, z + dz, side[0, dz]) and abs(f - y) <= STEP and (x + dx, z + dz, f) in self.reached:
                    yield (x + dx, z + dz, f), 1.414

    def tight(self, c):
        """What a cell costs: more near a wall or a ledge, where a computer player catches on the corners."""
        if not self.costs:
            around = {c: [n for n, _ in self.next_to(c)] for c in self.reached}
            edge = [c for c, n in around.items() if len(n) < 8]
            self.costs = dict.fromkeys(edge, BESIDE[0])
            for cost in BESIDE[1:]:
                edge = [n for n in {n for c in edge for n in around[c]} if n not in self.costs]
                self.costs.update(dict.fromkeys(edge, cost))
        return self.costs.get(c, 1.0)

    def route(self, a, ends, most):
        """The way from cell a to the nearest of the cells in ends, at most so many metres: cells, or None."""
        most /= CELL
        best, back, todo = {a: 0.0}, {a: None}, [(0.0, 0.0, a)]
        while todo:
            d, far, c = heapq.heappop(todo)
            if d > best[c]:
                continue
            if c in ends:
                way = []
                while c is not None:
                    way.append(c)
                    c = back[c]
                return way[::-1]
            if far > most:
                continue
            for n, w in self.next_to(c):
                e = d + w * self.tight(n)
                if e < best.get(n, 1e9):
                    best[n], back[n] = e, c
                    heapq.heappush(todo, (e, far + w, n))
        return None

    def corners(self, way, longest):
        """Of a way's cells the few to walk straight between."""
        out, i = [way[0]], 0
        cost = lambda cells: sum(self.tight(c) for c in cells)
        while i < len(way) - 1:
            k = min(len(way) - 1, i + int(longest / CELL))
            while k > i + 1:
                a, b = self.middle(way[i]), self.middle(way[k])
                if np.linalg.norm(b - a) <= longest and self.clear(a, b) and self.clear(b, a):
                    n = k - i
                    line = [self.near(a + (b - a) * t / n) for t in range(n + 1)]
                    if None not in line and cost(line) <= cost(way[i:k + 1]) * 1.05 + 1:
                        break
                k -= 1
            i = k
            out.append(way[i])
        return out

    def outline(self, loose=0.2, least=1.5):
        """The lines round where a player can walk: (points, pairs of point numbers)."""
        corners = collections.defaultdict(list)  # (x, z): [height, sum, count, id]
        ids = []

        def corner(x, z, y):
            for c in corners[x, z]:
                if abs(c[0] - y) < STEP:
                    c[1] += y
                    c[2] += 1
                    return c[3]
            c = [y, y, 1, len(ids)]
            corners[x, z].append(c)
            ids.append((x, z, c))
            return c[3]

        links = collections.defaultdict(set)
        for x, z, y in self.reached:
            for dx, dz, a, b in ((1, 0, (1, 0), (1, 1)), (-1, 0, (0, 0), (0, 1)), (0, 1, (0, 1), (1, 1)), (0, -1, (0, 0), (1, 0))):
                f = self.level(x + dx, z + dz, y)
                if f is not None and (x + dx, z + dz, f) in self.reached:
                    continue
                i, j = corner(x + a[0], z + a[1], y), corner(x + b[0], z + b[1], y)
                links[i].add(j)
                links[j].add(i)
        where = np.array([[self.lo[0] + x * CELL, c[1] / c[2], self.lo[2] + z * CELL] for x, z, c in ids])
        points, lines, number = [], [], {}

        def keep(i):
            if i not in number:
                number[i] = len(points)
                points.append(where[i])
            return number[i]

        def simple(run):
            """The run without the points that are near the straight line."""
            a, b = where[run[0]], where[run[-1]]
            if len(run) < 3:
                return [run[0], run[-1]]
            d, p = b - a, where[run[1:-1]] - a
            t = np.clip(p @ d / max(d @ d, 1e-9), 0, 1)
            off = np.linalg.norm(p - t[:, None] * d, axis=1)
            k = int(off.argmax())
            if off[k] <= loose:
                return [run[0], run[-1]]
            return simple(run[:k + 2])[:-1] + simple(run[k + 1:])

        done = set()
        ends = [i for i in links if len(links[i]) != 2] + list(links)
        for i in ends:
            for j in list(links[i]):
                if (i, j) in done:
                    continue
                run = [i, j]
                done |= {(i, j), (j, i)}
                while len(links[run[-1]]) == 2 and run[-1] != i:
                    k = next(k for k in links[run[-1]] if k != run[-2])
                    if (run[-1], k) in done:
                        break
                    done |= {(run[-1], k), (k, run[-1])}
                    run.append(k)
                if run[0] == run[-1]:
                    if len(run) * CELL < least:
                        continue
                    h = len(run) // 2
                    s = simple(run[:h + 1])[:-1] + simple(run[h:])
                else:
                    s = simple(run)
                n = [keep(k) for k in s]
                lines += [(a, b) for a, b in zip(n, n[1:]) if a != b]
        return np.array(points), lines
