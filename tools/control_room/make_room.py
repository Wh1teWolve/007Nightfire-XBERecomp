"""Phoenix Base's control room, ours in place of the level's: its six consoles, three chairs, the lamps and covers of its
desk, the map's other lamps in the same housing and the recesses in the wall, all in one picture (kit.py), and the pages on its eight large screens (pages.py).
And the same for Countdown's third part (countdown.py): its control room and the two rooms under the shuttles.

    python tools/control_room/make_room.py --assets <your copy of the game, unpacked>

The level's own meshes give the places and the light at them; nothing of them goes into the files. --assets is needed once.
Writes src/data/control_room.pcg, control_room_screens.pcg and jetty_stripes.pcg, which src/game/control_room.cpp draws, and
src/game/countdown_room.inc, which corners of Countdown's meshes ours are there instead of. Needs numpy, Pillow,
moderngl and Windows's Bahnschrift."""
import argparse
import concurrent.futures
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "chart_table")]
import level  # noqa: E402

BODIES = "screena", "screenb", "screenc", "screenc right", "screend", "screene", "screenf", "room", "lamps", "chair", "chair1", "chair2"
SHOWS = ("screena", "sonar"), ("screenb", "target"), ("screenc", "alone"), ("screend", "bay"), ("screene", "code"), ("screenf", "power"), ("screenf", "weather"), ("screenf", "sea")
# Countdown's: how many bodies each place has in the file, and the pages of its screens
PLACES = ("control room", ("sonar", "target", "alone", "bay", "code", "power", "weather", "sea")), ("under the first shuttle", ("target", "code")), ("under the second", ("target", "code"))
BLUE = np.array([40, 92, 170.])
MIDDLE = 16.747
GLASS = 100, 101, 106       # how bright a page is: 128 is as it was drawn
LIVE = 128, 128, 128
ADDED = 0x007B01C2          # a group's states: its light added, no depth written


def consoles():
    """Each body's places, normals, texels and light, and each screen's corners, in the level."""
    import bake
    import kit
    import parts
    import plans
    bodies, screens = {}, {}

    def world(frame):
        return lambda q, way=False: frame.world(q) - (frame.world(np.zeros(3)) if way else 0)

    def lamp(plane, box, to, strength=1.0, cells=5):
        moved = kit.Plane(to(plane.o[None])[0], to(plane.r[None], True)[0], to(plane.u[None], True)[0])
        return bake.screen_lamp(moved, box, BLUE * strength, cells)

    sides = ("screena", 1.262, 1.464, False, 1), ("screenb", 1.502, 1.705, False, 2), ("screend", 1.502, 1.705, True, 4), ("screene", 1.262, 1.464, True, 5)
    for i, (name, foot, screen_foot, mirrored, station) in enumerate(sides):
        body, (corners, plane, box) = parts.side_console(foot, screen_foot, mirrored, station, i)
        to = world(plans.screen_frame(name))
        bodies[name] = bake.finish(body.arrays(), to, bake.source([name]), [lamp(plane, box, to)])
        screens[name] = [to(np.array(corners))]

    body, (corners, plane, box) = parts.centre_console()
    to = world(plans.Frame((MIDDLE, 0, -25.0), 0))
    lamps = [lamp(plane, box, to)]
    for q in ([(1.200, 1.343, .336), (1.848, 1.345, .417), (1.213, 1.864, .232)], [(-1.909, 1.345, .417), (-1.262, 1.343, .336), (-1.923, 1.865, .313)]):
        lamps.append(bake.screen_lamp(kit.through(*to(np.array(q))), (.05, .06, .60, .47), BLUE * .8, 3))
    bodies["screenc"] = bake.finish(body.arrays(), to, bake.source(["screenc"]), lamps, gain=.84)
    screens["screenc"] = [to(np.array(corners))]

    def same(q, way=False): return q
    body, shown = parts.upper_screens()
    bodies["screenf"] = bake.finish(body.arrays(), same, bake.source(["screenf"]), [lamp(plane, box, same) for _, plane, box, _ in shown])
    screens["screenf"] = [np.array(corners) for corners, *_ in shown]

    # the desk and the wall belong to the room's own mesh: one body for all of them
    def near(low, high, textures): return bake.source(["stealthship"], textures, (np.array(low), np.array(high)), .3)
    path = parts.Path(parts.S[:, :2], parts.S[:, 2])
    side = 1 if (path(4, 0, 1) - path(4, 0, 0))[2] > 0 else -1
    path, lamps = parts.Path(parts.S[:, :2], parts.S[:, 2], side), []
    for k in np.arange(.15, 8, .1):
        if .1 < k % 1 < .9:
            out = path(k, 0, 1) - path(k, 0, 0)
            lamps.append((path(k, .34, .03)[None], out / np.linalg.norm(out), .38 * .26, np.array([60, 82, 200.])))
    under = bake.finish(parts.under_desk().arrays(), same, near((5, -.2, -26.5), (28, 1.05, -18.6), ("LIGHTbluestrip", "METALTHIN_silvershine", "METALTHIN_chromeflat")), lamps, most=.8)
    over = np.concatenate([bodies[n][0].reshape(-1, 3, 3) for n in ("screena", "screenb", "screenc", "screend", "screene")])
    top = bake.finish(parts.desk_top().arrays(), same, near((5, .75, -27), (28, 1.02, -18.6), ("METALTHIN_silvershine", "METALTHIN_chromeflat")), [], most=.6, extra=over, reach=.35)
    wall = bake.finish(parts.recesses().arrays(), same, near((8, 1.4, -27.3), (25.5, 4, -23), ("GENERIC_blueshine",)), [], reach=.3, gain=2.0, most=.8)
    bodies["room"] = [np.concatenate(v) for v in zip(under, top, wall)]
    rows = []
    for row in parts.ROWS:
        body, places, out, area = parts.wall_lamps(row)
        o, along, length, high, _ = (np.array(v, float) for v in row)
        ends = np.array([o, o + along * length + (0, high, 0)])
        lamps = [(p[None], out, area, np.array([60, 82, 200.])) for p in places]
        rows.append(bake.finish(body.arrays(), same, near(ends.min(0) - .5, ends.max(0) + .5, ("METALTHICK_plain",)), lamps, reach=.6, most=1.2))
    bodies["lamps"] = [np.concatenate(v) for v in zip(*rows)]
    for name in ("chair", "chair1", "chair2"):
        bodies[name] = bake.finish(parts.chair().arrays(), world(parts.chair_place(name)), bake.source([name], gap=.06), [], most=1, gain=2.1, reach=.1)
    return bodies, screens


