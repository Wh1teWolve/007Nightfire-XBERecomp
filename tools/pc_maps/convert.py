"""Turns a multiplayer level of the PC version into one the Xbox version loads.

python convert.py LEVEL.bsp ROUTES.wpt TEXTURES DONOR OUT
  ROUTES    the computer players' routes of the level
  TEXTURES  folder with the PC version's textures
  DONOR     a level of the Xbox version, for its pickups and start points
The result holds the game's own material: it is for your own copies of both games, not to be passed on."""
import os
import re
import struct
import sys
import numpy as np
from PIL import Image
import ground
import pcbsp
import xboxmap as xb

ROOM, STILL, START, PICKUP, ITEM, HILL, HOOK = 0xc047, 0x8019, 0x25, 0xf0, 0x26, 0xda, 0x3a
PLAIN, CUT = 0x1e0, 0x1e8
EDGE = 96.0  # the longest wall edge, in PC units: the light is kept per corner
PIECE = 8000  # triangles in one mesh
STEP = 4.0  # metres between route points
GLOW = 1.5  # the light on players over the floors'
LIGHT = 1.0  # the PC version's light as corner colour

CLIP = 0x10000  # a brush that stops players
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

turn = lambda v: np.asarray(v, float)[..., [0, 2, 1]] * [1, 1, -1]  # up is y in the Xbox version
to_xbox = lambda p: turn(p) * pcbsp.UNIT


def material(texture):
    folder, name = texture.split("/", 1) if "/" in texture else ("", texture)
    return next((n for n, words in MATERIALS if words.search(name)), 4 if folder == "casino" else 21)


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


def split(p, limit):
    """Cuts a triangle until no edge is longer than limit. The cut of an edge depends on that edge alone."""
    todo, out = [p], []
    while todo:
        t = todo.pop()
        e = [np.linalg.norm(t[(k + 1) % 3] - t[k]) for k in range(3)]
        k = int(np.argmax(e))
        if e[k] <= limit:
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


