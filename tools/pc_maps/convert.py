"""Turns a multiplayer level of the PC version into one the Xbox version loads.

python convert.py LEVEL.bsp ROUTES.wpt PCFILES DONOR OUT
  ROUTES    the computer players' routes of the level
  PCFILES   folder with the PC version's textures\ and models\
  DONOR     a level of the Xbox version, for its pickups and start points
The result holds the game's own material: it is for your own copies of both games, not to be passed on."""
import collections
import os
import re
import struct
import sys
import numpy as np
from PIL import Image
import ground
import movers
import pcbsp
import pcmdl
import xboxmap as xb

ROOM, STILL, START, PICKUP, ITEM, HILL, HOOK = 0xc047, 0x8019, 0x25, 0xf0, 0x26, 0xda, 0x3a
GLASS, LADDER, DEATH, SKY, DOOR = 0x20, 0x22, 0xe4, 0x2a, 0xdb
# a door's properties: turns or slides, then as the game's own have them; 5 and 6 are the sounds it opens and shuts with
TURNS, SLIDES = (0, 0, 0, 0, 1, 285, 284, 65535, 1, 2, 0, 0), (2, 0, 0, 0, 1, 23, 24, 65535, 1, 2, 0, 0)
STEP_OFF = 0.45  # a ladder goes on this far above its own top: the game lets go of it below the floor there
PLAIN, CUT = 0x1e0, 0x1e8
CUTOUT_FLAG = 1  # drawn after what is solid
EDGE = 96.0  # the longest wall edge, in PC units: the light is kept per corner
SOLID_LEAF = 2  # inside a wall
PIECE = 8000  # triangles in one mesh
STARTS = 32  # the most the game's own levels have
FEWEST = 16
STEP = 4.0  # metres between route points
ASIDE, BELOW, ABOVE = 1.4, -0.6, 2.4  # metres a computer's player reaches to a pickup, the last two from the feet: within src/game/pc_maps.cpp's
GLOW = 1.5  # the light on players over the floors'
LIGHT = 1.0  # the PC version's light as corner colour

SNOW, STONE, SOIL = 12, 10, (8, 9)

CLIP = 0x10000  # a brush that stops players
WALL = 0x40000000  # ours: a brush that stops everything though nothing of it is drawn; its last 5 bits say what it is made of
SEE_THROUGH = 0x40  # with a material: stops players, not shots

# What lies about. The weapon comes from the set picked in the menu, which has five, weakest to strongest: 7 to 11. The
# rest of a row is what the Xbox levels have for it: weapon and rounds without a set, model.
LIGHT_GUN, GUN, MARKSMAN, RIFLE, HEAVY = ((7, 10, 25, 0, 319, 3, 0), (8, 18, 60, 0, 319, 3, 0), (9, 30, 10, 0, 319, 3, 0),
                                          (10, 24, 30, 0, 319, 3, 0), (11, 44, 5, 0, 319, 3, 0))
SLOTS = {"weapon_" + n: slot for slot, names in (
    (LIGHT_GUN, "p99 pp9 kowloon mp9 raptor"), (GUN, "frinesi pdw90"), (MARKSMAN, "l96a1 l96a1_winter"),
    (RIFLE, "commando minigun"), (HEAVY, "rocketlauncher grenadelauncher ronin")) for n in names.split()}
AMMO = {"ammo_" + n: slot for slot, names in (
    (LIGHT_GUN, "p99 pp9 kowloon mp9 raptor"), (GUN, "shotgun pdw90"), (MARKSMAN, "sniper"), (RIFLE, "commando mini")) for n in names.split()}
ARMOUR = {"item_armor_vest": (3, 71, 100, 0, 321, 4, 0), "item_armor_plate": (3, 71, 50, 0, 321, 4, 0)}

# what a surface is made of, by its texture's name: the first that fits (steps, marks and puffs go by it)
MATERIALS = [(number, re.compile(words)) for number, words in (
    (12, "snow"), (15, "icicle|fountain_ice"), (1, "carpet"), (20, "drape|curtain"),
    (6, r"^\{.*(rail|ladder|cat|bars|gate)|gratewall|elevator|vault|metl"),
    (16, "glass|window|windo_|_mon_|light_(0|box|cei|gel|pan)|^light"), (2, "paper|book|painting|_pin_|mural"),
    (7, "grass_|isl_grass"), (8, "grassdirt|mulch|^ground|grnd|pond"), (11, "gravel"), (19, "foliage|leaves|bamboo|palm"),
    (18, "marble|granite|ceramic|kitchenflr|kitchenwall|blacktile|tileflr|pool_dome"),
    (6, "metal|alumin|steel|iron|pipe|duct|vent|tread|grat|girder|i_beam|truss|grill|fence|cargo|locker|machine|mach_|server|isle_"
        "(console|equip|comp|slide|door)|electric|fuse|barrel|tank|conveyor|crane|filing|file_|panel|chnlink|nuke|reactor|gondola"),
    (4, "wood|table|cabinet|crate|cratetop|door|desk|cbox|stair|bar(map|b)|^beam"),
    (10, "conc|stone|cliff|brick|cinder|rock|shale|cave|road|path|cobble|tarmac|plaster|roof|building|isl|column|pillar"))]

PANE = 110  # how solid glass looks, of 255
SKY_FAR, SKY_LIGHT = 600.0, 230.0  # metres; the PC version draws it without light, which is 128, and that looks dull
SKY_ORDER = ["skydome", "skyterrain"]  # its clouds are left out: they drift, and some are flashes of lightning

# the models that stand about in a level: lamp posts, trees, furniture. What breaks in the PC version just stands here
PROPS = ("item_generic", "item_breakable", "physics_lantern")
GLOWS = 200.0  # the light on what shines by itself
DIMMEST = 24.0

turn = lambda v: np.asarray(v, float)[..., [0, 2, 1]] * [1, 1, -1]  # up is y in the Xbox version
to_xbox = lambda p: turn(p) * pcbsp.UNIT


def material(texture):
    folder, name = texture.split("/", 1) if "/" in texture else ("", texture)
    return next((n for n, words in MATERIALS if words.search(name)), 4 if folder == "casino" else 21)


def turn_of(e):
    """The turn of a thing in a PC level: (pitch, yaw, roll), where a pitch above 0 looks down, but a model's goes up."""
    pitch, yaw, roll = np.radians([float(x) for x in e.get("angles", "0 0 0").split()])
    return pcmdl.turned(np.array([roll, -pitch, yaw]))


def light_near(lv, p, faces):
    """The light on the walls and floors next to a point that face it."""
    f, lo, hi, n, d = faces
    front = n @ p - d
    far = np.linalg.norm(np.maximum(0, np.maximum(lo - p, p - hi)), axis=1)
    far[front < 0] = np.inf
    total, weight = np.zeros(3), 0.0
    for i in np.argsort(far)[:8]:
        light = lv.lightmap(lv.faces[f[i]]) if far[i] < 400 else None
        if light is not None:
            w = 1 / (far[i] + 16)
            total, weight = total + sample(light, np.clip(p, lo[i], hi[i])) * w, weight + w
    return total / weight if weight else np.full(3, 100.0)