def quad(corners, colour, image):
    """A screen's glass, its corners from the foot's left on, anticlockwise."""
    from make_table import record
    pick = [0, 1, 2, 0, 2, 3]
    normal = np.cross(corners[1] - corners[0], corners[3] - corners[0])
    uv = np.array([(0, 1), (1, 1), (1, 0), (0, 0)], float)
    return record(corners[pick].reshape(-1, 3, 3), np.tile(normal / np.linalg.norm(normal), (2, 3, 1)), uv[pick], np.tile(colour, (6, 1)), image)[0]


# Phoenix Base's jetties: the floor's edge, where src/game/jetties.cpp has moved it, and where its last stretch begins,
# which keeps the light it has there and at the edge. The pit's own stripe goes along the edge, as wide and as long
JETTIES = (7.266, 5.083, 0.395, 5.450), (26.185, 28.383, 0.250, 5.473)
BAND, TILE, OVER = .635, 1.097, .003


def stripes():
    """The warning stripes at the jetties' ends, for the level's own METALTHICK_stripes."""
    import plans
    floor = plans.M["stealthship"]
    lights = ((677, 676), (679, 678)), ((1069, 1067), (1068, 1066))     # the floor's corners: at the edge and in, either side
    out = [[], [], [], []]
    for (edge, start, z0, z1), light in zip(JETTIES, lights):
        if edge < 16: light = light[::-1]       # the lower z first
        way = 1 if start > edge else -1
        steps = np.linspace(z0, z1, 5)
        for a, b in zip(steps, steps[1:]):
            corners = []
            for along, z in ((0, a), (0, b), (1, b), (1, a)):
                t, side = along * BAND / abs(start - edge), (z - z0) / (z1 - z0)
                near, far = ((1 - side) * floor.C[light[0][i], :3] + side * floor.C[light[1][i], :3] for i in (0, 1))
                corners.append(((edge + way * along * BAND, OVER, z), (1 - along, (z - z0) / TILE), near * (1 - t) + far * t))
            for pick in ((0, 1, 2), (0, 2, 3)):
                pick = pick if way > 0 else pick[::-1]
                for list_, part in zip(out, range(3)): list_.append([corners[i][part] for i in pick])
    p, uv, colour = (np.array(v, float) for v in out[:3])
    if np.cross(p[0, 1] - p[0, 0], p[0, 2] - p[0, 0])[1] < 0: p, uv, colour = p[:, ::-1], uv[:, ::-1], colour[:, ::-1]
    return p, np.tile((0., 1, 0), (len(p), 3, 1)), uv, colour


