"""Puts into a level what a match needs and it lacks: places to start, weapons, ammunition and armour all over it, and the
ways the computer's players go. It gives a level of the PC version's kind with a routes file, which convert.py takes."""
import collections
import struct
import numpy as np
import convert as cv
import ground
import pcbsp

APART = 4.5     # metres between the points of the routes
REACH = 9.0     # the longest link between two
MOST = 280      # points
STARTS = 16     # what a level should have, and the fewest it may have of its own to be left as it is
FEW_WEAPONS = 6
FREE_STARTS = 20  # all over a level that keeps its own starts, for matches without teams
SIDE_STARTS = 8  # and for each team there
TEAM_STARTS = 6  # in the base of each team, where the level has two
# weapons by what they are in the set picked for a match: the good ones are rarer
WEAPONS = ["weapon_pdw90", "weapon_commando", "weapon_p99", "weapon_l96a1", "weapon_pdw90", "weapon_p99", "weapon_commando",
           "weapon_rocketlauncher"]
AMMO = ["ammo_pdw90", "ammo_commando", "ammo_p99", "ammo_sniper"]
ARMOUR = ["item_armor_vest", "item_armor_plate"]
OPEN = ("func_illusionary", "func_water", "func_ladder", "func_wall_toggle", "func_door", "func_button", "func_train", "func_plat",
        "func_rot")
to_pc = lambda p: np.array([p[0], -p[2], p[1]]) / pcbsp.UNIT


def origin(e):
    return np.array([float(x) for x in e.get("origin", "0 0 0").split()])


def solid(lv):
    """What stops a player, where the level's doors stand open: triangles and their normals, in metres."""
    models = [(0, np.zeros(3))]
    for e in lv.entities:
        if e.get("model", "").startswith("*") and e["classname"].startswith("func_") and not e["classname"].startswith(OPEN):
            models.append((int(e["model"][1:]), origin(e)))
    tris, normals = [], []
    for m, place in models:
        for i in lv.model_faces(m):
            f = lv.faces[i]
            if lv.visible(f):
                t = lv.verts[lv.indices[f[3]:f[3] + f[4]].reshape(-1, 3) + f[1]] + place
                tris.append(cv.to_xbox(t))
                normals.append(np.repeat(cv.turn(lv.planes[f[0]]["n"])[None], len(t), 0))
    for b, (contents, _, _) in enumerate(lv.brushes):
        if contents & (cv.CLIP | cv.WALL):
            for _, n, p in lv.brush_faces(b):
                t = np.array([p[[0, k, k + 1]] for k in range(1, len(p) - 1)])
                tris.append(cv.to_xbox(t))
                normals.append(np.repeat(cv.turn(n)[None], len(t), 0))
    return np.concatenate(tris), np.concatenate(normals)


def floor_under(p, tris, normals):
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    cross = lambda u, v: u[:, 0] * v[:, 2] - u[:, 2] * v[:, 0]
    d = [cross(b - a, p - a), cross(c - b, p - b), cross(a - c, p - c)]
    hit = (normals[:, 1] > 0.3) & (np.all([x >= 0 for x in d], 0) | np.all([x <= 0 for x in d], 0))
    y = p[1] - ((p - a[hit]) * normals[hit]).sum(1) / normals[hit][:, 1]
    y = y[y <= p[1] + 0.35]
    return np.array([p[0], y.max(), p[2]]) if len(y) else None


def far_apart(points, most, apart, taken=()):
    """Numbers of points as far from each other as they go, and from those taken already."""
    far = np.full(len(points), 1e9)
    for t in taken:
        far = np.minimum(far, np.linalg.norm(points - t, axis=1))
    out = []
    while len(out) < most and len(points):
        i = int(far.argmax()) if out or len(taken) else 0
        if far[i] < apart:
            break
        out.append(i)
        far = np.minimum(far, np.linalg.norm(points - points[i], axis=1))
    return out


def played(lv, where, parts, tris, normals):
    """The numbers of the parts to put things in: the largest, or where a level keeps its own starts those that hold them.
    The largest may be the sea bed under its ships, or yards behind its houses."""
    if not lv.entities[0].get("keep_starts"):
        return {0}
    size, starts = collections.Counter(parts.values()), collections.Counter()
    for e in lv.entities:
        if e.get("classname") == "info_player_deathmatch":
            f = floor_under(cv.to_xbox(origin(e)) + [0, 0.3, 0], tris, normals)
            c = None if f is None else where.near(f)
            if c is not None:
                starts[parts[c]] += 1
    most = max((size[p] for p in starts), default=0)
    if most * ground.CELL ** 2 < 200:  # all on roofs or ledges, to jump down from
        return {0, *starts}
    return {p for p in starts if size[p] * 4 > most}


