"""Turns a multiplayer level of the PC version into one the Xbox version loads.

python convert.py LEVEL.bsp ROUTES.wpt PCFILES DONOR OUT
  ROUTES    the computer players' routes of the level
  PCFILES   folder with the PC version's textures\ and models\
  DONOR     a level of the Xbox version, for its pickups and start points
The result holds the game's own material: it is for your own copies of both games, not to be passed on."""
import atexit
import collections
import itertools
import os
import re
import shutil
import struct
import sys
import tempfile
import numpy as np
from PIL import Image
import fuel_drum
import ground
import movers
import pcbsp
import pcmdl
import xboxmap as xb

ROOM, STILL, START, PICKUP, ITEM, HILL, HOOK = 0xc047, 0x8019, 0x25, 0xf0, 0x26, 0xda, 0x3a
GLASS, LADDER, DEATH, SKY, DOOR = 0x20, 0x22, 0xe4, 0x2a, 0xdb
# The PC version's red barrels, which explode when shot, are brushes of the level's own. Each is made a thing the game
# breaks (BREAKS): as its own maps' oil barrels, it makes none in a match unless its Explosive Scenery rule is on (0x20040
# reads it at 0x26006C), and they have the properties those of its matches have (the last two: how it goes off, health)
# A broken thing's model is another, of kind BROKEN, which the models' table (chunk 0x27) names for it, as for the oil
# barrel's in the maps. A red barrel that stands is drawn as a drum of ours and leaves a burst one (fuel_drum.py); of any
# other, and of one on top of another, nothing is left but the game's explosion and debris
BREAKS, BROKEN = 0xe1, 0x2031
RED_BARREL = re.compile(r"barrel_(side|top)_boom")
BARREL_PROPS = (0, 0, 7, 0, 0, 300, 0)
# a door's properties: turns or slides, then as the game's own have them; 5 and 6 are the sounds it opens and shuts with
TURNS, SLIDES = (0, 0, 0, 0, 1, 285, 284, 65535, 1, 2, 0, 0), (2, 0, 0, 0, 1, 23, 24, 65535, 1, 2, 0, 0)
# Goes up with every change to what the maps are made as. The setup makes the PC version's maps again when it does
# (tools/setup/setup.py), custom.py the player's own (as the game asks, src/game/pc_maps.cpp)
MADE_AS = 13
# and these alone, by their name, are made otherwise since then: their red barrels
LATER = {"caviar": 14, "island": 14, "power": 14}
# Power Station's mini helicopter was in a closed shelf. The other maps' have room enough, checked in each, and stay where
# they are: two players' maps have to be the same, and those are not made again
MOVES_VEHICLE = "_power.bsp"
# The PC version's grapple points are on the wall or ceiling they hang from, where the game's look at them and its grapple
# shots meet the wall first: each stands this far out from it, along the way it faces
HOOK_OUT = 0.5
STEP_OFF = 0.45  # a ladder goes on this far above its own top: the game lets go of it below the floor there
LETS_GO = 1.78  # the room there has to be over a ladder's end for the game to let go of who climbs it
# The game holds a climber in the ladder's box (0xAEB30), whose face is where they climb. The PC version's ladder boxes are
# thin and against the wall, as are ours out of the water: there the view went into the wall. They stand this far out
STANDOFF = 0.4
PLAIN, CUT = 0x1e0, 0x1e8
CUTOUT_FLAG = 1  # drawn after what is solid
EDGE = 96.0  # the longest wall edge, in PC units: the light is kept per corner
SOLID_LEAF = 2  # inside a wall
PIECE = 8000  # triangles in one mesh
STARTS = 32  # the most the game's own levels have
FEWEST = 16
ANYONE = 2  # a start's side: for matches without teams. The console's game drops these, src/game/pc_maps.cpp lets them in
PLAIN_WALL, FENCE, BOUND = 1, 2, 3  # what is solid: to all, only to who walks, and that also not seen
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
# A dome's lake under the horizon (Caviar's) keeps the PC version's light, as water at night has it: as light as the sky
# where it meets the land beyond, darker nearer, at LAKE_NEAR of that from LAKE_DEEP below the horizon on
LAKE, LAKE_NEAR, LAKE_DEEP = re.compile(r"waterbotm"), 0.45, 0.06
SKY_ORDER = ["skydome", "skyterrain"]  # its clouds are left out: they drift, and some are flashes of lightning

# the models that stand about in a level: lamp posts, trees, furniture. What breaks in the PC version just stands here
PROPS = ("item_generic", "item_breakable", "physics_lantern")
# They stop players and shots by their own triangles, as on the PC, but for what one would only catch on: lamps on walls
# and ceilings, bushes, signs, and what is smaller than this every way. Of a tree only its trunk stops one.
LOOSE_PROP = re.compile(r"light|lamp|bush|clump|foliage|plant|grass|flower|ivy|vine|cable|wire|rope|flag|banner|sign|poster|"
                        r"cork_board|alarm_panel|card|antenna|glow|smoke|steam|cobweb|paper", re.I)
SMALL_PROP = 0.45  # metres
BOXED = 2.0  # metres: a prop no bigger stops one by its box, a dozen triangles, not its hundreds
# What breaks in the PC version and is no pane: each is a thing of its own the game takes hits for, of the kind of its
# windows, and src/game/pc_props.cpp does what the PC version did with it when hit. By its entity's keys: it comes apart
# (SHATTERS), another model of it is shown from then on, with splinters (WRECKED), or it swings or falls (MOVES).
# Monitors break as all of the game's do (src/game/map_monitors.cpp). The end of the map's .vis tells how (how_props_break).
SHATTERS, WRECKED, MOVES = 0, 1, 2
SCREENS = re.compile(r"monitor|^pc\d*\.")
SHELL = 0.015  # metres it stands out from what stops one where it stands, which stays: what is solid here is as it was
SPLINTERS = 8
BREAKS_AS = (2, r"scroll|paint|cork|lantern"), (6, "keyboard|fuse"), (16, "chandelier"), (4, "chair|desk")  # materials, by name
TRUNK = 2.5  # metres of a tree from its foot that stop one
# Water one could swim in on the PC. Shallow water gets a floor one wades on, as deep as WADE at most. Deeper water than
# SWIM is the game's own water (a thing of kind WATER sets the water level of its room): one sinks slowly in it, swims up
# with jump, runs out of air under it (src/game/pc_water.cpp), and climbs out by ladders, which are added along its walls
# wherever one is not within LADDER_GAP of another.
WADE, SWIM = 1.0, 1.5  # metres
WATER = 0x8017
LADDER_GAP = 18.0  # metres
LADDER_WIDE = 1.1
# A door that hangs open with less room under it than one crouched needs here (the PC's players crouch lower) is lifted to
# leave CROUCHED_ROOM. More room than PC_CROUCH it had to have, or it was never meant to be gone under.
PC_CROUCH, CROUCHED_ROOM = 0.9, 1.5  # metres
BELT, LID = re.compile(r"conveyor"), 0.3  # a low opening over a conveyor belt is crawled through; its lid's thickness, metres
HANGING = re.compile(r"garage_?door|shutter|roll_?door", re.I)  # other pictures named for doors trim walls
POND, POND_MARK = "_pond", bytes((0x86, 0x19, 0x65, 0x11)) + b"POND"  # water to the renderer (src/d3d/surfaces.cpp), as dark a block as the rest
TILED, TILED_MARK = "_tiled", b"RWGROUND"  # a RetroWars map's ground, two pictures in one (src/d3d/paint.cpp)
# begins the name of a wall's picture whose corners' colours are places in the map's picture of light (src/d3d/wall_light.h)
LIT = "lit_"
GLOWS = 200.0  # the light on what shines by itself
DIMMEST = 24.0

turn = lambda v: np.asarray(v, float)[..., [0, 2, 1]] * [1, 1, -1]  # up is y in the Xbox version
to_xbox = lambda p: turn(p) * pcbsp.UNIT
from_xbox = lambda p: np.asarray(p, float)[..., [0, 2, 1]] * [1, -1, 1] / pcbsp.UNIT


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


def walk_bounds(level):
    field = level.entities[0].get("imported_walk_bounds")
    if field:
        x0, y0, x1, y1 = map(float, field.split())
        return to_xbox([x0, y1, -np.inf]), to_xbox([x1, y0, np.inf])
    return None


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


def one_way(e):
    """The way a PC door that opens one way only (16) turns: 1 as its distance goes, anticlockwise from above, -1 back (2);
    0 for one that opens away from whoever opens it."""
    return 0 if e["classname"] != "func_door_rotating" or not door_flags(e) & 16 else -1 if door_flags(e) & 2 else 1


def turns(base, yaw, wide, x, one):
    """A hinged door's keys: open, shut, open. The game turns it to the end of its track that is away from whoever opens it
    (0x2F1F0), and sends those of its group the same way along theirs (0x2F7E0): each door's last key turns it to the same
    side of its doorway, +x or +z, so both leaves of a double door open away together. At its last key the free edge has
    gone toward y cross x; a one-way door opens the PC's way at both."""
    if one:
        return [(base, yaw + one * wide), (base, yaw), (base, yaw + one * wide)]
    side = 1 if np.cross([0, 1, 0], x).sum() > 0 else -1
    return [(base, yaw + way * side * wide) for way in (-1, 0, 1)]


def made_picture(pics, name, rgb):
    """A picture made while the map is: it goes into the map itself, not into the folders."""
    if name not in pics:
        scratch = tempfile.mkdtemp(prefix="nf_water_")
        atexit.register(shutil.rmtree, scratch, True)
        pics[name] = os.path.join(scratch, name.split("/")[-1] + ".png")
        Image.fromarray(rgb).save(pics[name])
    return name