def spread(points, most):
    """Which of the points to keep so that they are far from each other."""
    if not len(points):
        return []
    points, out = np.array(points), [0]
    far = np.linalg.norm(points - points[0], axis=1)
    while len(out) < min(most, len(points)) and far.max() > 0.5:
        out.append(int(far.argmax()))
        far = np.minimum(far, np.linalg.norm(points - points[out[-1]], axis=1))
    return out


def find_textures(folder):
    out = {}
    for r, _, files in os.walk(folder):
        for f in files:
            out[os.path.relpath(os.path.join(r, f), folder).replace("\\", "/").lower().rsplit(".", 1)[0]] = os.path.join(r, f)
    return out


def box(half):
    """The triangles of a box round the origin, and their normals."""
    t, n = [], []
    for a in range(3):
        for s in (-1, 1):
            u, v = np.eye(3)[(a + 1) % 3] * half, np.eye(3)[(a + 2) % 3] * half
            c = np.eye(3)[a] * s
            q = [c * half - u - v, c * half + (u - v) * s, c * half + u + v, c * half - (u - v) * s]
            t += [[q[0], q[1], q[2]], [q[0], q[2], q[3]]]
            n += [c, c]
    return np.array(t), np.array(n)
MOVER = (2, 0, 0, 0, 0, 23, 24, 65535, 1, 0x22, 0, 0)
STAYS, OPEN = 0x20, 4  # in a door's tenth: it does not shut by itself, it starts open
NEAR, NEAR_BOT = 0x40, 0x80  # and ours: it opens for whoever comes near, only for the computer's players


def door_flags(e):
    """A PC door's: 1 starts open, 256 opens by hand."""
    return int(e.get("spawnflags", e.get("Spawnflags", 0)))


def never_opens(e, everything):
    """Whether a door waits for a signal that nothing in the level gives."""
    name = e.get("targetname")
    return name is not None and not door_flags(e) & 256 and not any(k == name or (v == name and k != "targetname") for other in everything for k, v in other.items())


def door_way(e, size):
    """What a door does, the way it slides, and how far it turns or slides, None for what is not a door to walk through or opens only by a button."""
    if not e["classname"].startswith("func_door") or size[2] <= 24 or max(size[:2]) > 80:
        return None
    a = np.radians(float(e.get("angles", "0 0 0").split()[1]))
    if e["classname"] == "func_door_rotating":
        return TURNS, None, np.radians(float(e.get("distance", 90)))
    way = np.array([np.cos(a), np.sin(a), 0])
    return SLIDES, turn(way), (abs(way) @ size - float(e.get("lip", 8))) * pcbsp.UNIT


def room_to(p, way, solid):
    """How far it is from a point to the first wall."""
    a, e1, e2 = solid[:, 0], solid[:, 1] - solid[:, 0], solid[:, 2] - solid[:, 0]
    h = np.cross(way, e2)
    det = (e1 * h).sum(1)
    det[abs(det) < 1e-9] = np.inf
    u = ((p - a) * h).sum(1) / det
    q = np.cross(p - a, e1)
    v, d = (q @ way) / det, (e2 * q).sum(1) / det
    hit = (u >= 0) & (v >= 0) & (u + v <= 1) & (d > 0.02)
    return d[hit].min() if hit.any() else 1e3


def split(p, limit):
    """Cuts a triangle until no edge is longer than its limit, which goes by the edge's middle: the cut of an edge depends
    on that edge alone."""
    todo, out = [p], []
    while todo:
        t = todo.pop()
        e = [np.linalg.norm(t[(k + 1) % 3] - t[k]) for k in range(3)]
        k = next((k for k in np.argsort(e)[::-1] if e[k] > 96 and e[k] > limit((t[k] + t[(k + 1) % 3]) / 2)), None)
        if k is None:
            out.append(t)
            continue
        a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
        m = (a + b) / 2
        todo += [np.array([a, m, c]), np.array([m, b, c])]
    return out


def sample(light, p):
    pic, a, lo = light
    h, w = pic.shape[:2]
    s, t = (a[:, :3] @ p + a[:, 3] - lo)
    s, t = min(max(s, 0), w - 1), min(max(t, 0), h - 1)
    x, y = min(int(s), max(w - 2, 0)), min(int(t), max(h - 2, 0))
    fx, fy = s - x, t - y
    x1, y1 = min(x + 1, w - 1), min(y + 1, h - 1)
    return (pic[y, x] * (1 - fx) + pic[y, x1] * fx) * (1 - fy) + (pic[y1, x] * (1 - fx) + pic[y1, x1] * fx) * fy


def sight(lv, seen_in, meshes, out):
    """What can be seen from where, as the PC version has it: its planes, a row of bits for each leaf, and whose each run of
    a mesh's indices is."""
    row = lv.rows()
    starts = np.unique(lv.leaves["seen"][lv.leaves["seen"] >= 0])
    at = {int(s): i for i, s in enumerate(starts)}
    planes = lv.planes[lv.nodes["plane"]]
    nodes = np.zeros(len(lv.nodes), np.dtype([("n", "<f4", 3), ("d", "<f4"), ("sides", "<i4", 2)]))
    nodes["n"], nodes["d"], nodes["sides"] = turn(planes["n"]), planes["d"] * pcbsp.UNIT, lv.nodes["sides"]
    lists = sorted(seen_in, key=seen_in.get)
    ends = np.cumsum([len(x) for x in lists])
    data = struct.pack("<4s7I", b"NFPV", 1, len(nodes), len(lv.leaves), len(starts), row, len(lists), len(meshes)) + nodes.tobytes()
    data += np.array([-1 if kind == SOLID_LEAF else at.get(int(s), -1) for kind, s in zip(lv.leaves["kind"], lv.leaves["seen"])], "<i4").tobytes()
    data += b"".join(lv.seen[s:s + row].ljust(row, b"\0") for s in starts)
    data += b"\0" * (-len(data) % 4) + ends.astype("<u4").tobytes() + np.array([i for x in lists for i in x], "<u4").tobytes()
    for name, corners, indices, runs in meshes:
        data += name.encode().ljust(32, b"\0") + struct.pack("<3I", corners, indices, len(runs)) + np.array(runs, "<u4").tobytes()
    open(out, "wb").write(data)
    print(len(lists), "groups of faces seen together,", len(starts), "places to see them from,", len(data), "bytes")


# what the game's modes are played with, by the first property of each: a team's flag and the place it stands on, uplinks,
# what is blown up, where blueprints go, the places they may lie, two more things to find, what is protected, the one gun
FLAG, STAND, UPLINK, BOMBED, BLUEPRINT_TO, BLUEPRINT, FIND_A, FIND_B, GUARDED, ONE_GUN = range(10)


