"""Countdown's third part: its control room, which is Phoenix Base's turned a quarter round with a few things moved, and the
two rooms under the shuttles, which are one room twice. All in the level's own place, from the parts of parts.py."""
import math

import numpy as np

import bake
import kit
import level
import parts
import plans

V = np.array
BLUE = V([40, 92, 170.])


class Of:
    """The level, as plans.py has Phoenix Base."""
    LEVEL, MEANS = level.load(level.COUNTDOWN)
    M = {m.name: m for m in LEVEL.meshes}
    T = LEVEL.tex


SHIP, CHAIRS, FIRST, SECOND = 'stealthship', 'Controlroom_chairs', 'Objects_blastroom', 'Objects_blastroom2'
# Phoenix Base's places in here
TURN, SHIFT = V([[0, 0, 1.], [0, 1, 0], [-1, 0, 0]]), V([-.599, 5.708, -77.856])
PANELS = ('METALTHIN_silvershine', 'METALTHIN_silverradioplain')


def here(q, way=False):
    return np.asarray(q, float) @ TURN.T + (0 if way else SHIFT)


def there(p):
    return (np.asarray(p, float) - SHIFT) @ TURN


def glasses(mesh, texture):
    """The flat things with a texture, their corners as one faces them: left foot, right foot, right top, left top."""
    m, out = Of.M[mesh], []
    for tx, fl, tri in m.groups:
        if Of.T[tx][1] != texture or fl & 0xFFFF != 0x1E0:
            continue
        for q in range(0, len(tri), 2):
            p, n = np.unique(m.P[tri[q:q + 2]].reshape(-1, 3).round(4), axis=0), m.N[tri[q:q + 2]].reshape(-1, 3).mean(0)
            if len(p) != 4:
                continue
            r, s = np.cross([0, 1, 0], n), p[np.argsort(p[:, 1])]
            low, high = s[:2], s[2:]
            low, high = low[np.argsort(low @ r)], high[np.argsort(high @ r)]
            out.append(V([low[0], low[1], high[1], high[0]]))
    return out


def screens_of(mesh):
    return [q for t in ('GLASS_screen', 'GLASS_screentwo') for q in glasses(mesh, t)]


def small_ones(mesh, low, high):
    """The small dark screens between two heights; those of the hanging ones have a strip of their own over them."""
    q = [g for g in glasses(mesh, 'GLASS_blueshine') if low < g[0, 1] < high and np.linalg.norm(g[1] - g[0]) < 1]
    return [g for g in q if np.linalg.norm(g[3] - g[0]) > .2]


def lamp(q, strength=1.0, cells=5):
    pl = kit.through(q[0], q[1], q[3])
    return bake.screen_lamp(pl, (0, 0, np.linalg.norm(q[1] - q[0]), np.linalg.norm(q[3] - q[0])), BLUE * strength, cells)


def stands(q, way=False): return q


def lit(body, to, mesh, lamps, textures=PANELS, wide=.5, **more):
    """With the light the level has round there."""
    p = to(V(body.p).reshape(-1, 3))
    return bake.finish(body.arrays(), to, bake.source([mesh], textures, (p.min(0) - wide, p.max(0) + wide), .2, Of), lamps, **more)


def screen_body(q, n, top):
    """A small screen on its foot, by the glass of the level's."""
    pl = kit.through(q[0], q[1], q[3])
    w = np.linalg.norm(q[1] - q[0])
    a, b, c = pl([(-.056, -.066), (w + .056, -.066), (-.056, .466)])
    B = kit.Body(120 + n)
    parts.small_screen(B, a, b, c, n, top)
    return B


def hanging(q, n, ceiling):
    B = kit.Body(140 + n)
    parts.hanging_screen(B, q[0], q[1], q[3], .333, n, ceiling)
    return B


def chair_places(mesh):
    """Each chair's foot, the way its back is and the floor under it."""
    m = Of.M[mesh]
    foot = np.unique(np.concatenate([m.P[t].reshape(-1, 3) for tx, fl, t in m.groups if Of.T[tx][1] in ('METALTHIN_chromeflat', 'METALTHICK_romeseatbase')]).round(3), axis=0)
    cloth = np.concatenate([m.P[t].reshape(-1, 3) for tx, fl, t in m.groups if Of.T[tx][1].startswith('FABRIC')])
    feet = []
    for p in cloth:
        if not any(np.hypot(*(p - f)[[0, 2]]) < .75 for f in feet):
            near = foot[(np.hypot(foot[:, 0] - p[0], foot[:, 2] - p[2]) < .75) & (foot[:, 1] < p[1] + .1)]
            if len(near):
                low = near[near[:, 1] < near[:, 1].min() + .02]
                feet.append((low.min(0) + low.max(0)) / 2)
    for f in feet:
        floor = f[1] - .003
        back = cloth[(cloth[:, 1] > floor + 1.45) & (np.hypot(cloth[:, 0] - f[0], cloth[:, 2] - f[2]) < .75)].mean(0) - f
        yield plans.Frame(f, math.atan2(-back[0], back[2])), floor