def pod_picture(side=256):
    """One of Caviar's fish farm pens, from above, for a square of its water: a floating rope ring with buoys on it and a
    net across it, on black. The renderer lays this over its water (src/d3d/surface_hlsl.h): black is open water."""
    u = (np.arange(side) + 0.5) / side
    x, y = np.meshgrid(u, u)
    ring, round_ = 0.035, 0.24  # the ring's distance in from the square's edge, its corners' radius, of the side
    half = 0.5 - ring
    qx, qy = np.abs(x - 0.5) - (half - round_), np.abs(y - 0.5) - (half - round_)
    inside = round_ - (np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0))
    rgb = np.zeros((side, side, 3))
    # the net: thin cords on the diagonals, fading toward the middle, where it hangs deeper
    mesh = side / 22
    a, b = (x + y) * side / mesh, (x - y) * side / mesh
    cord = np.maximum(np.clip(1 - np.abs(a - np.round(a)) * mesh / 0.9, 0, 1), np.clip(1 - np.abs(b - np.round(b)) * mesh / 0.9, 0, 1))
    deep = np.clip(inside / 0.25, 0, 1)
    net = cord * (inside > 0) * (0.9 - 0.5 * deep)
    rgb += net[..., None] * np.array([70, 80, 72.0])
    # the ring: a dark rope, a little lit along its top
    rope = np.clip(1 - np.abs(inside) * side / 4.0, 0, 1)
    rgb = np.maximum(rgb, rope[..., None] * np.array([92, 82, 64.0]))
    # buoys on the ring: white and orange in turn
    on = np.argwhere(np.abs(inside) * side < 0.6)  # the rope's middle, as rows and columns
    turn = np.arctan2(on[:, 0] + 0.5 - side / 2, on[:, 1] + 0.5 - side / 2)
    for k, t in enumerate(np.linspace(-np.pi, np.pi, 16, endpoint=False) + 0.2):
        cy, cx = (on[np.argmin(np.abs(np.angle(np.exp(1j * (turn - t)))))] + 0.5) / side
        d = np.hypot(x - cx, y - cy) * side
        ball = np.clip(1 - d / 5.5, 0, 1) ** 0.6
        colour = np.array([196, 192, 182.0]) if k % 2 else np.array([204, 96, 30.0])
        shade = 0.6 + 0.4 * np.clip(1 - np.hypot(x - cx + 1.5 / side, y - cy + 1.5 / side) * side / 4, 0, 1)
        rgb = np.where((ball > 0.05)[..., None], np.maximum(rgb, ball[..., None] * colour * shade[..., None]), rgb)
    return np.clip(np.rint(rgb), 0, 255).astype(np.uint8)


def grate(lv, ids):
    """Whether a breakable is all of pictures with holes: a vent's grate."""
    seen = [lv.faces[i] for i in ids if lv.visible(lv.faces[i])]
    return bool(seen) and all(lv.materials[f[7]] == "wld_masked" for f in seen)


def hanging_doors(lv):
    """The level's faces of doors that hang half open, too low to crouch under here: {face: (its bottom, how far it goes
    up)}, in PC units. The door is the faces within its picture's slab."""
    unit = lambda m: m / pcbsp.UNIT
    level = [i for i in lv.model_faces(0) if lv.visible(lv.faces[i])]
    at = {i: lv.verts[lv.faces[i][1]:lv.faces[i][1] + lv.faces[i][2]] for i in level}
    up = lambda i: lv.planes[lv.faces[i][0]]["n"]
    floors = [i for i in level if up(i)[2] > 0.7]

    def floor_under(x, y, below):
        best = -np.inf
        for i in floors:
            v = at[i]
            if v[:, 2].max() >= below or not (v[:, 0].min() <= x <= v[:, 0].max() and v[:, 1].min() <= y <= v[:, 1].max()):
                continue
            d = np.roll(v, -1, 0) - v
            side = d[:, 0] * (y - v[:, 1]) - d[:, 1] * (x - v[:, 0])
            if (side >= -1e-3).all() or (side <= 1e-3).all():
                best = max(best, v[:, 2].mean())
        return best
    out = {}
    for i in level:
        name, n = lv.textures[lv.faces[i][6]], up(i)
        if not HANGING.search(name) or abs(n[2]) > 0.1:
            continue
        lo, hi = at[i].min(0), at[i].max(0)
        if np.hypot(*(hi - lo)[:2]) < unit(2.0):
            continue  # not one to go under
        room = lo[2] - floor_under((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2] - 1)
        if not unit(PC_CROUCH) <= room < unit(CROUCHED_ROOM):
            continue
        slab = np.abs(n) * 16 + 1
        for k in level:
            v = at[k]
            if (v >= lo - slab).all() and (v <= hi + slab).all():
                out[k] = (lo[2], unit(CROUCHED_ROOM) - room)
        print(f"a door hangs {room * pcbsp.UNIT:.2f} m over the floor at {np.round(to_xbox((lo + hi) / 2), 1)}: lifted to {CROUCHED_ROOM} m")
    return out


def low_vents(lv):
    """The vents behind grates, and the openings conveyor belts run through, too low for one crawling here, whose view
    went into their ceilings: [(the ceiling's height, how far it goes up, its faces' corners, the top of what goes up
    with it)], in PC units. A vent is the ceilings next to a grate or over a belt, at one height, from 1 to 1.4 m over
    their floors; they go up to CROUCHED_ROOM, or as far as the floor over them leaves room for. A thin lid on one (a
    belt's housing) goes up with it, but not the floor of a room over it, which goes on beside it at the same height:
    lifted, Caviar's stood 0.28 m over its own doorway."""
    unit = lambda m: m / pcbsp.UNIT
    level = [i for i in lv.model_faces(0) if lv.visible(lv.faces[i])]
    at = {i: lv.verts[lv.faces[i][1]:lv.faces[i][1] + lv.faces[i][2]] for i in level}
    up = lambda i: lv.planes[lv.faces[i][0]]["n"]
    floors = [i for i in level if up(i)[2] > 0.7]

    def inside(v, x, y):
        if not (v[:, 0].min() <= x <= v[:, 0].max() and v[:, 1].min() <= y <= v[:, 1].max()):
            return False
        d = np.roll(v, -1, 0) - v
        side = d[:, 0] * (y - v[:, 1]) - d[:, 1] * (x - v[:, 0])
        return (side >= -1e-3).all() or (side <= 1e-3).all()
    grates = []
    for e in lv.entities:
        m = int(e["model"][1:]) if e.get("model", "").startswith("*") else 0
        if e.get("classname") == "func_breakable" and m and grate(lv, lv.model_faces(m)):
            grates.append((np.array(lv.models[m][:3]), np.array(lv.models[m][3:6])))
    # the floors' boxes, so that each ceiling tries only those under or over it: a big outdoor level has thousands of
    # each, and trying every pair took hours
    corner_lo = np.array([at[k][:, :2].min(0) for k in floors]).reshape(-1, 2)
    corner_hi = np.array([at[k][:, :2].max(0) for k in floors]).reshape(-1, 2)
    box_lo, box_hi = (np.array([getattr(at[k], end)(0) for k in floors]).reshape(-1, 3) for end in ("min", "max"))

    def goes_on(k):
        """Whether another floor lies beside this one at its height, along at least a doorway's width of its edge."""
        lo, hi = at[k].min(0), at[k].max(0)
        along = np.minimum(box_hi, hi)[:, :2] - np.maximum(box_lo, lo)[:, :2]
        beside = (np.abs(box_lo[:, 2] - lo[2]) < 0.5) & (np.abs(box_hi[:, 2] - hi[2]) < 0.5) & (along > -1).all(1) & (along.max(1) >= unit(0.7))
        return bool((beside & (np.array(floors) != k)).any())
    low = {}
    for i in level:
        if up(i)[2] > -0.7:
            continue
        v = at[i]
        z, (x, y) = v[:, 2].mean(), v[:, :2].mean(0)
        column = [floors[n] for n in np.flatnonzero((corner_lo <= [x, y]).all(1) & ([x, y] <= corner_hi).all(1))]
        below = [k for k in column if at[k][:, 2].max() < z - 1 and inside(at[k], x, y)]
        under = [at[k][:, 2].mean() for k in below]
        over = [at[k][:, 2].mean() for k in column if at[k][:, 2].min() > z + 0.5 and inside(at[k], x, y)]
        if under and unit(1.0) <= z - max(under) < unit(1.4):
            belt = BELT.search(lv.textures[lv.faces[max(below, key=lambda k: at[k][:, 2].mean())][6]])
            lid = [at[k][:, 2].mean() for k in column if 0 < at[k][:, 2].mean() - z <= unit(LID) and inside(at[k], x, y) and not goes_on(k)]
            top = max(lid, default=z)
            over = [at[k][:, 2].mean() for k in column if at[k][:, 2].min() > top + 0.5 and inside(at[k], x, y)]
            low[i] = (z, max(under), min(over, default=np.inf), bool(belt), top)
    # those at one height that touch, together
    groups = []
    for i in low:
        lo, hi = at[i].min(0), at[i].max(0)
        near = [k for k, g in enumerate(groups) if abs(g[0] - low[i][0]) < 1 and (lo[:2] <= g[2][:2] + 1).all() and (g[1][:2] <= hi[:2] + 1).all()]
        g = [low[i][0], lo, hi, [i]]
        for other in (groups[k] for k in near):
            g = [g[0], np.minimum(g[1], other[1]), np.maximum(g[2], other[2]), g[3] + other[3]]
        groups = [h for k, h in enumerate(groups) if k not in near] + [g]
    out = []
    for z, lo, hi, ids in groups:
        belt = all(low[i][3] for i in ids)
        if not belt and not any((gl <= hi + 24).all() and (lo <= gh + 24).all() for gl, gh in grates):
            continue
        top = max(low[i][4] for i in ids) if belt else z
        by = min(min(unit(CROUCHED_ROOM) - (z - low[i][1]), low[i][2] - top - 2) for i in ids)
        if by > 1:
            out.append((z, by, [at[i][:, :2] for i in ids], top))
            print(f"{'an opening over a belt' if belt else 'a vent'} {(z - low[ids[0]][1]) * pcbsp.UNIT:.2f} m high at {np.round(to_xbox((lo + hi) / 2), 1)}: its ceiling {by * pcbsp.UNIT:.2f} m higher")
    return out