def own_starts(kept, at):
    """The starts a level brought, (place, side) each, and where they are few more like them out of the places at."""
    teams = [[f for f, t in kept if t == str(side)] for side in (0, 1)]
    for side, some in enumerate(teams):
        if some:
            away = np.min([np.linalg.norm((at - f) * [1, 5, 1], axis=1) for f in some], 0)
            near = at[away < 8]  # on the same floor
            some += [near[i] for i in far_apart(near, SIDE_STARTS - len(some), 1.8, some)]
    free = [f for f, t in kept if t == str(cv.ANYONE)]
    if len(free) < FREE_STARTS:
        every = free + [t[0] for t in teams if t]
        free = every + [at[i] for i in far_apart(at, FREE_STARTS - len(every), 5, every)]
    return [(f, str(cv.ANYONE)) for f in free] + [(f, str(side)) for side, some in enumerate(teams) for f in some]


def facing(where, c):
    """The PC angle with the most room ahead of a cell."""
    best, at = -1, where.middle(c)
    for k in range(8):
        v = k * np.pi / 4
        way = np.array([np.cos(v), 0, -np.sin(v)])
        r = 0
        while r < 14 and where.clear(at, at + way * (r + 1)):
            r += 1
        if r > best:
            best, angle = r, 45 * k
    return angle


def write(bsp, entities, out):
    """A copy of the level with other entities."""
    d = bytearray(open(bsp, "rb").read())
    text = "".join("{\n" + "".join(f'"{k}" "{v}"\n' for k, v in e.items()) + "}\n" for e in entities).encode("latin1") + b"\0"
    d += b"\0" * (-len(d) % 4)
    struct.pack_into("<2I", d, 4, len(d), len(text))
    open(out, "wb").write(d + text)


def write_routes(points, links, out):
    data = b"Bondbot".ljust(16, b"\0") + struct.pack("<I", len(points))
    data = data.ljust(52, b"\0") + b"".join(struct.pack("<I3f", 0, *p) for p in points)
    near = [[] for _ in points]
    for a, b in links:
        near[a].append(b)
        near[b].append(a)
    open(out, "wb").write(data + b"".join(struct.pack(f"<H{len(n)}H", len(n), *n) for n in near))


