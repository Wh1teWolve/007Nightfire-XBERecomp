"""Where a player can walk, worked out from what is solid, and the lines round it."""
import collections
import heapq
import numpy as np

CELL = 0.2     # metres
HIGH = 0.1     # height of a layer
BESIDE = 6.0, 4.0, 2.5, 1.5  # what a cell at an edge costs on a way, and those next to it
STEP = 0.5     # what a player walks up
KNEE, HEAD = 0.55, 1.6
FLOOR = 0.7    # least upward part of a floor's normal


def samples(tris, spacing, thin=False):
    """Points all over the triangles, with the triangle of each, a part at a time. With thin, a narrow triangle gets rows
    along its longest side in place of as many points each way: an imported level has little else."""
    rounded = lambda n: np.where(n > 8, (np.ceil(n / 8) * 8).astype(int), n)
    sides = np.linalg.norm(tris - np.roll(tris, 1, 1), axis=2)  # each corner's to the one before it
    longest = sides.max(1)
    parts = rounded(np.maximum(np.ceil(longest / spacing), 1).astype(int))
    if thin:
        area = np.linalg.norm(np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]), axis=1)
        rows = rounded(np.maximum(np.ceil(area / np.maximum(longest, 1e-6) / spacing), 1).astype(int))
        few = 2 * rows < parts
        end = sides.argmax(1)
        turned = tris[np.arange(len(tris))[:, None], np.stack([end, end - 1, end - 2], 1)]  # the longest side's ends first
        for n, m in np.unique(np.stack([parts, rows], 1)[few], axis=0):
            u, v = np.meshgrid(np.arange(n + 1) / n, np.arange(m + 1) / m)
            u, v = u.ravel(), v.ravel()
            w = np.stack([(1 - u) * (1 - v), u * (1 - v), v], 1)
            which = np.nonzero(few & (parts == n) & (rows == m))[0]
            for some in np.array_split(which, max(1, len(which) * len(w) // 2000000)):
                yield np.einsum("kc,tcd->tkd", w, turned[some]).reshape(-1, 3).astype(np.float32), np.repeat(some, len(w))
        parts[few] = 0
    for n in np.unique(parts[parts > 0]):
        u, v = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        k = u + v <= n
        u, v = u[k] / n, v[k] / n
        w = np.stack([1 - u - v, u, v], 1)
        for some in np.array_split(np.nonzero(parts == n)[0], max(1, (parts == n).sum() * len(w) // 2000000)):
            yield np.einsum("kc,tcd->tkd", w, tris[some]).reshape(-1, 3).astype(np.float32), np.repeat(some, len(w))


class Ground:
    def __init__(self, tris, normals, seeds, everywhere=False, bounds=None):
        """It looks 20 metres round the places it is given, or at the whole level."""
        seeds = np.array(seeds)
        lo, hi = seeds.min(0) - [20, 4, 20], seeds.max(0) + [20, 8, 20]
        if everywhere:
            lo, hi = tris.min((0, 1)) - 1, np.minimum(tris.max((0, 1)), seeds.max(0) + 40) + 1
        if bounds is not None:
            lo, hi = np.maximum(lo, bounds[0]), np.minimum(hi, bounds[1])
        keep = ((tris.min(1) <= hi) & (tris.max(1) >= lo)).all(1)
        tris, normals = tris[keep], normals[keep]
        self.lo = np.maximum(tris.reshape(-1, 3).min(0), lo) - [CELL, 1, CELL]
        nx, ny, nz = ((np.minimum(tris.reshape(-1, 3).max(0), hi) - self.lo) / [CELL, HIGH, CELL]).astype(int) + [2, 25, 2]
        full = np.zeros((nx, nz, ny), bool)

        def highest(c, y):
            """Of each cell's layer."""
            order = np.lexsort((-y, c[:, 1], c[:, 2], c[:, 0]))
            c, y = c[order], y[order]
            first = np.r_[True, (c[1:] != c[:-1]).any(1)]
            return c[first], y[first]
        floors = [(np.empty((0, 3), np.int32), np.empty(0, np.float32))]  # where a floor is, and how high
        for pts, owner in samples(tris, CELL / 2, bounds is not None):
            keep = ((pts <= hi) & (pts >= lo)).all(1)
            pts, owner = pts[keep], owner[keep]
            cell = ((pts - self.lo) / [CELL, HIGH, CELL]).astype(np.int32)
            full[cell[:, 0], cell[:, 2], cell[:, 1]] = True
            up = normals[owner, 1] > FLOOR
            if up.any():
                floors.append(highest(cell[up], pts[up, 1]))
        c, y = highest(*(np.concatenate(x) for x in zip(*floors)))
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
        # In an imported level's stairs, which are loose treads over the floor, the way goes over the tread, not under it
        apart = 0.3 if bounds is None else KNEE + 0.01
        for i in order:
            x, l, z = c[i]
            have = self.floors[x, z]
            if have and have[-1] - y[i] < apart:
                continue
            have.append(float(y[i]))
        self.link(seeds, nx, nz)

    def at(self, p):
        x, _, z = ((np.asarray(p) - self.lo) / [CELL, HIGH, CELL]).astype(int)
        return int(x), int(z)

    def level(self, x, z, y, reach=STEP):
        """The floor of a cell that is a step from y, or None."""
        best = min(self.floors.get((x, z), ()), key=lambda f: abs(f - y), default=None)
        return best if best is not None and abs(best - y) <= reach else None

    def link(self, seeds, nx, nz):
        """The cells that can be reached from the seeds, and of each the eight round it one can walk to and back from. All
        cells are gone over at once, as an imported level has close to a million."""
        cells = [(x, z, y) for (x, z), have in self.floors.items() for y in have]
        number = {c: i for i, c in enumerate(cells)}
        x, z = np.array([c[0] for c in cells], int), np.array([c[1] for c in cells], int)
        y = np.array([c[2] for c in cells] + [np.inf])  # the last is none
        count, first = np.zeros((nx + 2, nz + 2), np.int32), np.zeros((nx + 2, nz + 2), np.int32)
        starts = np.nonzero(np.r_[True, (np.diff(x) != 0) | (np.diff(z) != 0)])[0] if len(cells) else np.empty(0, int)
        count[x[starts], z[starts]] = np.diff(np.r_[starts, len(cells)])
        first[x[starts], z[starts]] = starts
        none = len(cells)

        def level(x, z, h):
            """Of each place the number of the floor that is a step from a height."""
            many, at = count[x, z], first[x, z]  # what is a cell before the first is in the empty last
            best, off = np.full(len(x), none, np.int32), np.full(len(x), np.inf)
            for k in range(int(many.max(initial=0))):
                have = np.nonzero(many > k)[0]
                d = np.abs(y[at[have] + k] - h[have])
                nearer = (d < off[have]) & (d <= STEP)
                best[have[nearer]], off[have[nearer]] = at[have[nearer]] + k, d[nearer]
            return best

        sides = ((1, 0), (-1, 0), (0, 1), (0, -1))
        side = np.stack([level(x + dx, z + dz, y[:-1]) for dx, dz in sides], 1)
        seen = np.zeros(none + 1, bool)
        for p in seeds:
            i, j = self.at(p)
            for dx, dz in ((0, 0), *sides, (2, 0), (-2, 0), (0, 2), (0, -2)):
                f = self.level(i + dx, j + dz, p[1], 0.6)
                if f is not None:
                    seen[number[i + dx, j + dz, f]] = True
                    break
        todo = np.nonzero(seen)[0]
        while len(todo):
            todo = np.unique(side[todo])
            todo = todo[(todo != none) & ~seen[todo]]
            seen[todo] = True
        some = np.nonzero(seen)[0]
        near = np.full((none + 1, 8), none, np.int32)
        for k in range(4):  # also the way back must lead here
            f = side[some, k]
            back = np.nonzero(seen[f])[0]
            back = back[level(x[some[back]], z[some[back]], y[f[back]]) == some[back]]
            near[some[back], k] = f[back]
        for k, (a, b) in enumerate(((0, 2), (0, 3), (1, 2), (1, 3)), 4):
            on = some[(near[some, a] != none) & (near[some, b] != none)]
            i, j = x[on] + sides[a][0], z[on] + sides[b][1]
            f = level(i, j, y[near[on, a]])
            good = (f != none) & (f == level(i, j, y[near[on, b]])) & seen[f] & (np.abs(y[f] - y[on]) <= STEP)
            near[on[good], k] = f[good]
        costs = np.ones(none)
        edge = seen[:-1] & (near[:-1] == none).any(1)
        done = edge.copy()
        costs[edge] = BESIDE[0]
        for cost in BESIDE[1:]:
            more = np.zeros(none + 1, bool)
            more[near[:-1][edge]] = True
            edge = more[:-1] & ~done
            done |= edge
            costs[edge] = cost
        new = np.full(none + 1, -1, np.int32)
        new[some] = np.arange(len(some))
        self.cells = [cells[i] for i in some]
        self.number = {c: i for i, c in enumerate(self.cells)}
        self.reached = self.number.keys()
        self.around = new[near[some]]  # -1 is none; the first four are the straight ones
        self.costs = costs[some].tolist()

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
        around, found, parts = self.around.tolist(), [-1] * len(self.cells), []
        for s in range(len(found)):
            if found[s] >= 0:
                continue
            found[s], todo, size = len(parts), [s], 0
            while todo:
                size += 1
                for n in around[todo.pop()]:
                    if n >= 0 and found[n] < 0:
                        found[n] = len(parts)
                        todo.append(n)
            parts.append(size)
        order = {i: k for k, i in enumerate(sorted(range(len(parts)), key=lambda i: -parts[i]))}
        return {c: order[i] for c, i in zip(self.cells, found)}

    def tight(self, c):
        """What a cell costs: more near a wall or a ledge, where a computer player catches on the corners."""
        i = self.number.get(c)
        return 1.0 if i is None else self.costs[i]

    def route(self, a, ends, most):
        """The way from cell a to the nearest of the cells in ends, at most so many metres: cells, or None."""
        most /= CELL
        cells, costs = self.cells, self.costs
        ends = {self.number[c] for c in ends}
        a = self.number[a]
        goal = cells[next(iter(ends))] if len(ends) == 1 else None

        def distance(i):
            if goal is None:
                return 0.0
            x, z = abs(cells[i][0] - goal[0]), abs(cells[i][1] - goal[1])
            return max(x, z) + .414 * min(x, z)

        best, back, todo = {a: 0.0}, {a: None}, [(distance(a), 0.0, 0.0, a)]
        while todo:
            _, d, far, c = heapq.heappop(todo)
            if d > best[c]:
                continue
            if c in ends:
                way = []
                while c is not None:
                    way.append(cells[c])
                    c = back[c]
                return way[::-1]
            if far + distance(c) > most:
                continue
            for k, n in enumerate(self.around[c].tolist()):
                if n < 0:
                    continue
                w = 1.0 if k < 4 else 1.414
                e = d + w * costs[n]
                if e < best.get(n, 1e9):
                    best[n], back[n] = e, c
                    heapq.heappush(todo, (e + distance(n), e, far + w, n))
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