def place(number):
    """Phoenix Base's room, or one of Countdown's: a process each."""
    if number < 0:
        return consoles()
    import countdown
    bodies, screens = countdown.control_room() if number == 0 else countdown.under_shuttle((countdown.FIRST, countdown.SECOND)[number - 1])
    return packed(bodies), screens


def packed(bodies, most=64500):
    """As few as they fit in: the game counts a strip's corners with 16 bits."""
    from make_table import strip_of
    def corners(b):
        key = np.c_[tuple(np.asarray(v, float).reshape(len(b[0]), -1).round(5) for v in b)]
        return len(strip_of(np.unique(key, axis=0, return_inverse=True)[1].reshape(-1, 3))) + 4
    out = []
    for size, i in sorted(((corners(b), i) for i, b in enumerate(bodies)), reverse=True):
        room = next((x for x in out if x[0] + size <= most), None)
        if room is None: out.append(room := [0, []])
        room[0] += size
        room[1].append(bodies[i])
    return [[np.concatenate(v) for v in zip(*x)] for _, x in out]


def hidden(counts):
    """Countdown's corners that ours are there instead of, for control_room.cpp."""
    import countdown
    lines = ["// made by tools/control_room/make_room.py: the first of a run of corners and the one after its last"]
    lines.append("constexpr size_t kPlaceBodies[] = {%s};" % ", ".join(map(str, counts)))
    for name, mesh in ("kControlRoomGone", countdown.SHIP), ("kChairsGone", countdown.CHAIRS), ("kFirstGone", countdown.FIRST), ("kSecondGone", countdown.SECOND):
        lines.append("constexpr Run %s[] = {%s};" % (name, ", ".join("{%d, %d}" % tuple(r) for r in countdown.replaced(mesh))))
    with open(os.path.join(REPO, "src", "game", "countdown_room.inc"), "w", newline="\n") as f: f.write("\n".join(lines) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", help="your copy of the game, unpacked: the level is read out of it")
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data"))
    args = ap.parse_args()
    if args.assets: level.unpack(args.assets)
    import kit
    import pages
    from make_table import record

    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        (bodies, screens), *others = pool.map(place, range(-1, len(PLACES)))
    hidden([len(parts) for parts, _ in others])
    atlas, data, total = kit.atlas().convert("RGB"), b"CRM3", 0
    middle = bodies["screenc"]       # more corners than one strip can have: its left and its right
    right = np.repeat(middle[0].reshape(-1, 3, 3)[..., 0].mean(1) > MIDDLE, 3)
    bodies["screenc"], bodies["screenc right"] = [v[~right] for v in middle], [v[right] for v in middle]
    all_ = [(name, bodies[name]) for name in BODIES] + [(name, b) for (name, _), (parts, _) in zip(PLACES, others) for b in parts]
    for i, (name, (p, n, uv, colour)) in enumerate(all_):
        made, count = record(p.reshape(-1, 3, 3), n.reshape(-1, 3, 3), uv / kit.A, colour, atlas if not i else Image.new("RGB", (4, 4)))
        data += made
        total += len(p) // 3
        print("%-24s %6d triangles, %6d vertices" % (name, len(p) // 3, count))
    print(total, "triangles in all")
    with open(os.path.join(args.out, "control_room.pcg"), "wb") as f: f.write(data)

    left = {name: list(q) for name, q in screens.items()}
    data = b"CRS2"
    glasses = [(left[name].pop(0), page) for name, page in SHOWS] + [x for (_, shows), (_, q) in zip(PLACES, others) for x in zip(q, shows, strict=True)]
    for i, (corners, page) in enumerate(glasses):
        first = i < len(SHOWS)      # the others wear theirs
        data += quad(corners, GLASS, pages.PAGES[page]() if first else Image.new("RGB", (4, 4)))
        # over it, what the game draws on it: a picture each of its own to begin with, black but for a dot
        black = Image.new("RGB", (32, 32) if first else (4, 4))
        if first: black.putpixel((i * 4, 0), (0, 0, 8))
        made = quad(corners, LIVE, black)
        states = struct.pack("<I", 0x007B01E0)
        size, = struct.unpack_from("<I", made)
        if made[size:size + 4] != states: sys.exit("the record is not as it was")
        data += made[:size] + struct.pack("<I", ADDED) + made[size + 4:]
    with open(os.path.join(args.out, "control_room_screens.pcg"), "wb") as f: f.write(data)
    with open(os.path.join(args.out, "jetty_stripes.pcg"), "wb") as f: f.write(b"JST1" + record(*stripes(), Image.new("RGB", (4, 4)))[0])


if __name__ == "__main__":
    main()