def chairs(mesh, gain):
    out = []
    for frame, floor in chair_places(mesh):
        def to(q, way=False, frame=frame, floor=floor):
            return frame.world(q) - (frame.world(np.zeros(3)) if way else V([0, -floor, 0]))
        out.append(lit(parts.chair(), to, mesh, [], None, .1, most=1, gain=gain, reach=.1))
    return out


def control_room():
    """Bodies' corners, and the corners of the large screens in the order of Phoenix Base's."""
    big = sorted(screens_of(SHIP), key=lambda q: q[:, 0].mean())
    desk, upper = [], []
    for q in big:
        (upper if q[0, 1] > 8.9 else desk).append(q)
    # along the desk from Phoenix Base's first to its last
    along = lambda q: there(q)[:, 0].mean()
    desk, upper = sorted(desk, key=along), sorted(upper, key=along)
    assert len(desk) == 5 and len(upper) == 3
    bodies = []
    sides = (0, 1.262, 1.464, False, 1), (1, 1.502, 1.705, False, 2), (3, 1.502, 1.705, True, 4), (4, 1.262, 1.464, True, 5)
    for i, (at, foot, screen_foot, mirrored, station) in enumerate(sides):
        body, (corners, _, _) = parts.side_console(foot, screen_foot, mirrored, station, i)
        q = there(desk[at])
        n = np.cross(q[1] - q[0], q[3] - q[0])
        frame = plans.Frame((q.min(0) + q.max(0)) / 2, math.atan2(-n[0], n[2]))
        def to(p, way=False, frame=frame): return here(frame.world(p) - (frame.world(np.zeros(3)) if way else 0), way)
        assert np.abs(to(V(corners)) - desk[at]).max() < .03, np.abs(to(V(corners)) - desk[at])
        desk[at] = to(V(corners))
        bodies.append(lit(body, to, SHIP, [lamp(desk[at])]))
    small = [q for q in small_ones(SHIP, 7, 7.3)]
    middle = [q for q in small if q[:, 0].mean() < -25.3]
    body, (corners, _, _) = parts.centre_console(.252)
    frame = plans.Frame((16.747, 0, -25.0), 0)
    def to(p, way=False): return here(frame.world(p) - (frame.world(np.zeros(3)) if way else 0), way)
    desk[2] = to(V(corners))
    bodies += cut(lit(body, to, SHIP, [lamp(desk[2])] + [lamp(q, .8, 3) for q in middle], gain=.84), lambda p: p[:, 2] < desk[2][:, 2].mean())
    # the two places between the consoles
    for n, q in enumerate(q for q in small if q[:, 0].mean() >= -25.3):
        body = kit.Body(100 + n)
        parts.side_desk(body, *WEDGES[int(q[:, 2].mean() < -95)], n)
        body.add(screen_body(q, 2 + n, 6.894))
        bodies.append(lit(body, stands, SHIP, [lamp(q, .8, 3)]))
    # over the windows
    body, lamps = kit.Body(41), []
    for i, q in enumerate(upper):
        w, h = np.linalg.norm(q[1] - q[0]), np.linalg.norm(q[3] - q[0])
        parts.monitor(body, kit.through(q[0], q[1], q[3]), (-.19, -.125, w + .19, h + .11), (0, 0, w, h), .06, 4 + i % 2, controls=False)
        lamps.append(lamp(q))
    for n, q in enumerate(small_ones(SHIP, 9.5, 9.9)):
        body.add(hanging(q, (2, 1, 3, 0)[n], 10.662))
        lamps.append(lamp(q, .7, 3))
    bodies.append(lit(body, stands, SHIP, lamps))
    return bodies + chairs(CHAIRS, 2.1), desk + upper


# the sloping tops between the consoles: the front's left and right corners and the back's left one
WEDGES = (((-22.246, 6.707, -87.491), (-22.998, 6.704, -88.336), (-22.533, 6.915, -87.218)),
          ((-23.131, 6.707, -100.928), (-22.340, 6.704, -101.736), (-23.423, 6.915, -101.195)))


def cut(arrays, first):
    """In two, by the triangles' middles."""
    k = np.repeat(first(arrays[0].reshape(-1, 3, 3).mean(1)), 3)
    return [[v[k] for v in arrays], [v[~k] for v in arrays]]