def barycentric(p, v):
    """v's weights from the corners of the triangle p."""
    a, b = p[1] - p[0], p[2] - p[0]
    n = np.cross(a, b)
    nn = max(n @ n, 1e-12)
    w1, w2 = np.cross(v - p[0], b) @ n / nn, np.cross(a, v - p[0]) @ n / nn
    return np.array([1 - w1 - w2, w1, w2])


def cut_openings(p, n, cuts):
    """The triangle p, of a face whose plane's normal is n, less what of it is in the boxes cuts [(lo, hi)]: where an
    opening over a belt goes up (low_vents), the wall it passes through is cut to its new height. As triangles."""
    if abs(n[2]) > 0.3 or not cuts:
        return [p]
    pieces = [p]
    for lo, hi in cuts:
        if (p.max(0) <= lo).any() or (p.min(0) >= hi).any():
            continue
        outside, kept = [], []
        for poly in pieces:
            inside = poly
            for axis in (0, 1, 2):
                for bound, way in ((lo[axis], 1), (hi[axis], -1)):
                    d = (inside[:, axis] - bound) * way  # >= 0 on the box's side
                    if len(inside) < 3:
                        break
                    out_part, in_part = [], []
                    for k in range(len(inside)):
                        a, b, da, db = inside[k], inside[(k + 1) % len(inside)], d[k], d[(k + 1) % len(inside)]
                        (in_part if da >= 0 else out_part).append(a)
                        if (da >= 0) != (db >= 0):
                            c = a + (b - a) * (da / (da - db))
                            in_part.append(c)
                            out_part.append(c)
                    if len(out_part) >= 3:
                        outside.append(np.array(out_part))
                    inside = np.array(in_part) if in_part else np.zeros((0, 3))
        pieces = outside
    return [np.array([q[0], q[k], q[k + 1]]) for q in pieces for k in range(1, len(q) - 1)]


def raised_in_vents(p, vents):
    """p, its corners at the ceiling of a low vent (low_vents) or the tops of its walls lifted with the ceiling."""
    p = p.copy()
    for z, by, polys, top in vents:
        for k, v in enumerate(p):
            if not z - 0.5 <= v[2] <= top + 0.5:
                continue
            reach = 1 if v[2] < z + 0.5 else LID / pcbsp.UNIT  # a lid reaches out over the walls round the opening
            for poly in polys:
                d = np.roll(poly, -1, 0) - poly
                side = d[:, 0] * (v[1] - poly[:, 1]) - d[:, 1] * (v[0] - poly[:, 0])
                t = np.clip(((v[:2] - poly) * d).sum(1) / np.maximum((d * d).sum(1), 1e-9), 0, 1)
                gap = np.linalg.norm(poly + d * t[:, None] - v[:2], axis=1).min()
                if (side >= -1e-3).all() or (side <= 1e-3).all() or gap < reach:
                    p[k, 2] += by
                    break
    return p


def grapple_facing(lv, e):
    """The way a grapple point faces, away from what it is on, in the Xbox version's axes. Its angles say it (the PC's
    pitch, -90 for one on a ceiling, and yaw), unless that way is no room before a wall: then the way among the six axes
    that is."""
    pitch, yaw = np.radians([float(a) for a in e.get("angles", "0 0 0").split()[:2]])
    ahead = np.array([np.cos(pitch) * np.cos(yaw), np.cos(pitch) * np.sin(yaw), np.sin(pitch)])
    at = np.array([float(x) for x in e.get("origin", "0 0 0").split()])

    def open_at(q):
        i = 0
        while i >= 0:
            plane = lv.planes[lv.nodes["plane"][i]]
            i = int(lv.nodes["sides"][i][0 if q @ plane["n"] - plane["d"] >= 0 else 1])
        return lv.leaves["kind"][-1 - i] != SOLID_LEAF
    for way in (ahead, *np.vstack([np.eye(3), -np.eye(3)])):  # the angles' way first
        if open_at(at + way * 12) and not open_at(at - way * 12):
            ahead = way
            break
    f = to_xbox(ahead) - to_xbox(np.zeros(3))
    return f / np.linalg.norm(f)


def grapple_turn(f):
    """A grapple point's turn, as the Xbox version's levels have it: (the turn as angles, its quaternion's rest), which
    takes the model's +y, the plate it hangs by (its loop is at -y), to the wall or ceiling, against f. Their quaternion
    turns the other way to their angles: a point on a wall facing -z has the angles (pi/2, 0, 0), one under a ceiling
    none (Phoenix Base's points; the plate's side is the model's wide end)."""
    to = -np.asarray(f, float)
    axis = np.array([to[2], 0.0, -to[0]])
    angle = np.arccos(np.clip(to[1], -1, 1))
    axis = axis / np.linalg.norm(axis) if np.linalg.norm(axis) > 1e-6 else np.array([1.0, 0, 0])
    q = (*(-axis * np.sin(angle / 2)), np.cos(angle / 2))
    return tuple(axis * angle), struct.pack("<7f", *q, 1, 1, 1)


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


def floor_at(p, below, tris, normals):
    """The height of the highest floor under a point that is lower than below, or -inf."""
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    xz = lambda u, v: u[..., 0] * v[..., 2] - u[..., 2] * v[..., 0]
    d0, d1, d2 = xz(b - a, p - a), xz(c - b, p - b), xz(a - c, p - c)
    hit = (normals[:, 1] > 0.7) & (((d0 >= 0) & (d1 >= 0) & (d2 >= 0)) | ((d0 <= 0) & (d1 <= 0) & (d2 <= 0)))
    y = p[1] - (((p - a[hit]) * normals[hit]).sum(1) / normals[hit][:, 1])
    y = y[y < below]
    return y.max() if len(y) else -np.inf


def ladder_slab(lv, m, at):
    """A ladder of the level (m: its model, at: its origin) is a thin board standing up, not always square to the level's
    axes (some on Jungle and Island stand at 45 and 27 degrees). Which way its flat sides face, and its middle, half its
    width and its thickness along that, in metres: (way, middle, half, thick). Its faces have planes and no corners: its
    outline seen from above is its box cut by its upright planes, and its flat sides are the two closest together."""
    lo, hi = np.array(lv.models[m][:3]) + at, np.array(lv.models[m][3:6]) + at
    outline = np.array([[lo[0], lo[1]], [hi[0], lo[1]], [hi[0], hi[1]], [lo[0], hi[1]]])
    upright = []
    for i in lv.model_faces(m):
        plane = lv.planes[lv.faces[i][0]]
        n = np.array(plane["n"][:2], float)
        if abs(plane["n"][2]) < 0.1 and np.linalg.norm(n) > 0.5:
            d = float(plane["d"]) + n @ at[:2]
            upright.append(n / np.linalg.norm(n))
            keep, out = outline @ n <= d + 1e-6, []
            for k in range(len(outline)):  # the outline's part behind the plane
                p, q = outline[k], outline[(k + 1) % len(outline)]
                if keep[k]:
                    out.append(p)
                if keep[k] != keep[(k + 1) % len(outline)]:
                    t = (d - p @ n) / ((q - p) @ n)
                    out.append(p + (q - p) * t)
            outline = np.array(out)
    if not upright:
        upright = [np.array([1.0, 0]), np.array([0, 1.0])]
    span = lambda n: (outline @ n).max() - (outline @ n).min()
    n = min(upright, key=span)
    across = np.array([-n[1], n[0]])
    a, b = outline @ n, outline @ across
    middle = n * (a.min() + a.max()) / 2 + across * (b.min() + b.max()) / 2
    flat = lambda v: turn([v[0], v[1], 0.0])
    return flat(n), to_xbox([middle[0], middle[1], 0.0]), (b.max() - b.min()) / 2 * pcbsp.UNIT, span(n) * pcbsp.UNIT


def imported_ladder(e, solid):
    """A ladder of an importer, known by its place, the way it is climbed from and its own height, half its width and
    those in metres: its board from the floor in front of it to the edge one gets off over: (base, way, half, high). None
    when it is for show, with nowhere to get off."""
    low, high, half = (float(x) for x in e["reach"].split())
    base = to_xbox([float(x) for x in e["origin"].split()])
    way = turn([float(x) for x in e["way"].split()])
    at = lambda out, y: base + way * out + [0, y, 0]
    down = np.array([0, -1.0, 0])
    bottom = max(high - room_to(at(0.5, high), down, solid), low - 2)  # some hang above the floor, some go on under it
    floors = [high + 0.2 - room_to(at(-back, high + 0.2), down, solid) for back in np.arange(3, 13) / 10]
    top = max(floors)
    while top < high + 0.5 and room_to(at(0.3, top + 0.15), -way, solid) < 1.3:  # over a thin edge too
        top += 0.1
    if top < bottom + 1 or top >= high + 0.5:
        print(f"a ladder at {np.round(base, 1)} is for show")
        return None
    print(f"a ladder at {np.round(base, 1)}, climbed facing {np.round(-way[[0, 2]], 2)}, {top - bottom:.2f} m from {bottom - low:+.2f} to {top - high:+.2f} of its own")
    # under a low ceiling the head meets it before the feet are as far over the edge as STEP_OFF takes them
    over = room_to(at(0.5, top - 1), -down, solid) - 1 - LETS_GO
    return base + [0, bottom, 0], way, half, top - bottom + min(over - STEP_OFF, 0)