def objectives(things, routed, bases, sites):
    """Where each goes in a level that has two bases, and places to fight over: the routes' points nearest to where it
    belongs, each taken once. Those of one mode that only one of is used keep away from each other."""
    middle = min(routed, key=lambda p: abs(np.linalg.norm(p - bases[0]) - np.linalg.norm(p - bases[1])) + 0.5 * (np.linalg.norm(p - bases[0]) + np.linalg.norm(p - bases[1])))
    sites = [*sites[:3]] or [routed[int(np.argmin(np.linalg.norm(routed - (bases[0] * 0.7 + middle * 0.3), axis=1)))]]
    by_defence = sorted(sites, key=lambda s: np.linalg.norm(s - bases[0]) - np.linalg.norm(s - bases[1]))
    key = [*sites, middle]
    for _ in range(5):  # and places far from all these
        away = np.min([np.linalg.norm(routed - k, axis=1) for k in (*key, *bases.values())], 0)
        if away.max() > 8:
            key.append(routed[int(away.argmax())])
    taken, count, stands, out = [], collections.Counter(), {}, []

    def near(p):
        far = np.linalg.norm(routed - p, axis=1)
        for t in taken:
            far[np.linalg.norm(routed - t, axis=1) < 2] += 1000
        taken.append(routed[int(far.argmin())])
        return taken[-1]
    places = [None] * len(things)
    for i, (_, _, kind, p, _, props, _) in sorted(enumerate(things), key=lambda x: x[1][2] & 0xffff == ITEM and x[1][5][0][1] == FLAG):
        role, team = (-1, 0) if kind & 0xffff == HILL else (props[0][1], props[1][1])
        n = count[role]
        count[role] += 1
        if role == FLAG and team in stands:
            places[i] = stands[team][0] + (p - stands[team][1])  # upon its stand
        elif role in (FLAG, STAND, BLUEPRINT_TO):
            places[i] = near(bases.get(team, middle))
            if role == STAND:
                stands[team] = places[i], p
        elif role in (BOMBED, GUARDED):
            places[i] = near(by_defence[0 if role == BOMBED else -1])
        elif role == ONE_GUN:
            places[i] = near(middle)
        elif role in (FIND_A, FIND_B):
            places[i] = near(key[(n * 2 + role - FIND_A) % len(key)])
        else:
            places[i] = near(key[n % len(key)])
    print("modes are played round", len(sites), "sites, with", dict(count))
    return places