def fill(bsp, bsp_out, routes_out):
    """Returns what the picture is drawn from: the level and the places to walk, in PC units, 1 metre 60 up."""
    lv = pcbsp.Level(bsp)
    if not any(lv.visible(f) for f in lv.faces[lv.model_faces(0)]):
        raise SystemExit("nothing in this level can be seen")
    tris, normals = solid(lv)
    seeds = [e for e in lv.entities if e.get("classname", "").startswith(("info_player", "info_ctfspawn")) and "origin" in e]
    floors = [f for f in (floor_under(cv.to_xbox(origin(e)) + [0, 0.3, 0], tris, normals) for e in seeds) if f is not None]
    if not floors:
        raise SystemExit("no info_player_start or info_player_deathmatch stands on a floor, so there is no telling where players go")
    lo, hi = tris.min((0, 1)), tris.max((0, 1))
    bounds = cv.walk_bounds(lv)
    if bounds is not None:
        lo, hi = np.maximum(lo, bounds[0]), np.minimum(hi, bounds[1])
    size = (hi - lo) / [ground.CELL, ground.HIGH, ground.CELL]
    everywhere = np.prod(size) < 2e8 or bounds is not None  # an imported level's playing area, no more than 200 metres wide
    where = ground.Ground(tris, normals, floors, everywhere, bounds)
    for _ in range(0 if everywhere else 12):  # it looks 20 metres round the places it is given: on from the outermost it came to
        came = np.array([where.middle(c) for c in where.reached])
        ends = [came[i] for a in (0, 2) for i in (came[:, a].argmin(), came[:, a].argmax())]
        if all(np.min(np.linalg.norm(np.array(floors)[:, [0, 2]] - e[[0, 2]], axis=1)) < 8 for e in ends):
            break
        floors += ends
        where = ground.Ground(tris, normals, floors, bounds=bounds)
    parts = where.regions()
    on = played(lv, where, parts, tris, normals)
    main = [c for c, part in parts.items() if part in on]
    if len(main) * ground.CELL ** 2 < 40:
        raise SystemExit("there are less than 40 square metres to walk on")
    main.sort()
    roomy = [c for c in main if where.tight(c) <= cv.ground.BESIDE[-1]] or main
    at = np.array([where.middle(c) for c in roomy])
    area = len(main) * ground.CELL ** 2

    entities = [dict(e) for e in lv.entities]
    world = entities[0]
    names = [e.get("classname") for e in entities]
    if not world.get("skydome") and any(lv.textures[f[6]].startswith("special/sky") for f in lv.faces):
        world["skydome"], world["skyterrain"] = "sky_dome_island01", world.get("skyterrain", "none")
    add = lambda kind, p, angle=0: entities.append({"classname": kind, "origin": "%.1f %.1f %.1f" % tuple(to_pc(p)), "angles": f"0 {angle} 0"})
    own = max(names.count(n) for n in ("info_player_deathmatch", "info_ctfspawn"))
    starts = []
    if world.get("custom_map"):  # out of another game, which has each team start in one place
        bases = [[f for f in (floor_under(cv.to_xbox(origin(e)) + [0, 0.3, 0], tris, normals) for e in entities if e.get("team_no") == str(t)) if f is not None] for t in (0, 1)]
        bases = [f for f in bases if f]
        far = [np.min([np.linalg.norm(at - b, axis=1) for b in base], 0) for base in bases]  # of each cell from each team's
        # A level that brings enough starts of its own on floors keeps them (RetroWars): the cells walked to also take in
        # roofs and ground past the playing area, where those chosen here could put players.
        kept = [(f, e.get("team_no", "0")) for f, e in ((floor_under(cv.to_xbox(origin(e)) + [0, 0.3, 0], tris, normals), e)
                for e in entities if e.get("classname") == "info_player_deathmatch") if f is not None
                and cv.to_xbox(origin(e))[1] - f[1] < 2.5]  # else its floor is not there
        kept = kept if world.get("keep_starts") and len(kept) >= STARTS // 2 else []
        entities[:] = [e for e in entities if e.get("classname") not in ("info_player_deathmatch", "info_player_start")]
        chosen = []
        for t, base in enumerate(bases if len(bases) == 2 else []):
            close = far[t]
            mine = np.argsort(close)[:max(int((close < 4).sum()), 12)]
            chosen += [(int(mine[i]), t) for i in far_apart(at[mine], TEAM_STARTS, 1.3)]
            add("info_custom_base", at[mine[0]] + [0, 0.3, 0])
            entities[-1]["team_no"] = str(t)
        if kept:
            chosen = []
            kept = own_starts(kept, at)
            for f, t in kept:
                add("info_player_deathmatch", f + [0, 0.95, 0], facing(where, roomy[int(np.linalg.norm(at - f, axis=1).argmin())]))
                entities[-1]["team_no"] = t
            starts = [f for f, _ in kept]
        for i in [] if kept else far_apart(at, STARTS, 2.5, [at[i] for i, _ in chosen]):
            chosen.append((i, int(far[1][i] < far[0][i]) if len(bases) == 2 else len(chosen) % 2))
        for i, t in chosen:
            add("info_player_deathmatch", at[i] + [0, 0.95, 0], facing(where, roomy[i]))
            entities[-1]["team_no"] = str(t)
        if not kept:
            starts = [at[i] for i, _ in chosen]
    elif own < STARTS // 2:
        chosen = far_apart(at, STARTS, 2.5)
        for i in chosen:
            add("info_player_deathmatch", at[i] + [0, 0.95, 0], facing(where, roomy[i]))
        starts = [at[i] for i in chosen]
    lying = [n for n in names if n in cv.SLOTS]
    things = 0
    if len(lying) < FEW_WEAPONS:
        guns, rounds, vests = (int(np.clip(area / per, lo, hi)) for per, lo, hi in ((90, 8, 18), (250, 4, 8), (250, 3, 8)))
        kinds = [WEAPONS[i % len(WEAPONS)] for i in range(guns)]
        more = [AMMO[i % len(AMMO)] for i in range(rounds)] + [ARMOUR[i % 2] for i in range(vests)]
        step = max(1, len(kinds) // max(len(more), 1))
        mixed = []
        for i, k in enumerate(kinds):  # what is not a weapon goes in between, so that each kind is all over the level
            mixed.append(k)
            if i % step == step - 1 and more:
                mixed.append(more.pop(0))
        mixed += more
        spots = far_apart(at, len(mixed), 1.6, starts[:1])
        for i, kind in zip(spots, mixed):
            add(kind, at[i] + [0, 0.3, 0])
        things = len(spots)
    write(bsp, entities, bsp_out)

    points = [at[i] for i in far_apart(at, MOST, max(APART, np.sqrt(area / MOST)))]
    links = set()
    for i, p in enumerate(points):
        away = np.linalg.norm(np.array(points) - p, axis=1)
        links |= {(min(i, int(j)), max(i, int(j))) for j in np.argsort(away)[1:7] if away[j] < max(REACH, np.sqrt(area / MOST) * 2)}
    write_routes([to_pc(p + [0, 0.9, 0]) for p in points], sorted(links), routes_out)
    print(f"{area:.0f} square metres; {len(starts)} starts, {things} things to pick up and {len(points)} route points added")
    return lv, np.array([to_pc(p + [0, 1.6, 0]) for p in (points or at[:1])])