def pool_ladders(water, walls, normals, have):
    """Where ladders go out of deep water (water: its triangles), the farthest from those there are (have: their places)
    first, until none is LADDER_GAP away from all: [(box from the floor of the water to the top of its side, way out)]."""
    level, step = water[0, 0, 1], 0.5
    xz = water[..., [0, 2]]
    lo, hi = xz.reshape(-1, 2).min(0), xz.reshape(-1, 2).max(0)

    def wet(x, z):
        a, b, c = xz[:, 0], xz[:, 1], xz[:, 2]
        cross = lambda u, v: (v[:, 0] - u[:, 0]) * (z - u[:, 1]) - (v[:, 1] - u[:, 1]) * (x - u[:, 0])
        d0, d1, d2 = cross(a, b), cross(b, c), cross(c, a)
        return bool((((d0 >= 0) & (d1 >= 0) & (d2 >= 0)) | ((d0 <= 0) & (d1 <= 0) & (d2 <= 0))).any())
    near = (walls[..., 1].max(1) > level - 15) & (walls[..., 1].min(1) < level + 8)
    near &= (walls[..., 0].max(1) > lo[0] - 3) & (walls[..., 0].min(1) < hi[0] + 3)
    near &= (walls[..., 2].max(1) > lo[1] - 3) & (walls[..., 2].min(1) < hi[1] + 3)
    walls, normals = walls[near], normals[near]
    up = np.array([0, 1.0, 0])
    found = []
    for x in np.arange(lo[0] + step / 2, hi[0], step):
        for z in np.arange(lo[1] + step / 2, hi[1], step):
            if not wet(x, z):
                continue
            for way in (np.array([1.0, 0, 0]), np.array([-1.0, 0, 0]), np.array([0, 0, 1.0]), np.array([0, 0, -1.0])):
                p = np.array([x, level - 0.3, z])
                far = room_to(p, way, walls)
                if far > step:
                    continue
                side = np.array([-way[2], 0, way[0]])
                if any(abs(room_to(p + side * s * LADDER_WIDE / 2, way, walls) - far) > 0.08 for s in (-1, 1)):
                    continue  # a corner, or what stands out of the side
                at = p + way * far
                top = floor_at(at + way * 0.6, level + 7, walls, normals)
                if not level + 1.0 < top < level + 7:  # what is lower one climbs out onto
                    continue
                edge = np.array([at[0], top + 0.5, at[2]]) - way * 0.3
                if room_to(edge, way, walls) < 1.2 or room_to(edge + way * 0.9, up, walls) < 2.0:
                    continue  # a rail at the top, or no room to stand there
                climb = [at - way * (STANDOFF + out) + side * s * LADDER_WIDE / 2 + [0, -1.0, 0] for out in (0.1, 0.3, 0.6) for s in (-1, 0, 1)]
                if min(room_to(c, up, walls) for c in climb) < top - level + 2.5:
                    continue  # something over the water where one climbs, as a grate
                beside = [room_to(at - way * (STANDOFF + 0.3) + [0, y, 0], side * s, walls) for y in (-1.0, (top - at[1]) / 2) for s in (-1, 1)]
                if min(beside) < LADDER_WIDE / 2 + 0.3:
                    continue  # a wall at its side, which one would climb into
                bottom = floor_at(at - way * 0.35, level, walls, normals)
                if bottom == -np.inf:
                    continue
                found.append((at, way, top, bottom))
    print(len(found), "places for ladders out of the water")
    taken, out = [np.asarray(h)[[0, 2]] for h in have], []
    while found:
        far = [min((np.linalg.norm(at[[0, 2]] - t) for t in taken), default=np.inf) for at, _, _, _ in found]
        k = int(np.argmax(far))
        if far[k] < LADDER_GAP:
            break
        at, way, top, bottom = found.pop(k)
        taken.append(at[[0, 2]])
        side = np.abs(np.array([-way[2], 0, way[0]])) * LADDER_WIDE / 2
        out.append((np.array([at - side + [0, bottom - at[1], 0], at - way * 0.05 + side + [0, top - at[1], 0]]), -way))
        print(f"a ladder out of the water at {np.round(at[[0, 2]], 1)}, {bottom:.2f} to {top:.2f}, climbed facing {np.round(way[[0, 2]], 2)}")
    return out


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


def way_to_break(e, files):
    """How the PC version breaks what stands there, None for what it does not or that a shot does not change."""
    name = os.path.basename(e.get("model", "")).lower()
    if e.get("classname") != "item_breakable" or SCREENS.search(name) or name not in files:
        return None
    if "damagedbody" in e:
        return WRECKED
    if os.path.basename(e.get("gibmodel", "none")).lower() in files:
        return SHATTERS
    some = (e.get("hitanim", "none").lower(), e.get("posthitanim", "none").lower())
    if some[0] not in ("none", e.get("sequencename", "").lower()) and pcmdl.moves(files[name], some[0], e.get("sequencename", "")):
        return MOVES
    return None


def how_props_break(things):
    """What src/game/pc_props.cpp needs of the props that break: of each mesh its name, the way its thing breaks, its
    health, what it is made of, its place, its corners beside it with the group each goes with, and how the groups move."""
    data = struct.pack("<4s2I", b"NFPB", 1, len(things))
    for name, way, health, made, base, at, group, sequences in things:
        moving = sequences if way == MOVES else []
        data += name.encode().ljust(32, b"\0") + struct.pack("<If I3f 3I", way, health, made, *base, len(at), max(group) + 1, len(moving))
        data += np.asarray(at, "<f4").tobytes() + np.array(group, "<u4").tobytes()
        for rate, frames in moving:
            data += struct.pack("<fI", rate, len(frames)) + frames[:, :4 * (max(group) + 1)].astype("<f4").tobytes()
    return data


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


def red_barrels(lv):
    """The level's red barrels: the faces of each, by the brush it is a side of."""
    hulls = []
    for _, first, count in lv.brushes:
        sides = range(first, first + count)
        if any(RED_BARREL.search(lv.textures[lv.faces[lv.sides[i][0]][6]]) for i in sides):
            p = lv.planes[[lv.sides[i][1] for i in sides]]
            hulls.append((p["n"].astype(float), p["d"].astype(float)))
    out = {}
    for i in lv.model_faces(0):
        f = lv.faces[i]
        if not f[2] or not lv.visible(f) or not RED_BARREL.search(lv.textures[f[6]]):
            continue
        c, facing = lv.verts[f[1]:f[1] + f[2]].mean(0), lv.planes[f[0]]["n"].astype(float)
        # in the brush and in one of its planes, facing the same way: a barrel's top and the bottom of one on it meet
        k = next((k for k, (n, d) in enumerate(hulls) if (n @ c - d <= 0.5).all() and ((n @ facing > 0.99) & (abs(n @ c - d) < 0.5)).any()), None)
        if k is not None:
            out.setdefault(k, []).append(i)
    return list(out.values())