def under_shuttle(mesh):
    """The first of the two, where its mesh or its twin's is."""
    target, code = screens_of(FIRST)
    to = stands
    if mesh != FIRST:
        a, b = [V(screens_of(m)).reshape(-1, 3) for m in (FIRST, mesh)]
        x, y = [(q - q.mean(0))[:, 0] + 1j * (q - q.mean(0))[:, 2] for q in (a, b)]
        t = np.angle((y * x.conj()).sum())
        turn = V([[math.cos(t), 0, -math.sin(t)], [0, 1, 0], [math.sin(t), 0, math.cos(t)]])
        assert np.abs((a - a.mean(0)) @ turn.T + b.mean(0) - b).max() < .01
        def to(q, way=False): return (np.asarray(q, float) - (0 if way else a.mean(0))) @ turn.T + (0 if way else b.mean(0))
    small, high = small_ones(FIRST, -21.7, -21.5), small_ones(FIRST, -20.7, -20.5)
    assert len(small) == 2 and len(high) == 4
    shine = [lamp(to(q), .55) for q in (target, code)] + [lamp(to(q), .6, 3) for q in small] + [lamp(to(q), .5, 3) for q in high]
    # the desk is the control room's
    left, right = V([19.587, -22.04, -173.551]), V([22.002, -22.04, -169.832])
    frame = plans.Frame((0, 0, 0), math.atan2(right[2] - left[2], right[0] - left[0]))
    frame.o = left - frame.u * -2.074 - frame.n * .867
    frame.o[1] = left[1] - .999
    def set_(p, way=False): return to(frame.world(p) - (frame.world(np.zeros(3)) if way else 0), way)
    body = kit.Body(131)
    parts.desk(body)
    bodies = [lit(body, set_, mesh, shine)]
    body = kit.Body(151)
    for i, q in enumerate((target, code)):
        w, h = np.linalg.norm(q[1] - q[0]), np.linalg.norm(q[3] - q[0])
        parts.monitor(body, kit.through(q[0], q[1], q[3]), (-.085, -.087, w + .085, h + .082), (0, 0, w, h), .09, i + 1, controls=False)
    for n, q in enumerate(high):
        body.add(hanging(q, (3, 0, 2, 1)[n], -19.868))
    bodies.append(lit(body, to, mesh, shine, reach=.3))
    return bodies + chairs(mesh, 1.6), [to(target), to(code)]


# ---- which of the level's own corners ours are there instead of

OURS = {'METALTHIN_silvershine', 'METALTHIN_silverradioplain', 'METALTHIN_silverradiokeypad', 'GENERIC_turqoscreen', 'GENERIC_mackeyboard', 'GLASS_blueshine', 'GLASS_screen',
        'GLASS_screentwo', 'GENERIC_BUCKLE', 'GENERIC_whitelightswitch', 'shelf', 'FABRIC_black', 'METALTHICK_blackshine', 'METALTHIN_chromeflat', 'METALTHICK_romeseatbase'}


def replaced(name):
    """Ranges of a mesh's corners: of all pieces that hang together, those that are made of such things and stand in the rooms."""
    m = Of.M[name]
    if name == CHAIRS:
        return [(0, m.nv)]
    parent = list(range(m.nv))
    def root(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    seen = {}
    for i, p in enumerate(map(tuple, m.P.round(3))):
        parent[root(i)] = root(seen.setdefault(p, i))
    wears = {}
    for tx, fl, tri in m.groups:
        for a, b, c in tri:
            parent[root(a)] = root(b)
            parent[root(b)] = root(c)
    for tx, fl, tri in m.groups:
        if fl & 0xFFFF != 0x182:
            for a in {root(t[0]) for t in tri}:
                wears.setdefault(a, set()).add(Of.T[tx][1])
    pieces = {}
    for i in range(m.nv):
        pieces.setdefault(root(i), []).append(i)
    low, high = (V([-27.6, 5.5, -107.9]), V([-13.8, 12, -81.6])) if name == SHIP else (V([-999.] * 3), V([999.] * 3))
    gone = set()
    for r, corners in pieces.items():
        q, has = m.P[corners], wears.get(r, set())
        if (q.min(0) < low).any() or (q.max(0) > high).any() or not has or not has <= OURS or (q.max(0) - q.min(0)).max() > 7:
            continue
        # posts, windows and lamps of the control room stay
        if name == SHIP and ('METALTHIN_chromeflat' in has or has == {'METALTHICK_blackshine'}):
            continue
        gone |= set(corners)
    out = []
    for i in sorted(gone):
        if out and out[-1][1] == i:
            out[-1][1] = i + 1
        else:
            out.append([i, i + 1])
    return out