def convert(bsp, routes, textures, donor, out):
    lv = pcbsp.Level(bsp)
    pics = find_textures(textures)
    old = open(donor, "rb").read()
    parts = list(xb.walk(old))
    part = lambda kind: next((old[o + 4:o + z] for o, t, z in parts if t == kind), b"")
    map_id, models, _, donor_tex = struct.unpack("<4I", part(0x0e))

    # what is drawn and what is solid: the level itself and its still walls
    faces = list(lv.model_faces(0))
    for e in lv.entities:
        if e.get("model", "").startswith("*") and e["classname"] in ("func_wall", "func_breakable", "func_button", "func_train"):
            faces += lv.model_faces(int(e["model"][1:]))
    names, tex_chunks, rows = [], [], []
    verts, flags, pos, nrm, col, uvs, tris = {}, [], [], [], [], [], []
    solid, solid_n, made_of = [], [], []
    size = {}
    for fi in faces:
        f = lv.faces[fi]
        if not lv.visible(f):
            continue
        n = lv.planes[f[0]]["n"].astype(float)
        name = lv.textures[f[6]]
        if name not in size:
            if name in pics:
                im = Image.open(pics[name])
                size[name] = im.size
                a = np.asarray(im.convert("RGBA"))
                hole = a[..., 3] < 128 if im.mode == "RGBA" and "{" in name and (a[..., 3] < 128).any() else None
                c, r = xb.texture(name.split("/")[-1], a[..., :3], hole)
            else:
                print("no picture for", name)
                size[name] = (64, 64)
                hole = None
                c, r = xb.texture("missing", np.full((64, 64, 3), 96, np.uint8))
            names.append(name)
            flags.append(CUT if hole is not None else PLAIN)
            tex_chunks.append(c)
            rows.append(r)
        light, surface = lv.lightmap(f), names.index(name)
        st = lv.axes[f[8]]
        for t in lv.indices[f[3]:f[3] + f[4]].reshape(-1, 3) + f[1]:
            p = lv.verts[t]
            if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) < 1e-3:
                continue
            solid.append(to_xbox(p))
            solid_n.append(turn(n))
            made_of.append(material(name))
            for q in split(p, EDGE):
                ids = []
                for v in q:
                    uv = (st[:, :3] @ v + st[:, 3]) / size[name]
                    c = np.full(3, 255.0) if light is None else sample(light, v) * LIGHT
                    key = (*np.round(v, 2), *np.round(n, 3), *np.round(uv, 4), *np.rint(c))
                    if key not in verts:
                        verts[key] = len(pos)
                        pos.append(to_xbox(v)); nrm.append(turn(n)); col.append([*c[::-1], 255]); uvs.append(uv)
                    ids.append(verts[key])
                if len(set(ids)) == 3:
                    tris.append((surface, *ids))
    pos, nrm = np.array(pos), -np.array(nrm)  # a mesh's normals and the order of its corners point into the wall
    col, uvs, tris = np.clip(col, 0, 255), np.array(uvs), np.array(tris)
    p = pos[tris[:, 1:]]
    back = (np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) * nrm[tris[:, 1]]).sum(1) < 0
    tris[back] = tris[back][:, [0, 1, 3, 2]]
    solid, solid_n = np.array(solid), np.array(solid_n)
    flip = (np.cross(solid[:, 1] - solid[:, 0], solid[:, 2] - solid[:, 0]) * solid_n).sum(1) < 0
    solid[flip] = solid[flip][:, [0, 2, 1]]

    # the brushes that only stop players: an unseen model of its own
    clip, clip_n = [], []
    for b, (contents, _, _) in enumerate(lv.brushes):
        if contents & CLIP:
            for _, n, p in lv.brush_faces(b):
                for k in range(1, len(p) - 1):
                    t = to_xbox(p[[0, k, k + 1]])
                    c = np.cross(t[1] - t[0], t[2] - t[0])
                    if np.linalg.norm(c) < 1e-5:
                        continue
                    clip.append(t if c @ turn(n) > 0 else t[[0, 2, 1]])
                    clip_n.append(turn(n))
    clip, clip_n = np.array(clip).reshape(-1, 3, 3), np.array(clip_n).reshape(-1, 3)
    def piece(name, kind, t):
        used, at = np.unique(t[:, 1:], return_inverse=True)
        at = at.reshape(-1, 3)
        groups = [(donor_tex + k, flags[k], at[t[:, 0] == k].tolist()) for k in sorted(np.unique(t[:, 0]), key=lambda k: flags[k])]
        return xb.mesh(name, kind, pos[used], nrm[used], col[used], uvs[used], groups)

    def cut(t):
        """Pieces a mesh's 16-bit counts can hold, near to each other."""
        if len(t) <= PIECE:
            return [t]
        c = pos[t[:, 1:]].mean(1)
        o = np.argsort(c[:, np.ptp(c, axis=0).argmax()], kind="stable")
        return cut(t[o[:len(t) // 2]]) + cut(t[o[len(t) // 2:]])

    pieces = cut(tris)
    room = xb.collision(solid, solid_n, made_of) + piece("room", ROOM, pieces[0]) + xb.bounds("room", 0, pos)
    more = b"".join(piece(f"room{i}", STILL, t) + xb.bounds(f"room{i}", 0, pos[np.unique(t[:, 1:])]) for i, t in enumerate(pieces) if i)
    extra = len(pieces) - 1
    if len(clip):
        more += xb.collision(clip, clip_n, np.full(len(clip), SEE_THROUGH)) + xb.mesh("clip", STILL, np.zeros((0, 3)), np.zeros((0, 3)), np.zeros((0, 4)), np.zeros((0, 2)), []) + xb.bounds("clip", 0x10, clip.reshape(-1, 3))
        extra += 1
    print(f"{len(pos)} corners, {len(tris)} triangles in {len(pieces)} pieces, {len(solid)} solid, {len(clip)} of clip, {len(names)} textures")

    def floor(p):
        """The floor below a PC point, in metres."""
        a, b, c = solid[:, 0], solid[:, 1], solid[:, 2]
        p = to_xbox(p) + [0, 0.3, 0]
        xz = lambda u, v: u[..., 0] * v[..., 2] - u[..., 2] * v[..., 0]
        d0, d1, d2 = xz(b - a, p - a), xz(c - b, p - b), xz(a - c, p - c)
        hit = (solid_n[:, 1] > 0.3) & (((d0 >= 0) & (d1 >= 0) & (d2 >= 0)) | ((d0 <= 0) & (d1 <= 0) & (d2 <= 0)))
        y = p[1] - (((p - a[hit]) * solid_n[hit]).sum(1) / solid_n[hit][:, 1])
        y = y[y <= p[1] + 0.05]
        return np.array([p[0], y.max() if len(y) else p[1] - 1.2, p[2]])

    spots = [e for e in lv.entities if e.get("classname") == "info_player_deathmatch"] or [e for e in lv.entities if e.get("classname") == "info_player_start"]
    origin = lambda e: [float(x) for x in e["origin"].split()]
    starts = [(floor(origin(e)) + [0, 1.15, 0], np.pi / 2 + np.radians(float(e.get("angles", "0 0 0").split()[1]))) for e in spots]
    pickups = []
    for kinds, most in ((SLOTS, 20), (AMMO, 8), (ARMOUR, 10)):
        found = [(floor(origin(e)), kinds[e["classname"]]) for e in lv.entities if e.get("classname") in kinds]
        pickups += [found[i] for i in spread([p for p, _ in found], most)]
    hooks = [to_xbox(origin(e)) for e in lv.entities if e.get("classname") == "item_grappletarget"]
    print(len(starts), "starts,", len(pickups), "pickups,", len(hooks), "grapple points")

    def network(where):
        """The PC routes, with a point every few metres and one at every start: the Xbox version's players look for a
        point near them, and one that finds none stands still."""
        points, links = pcbsp.waypoints(routes)
        points, out = [floor(p) + [0, 0.08, 0] for p in points], []
        for a, b in links:
            p, q = points[a], points[b]
            parts, last = int(np.ceil(np.linalg.norm(q - p) / STEP)), a
            for i in range(1, parts):
                m = p + (q - p) * i / parts
                points.append(floor(m / pcbsp.UNIT @ [[1, 0, 0], [0, 0, 1], [0, -1, 0]] + [0, 0, 24]) + [0, 0.08, 0])
                out.append((last, len(points) - 1))
                last = len(points) - 1
            out.append((last, b))
        known, alone = len(points), 0
        for s, _ in starts:
            s = s - [0, 1.07, 0]
            d = np.linalg.norm(np.array(points[:known]) - s, axis=1)
            near = [i for i in np.argsort(d)[:30] if d[i] < 12 and where.clear(s, points[i])][:2]
            alone += not near
            points.append(s)
            out += [(len(points) - 1, int(i)) for i in near]
        print(f"{len(points)} route points, {len(out)} links, {alone} starts without one")
        return points, out

    where = ground.Ground(np.concatenate([solid, clip]), np.concatenate([solid_n, clip_n]),
                          [floor(p) for p in pcbsp.waypoints(routes)[0]] + [s - [0, 1.15, 0] for s, _ in starts])
    points, links = network(where)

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
            lit = np.average(col[nrm[:, 1] < -0.7, :3], axis=0)[::-1] * GLOW
            print("light", np.rint(lit))
            props = [(k, int(np.clip(lit[k], 30, 160)) if k < 3 else v) for k, v in props]
            inst += xb.instance(model, ident, kind, p, r, props, rest)
            for i in range(1, extra + 1):
                inst += xb.instance(models + i - 1, -1, STILL, (0, 0, 0), (0, 0, 0), [])
        elif low == START:
            for i, (s, yaw) in enumerate(starts):
                yaw = (yaw + np.pi) % (2 * np.pi) - np.pi
                inst += xb.instance(model, ident, kind, s, (0, yaw, 0), [(0, i % 2)])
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
    for g, i in zip(groups, spread(routed, len(groups))):
        for model, ident, kind, p, r, props, rest in g:
            inst += xb.instance(model, ident, kind, routed[i] + (p - g[0][3]), r, props, rest)

    new = old[:4]
    placed = room_done = False
    for o, t, z in parts:
        raw = old[o:o + z]
        body = raw[4:]
        if t == 0x0e:
            raw = xb.chunk(t, struct.pack("<4I", map_id, models + extra, 0, donor_tex + len(names)))
        elif t == 0x10:
            raw = xb.chunk(t, body[:12 * donor_tex] + b"".join(rows))
        elif t == 0x0f:
            raw = xb.chunk(t, body[:8 * donor_tex] + struct.pack("<Ii", 0, -1) * len(names))
        elif t in (0x2e, 0x0d, 0x04) and not room_done:  # the donor's room makes way
            if not placed:
                new += b"".join(tex_chunks) + room
                placed = True
            room_done = t == 0x04
            continue
        elif t == 0x05:
            corners, walls = where.outline()
            print(f"{len(where.reached) * ground.CELL ** 2:.0f} square metres to walk on, {len(walls)} lines round them")
            raw = xb.paths(points, links, corners, walls)
        elif t == 0x1c:
            new += more  # after the donor's models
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
    print(out, len(new), "bytes, the donor", len(old))


if __name__ == "__main__":
    if len(sys.argv) != 6:
        raise SystemExit(__doc__)
    convert(*sys.argv[1:])