def convert(bsp, routes, textures, donor, out, more=None, lights=None):
    """more: folders with pictures besides the PC version's. lights: by face, the axes that make a place in a picture of the
    whole map's light, 0 to 1, of a place in the level."""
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
    barrels = red_barrels(lv)
    reds = len(barrels)
    barrels += [list(lv.model_faces(int(e["model"][1:]))) for e in lv.entities if e["classname"] == "func_imported_barrel"]
    in_barrels = {i for b in barrels for i in b}
    jobs = [("room", ROOM, np.zeros(3), [i for i in lv.model_faces(0) if not glassy(lv.faces[i]) and i not in in_barrels], 255, True),
            ("glass", STILL, np.zeros(3), [i for i in lv.model_faces(0) if glassy(lv.faces[i])], PANE, True)]
    jobs += [(f"barrel{k}", BREAKS, np.zeros(3), ids, 255, True) for k, ids in enumerate(barrels)]
    ladders, deaths, waters, doors, tracks, together, moved, once = [], [], [], {}, [], {}, {}, {}
    solid_sides = set()  # faces of a breaking window that one does not see through
    slabs = {}  # of a ladder of the level's own: which way its flat sides face (see ladder_slab)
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
            slabs[len(ladders) - 1] = ladder_slab(lv, m, origin(e))
        elif what == "trigger_hurt":
            deaths.append(to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)))
        elif what == "func_water":
            waters.append((e, m))
        elif what == "func_breakable" and grate(lv, ids):
            # a vent's grate: it breaks as the game's glass does, and one crawls in behind it. By its name it comes apart
            # as metal (src/game/vent_break.cpp)
            jobs.append((f"grate{m}", GLASS, origin(e), ids, 255, True))
        elif what == "func_breakable" and e.get("material") in ("1", "2") and "imported_edge" not in lv.entities[0] and not any(glassy(lv.faces[i]) for i in ids):
            # a duct's side or boards over an opening: apart like a grate, boards as wood
            jobs.append((f"{'board' if e['material'] == '1' else 'grate'}{m}", GLASS, origin(e), ids, 255, True))
        elif what == "info_imported_skydome":
            jobs.append(("skydome", SKY, origin(e), ids, 255, False))
        elif what == "func_imported_barrel":
            continue  # with the red barrels above
        elif what == "info_imported_water":
            jobs.append(("water", STILL, origin(e), ids, 170, False))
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
            doors[f"door{m}"] = (props, slides, wide, to_xbox(np.array([lv.models[m][:3], lv.models[m][3:6]]) + origin(e)), to_xbox(origin(e)), one_way(e))
            jobs.append((f"door{m}", DOOR, origin(e), ids, 255, True))
        elif any(glassy(lv.faces[i]) for i in ids):
            breaks = what == "func_breakable"
            if breaks:  # the game breaks a pane of one picture: its frame (wld_lightmap faces) stays, as the room's
                # a window seen into from one side only has the same picture on its other side, solid: that breaks too
                panes = {lv.textures[lv.faces[i][6]] for i in ids if glassy(lv.faces[i])}
                backs = {i for i in ids if not glassy(lv.faces[i]) and lv.textures[lv.faces[i][6]] in panes and lv.materials[lv.faces[i][7]] == "wld_maskedenvmapsolid"}
                solid_sides |= backs
                frame = [i for i in ids if not glassy(lv.faces[i]) and i not in backs]
                ids = [i for i in ids if glassy(lv.faces[i]) or i in backs]
                if frame:
                    jobs.append((f"glassframe{m}", STILL, origin(e), frame, 255, True))
            jobs.append((f"glass{m}", GLASS if breaks else STILL, origin(e), ids, PANE, True))
        elif what.startswith("func_door") and size_of[2] > 24 or what == "func_wall_toggle":
            continue  # doors stand open
        elif what == "func_illusionary":
            if "together" in e:  # one small thing: all of it is seen or none
                once.update(dict.fromkeys(ids, (np.array(lv.models[m][:3]) + origin(e) - 1, np.array(lv.models[m][3:6]) + origin(e) + 1)))
            jobs.append(("room", ROOM, origin(e), ids, 255, False))
        elif what.startswith("func_"):
            stops = {"func_imported_fence": FENCE, "func_imported_bound": BOUND}.get(what, PLAIN_WALL)
            jobs.append(("room", ROOM, origin(e), ids, 255, stops))
    names, tex_chunks, rows = [], [], []
    verts, flags, pos, nrm, col, uvs, tris = {}, [], [], [], [], [], []
    solids = {}  # by model: triangles, normals, what they are made of
    size = {}
    # A face's material says whether its picture has holes: the same picture is a wall with a painted window elsewhere, and
    # some keep something else in their alpha.
    with_holes = {k for k in pics if k.startswith("models/") and not k.startswith("models/sky_dome")}

    surfaces = {}

    def surface_of(name, masked=None, lit=False):
        """masked: whether the picture's alpha means holes, None for a model's that does not say."""
        masked = name in with_holes if masked is None else masked
        key = (name, masked, lit)
        if key not in surfaces:
            surfaces[key] = len(names)
            if name in pics:
                im = Image.open(pics[name])
                size[name] = im.size
                a = np.asarray(im.convert("RGBA"))
                hole = a if im.mode == "RGBA" and masked and (a[..., 3] < 128).any() else None
                known_as = (LIT if lit else "") + name.split("/")[-1]
                c, r = xb.texture(known_as, a[..., :3], mark=TILED_MARK if TILED in name else POND_MARK if name.endswith(POND) else b"") if hole is None else xb.cutout(known_as, a)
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
    finest = float(lv.entities[0].get("imported_edge", EDGE))

    def edge(p):
        """Fine where players go, coarse far from it."""
        return max(finest, np.sqrt(((near_to - p) ** 2).sum(1).min()) * 0.35)
    level_faces, looked = lv.model_faces(0), {}

    def leaves_round(lo, hi):
        key = (*lo, *hi)
        if key not in looked:
            looked[key] = lv.leaves_in(lo, hi)
        return looked[key]
    lifted = hanging_doors(lv)
    vents = low_vents(lv)
    cuts = [(np.r_[np.vstack(polys).min(0) + 0.5, z + 0.5], np.r_[np.vstack(polys).max(0) - 0.5, top + by]) for z, by, polys, top in vents if top > z]
    for part_name, kind, place, ids_of_faces, alpha, hard in jobs:
        for fi in ids_of_faces:
            f = lv.faces[fi]
            if not lv.visible(f):
                continue
            n = lv.planes[f[0]]["n"].astype(float)
            shows = 255 if fi in solid_sides else alpha

            name = lv.textures[f[6]]
            on_light = (lights or {}).get(fi)
            light, surface = lv.lightmap(f) if on_light is None else None, surface_of(name, lv.materials[f[7]] == "wld_masked", on_light is not None)
            st = lv.axes[f[8]]
            parts_made.setdefault(part_name, kind)
            s_tris, s_n, s_of = solids.setdefault(part_name, ([], [], []))
            if kind in (ROOM, STILL) or part_name.startswith(("glass", "grate", "board")):
                at = lv.verts[f[1]:f[1] + f[2]] + place
                at_face = number_of(leaves_of[fi] if fi in level_faces else leaves_round(*once.get(fi, (at.min(0) - 1, at.max(0) + 1))))
            else:
                at_face = 0
            for t in lv.indices[f[3]:f[3] + f[4]].reshape(-1, 3) + f[1]:
                for p in cut_openings(lv.verts[t], n, cuts if kind == ROOM else []):
                    if fi in lifted and kind == ROOM:
                        bottom, by = lifted[fi]
                        p = p + np.outer(p[:, 2] <= bottom + 0.5, [0, 0, by])
                    was = None
                    if vents and (kind == ROOM or part_name.startswith(("glass", "grate", "board"))):
                        was, p = p, raised_in_vents(p, vents)
                        if (was == p).all():
                            was = None
                    if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) < 1e-3:
                        continue
                    if hard:
                        s_tris.append(to_xbox(p + place))
                        s_n.append(turn(n))
                        made = material(name) if alpha == 255 else 16
                        # snow shows no bullet holes, and a steep side of earth or sand is a wall
                        s_of.append(STONE if (made == SNOW or made in SOIL) and n[2] < 0.7 else made)
                        if hard in (FENCE, BOUND):  # from behind too: many are a single sheet
                            s_of[-1] |= SEE_THROUGH
                            s_tris.append(s_tris[-1][::-1].copy())
                            s_n.append(-s_n[-1])
                            s_of.append(s_of[-1])
                    if hard == BOUND:
                        continue
                    for q in (p + place,) if kind == SKY or part_name == "water" else split(p + place, edge):
                        ids = []
                        for v in q:
                            uv, own = (st[:, :3] @ (v - place) + st[:, 3]) / size[name], v - place
                            if was is not None:  # a vent's raised wall: its picture stretched up with it, not more of it
                                own = was.T @ barycentric(p, v - place)
                                uv = (st[:, :3] @ own + st[:, 3]) / size[name]
                            c = np.full(3, 255.0) if light is None else sample(light, v - place) * LIGHT
                            if on_light is None:
                                ids.append(corner(to_xbox(v), turn(n), uv, c, shows))
                                continue
                            # across in red and green, down in blue and alpha: each two are a number of 16 bits
                            across, down = np.clip(np.rint((on_light[:, :3] @ own + on_light[:, 3]) * 65535), 0, 65535).astype(int)
                            ids.append(corner(to_xbox(v), turn(n), uv, np.array([across >> 8, across & 255, down >> 8]), int(down & 255)))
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
    breaking = []  # props that break: their entity's (kind, health, material, place, corners' groups, bounds, sequences)
    hit_solid = {}  # of each: the triangles that take its hits, their normals and materials
    prop_solid, prop_n, prop_of = [], [], []  # the props' triangles that stop players and shots, in the Xbox version's places

    def draw_breaking(name, some, whose_bones, lit):
        """Triangles of a prop that breaks, some = [(texture, shader, corners, normals, uv)] where they are in the level, as
        part name. {corner's number: its group}."""
        group = {}
        for (tex, shader, p, n, uv), bones in zip(some, whose_bones):
            surface = surface_of("models/" + tex, shader == "mdl_masked")
            n = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
            c = np.full((*n.shape[:2], 3), GLOWS) if "selfillum" in shader else lit * (0.8 + 0.25 * n[..., 2:])
            for k in range(len(p)):
                if np.linalg.norm(np.cross(p[k, 1] - p[k, 0], p[k, 2] - p[k, 0])) < 1e-4:
                    continue
                ids = [corner(to_xbox(p[k, j]), turn(n[k, j]), uv[k, j], np.clip(c[k, j], 0, 255)) for j in range(3)]
                if len(set(ids)) == 3:
                    tris.append((surface, *ids))
                    part_of.append(name)
                    whose.append(0)
                    group.update(zip(ids, bones[k].tolist()))
        return group

    def place_breaking(e, key, way, r, o, lit):
        """A prop that breaks, as a thing of its own."""
        name, path = f"brk{len(breaking)}", files[key[0]]
        bones = []
        stands = pcmdl.prop(path, *key[1:], bones)
        at_level = lambda some, by=0: [(t, s, p @ r.T + o + by, n @ r.T, uv) for t, s, p, n, uv in some]
        here = at_level(stands)
        own = draw_breaking(name, here, bones, lit)
        corners_at = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in here])
        lo, hi = corners_at.min(0), corners_at.max(0)
        made = material(key[0].rsplit(".", 1)[0] + " " + stands[0][0])
        made = next((m for m, words in BREAKS_AS if re.search(words, key[0])), 18 if way == SHATTERS else made)
        # what is hit: the box of what is small, else its triangles, a little outside of it
        shell, faces, all_of = [], [], []
        if (hi - lo).max() * pcbsp.UNIT <= BOXED:
            model_at = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in stands])
            grow = SHELL / pcbsp.UNIT
            for q in box((model_at.max(0) - model_at.min(0)) / 2 + grow)[0]:
                q = (q + (model_at.max(0) + model_at.min(0)) / 2) @ r.T + o
                n = np.cross(q[1] - q[0], q[2] - q[0])
                n = n / max(np.linalg.norm(n), 1e-9)
                shell.append(to_xbox(q))
                faces.append(turn(n if n @ (q.mean(0) - (lo + hi) / 2) >= 0 else -n))
        else:
            for _, _, p, n, _ in here:
                for k in range(len(p)):
                    face = np.cross(p[k, 1] - p[k, 0], p[k, 2] - p[k, 0])
                    if np.linalg.norm(face) < 1e-3:
                        continue
                    face = face / np.linalg.norm(face) * (1 if face @ n[k].sum(0) >= 0 else -1)
                    shell.append(to_xbox(p[k] + face * SHELL / pcbsp.UNIT))
                    faces.append(turn(face))
        hit_solid[name] = shell, faces, [made] * len(shell)
        after, sequences = {}, []
        rng = np.random.default_rng(len(breaking))
        if way != MOVES:
            broken, groups_of = [], []
            if way == WRECKED:
                wreck = pcmdl.prop(path, key[1], int(e["damagedbody"]), key[3])
                broken += at_level(wreck)
                groups_of += [np.zeros(p.shape[:2], int) for _, _, p, _, _ in wreck]
            gibs = files.get(os.path.basename(e.get("gibmodel", "none")).lower())
            if gibs:
                count = pcmdl.bodies(gibs)
                for g in range(count if way == SHATTERS else min(count, SPLINTERS)):
                    piece_of = pcmdl.prop(gibs, "", g, 0)
                    if not piece_of:
                        continue
                    middle = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in piece_of])
                    # round its middle, each its share of the way up and round
                    a, up = 2 * np.pi * (g * 0.38), (g + 0.5) / count
                    spot = (lo + hi) / 2 + (hi - lo) * [np.cos(a) * 0.28, np.sin(a) * 0.28, (up - 0.5) * 0.9 if way == SHATTERS else 0.45]
                    by = spot - o - (middle.min(0) + middle.max(0)) / 2 @ r.T
                    broken += at_level(piece_of, by)
                    groups_of += [np.full(p.shape[:2], g + 1) for _, _, p, _, _ in piece_of]
            after = draw_breaking(name + "x", broken, groups_of, lit)
        else:
            for sequence in dict.fromkeys((e.get("hitanim", ""), e.get("posthitanim", ""))):
                found = pcmdl.moves(path, sequence, key[1])
                if not found:
                    continue
                rate, frames = found
                base_pc = (np.r_[(lo + hi)[:2] / 2, lo[2]])
                kept = []
                for frame in frames:
                    row = []
                    for turned_by, moved_by in frame:
                        # a point x beside the thing's place, in the Xbox version's axes, is at f(x) then
                        f = lambda x: turn(r @ (turned_by @ (r.T @ (from_xbox(x) + base_pc - o)) + moved_by) + o - base_pc) * pcbsp.UNIT
                        zero = f(np.zeros(3))
                        row += [f(x) - zero for x in np.eye(3)] + [zero]
                    kept.append(np.array(row))
                sequences.append((rate, np.array(kept)))
        breaking.append((name, way, float(e.get("max_health", 1)), made, to_xbox(np.r_[(lo + hi)[:2] / 2, lo[2]]), own, after, sequences))
    for e in lv.entities:
        if e.get("classname") not in PROPS or not e.get("model", "").lower().endswith(".mdl"):
            continue
        key = os.path.basename(e["model"]).lower(), e.get("sequencename", ""), int(e.get("body", 0)), max(int(e.get("skin", 0)), 0)
        if key[0] not in files:
            print("no model", e["model"])
            continue
        if key not in known:
            known[key] = pcmdl.prop(files[key[0]], *key[1:])
        breaks_as = way_to_break(e, files)
        if not known[key]:
            continue
        r, o = turn_of(e), origin(e)
        everywhere = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in known[key]]) @ r.T + o
        fixed = np.array([float(x) for x in e.get("fixedlight", "0 0 0").split()])
        lit = np.maximum(fixed if fixed.any() else light_near(lv, (everywhere.min(0) + everywhere.max(0)) / 2, walls), DIMMEST)
        seen_at = number_of(lv.leaves_in(everywhere.min(0) - 1, everywhere.max(0) + 1))
        stood += 1
        extent = (everywhere.max(0) - everywhere.min(0)) * pcbsp.UNIT
        stops = not LOOSE_PROP.search(key[0]) and extent.max() >= SMALL_PROP
        top = (everywhere[:, 2].min() + TRUNK / pcbsp.UNIT) if "tree" in key[0] else np.inf
        if breaks_as is not None:
            place_breaking(e, key, breaks_as, r, o, lit)
            if breaks_as == SHATTERS:
                continue  # nothing of it stays
        if stops and extent.max() <= BOXED and top == np.inf:
            model_at = np.concatenate([p.reshape(-1, 3) for _, _, p, _, _ in known[key]])
            b_lo, b_hi = model_at.min(0), model_at.max(0)
            b_corner = np.array([[(b_lo, b_hi)[i >> k & 1][k] for k in range(3)] for i in range(8)]) @ r.T + o
            for i0, i1, i2, i3 in ((0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6), (0, 1, 3, 2), (4, 6, 7, 5)):
                for q in ((i0, i1, i2), (i0, i2, i3)):
                    at_k = to_xbox(b_corner[list(q)])
                    face = np.cross(at_k[1] - at_k[0], at_k[2] - at_k[0])
                    away = at_k.mean(0) - to_xbox(b_corner).mean(0)
                    if np.linalg.norm(face) > 1e-6:
                        prop_solid.append(at_k)
                        prop_n.append(face / np.linalg.norm(face) * (1 if face @ away >= 0 else -1))
                        prop_of.append(material(known[key][0][0]))
            stops = False
        for tex, shader, p, n, uv in known[key]:
            surface = surface_of("models/" + tex, shader == "mdl_masked")
            drawn_here = breaks_as is None  # else its own thing draws it
            part_name = "propcut" if flags[surface] == CUT else "prop"
            parts_made[part_name] = STILL
            p, n = p @ r.T + o, n @ r.T
            n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9)
            c = np.full((*n.shape[:2], 3), GLOWS) if "selfillum" in shader else lit * (0.8 + 0.25 * n[..., 2:])  # brighter from above
            for k in range(len(p)):
                if np.linalg.norm(np.cross(p[k, 1] - p[k, 0], p[k, 2] - p[k, 0])) < 1e-4:
                    continue
                if stops and p[k, :, 2].max() <= top:
                    at_k = to_xbox(p[k])
                    face = np.cross(at_k[1] - at_k[0], at_k[2] - at_k[0])
                    away = turn(n[k].sum(0))  # the model's own normals face out of it
                    if np.linalg.norm(face) > 1e-6:
                        prop_solid.append(at_k)
                        prop_n.append(face / np.linalg.norm(face) * (1 if face @ away >= 0 else -1))
                        prop_of.append(material(tex))
                if not drawn_here:
                    continue
                ids = [corner(to_xbox(p[k, j]), turn(n[k, j]), uv[k, j], np.clip(c[k, j], 0, 255)) for j in range(3)]
                if len(set(ids)) == 3:
                    tris.append((surface, *ids))  # in the PC's order, which is the one a mesh has here
                    part_of.append(part_name)
                    whose.append(seen_at)
    props_to = len(pos)
    print(f"{stood} models stand about, {len(tris) - held} triangles, {len(prop_solid)} of them solid")

    # water: its surface is a model, made on its side like all of the PC version's
    # The PC version lays on Caviar's water a picture of its fish farm's pens, one to a square (caviar_water_envmap): a
    # mirror's picture of the room in a rounded frame, which repeated read as one picture over and over. Here each square
    # is a pen of rope, buoys and net (pod_picture) that the renderer's WATER lays over its rippling water
    # (src/d3d/surface_hlsl.h, game::PcMapPods; tools/surfaces/make_list.py lists the picture). Other water is of one
    # colour, the level's own plain water picture's.
    upright = lambda v: np.c_[-v[:, 1], v[:, 0], v[:, 2]]
    wade, wade_n, pools = [], [], []
    for e, m in waters:
        path = os.path.join(textures, "models", *e.get("watermodel", "none").split("/"))
        if not os.path.exists(path):
            print("no water", path)
            continue
        water = pcmdl.load(path)
        p = to_xbox(upright(water["P"]) + origin(e))
        lo = to_xbox(np.array(lv.models[m][:3]) + origin(e))[1]
        top = p[:, 1].max()
        deep = top - lo > SWIM and not pools  # a room has one water level
        if deep:
            p[:, 1] = top
        wet = "pool" if deep else "water"
        parts_made[wet] = WATER if deep else STILL
        for models_of in water["parts"].values():
            for tex, some in models_of[0][1]:
                name = "models/" + water["tex"][tex].lower().rsplit(".", 1)[0]
                pods = name.endswith("_envmap") and name in pics
                if pods:
                    name = made_picture(pics, "water/caviar_pods", pod_picture())
                elif name in pics:
                    a = np.asarray(Image.open(pics[name]).convert("RGB"), float)
                    look = np.rint(np.median(a.reshape(-1, 3), 0) * 0.6).astype(np.uint8)
                    name = made_picture(pics, "water/plain_" + name.split("/")[-1], np.tile(look, (16, 16, 1)))
                surface = surface_of(name, False)
                for t in some:
                    tris.append((surface, *[corner(p[k], turn(np.array([0, 0, 1.0])), water["U"][k], np.full(3, 150.0), 255 if pods else 170) for k in t]))
                    part_of.append(wet)
                    whose.append(0)
                    if deep:  # and its underside, seen through from under it (the renderer's Underside)
                        tris.append((surface, *[corner(p[k], turn(np.array([0, 0, -1.0])), water["U"][k], np.full(3, 150.0), 90) for k in t[::-1]]))
                        part_of.append(wet)
                        whose.append(0)
                if deep:
                    pools += [p[list(t)] for t in some]
        if deep:
            print(f"water {name}: {top - lo:.2f} m deep, the game's own, its level {top:.2f}")
            continue
        drop = min(WADE, top - lo)
        if drop > 0.3:
            for models_of in water["parts"].values():
                for _, some in models_of[0][1]:
                    for t in some:
                        q = p[list(t)] - [0, drop, 0]
                        c = np.cross(q[1] - q[0], q[2] - q[0])
                        if np.linalg.norm(c) > 1e-6:
                            wade.append(q if c[1] > 0 else q[[0, 2, 1]])
                            wade_n.append([0, 1.0, 0])
        print(f"water {name}: {len(wade)} triangles to wade on, {drop:.2f} m deep")

    # ladders out of deep water, drawn with the picture of the level's own ladders
    if pools:
        pools = np.array(pools)
        # all that stops one: grates over the water as well, which are cut out
        hard = [k for k in solids if len(solids[k][0]) and k not in ("water", "pool")]
        level_walls, level_n = (np.concatenate([np.array(solids[k][i]) for k in hard]) for i in (0, 1))
        lit = lambda at: np.maximum(light_near(lv, from_xbox(at), walls), DIMMEST)
        have = [(b[0] + b[1]) / 2 for b in ladders if b[:, 1].min() < pools[0, 0, 1]]
        rungs = next(((i, f) for i, f in enumerate(lv.faces) if "ladder" in lv.textures[f[6]] and lv.materials[f[7]] == "wld_masked"), None)
        for lo_hi, facing in pool_ladders(pools, level_walls, level_n, have):
            ladders.append(lo_hi)
            if rungs is None:
                continue
            face, f = rungs
            name = lv.textures[f[6]]
            surface = surface_of(name, True)
            st = lv.axes[f[8]]
            per = np.linalg.norm(st[:, :3], axis=1) / size[name]  # of the picture, a PC unit
            lo, hi = lo_hi.min(0), lo_hi.max(0)
            side = np.array([-facing[2], 0, facing[0]])
            middle = (lo + hi) / 2 * [1, 0, 1] + facing * 0.02
            c = lit(np.array([middle[0], (lo[1] + hi[1]) / 2, middle[2]]))
            q = [middle + side * s * LADDER_WIDE / 2 + [0, y, 0] for s, y in ((-1, lo[1]), (1, lo[1]), (1, hi[1]), (-1, hi[1]))]
            # the picture is a ladder across, its rails at its sides: the ladder its middle across
            uv = [np.array([0.5, 0]) + np.array([s * LADDER_WIDE / 2, -y]) / pcbsp.UNIT * per for s, y in ((-1, lo[1]), (1, lo[1]), (1, hi[1]), (-1, hi[1]))]
            ids = [corner(q[k], facing, uv[k], c) for k in range(4)]
            seen_at = number_of(lv.leaves_in(*np.sort([from_xbox(q[0]), from_xbox(q[2])], 0) + [[-8], [8]]))
            for t in ((0, 1, 2), (0, 2, 3)):
                tris.append((surface, *[ids[k] for k in t]))
                part_of.append("room")
                whose.append(seen_at)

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
                lake = bool(LAKE.search(name))
                for t in some:
                    q = around[t]
                    n = np.cross(q[1] - q[0], q[2] - q[0])
                    if np.linalg.norm(n) < 1e-6:
                        continue
                    n = n / np.linalg.norm(n) * (-1 if n @ q.mean(0) > 0 else 1)  # towards the middle
                    shade = [1 - (1 - LAKE_NEAR) * np.clip(-q[k][1] / (LAKE_DEEP * SKY_FAR), 0, 1) if lake else 1 for k in range(3)]
                    light = 128 if lake else glow
                    tris.append((surface, *[corner(q[k], n, sky["U"][t[k]], np.full(3, light * shade[k])) for k in range(3)]))
                    part_of.append(kind)
                    whose.append(0)
    pos, nrm = np.array(pos), -np.array(nrm)  # a mesh's normals and the order of its corners point into the wall
    col, uvs, tris = np.clip(col, 0, 255), np.array(uvs), np.array(tris)
    p = pos[tris[:, 1:4]]
    back = (np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) * nrm[tris[:, 1]]).sum(1) < 0
    back &= ~np.char.startswith(np.array(part_of), "prop") & ~np.char.startswith(np.array(part_of), "brk")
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
    if prop_solid:
        prop_solid, prop_n = wound(prop_solid, prop_n)
        solid, solid_n, made_of = np.concatenate([solid, prop_solid]), np.concatenate([solid_n, prop_n]), [*made_of, *prop_of]
    clip += wade
    clip_n += wade_n
    clip, clip_n = np.array(clip).reshape(-1, 3, 3), np.array(clip_n).reshape(-1, 3)
    def piece(name, kind, t, place=np.zeros(3)):
        through = (col[t[0, 1], 3] < 255)
        used, at = np.unique(t[:, 1:4], return_inverse=True)
        at, groups, runs = at.reshape(-1, 3), [], []
        for k in sorted(np.unique(t[:, 0]), key=lambda k: flags[k]):
            some = [(w, at[(t[:, 0] == k) & (t[:, 4] == w)].tolist()) for w in np.unique(t[t[:, 0] == k, 4])]
            groups.append((donor_tex + k, CUT if through else flags[k], some))
        made = xb.mesh(name, kind, pos[used] - place, nrm[used], col[used], uvs[used], groups, runs)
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
    broken_as = {}  # of those: the one a thing becomes when broken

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
        if name == "room" or kind in (DOOR, BREAKS):
            continue
        for i, t in enumerate(cut(tris[part_of == name])):
            hard = xb.collision(*wound(*solids[name][:2]), solids[name][2]) if i == 0 and len(solids.get(name, ([],))[0]) else b""
            flag = 0 if kind == SKY else CUTOUT_FLAG if name in ("cutout", "propcut") else 0 if name == "prop" else 0x41 if name in ("water", "pool") else 0x201
            # the game finds the room of the water's thing from where it stands, over the water, and takes the bottom of
            # its bounds for the water level (0x20F70): so it stands at height 0
            place = pools[np.argmin(np.linalg.norm(pools.mean(1) - pools.mean((0, 1)), axis=1))].mean(0) * [1, 0, 1] if kind == WATER else np.zeros(3)
            add(hard + piece(name, kind, t, place) + xb.bounds(name, flag, pos[np.unique(t[:, 1:4])] - place), kind, place,
                props=(2, 0, 0) if kind == GLASS else (2 * SKY_ORDER.index(name), 0, 0, 0, int(name != "skydome")) if kind == SKY else ())
    for name, (props, slides, wide, lo_hi, hinge, one) in doors.items():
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
            DOOR, base, yaw, props, turns(base, yaw, wide, x, one) if slides is None else [(base, yaw), (base + slides * wide, yaw)])
    extents = [pos[np.unique(tris[part_of == f"barrel{k}"][:, 1:4])] for k in range(len(barrels))]
    extents = [np.array([p.min(0), p.max(0)]) if len(p) else np.full((2, 3), 1e9) for p in extents]
    drums, turned = 0, fuel_drum.turns([e.mean(0) for e in extents])
    for k in range(len(barrels)):  # each its own thing, standing on the middle of its bottom
        name = f"barrel{k}"
        t, (walls, walls_n, walls_of_barrel) = tris[part_of == name], solids[name]
        if not len(t):
            continue
        used, at = np.unique(t[:, 1:4], return_inverse=True)
        at = at.reshape(-1, 3)
        lo, hi = pos[used].min(0), pos[used].max(0)
        base = np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2])
        groups = [(donor_tex + j, flags[j], at[t[:, 0] == j].tolist()) for j in sorted(np.unique(t[:, 0]), key=lambda j: flags[j])]
        walls, walls_n = wound(np.array(walls) - base, walls_n)
        shape, left = (pos[used] - base, nrm[used], col[used], uvs[used], groups), None
        if k < reds and fuel_drum.upright(hi - lo):
            pics.update(fuel_drum.PICTURES)

            def ours(which):
                p, n, uv, shade, t = fuel_drum.fitted(which, hi - lo, turned[k])
                c = fuel_drum.light(p, n, shade * fuel_drum.BRIGHTER[which], pos[used] - base, -nrm[used], col[used])
                surface = surface_of("fuel_" + which)
                return p, -n, c, uv, [(donor_tex + surface, flags[surface], t[:, ::-1].tolist())]
            shape = ours("drum")
            drums += 1
            on_another = any(abs(b[1, 1] - lo[1]) < 0.15 and (b[0, [0, 2]] < hi[[0, 2]] - 0.05).all() and (b[1, [0, 2]] > lo[[0, 2]] + 0.05).all() for j, b in enumerate(extents) if j != k)
            left = None if on_another else ours("wreck")
        elif k < reds:
            print("a red barrel that lies", np.round(base, 2), np.round(hi - lo, 2))
        add(xb.collision(walls, walls_n, walls_of_barrel) + xb.mesh(name, BREAKS, *shape) + xb.bounds(name, 1, np.concatenate([shape[0], pos[used] - base])),
            BREAKS, base, 0.0, BARREL_PROPS)
        broken_as[len(placed_things) - 1] = len(placed_things)
        if left is None:
            add(hollow(name + "_destroyed", BROKEN) + xb.bounds(name + "_destroyed", 1, pos[used] - base), None)
        else:
            t, n = wound(*fuel_drum.wreck_walls(hi - lo))
            add(xb.collision(t, n, [walls_of_barrel[0]] * len(t)) + xb.mesh(name + "_destroyed", BROKEN, *left) + xb.bounds(name + "_destroyed", 1, left[0]), None)
    if drums:
        print(f"{drums} red barrels are drums of ours, {hi - lo} the last one's size")
    if breaking:
        print(f"{len(breaking)} props break")
    told = []
    for name, way, health, made, base, own, after, sequences in breaking:

        def thing(name, kind, group):
            t = tris[part_of == name]
            used, at = np.unique(t[:, 1:4], return_inverse=True)
            at = at.reshape(-1, 3)
            groups = [(donor_tex + j, flags[j], at[t[:, 0] == j].tolist()) for j in sorted(np.unique(t[:, 0]), key=lambda j: flags[j])]
            told.append((name, way, health, made, base, pos[used] - base, [group.get(int(k), 0) for k in used], sequences))
            return xb.mesh(name, kind, pos[used] - base, nrm[used], col[used], uvs[used], groups), pos[used] - base

        drawn, own_at = thing(name, GLASS, own)
        shell, faces, made_there = hit_solid[name]
        shell, faces = wound(np.array(shell) - base, faces)
        room_for = own_at if way != MOVES else np.concatenate([own_at, own_at * 1.4])
        life = 0 if way == MOVES or health <= 1 else round(health)
        add(xb.collision(shell, faces, made_there) + drawn + xb.bounds(name, 1, room_for), GLASS, base, 0.0, (2, life, 0))
        if way != MOVES:
            drawn, broken_at = thing(name + "x", BROKEN, after)
            broken_as[len(placed_things) - 1] = len(placed_things)
            add(drawn + xb.bounds(name + "x", 1, np.concatenate([broken_at, [[-4, -4, -4], [4, 3, 4]]])), None)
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
    boards = [imported_ladder(e, solid) for e in lv.entities if e["classname"] == "info_imported_ladder"]
    boards = [b for b in boards if b is not None]
    for k, lo_hi in enumerate(ladders):
        lo, hi = lo_hi.min(0), lo_hi.max(0)
        if k in slabs:
            side, middle, half, thick = slabs[k]
            middle = np.array([middle[0], (lo[1] + hi[1]) / 2, middle[2]])
        else:  # one along the side of a pool: square to the level's axes
            thin = 0 if hi[0] - lo[0] < hi[2] - lo[2] else 2
            side, middle = np.eye(3)[thin], (lo + hi) / 2
            half, thick = (hi - lo)[2 - thin] / 2, (hi - lo)[thin]
        reach = lambda way: room_to(middle, way, solid)
        way = side if reach(side) > reach(-side) else -side
        boards.append((np.array([middle[0], lo[1], middle[2]]) + way * thick / 2, way, half, hi[1] - lo[1]))
    for base, way, half, high in boards:
        high += STEP_OFF
        behind = min(room_to(base + [0, y, 0], -way, solid) for y in (0.5, high / 2, high - 0.5))
        if behind < STANDOFF:
            base += way * (STANDOFF - behind)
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
    everyone = [e for e in spots if e.get("team_no") == str(ANYONE)]  # first, as the game looks for them
    spots = [some[i] for some in (everyone, [e for e in spots if e not in everyone]) for i in sorted(spread([origin(e) for e in some], STARTS))]
    starts = [(floor(origin(e)) + [0, 1.15, 0], np.pi / 2 + np.radians(float(e.get("angles", "0 0 0").split()[1]))) for e in spots]
    sides = [ANYONE if e in everyone else int(e["team_no"]) % 2 if "team_no" in e else i % 2 for i, e in enumerate(spots)]
    pickups = []
    for kinds, most in ((SLOTS, 20), (AMMO, 8), (ARMOUR, 10)):
        found = [(floor(origin(e)), kinds[e["classname"]]) for e in lv.entities if e.get("classname") in kinds]
        pickups += [found[i] for i in spread([p for p, _ in found], most)]
    hooks = [(to_xbox(origin(e)), grapple_facing(lv, e)) for e in lv.entities if e.get("classname") == "item_grappletarget"]
    hooks = [(p + f * HOOK_OUT, f) for p, f in hooks]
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
                          [floor(p) for p in pcbsp.waypoints(routes)[0]] + [s - [0, 1.15, 0] for s, _ in starts],
                          bounds=walk_bounds(lv))
    # a start on a roof or behind a ledge, where one only gets by a jump or the grapple, keeps the computer's players there
    # for good. Others take its place, between the routes' points far from the rest
    areas = where.regions()
    size_of = collections.Counter(areas.values())
    most, home = size_of[0], {0}
    if lv.entities[0].get("keep_starts"):  # the largest may be a sea bed or yards no one comes to (fill.played)
        home = {areas[c] for c in (where.near(s - [0, 1.15, 0]) for s, _ in starts) if c is not None} or home
        most = max(size_of[a] for a in home)
        most = 0 if most * ground.CELL ** 2 < 200 else most
        home = {a for a in home if size_of[a] * 4 > most}
    roomy = lambda c: c is not None and size_of[areas[c]] * 4 > most
    kept = [i for i, (s, _) in enumerate(starts) if roomy(where.near(s - [0, 1.15, 0]))]
    print(f"{len(starts) - len(kept)} starts with no way out")
    starts, sides = [starts[i] for i in kept], [sides[i] for i in kept]
    others = [c for c in (where.near(floor(p)) for p in pcbsp.waypoints(routes)[0]) if c is not None and areas[c] in home and where.tight(c) <= 1.5]
    while len(starts) < FEWEST and others and not lv.entities[0].get("keep_starts"):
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
                if k is not None:  # a model only
                    inst += xb.instance(models + i, -1, k, at_, (0, yaw, 0), values, track=way)
        elif low == START:
            for i, (s, yaw) in enumerate(starts):
                yaw = (yaw + np.pi) % (2 * np.pi) - np.pi
                inst += xb.instance(model, ident, kind, s, (0, yaw, 0), [(0, sides[i])])
            done.add(low)
        elif low == PICKUP:
            for p, values in pickups:
                # armour has no model of its own: with the weapons' stand it was not drawn, as the console's maps have it
                inst += xb.instance(65535 if values[0] == 3 else model, ident, kind, p + [0, 0.1, 0], r, list(enumerate(values)), rest)
            done.add(low)
        elif low == HOOK:
            for p, facing in hooks:
                angles, quaternion = grapple_turn(facing)
                inst += xb.instance(model, ident, kind, p, angles, props, quaternion + rest[28:])
            done.add(low)
    routed = [p for p in points if p is not None]
    ways = [np.array(w) / np.linalg.norm(w) for w in itertools.product((-1.0, 0, 1), repeat=3) if any(w)]

    def vehicle_spot(p, taken):
        """The place itself, or the nearest of the routes' with room for a mini vehicle: the helicopter hangs 1.5 m over it
        and blows up on what it touches."""
        fits = lambda q: all(room_to(q + [0, 1.5, 0], w, firm) > 0.7 for w in ways)
        if fits(p):
            return p
        for q in sorted(routed, key=lambda q: np.linalg.norm(q - p)):
            if all(np.linalg.norm(q - t) > 3 for t in taken) and fits(q):
                print("no room for a mini vehicle at", p.round(2), "so it is at", q.round(2))
                return q
        return p
    bases = {int(e["team_no"]): floor(origin(e)) for e in kinds_of("info_custom_base")}
    sites = [floor(origin(e)) for e in kinds_of("info_custom_site")]
    goes_at = []
    if len(bases) == 2:
        for (model, ident, kind, p, r, props, rest), at_ in zip((t for g in groups for t in g), objectives([t for g in groups for t in g], np.array(routed), bases, sites)):
            goes_at.append((kind & 0xffff, at_, (model, ident, kind), (r, props, rest)))
        groups = []
    for g, i in zip(groups, spread(routed, len(groups))):
        for model, ident, kind, p, r, props, rest in g:
            goes_at.append((kind & 0xffff, routed[i] + (p - g[0][3]), (model, ident, kind), (r, props, rest)))
    taken = [at_ for _, at_, _, _ in goes_at]
    for i, (low, at_, before, after) in enumerate(goes_at):
        if low == HILL and bsp.lower().endswith(MOVES_VEHICLE):
            taken[i] = at_ = vehicle_spot(at_, taken[:i] + taken[i + 1:])
        inst += xb.instance(*before, at_, *after)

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
            raw = xb.chunk(t, body[:8 * models] + b"".join(struct.pack("<if", models + broken_as[i], 1) if i in broken_as else body[8:16] for i in range(extra)))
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
    if told:
        with open(out[:-4] + ".vis", "ab") as f:
            f.write(how_props_break(told))
    print(out, len(new), "bytes, the donor", len(old))


if __name__ == "__main__":
    if len(sys.argv) != 6:
        raise SystemExit(__doc__)
    convert(*sys.argv[1:])