def convert(bsp, routes, textures, donor, out, more=None):
    """more: folders with pictures besides the PC version's."""
    lv = pcbsp.Level(bsp)
    pics = find_textures(os.path.join(textures, "textures"))
    for k, v in find_textures(os.path.join(textures, "models", "textures")).items():
        pics["models/" + k] = pics["water/" + k] = v
    for folder in more or ():
        pics.update(find_textures(folder))
    old = open(donor, "rb").read()
    parts = list(xb.walk(old))
    part = lambda kind: next((old[o + 4:o + z] for o, t, z in parts if t == kind), b"")
    map_id, models, _, donor_tex = struct.unpack("<4I", part(0x0e))

    # what is drawn and what is solid: the level itself and what hangs in it. (faces, name, kind, place, opacity, solid)
    origin = lambda e: np.array([float(x) for x in e.get("origin", "0 0 0").split()])
    glassy = lambda f: lv.materials[f[7]] in ("wld_glass", "wld_multiglass")
    jobs = [("room", ROOM, np.zeros(3), [i for i in lv.model_faces(0) if not glassy(lv.faces[i])], 255, True),
            ("glass", STILL, np.zeros(3), [i for i in lv.model_faces(0) if glassy(lv.faces[i])], PANE, True)]
    ladders, deaths, waters, doors, tracks, together, moved, once = [], [], [], {}, [], {}, {}, {}
    moving = movers.find(lv, origin, lambda e, size: door_way(e, size) is not None)
    for e in lv.entities:
        if not e.get("model", "").startswith("*"):
            continue
        what, m = e["classname"], int(e["model"][1:])
        ids = list(lv.model_faces(m))
        size_of = np.subtract(lv.models[m][3:6], lv.models[m][:3])
        if m in moving:
            x = moving[m]
            moved[f"mover{m}"] = (x, to_xbox(origin(e)), to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)))
            if not x.bits & movers.TRIGGER:
                jobs.append((f"mover{m}", DOOR, origin(e), ids, 255, True))
        elif what == "func_ladder":
            ladders.append(to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)))
        elif what == "trigger_hurt":
            deaths.append(to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)))
        elif what == "func_water":
            waters.append((e, m))
        elif door_way(e, size_of) is not None and never_opens(e, lv.entities):
            jobs.append(("room", ROOM, origin(e), ids, 255, True))
        elif door_way(e, size_of) is not None:
            props, slides, wide = door_way(e, size_of)
            props = list(props)
            if "targetname" in e:  # those of one name open together
                props[1] = together.setdefault(e["targetname"], len(together) + 1)
            if e.get("wait") == "-1":
                props[9] |= STAYS
            props[9] |= NEAR_BOT if door_flags(e) & 256 else NEAR
            if door_flags(e) & 1:
                props[9] |= OPEN
            doors[f"door{m}"] = (props, slides, wide, to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)), to_xbox(origin(e)))
            jobs.append((f"door{m}", DOOR, origin(e), ids, 255, True))
        elif any(glassy(lv.faces[i]) for i in ids):
            breaks = what == "func_breakable"
            jobs.append((f"glass{m}", GLASS if breaks else STILL, origin(e), ids, PANE, True))
        elif what.startswith("func_door") and size_of[2] > 24 or what == "func_wall_toggle":
            continue  # doors stand open
        elif what == "func_illusionary":
            if "together" in e:  # one small thing: all of it is seen or none
                once.update(dict.fromkeys(ids, (np.array(lv.models[m][:3]) + origin(e) - 1, np.array(lv.models[m][3:6]) + origin(e) + 1)))
            jobs.append(("room", ROOM, origin(e), ids, 255, False))
        elif what.startswith("func_"):
            jobs.append(("room", ROOM, origin(e), ids, 255, True))
    names, tex_chunks, rows = [], [], []
    verts, flags, pos, nrm, col, uvs, tris = {}, [], [], [], [], [], []
    solids = {}  # by model: triangles, normals, what they are made of
    size = {}
    # A face's material says whether its picture has holes: the same picture is a wall with a painted window elsewhere, and
    # some keep something else in their alpha.
    with_holes = {k for k in pics if k.startswith("models/") and not k.startswith("models/sky_dome")}

    surfaces = {}

    def surface_of(name, masked=None):
        """masked: whether the picture's alpha means holes, None for a model's that does not say."""
        masked = name in with_holes if masked is None else masked
        key = (name, masked)
        if key not in surfaces:
            surfaces[key] = len(names)
            if name in pics:
                im = Image.open(pics[name])
                size[name] = im.size
                a = np.asarray(im.convert("RGBA"))
                hole = a if im.mode == "RGBA" and masked and (a[..., 3] < 128).any() else None
                c, r = xb.texture(name.split("/")[-1], a[..., :3]) if hole is None else xb.cutout(name.split("/")[-1], a)
            else:
                print("no picture for", name)
                size[name] = (64, 64)
                hole = None
                c, r = xb.texture("missing", np.full((64, 64, 3), 96, np.uint8))
            names.append(name)
            flags.append(CUT if hole is not None else PLAIN)
            tex_chunks.append(c)
            rows.append(r)
        return surfaces[key]

    def corner(v, n, uv, c, alpha=255):
        """A corner's number, by its place in the Xbox version; c is red, green, blue."""
        key = (*np.round(v, 4), *np.round(n, 3), *np.round(uv, 4), *np.rint(c), alpha)
        if key not in verts:
            verts[key] = len(pos)
            pos.append(v); nrm.append(n); col.append([*c[::-1], alpha]); uvs.append(uv)
        return verts[key]

    part_of, parts_made = [], {}
    # What the PC version draws depends on where one stands: its leaves list what can be seen from them. Each triangle has
    # the number of the leaves it lies in, 0 for what is always drawn.
    seen_in, leaves_of, whose, at_face = {(): 0}, [[] for _ in lv.faces], [], 0
    for leaf, (first_face, count) in enumerate(lv.leaves["faces"]):
        if lv.leaves["seen"][leaf] >= 0:
            for i in lv.leaf_faces[first_face:first_face + count]:
                leaves_of[i].append(leaf)
    number_of = lambda leaves: seen_in.setdefault(tuple(leaves), len(seen_in))
    near_to = np.array(pcbsp.waypoints(routes)[0])

    def edge(p):
        """Fine where players go, coarse far from it."""
        return max(EDGE, np.sqrt(((near_to - p) ** 2).sum(1).min()) * 0.35)
    level_faces, looked = lv.model_faces(0), {}

    def leaves_round(lo, hi):
        key = (*lo, *hi)
        if key not in looked:
            looked[key] = lv.leaves_in(lo, hi)
        return looked[key]
    for part_name, kind, place, ids_of_faces, alpha, hard in jobs:
        for fi in ids_of_faces:
            f = lv.faces[fi]
            if not lv.visible(f):
                continue
            n = lv.planes[f[0]]["n"].astype(float)

            name = lv.textures[f[6]]
            light, surface = lv.lightmap(f), surface_of(name, lv.materials[f[7]] == "wld_masked")
            st = lv.axes[f[8]]
            parts_made.setdefault(part_name, kind)
            s_tris, s_n, s_of = solids.setdefault(part_name, ([], [], []))
            if kind in (ROOM, STILL) or part_name.startswith("glass"):
                at = lv.verts[f[1]:f[1] + f[2]] + place
                at_face = number_of(leaves_of[fi] if fi in level_faces else leaves_round(*once.get(fi, (at.min(0) - 1, at.max(0) + 1))))
            else:
                at_face = 0
            for t in lv.indices[f[3]:f[3] + f[4]].reshape(-1, 3) + f[1]:
                p = lv.verts[t]
                if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) < 1e-3:
                    continue
                if hard:
                    s_tris.append(to_xbox(p + place))
                    s_n.append(turn(n))
                    made = material(name) if alpha == 255 else 16
                    # snow shows no bullet holes, and a steep side of earth or sand is a wall
                    s_of.append(STONE if (made == SNOW or made in SOIL) and n[2] < 0.7 else made)
                for q in split(p + place, edge):
                    ids = []
                    for v in q:
                        uv = (st[:, :3] @ (v - place) + st[:, 3]) / size[name]
                        c = np.full(3, 255.0) if light is None else sample(light, v - place) * LIGHT
                        ids.append(corner(to_xbox(v), turn(n), uv, c, alpha))
                    if len(set(ids)) == 3:
                        tris.append((surface, *ids))
                        part_of.append(part_name)
                        whose.append(at_face)

    # what stands about: models at the pose their sequence begins with, put together into a few meshes
    files = {f.lower(): os.path.join(textures, "models", f) for f in os.listdir(os.path.join(textures, "models")) if f.lower().endswith(".mdl")}
    walls = [i for i in level_faces if lv.visible(lv.faces[i])]
    at = [lv.verts[lv.faces[i][1]:lv.faces[i][1] + lv.faces[i][2]] for i in walls]
    sides_of = lv.planes[lv.faces[walls, 0]]
    walls = walls, np.array([v.min(0) for v in at]), np.array([v.max(0) for v in at]), sides_of["n"].astype(float), sides_of["d"].astype(float)
    known, stood, held, props_from = {}, 0, len(tris), len(pos)
    for e in lv.entities:
        if e.get("classname") not in PROPS or not e.get("model", "").lower().endswith(".mdl"):
            continue
        key = os.path.basename(e["model"]).lower(), e.get("sequencename", ""), int(e.get("body", 0)), max(int(e.get("skin", 0)), 0)
        if key[0] not in files:
            print("no model", e["model"])
            continue
        if key not in known:
            known[key] = pcmdl.prop(files[key[0]], *key[1:])
        if not known[key]:
            continue
        r, o = turn_of(e), origin(e)
        everywhere = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in known[key]]) @ r.T + o
        fixed = np.array([float(x) for x in e.get("fixedlight", "0 0 0").split()])
        lit = np.maximum(fixed if fixed.any() else light_near(lv, (everywhere.min(0) + everywhere.max(0)) / 2, walls), DIMMEST)
        seen_at = number_of(lv.leaves_in(everywhere.min(0) - 1, everywhere.max(0) + 1))
        stood += 1
        for tex, shader, p, n, uv in known[key]:
            surface = surface_of("models/" + tex, shader == "mdl_masked")
            part_name = "propcut" if flags[surface] == CUT else "prop"
            parts_made[part_name] = STILL
            p, n = p @ r.T + o, n @ r.T
            n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
            c = np.full((*n.shape[:2], 3), GLOWS) if "selfillum" in shader else lit * (0.8 + 0.25 * n[..., 2:])  # brighter from above
            for k in range(len(p)):
                if np.linalg.norm(np.cross(p[k, 1] - p[k, 0], p[k, 2] - p[k, 0])) < 1e-4:
                    continue
                ids = [corner(to_xbox(p[k, j]), turn(n[k, j]), uv[k, j], np.clip(c[k, j], 0, 255)) for j in range(3)]
                if len(set(ids)) == 3:
                    tris.append((surface, *ids))  # in the PC's order, which is the one a mesh has here
                    part_of.append(part_name)
                    whose.append(seen_at)
    props_to = len(pos)
    print(f"{stood} models stand about, {len(tris) - held} triangles")

    # water: its surface is a model, made on its side like all of the PC version's
    upright = lambda v: np.c_[-v[:, 1], v[:, 0], v[:, 2]]
    for e, _ in waters:
        path = os.path.join(textures, "models", *e.get("watermodel", "none").split("/"))
        if not os.path.exists(path):
            print("no water", path)
            continue
        water = pcmdl.load(path)
        p = to_xbox(upright(water["P"]) + origin(e))
        for models_of in water["parts"].values():
            for tex, some in models_of[0][1]:
                surface = surface_of("models/" + water["tex"][tex].lower().rsplit(".", 1)[0])
                parts_made["water"] = STILL
                for t in some:
                    tris.append((surface, *[corner(p[k], turn(np.array([0, 0, 1.0])), water["U"][k], np.full(3, 150.0), 170) for k in t]))
                    part_of.append("water")
                    whose.append(0)

    # the sky: models the PC version draws round the player
    for order, kind in enumerate(("skydome", "skyterrain")):
        path = os.path.join(textures, "models", "sky", lv.entities[0].get(kind, "none") + ".mdl")
        if not os.path.exists(path):
            continue
        sky = pcmdl.load(path)
        around = turn(upright(sky["P"]))
        around = around * ((SKY_FAR if kind == "skydome" else SKY_FAR * 0.9) / np.linalg.norm(around[:, [0, 2]], axis=1).max())
        if kind == "skydome" and around[:, 1].min() > -0.1 * SKY_FAR:
            around[around[:, 1] < around[:, 1].min() + 1, 1] = -0.5 * SKY_FAR  # or nothing is drawn where the land beyond has a gap
        parts_made[kind] = SKY
        for models_of in sky["parts"].values():
            for tex, some in models_of[0][1]:
                name = "models/" + sky["tex"][tex].lower().rsplit(".", 1)[0]
                surface = surface_of(name)
                bright = np.percentile(np.asarray(Image.open(pics[name]).convert("RGB")).max(2), 98) if name in pics else 255
                glow = np.clip(128 * 255 / max(bright, 1), 128, SKY_LIGHT)  # a day's sky would turn white
                for t in some:
                    q = around[t]
                    n = np.cross(q[1] - q[0], q[2] - q[0])
                    if np.linalg.norm(n) < 1e-6:
                        continue
                    n = n / np.linalg.norm(n) * (-1 if n @ q.mean(0) > 0 else 1)  # towards the middle
                    tris.append((surface, *[corner(q[k], n, sky["U"][t[k]], np.full(3, glow)) for k in range(3)]))
                    part_of.append(kind)
                    whose.append(0)
    pos, nrm = np.array(pos), -np.array(nrm)  # a mesh's normals and the order of its corners point into the wall
    col, uvs, tris = np.clip(col, 0, 255), np.array(uvs), np.array(tris)
    p = pos[tris[:, 1:4]]
    back = (np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) * nrm[tris[:, 1]]).sum(1) < 0
    back &= ~np.char.startswith(np.array(part_of), "prop")
    tris[back] = tris[back][:, [0, 1, 3, 2]]
    part_of, whose = np.array(part_of), np.array(whose)
    tris = np.c_[tris, whose]
    mesh_runs = []  # (mesh, corners, indices, runs)

    def wound(t, n):
        t, n = np.array(t).reshape(-1, 3, 3), np.array(n).reshape(-1, 3)
        flip = (np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]) * n).sum(1) < 0
        t[flip] = t[flip][:, [0, 2, 1]]
        return t, n
    solid, solid_n = wound(*solids["room"][:2])
    made_of = solids["room"][2]

    # the brushes that only stop players: an unseen model of its own
    clip, clip_n, unseen = [], [], ([], [], [])
    for b, (contents, _, _) in enumerate(lv.brushes):
        if contents & (CLIP | WALL):
            for _, n, p in lv.brush_faces(b):
                for k in range(1, len(p) - 1):
                    t = to_xbox(p[[0, k, k + 1]])
                    c = np.cross(t[1] - t[0], t[2] - t[0])
                    if np.linalg.norm(c) < 1e-5:
                        continue
                    t = t if c @ turn(n) > 0 else t[[0, 2, 1]]
                    if contents & WALL:
                        for x, what in zip(unseen, (t, turn(n), contents & 31)):
                            x.append(what)
                    else:
                        clip.append(t)
                        clip_n.append(turn(n))
    if unseen[0]:
        solid, solid_n, made_of = np.concatenate([solid, unseen[0]]), np.concatenate([solid_n, unseen[1]]), [*made_of, *unseen[2]]
    clip, clip_n = np.array(clip).reshape(-1, 3, 3), np.array(clip_n).reshape(-1, 3)
    def piece(name, kind, t):
        through = (col[t[0, 1], 3] < 255)
        used, at = np.unique(t[:, 1:4], return_inverse=True)
        at, groups, runs = at.reshape(-1, 3), [], []
        for k in sorted(np.unique(t[:, 0]), key=lambda k: flags[k]):
            some = [(w, at[(t[:, 0] == k) & (t[:, 4] == w)].tolist()) for w in np.unique(t[t[:, 0] == k, 4])]
            groups.append((donor_tex + k, CUT if through else flags[k], some))
        made = xb.mesh(name, kind, pos[used], nrm[used], col[used], uvs[used], groups, runs)
        mesh_runs.append((name, len(used), struct.unpack_from("<I", made, 16)[0], runs))
        return made

    def cut(t):
        """Pieces a mesh's 16-bit counts can hold, near to each other."""
        if len(t) <= PIECE:
            return [t]
        c = pos[t[:, 1:4]].mean(1)
        o = np.argsort(c[:, np.ptp(c, axis=0).argmax()], kind="stable")
        return cut(t[o[:len(t) // 2]]) + cut(t[o[len(t) // 2:]])

    # what has holes is drawn after all that is solid: its soft edges let through what is there already
    holed = np.array([f == CUT for f in flags])[tris[:, 0]] & (part_of == "room")
    part_of = np.where(holed, "cutout", part_of)
    if holed.any():
        parts_made["cutout"] = STILL
    pieces = cut(tris[part_of == "room"])
    walls_of = np.array(made_of)
    halves = [np.arange(len(solid))]  # parts of the walls a collision model's 16-bit counts can hold
    while max(map(len, halves)) > 14000:
        big = halves.pop(int(np.argmax([len(h) for h in halves])))
        c = solid[big].mean(1)
        o = big[np.argsort(c[:, np.ptp(c, axis=0).argmax()], kind="stable")]
        halves += [o[:len(o) // 2], o[len(o) // 2:]]
    first = xb.collision(solid[halves[0]], solid_n[halves[0]], walls_of[halves[0]]) + piece("room", ROOM, pieces[0]) + xb.bounds("room", 0, [solid.min((0, 1)) - 8, solid.max((0, 1)) + 8])  # all in it has to be in a room
    more, placed_things = b"", []  # models after the donor's, and (kind, place, turn, properties) of each

    def add(chunks, kind=STILL, place=(0, 0, 0), yaw=0.0, props=(), keys=None, seconds=0):
        nonlocal more
        more += chunks
        placed_things.append((kind, place, yaw, list(enumerate(props)), None if keys is None else (len(keys), round(seconds * 60), len(tracks))))
        if keys is not None:
            tracks.append(xb.track(keys))
    hollow = lambda name, kind: xb.mesh(name, kind, np.zeros((0, 3)), np.zeros((0, 3)), np.zeros((0, 4)), np.zeros((0, 2)), [])
    for i, t in enumerate(pieces[1:], 1):
        add(piece(f"room{i}", STILL, t) + xb.bounds(f"room{i}", 0, pos[np.unique(t[:, 1:4])]))
    for h in halves[1:]:
        add(xb.collision(solid[h], solid_n[h], walls_of[h]) + hollow("walls", STILL) + xb.bounds("walls", 0x10, solid[h].reshape(-1, 3)))
    if len(clip):
        add(xb.collision(clip, clip_n, np.full(len(clip), SEE_THROUGH)) + hollow("clip", STILL) + xb.bounds("clip", 0x10, clip.reshape(-1, 3)))
    for name, kind in sorted(parts_made.items(), key=lambda x: SKY_ORDER.index(x[0]) if x[0] in SKY_ORDER else 9):
        if name == "room" or kind == DOOR:
            continue
        for i, t in enumerate(cut(tris[part_of == name])):
            hard = xb.collision(*wound(*solids[name][:2]), solids[name][2]) if i == 0 and len(solids.get(name, ([],))[0]) else b""
            flag = 0 if kind == SKY else CUTOUT_FLAG if name in ("cutout", "propcut") else 0 if name == "prop" else 0x201 if name != "water" else 0x41
            add(hard + piece(name, kind, t) + xb.bounds(name, flag, pos[np.unique(t[:, 1:4])]), kind,
                props=(2, 0, 0) if kind == GLASS else (2 * SKY_ORDER.index(name), 0, 0, 0, int(name != "skydome")) if kind == SKY else ())
    for name, (props, slides, wide, lo_hi, hinge) in doors.items():
        # its own axes: x from the hinge along it, or the way it slides, y up
        lo, hi = lo_hi.min(0), lo_hi.max(0)
        along = (lo + hi) / 2 - hinge if slides is None else slides
        a = 0 if abs(along[0]) > abs(along[2]) else 2
        x = np.eye(3)[a] * np.sign(along[a])
        base = np.array([hinge[0], lo[1], hinge[2]]) if slides is None else np.where(x < 0, hi, lo) * np.abs(x) + (lo + hi) / 2 * (1 - np.abs(x)) * [1, 0, 1] + [0, lo[1], 0]
        to_own = np.array([x, [0, 1, 0], np.cross(x, [0, 1, 0])])
        t, (walls, walls_n, walls_of_door) = tris[part_of == name], solids[name]
        used, at = np.unique(t[:, 1:4], return_inverse=True)
        at, own = at.reshape(-1, 3), (pos[used] - base) @ to_own.T
        yaw = float(np.arctan2(-x[2], x[0]))
        groups = [(donor_tex + k, flags[k], at[t[:, 0] == k].tolist()) for k in sorted(np.unique(t[:, 0]), key=lambda k: flags[k])]
        walls, walls_n = wound((np.array(walls) - base) @ to_own.T, np.array(walls_n) @ to_own.T)
        add(xb.collision(walls, walls_n, walls_of_door) + xb.mesh(name, DOOR, own, nrm[used] @ to_own.T, col[used], uvs[used], groups) + xb.bounds(name, 0, own),
            DOOR, base, yaw, props, [(base, yaw + way * wide) for way in (-1, 0, 1)] if slides is None else [(base, yaw), (base + slides * wide, yaw)])
    for name, (x, hinge, lo_hi) in moved.items():
        props = list(MOVER)
        props[7], props[9] = x.code, props[9] | x.bits
        if not x.bits & (movers.BUTTON | movers.SPINS | movers.CRUSHES) and lo_hi.max(0)[1] - lo_hi.min(0)[1] > 60 * pcbsp.UNIT:
            props[9] |= NEAR_BOT
        if x.bits & (movers.BUTTON | movers.TRIGGER | movers.SPINS):
            props[5] = props[6] = 65535
        base = hinge if "rotating" in x.e["classname"] or "rot_" in x.e["classname"] else (lo_hi[0] + lo_hi[1]) / 2
        keys = [(base + to_xbox(x.start + by), np.radians(turned), turn(x.axis)) for by, turned in x.keys()]
        if x.bits & movers.TRIGGER:
            own = lo_hi - base
            chunks = hollow(name, DOOR) + xb.bounds(name, 0x10, own)
        else:
            t, (walls, walls_n, made) = tris[part_of == name], solids[name]
            used, at = np.unique(t[:, 1:4], return_inverse=True)
            at, own = at.reshape(-1, 3), pos[used] - base
            groups = [(donor_tex + k, flags[k], at[t[:, 0] == k].tolist()) for k in sorted(np.unique(t[:, 0]), key=lambda k: flags[k])]
            chunks = xb.collision(*wound(np.array(walls) - base, np.array(walls_n)), made) + xb.mesh(name, DOOR, own, nrm[used], col[used], uvs[used], groups) + xb.bounds(name, 0, own)
        add(chunks, DOOR, base, 0.0, props, keys, x.seconds)
    for lo_hi in ladders:
        lo, hi = lo_hi.min(0), lo_hi.max(0)
        thin = 0 if hi[0] - lo[0] < hi[2] - lo[2] else 2
        side = np.eye(3)[thin]
        middle = (lo + hi) / 2
        reach = lambda way: room_to(middle, way, solid)
        way = side if reach(side) > reach(-side) else -side
        half, high = (hi - lo)[2 - thin] / 2, hi[1] - lo[1] + STEP_OFF
        base = np.array([middle[0], lo[1], middle[2]]) + way * (hi - lo)[thin] / 2
        t = np.array([[[-half, 0, 0], [half, 0, 0], [half, high, 0]], [[-half, 0, 0], [half, high, 0], [-half, high, 0]]], float)
        add(xb.collision(*wound(t, [[0, 0, 1]] * 2), [5 | SEE_THROUGH] * 2) + hollow("ladder", LADDER) + xb.bounds("ladder", 0x1210, t.reshape(-1, 3)),
            LADDER, base, float(np.arctan2(way[0], way[2])), (0, 0))
    bottom = solid[..., 1].min() - 6
    everything = solid.reshape(-1, 3)
    deaths.append(np.array([[everything[:, 0].min() - 60, bottom - 2, everything[:, 2].min() - 60], [everything[:, 0].max() + 60, bottom, everything[:, 2].max() + 60]]))
    for lo_hi in deaths:
        lo, hi = lo_hi.min(0), lo_hi.max(0)
        place, t, n = (lo + hi) / 2, *box((hi - lo) / 2)
        add(xb.collision(t, n, [SEE_THROUGH] * len(t)) + hollow("death", DEATH) + xb.bounds("death", 0x10, t.reshape(-1, 3)), DEATH, place,
            props=(6, 1000, 0, 65535, 0, 0))
    print(f"{len(pos)} corners, {len(tris)} triangles in {len(pieces)} pieces, {len(solid)} solid, {len(clip)} of clip, {len(names)} textures")

    # what one stands on and cannot walk through: the walls, and the glass that does not break
    panes = [wound(*solids[k][:2]) for k, kind in parts_made.items() if kind == STILL and len(solids.get(k, ([],))[0])]
    print(sum(len(t) for t, _ in panes), "triangles of glass that does not break")
    firm, firm_n = (np.concatenate(x) for x in zip((solid, solid_n), *panes))

    def floor(p):
        """The floor below a PC point, in metres."""
        a, b, c = firm[:, 0], firm[:, 1], firm[:, 2]
        p = to_xbox(p) + [0, 0.3, 0]
        xz = lambda u, v: u[..., 0] * v[..., 2] - u[..., 2] * v[..., 0]
        d0, d1, d2 = xz(b - a, p - a), xz(c - b, p - b), xz(a - c, p - c)
        hit = (firm_n[:, 1] > 0.3) & (((d0 >= 0) & (d1 >= 0) & (d2 >= 0)) | ((d0 <= 0) & (d1 <= 0) & (d2 <= 0)))
        y = p[1] - (((p - a[hit]) * firm_n[hit]).sum(1) / firm_n[hit][:, 1])
        y = y[y <= p[1] + 0.05]
        return np.array([p[0], y.max() if len(y) else p[1] - 1.2, p[2]])

    kinds_of = lambda name: [e for e in lv.entities if e.get("classname") == name]
    spots = kinds_of("info_player_deathmatch") or kinds_of("info_ctfspawn") or kinds_of("info_player_start")
    spots = [spots[i] for i in sorted(spread([origin(e) for e in spots], STARTS))]
    starts = [(floor(origin(e)) + [0, 1.15, 0], np.pi / 2 + np.radians(float(e.get("angles", "0 0 0").split()[1]))) for e in spots]
    sides = [int(e["team_no"]) % 2 if "team_no" in e else i % 2 for i, e in enumerate(spots)]
    pickups = []
    for kinds, most in ((SLOTS, 20), (AMMO, 8), (ARMOUR, 10)):
        found = [(floor(origin(e)), kinds[e["classname"]]) for e in lv.entities if e.get("classname") in kinds]
        pickups += [found[i] for i in spread([p for p, _ in found], most)]
    hooks = [to_xbox(origin(e)) for e in lv.entities if e.get("classname") == "item_grappletarget"]
    print(len(starts), "starts,", len(pickups), "pickups,", len(hooks), "grapple points")

    def network(where):
        """The PC routes, with a point every few metres and one at every start: the Xbox version's players look for a
        point near them, and one that finds none stands still."""
        marks, links = pcbsp.waypoints(routes)
        part, spots, points, out = where.regions(), [where.near(floor(p)) for p in marks], [], []
        number = {}

        def add_point(c):
            if c not in number:
                number[c] = len(points)
                points.append(where.middle(c) + [0, 0.08, 0])
            return number[c]

        def join(way):
            n = [add_point(c) for c in where.corners(way, STEP)]
            out.extend((i, j) for i, j in zip(n, n[1:]) if i != j and (i, j) not in out and (j, i) not in out)

        # A link of the PC's may be a jump, a drop, a ladder or a shot of the grapple: none of these do here. Where one can
        # walk round, the link does.
        lost = 0
        for a, b in links:
            a, b = spots[a], spots[b]
            if a is None or b is None or part[a] != part[b]:
                lost += 1
                continue
            flat = np.hypot(a[0] - b[0], a[1] - b[1]) * ground.CELL
            way = where.route(a, {b}, flat * 1.5 + 4)
            if way:
                join(way)
            else:
                lost += 1
        # what is still apart, though one can walk there
        begins = [where.near(s - [0, 1.15, 0]) for s, _ in starts]
        goals = [where.near(p) for p, _ in pickups]
        for c in [c for c in spots + begins + goals if c is not None] + list(number):
            group = {}
            for i, j in out:
                group.setdefault(i, set()).add(j)
                group.setdefault(j, set()).add(i)
            seen, todo = {number.get(c)}, [number.get(c)]
            while todo:
                for j in group.get(todo.pop(), ()):
                    if j not in seen:
                        seen.add(j)
                        todo.append(j)
            rest = {n for n, i in number.items() if i not in seen and part[n] == part[c]}
            if rest:
                way = where.route(c, rest, 1000)
                if way:
                    join(way)
        known = len(points)
        sizes = collections.Counter(part.values())
        print(f"{lost} of {len(links)} links are no way to walk; parts of", [round(n * ground.CELL ** 2) for _, n in sizes.most_common(6)], "square metres")
        print("route points in each part", sorted(collections.Counter(part[c] for c in number).items())[:12])
        print("starts in each part", sorted(collections.Counter(-1 if c is None else part[c] for c in begins).items()))
        print("pickups in each part", sorted(collections.Counter(-1 if c is None else part[c] for c in goals).items()))
        # what lies on a crate or a table is inside the lines round it, which no way crosses, and nobody would go for it:
        # a point right there, next to where one can touch it
        raised, far = 0, 0
        cells = sorted(part)
        stand = np.array([where.middle(c) for c in cells]) + [0, 1.1, 0]
        for p, _ in pickups:
            p = p + [0, 0.1, 0]
            d = np.linalg.norm(stand - p, axis=1)
            flat, up = np.hypot(*(stand - p)[:, [0, 2]].T), p[1] - (stand[:, 1] - 1.1)
            d[(flat > ASIDE) | (up < BELOW) | (up > ABOVE)] = np.inf
            best = cells[int(d.argmin())]
            if d.min() == np.inf:
                far += 1
                print("out of reach: pickup at", np.round(p, 1))
                continue
            if best not in number:
                way = where.route(best, set(number), 60)
                if not way:
                    far += 1
                    continue
                join(way)
            if where.clear(p - [0, 0.1, 0], points[number[best]]):
                continue
            raised += 1
            points.append(p)
            out.append((len(points) - 1, number[best]))
        print(f"{raised} pickups got a point of their own, {far} are out of the computer players' reach")
        print(f"{len(points)} route points, {len(out)} links")
        return points, out

    where = ground.Ground(np.concatenate([firm, clip]), np.concatenate([firm_n, clip_n]),
                          [floor(p) for p in pcbsp.waypoints(routes)[0]] + [s - [0, 1.15, 0] for s, _ in starts])
    # a start on a roof or behind a ledge, where one only gets by a jump or the grapple, keeps the computer's players there
    # for good. Others take its place, between the routes' points far from the rest
    areas = where.regions()
    size_of = collections.Counter(areas.values())
    roomy = lambda c: c is not None and size_of[areas[c]] * 4 > size_of[0]
    kept = [i for i, (s, _) in enumerate(starts) if roomy(where.near(s - [0, 1.15, 0]))]
    print(f"{len(starts) - len(kept)} starts with no way out")
    starts, sides = [starts[i] for i in kept], [sides[i] for i in kept]
    others = [c for c in (where.near(floor(p)) for p in pcbsp.waypoints(routes)[0]) if c is not None and areas[c] == 0 and where.tight(c) <= 1.5]
    while len(starts) < FEWEST and others:
        away = [min([np.linalg.norm(where.middle(c) - s + [0, 1.15, 0]) for s, _ in starts] or [0]) for c in others]
        c = others[int(np.argmax(away))]
        if starts and max(away) < 4:
            break
        # it looks where there is most room
        views = [2 * np.pi * k / 8 for k in range(8)]
        ahead = [next((r for r in range(1, 13) if not where.clear(where.middle(c), where.middle(c) + [np.sin(v) * r, 0, np.cos(v) * r])), 13) for v in views]
        starts.append((where.middle(c) + [0, 1.15, 0], views[int(np.argmax(ahead))]))
        sides.append(len(starts) % 2)
    points, links = network(where)
    extra = len(placed_things)

    # the things a level holds: the donor's, on new spots. What the game's modes are played with keeps together as it is
    # in the donor, its groups as far from each other as they go
    things, at = [], 0
    raw = part(0x1a)
    while at + 76 <= len(raw):
        count, = struct.unpack_from("<I", raw, at + 72)
        things.append((*struct.unpack_from("<HxxiI", raw, at), np.array(struct.unpack_from("<3f", raw, at + 12)),
                       struct.unpack_from("<3f", raw, at + 24), [struct.unpack_from("<2I", raw, at + 76 + 8 * i) for i in range(count)],
                       raw[at + 36:at + 72]))
        at += 76 + 8 * count
    groups = []
    for t in things:
        if t[2] & 0xffff in (ITEM, HILL):
            near = next((g for g in groups if np.linalg.norm(g[0][3] - t[3]) < 1.5), None)
            if near:
                near.append(t)
            else:
                groups.append([t])
    inst, done = b"", set()
    for model, ident, kind, p, r, props, rest in things:
        low = kind & 0xffff
        if low in done:
            continue
        if low == ROOM and model == 0:
            # the light on players and weapons: what the floors have
            under = nrm[:, 1] < -0.7
            under[props_from:props_to] = False  # no furniture
            lit = np.average(col[under, :3], axis=0)[::-1] * GLOW
            print("light", np.rint(lit))
            props = [(k, int(np.clip(lit[k], 30, 160)) if k < 3 else 0 if k == 3 else v) for k, v in props]  # 3: no sky is seen from the room
            inst += xb.instance(model, ident, kind, p, r, props, rest)
            for i, (k, at_, yaw, values, way) in enumerate(placed_things):
                inst += xb.instance(models + i, -1, k, at_, (0, yaw, 0), values, track=way)
        elif low == START:
            for i, (s, yaw) in enumerate(starts):
                yaw = (yaw + np.pi) % (2 * np.pi) - np.pi
                inst += xb.instance(model, ident, kind, s, (0, yaw, 0), [(0, sides[i])])
            done.add(low)
        elif low == PICKUP:
            for p, values in pickups:
                inst += xb.instance(model, ident, kind, p + [0, 0.1, 0], r, list(enumerate(values)), rest)
            done.add(low)
        elif low == HOOK:
            for p in hooks:
                inst += xb.instance(model, ident, kind, p, r, props, rest)
            done.add(low)
    routed = [p for p in points if p is not None]
    bases = {int(e["team_no"]): floor(origin(e)) for e in kinds_of("info_custom_base")}
    sites = [floor(origin(e)) for e in kinds_of("info_custom_site")]
    if len(bases) == 2:
        for (model, ident, kind, p, r, props, rest), at_ in zip((t for g in groups for t in g), objectives([t for g in groups for t in g], np.array(routed), bases, sites)):
            inst += xb.instance(model, ident, kind, at_, r, props, rest)
        groups = []
    for g, i in zip(groups, spread(routed, len(groups))):
        for model, ident, kind, p, r, props, rest in g:
            inst += xb.instance(model, ident, kind, routed[i] + (p - g[0][3]), r, props, rest)

    new = old[:4]
    placed = room_done = False
    for o, t, z in parts:
        raw = old[o:o + z]
        body = raw[4:]
        if t == 0x0e:
            raw = xb.chunk(t, struct.pack("<4I", map_id, models + extra, len(tracks), donor_tex + len(names)))
        elif t == 0x10:
            raw = xb.chunk(t, body[:12 * donor_tex] + b"".join(rows))
        elif t == 0x0f:
            raw = xb.chunk(t, body[:8 * donor_tex] + struct.pack("<Ii", 0, -1) * len(names))
        elif t in (0x2e, 0x0d, 0x04) and not room_done:  # the donor's room makes way
            if not placed:
                new += b"".join(tex_chunks) + first
                placed = True
            room_done = t == 0x04
            continue
        elif t == 0x05:
            corners, walls = where.outline()
            print(f"{len(where.reached) * ground.CELL ** 2:.0f} square metres to walk on, {len(walls)} lines round them")
            raw = xb.paths(points, links, corners, walls)
        elif t == 0x1c:
            new += b"".join(tracks) + more  # after the donor's models
        elif t == 0x27:
            raw = xb.chunk(t, body[:8 * models] + body[8:16] * extra)
        elif t == 0x1a:
            raw = xb.chunk(t, inst)
        elif t == 0x26:
            raw = xb.chunk(t, struct.pack("<I", 0))
        elif t == 0x21:
            raw = xb.chunk(t, struct.pack("<I", 0))
        new += raw
    new += b"\xff" * (-len(new) % 32)
    # what the game checks before it puts the map in: the level it is made for
    open(out, "wb").write(struct.pack("<4s3I", b"NFPM", 1, map_id, len(old)) + new)
    sight(lv, seen_in, mesh_runs, out[:-4] + ".vis")
    print(out, len(new), "bytes, the donor", len(old))


if __name__ == "__main__":
    if len(sys.argv) != 6:
        raise SystemExit(__doc__)
    convert(*sys.argv[1:])
