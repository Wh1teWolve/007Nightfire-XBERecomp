"""Bloc's fountain: water that ripples in both its bowls, where RetroWars has a sheet next to clear, and leaves drawn here
lying on it, where it has a few of 24 pixels."""

import numpy as np
from PIL import Image

MESH = "fm104x_fountain"
WATER, LEAVES = "fountain_texture_2", "fountain_texture_1"  # its pictures; of the second only what is flagged as cut out
# Each bowl's water in the mesh's units: how high, the corners of its edge and how far out they are (a little into the
# stone), where leaves may lie, from the column outwards, and how many
BOWLS = ((16.3, 8, 49.0, 14.5, 41.0, 46), (57.0, 6, 20.0, 6.5, 14.0, 9))
OVER = .16  # of a leaf over the water: 5 mm
SIDE = 256  # of a leaf's picture; four of them lie in one
FINE = 4
# the blade, the veins and what is withered at its edge
COLOURS = (((206, 152, 38), (232, 196, 92), (148, 84, 24)), ((178, 84, 30), (214, 140, 62), (104, 44, 20)),
           ((136, 86, 42), (176, 126, 72), (78, 46, 24)), ((172, 152, 50), (206, 192, 104), (128, 86, 30)))
# a plane tree's leaf: half of its outline, tips and the hollows between them, from the top of it down to the stalk
OUTLINE = np.array([(0, 1), (.10, .78), (.21, .74), (.19, .60), (.25, .46), (.44, .58), (.52, .74), (.60, .62), (.76, .62),
                    (.70, .46), (.80, .36), (.62, .27), (.50, .14), (.68, .06), (.74, -.06), (.58, -.12), (.52, -.26),
                    (.36, -.20), (.16, -.30), (.04, -.22)])
TIPS = np.array([(0, .94), (.54, .68), (.70, -.08)])


def smooth_noise(random, size, cells):
    small = Image.fromarray(random.random((cells, cells)).astype("f4"))
    return np.asarray(small.resize((size, size), Image.BICUBIC))


def near_line(x, y, a, b):
    """How far each place is from the line from a to b, and how far along it."""
    a, way = np.asarray(a, float), np.subtract(b, a)
    along = np.clip(((x - a[0]) * way[0] + (y - a[1]) * way[1]) / (way @ way), 0, 1)
    return np.hypot(x - a[0] - along * way[0], y - a[1] - along * way[1]), along


def leaf(random, colours):
    from PIL import ImageDraw
    n = SIDE * FINE
    place = lambda p: (.5 + p[0] * .5 * .92, .43 - p[1] * .5 * .80)  # in the picture, 0 to 1
    wide = [1 + random.uniform(-.10, .10) for _ in range(2)]
    sides = [np.stack([OUTLINE[:, 0] * s * wide[k], OUTLINE[:, 1]], 1) + random.normal(0, .014, OUTLINE.shape) for k, s in enumerate((1, -1))]
    edge = np.concatenate([sides[0], sides[1][::-1]])
    drawn = Image.new("L", (n, n))
    draw = ImageDraw.Draw(drawn)
    draw.polygon([tuple(n * v for v in place(p)) for p in edge], fill=255)
    stalk = [(0, -.2), (.03, -.6), (.10, -1.02)]
    draw.line([tuple(n * v for v in place(p)) for p in stalk], fill=255, width=n // 52, joint="curve")
    alpha = np.asarray(drawn.resize((SIDE, SIDE), Image.BOX), float) / 255

    y, x = (np.mgrid[:SIDE, :SIDE] + .5) / SIDE
    x, y = (x - .5) / .46, (.43 - y) / .40
    blade, vein, dry = (np.array(c, float) for c in colours)
    veins, ridges = np.zeros((SIDE, SIDE)), np.zeros((SIDE, SIDE))
    for tip in [TIPS[0], *(t * (s, 1) for t in TIPS[1:] for s in (1, -1))]:
        far, along = near_line(x, y, (0, -.22), tip)
        veins = np.maximum(veins, np.clip(1.3 - far / (.026 * (1.15 - along)), 0, 1))
        ridges += np.exp(-(far / .10) ** 2)
        way = np.subtract(tip, (0, -.22))
        for k in np.arange(.25, .95, .14):
            root = np.array((0, -.22)) + way * k
            for turn in (.75, -.75):
                c, s = np.cos(turn), np.sin(turn)
                out = np.array((way[0] * c - way[1] * s, way[0] * s + way[1] * c)) * .30 * (1.1 - k)
                far, along = near_line(x, y, root, root + out)
                veins = np.maximum(veins, .55 * np.clip(1.2 - far / .011, 0, 1) * (1 - along * .6))
    inside = np.asarray(Image.fromarray(alpha.astype("f4")).resize((32, 32), Image.BOX).resize((SIDE, SIDE), Image.BICUBIC))
    withered = np.clip(1.15 - inside * 1.25 + (smooth_noise(random, SIDE, 9) - .5) * 1.1, 0, 1) * .8
    spots = np.clip((smooth_noise(random, SIDE, 26) - .80) * 6, 0, 1) * .6
    blotch = .80 + .26 * smooth_noise(random, SIDE, 6) + .14 * (smooth_noise(random, SIDE, 60) - .5)
    colour = blade * blotch[..., None]
    for much, other in ((withered, dry), (spots, dry * .8), (veins * .75, vein)):
        colour = colour + (other - colour) * much[..., None]
    colour *= (.88 + .16 * np.clip(ridges, 0, 1))[..., None]
    return np.dstack([np.clip(colour, 0, 255), alpha * 255]).round().astype(np.uint8)


def leaves_picture():
    random = np.random.default_rng(104)
    four = [leaf(random, c) for c in COLOURS]
    return Image.fromarray(np.block([[[four[0]], [four[1]]], [[four[2]], [four[3]]]]), "RGBA")


def water_picture():
    """Dark green, no two places quite alike; its waves and what it mirrors are the renderer's (surfaces.cpp)."""
    random = np.random.default_rng(7)
    shade = .9 + .2 * smooth_noise(random, 256, 7)
    return Image.fromarray(np.clip(np.array((30, 44, 38)) * shade[..., None], 0, 255).astype(np.uint8), "RGB")


def water():
    """Its triangles in the mesh's units and where each of their corners is in its picture."""
    points = []
    for height, corners, far, *_ in BOWLS:
        turns = np.arange(corners) * 2 * np.pi / corners
        ring = np.stack([np.cos(turns) * far, np.sin(turns) * far, np.full(corners, height)], 1)
        points += [(ring[0], ring[k], ring[k + 1]) for k in range(1, corners - 1)]
    points = np.array(points)
    return points, points[..., :2] / 110 + .5


def leaves():
    """The same of the leaves: each two sheets that rise from its middle to its sides."""
    random, points, uv = np.random.default_rng(41), [], []
    for height, _, _, near, far, many in BOWLS:
        lying = []
        while len(lying) < many:
            turn = random.uniform(0, 2 * np.pi)
            # most of them have drifted against the edge
            out = near + (far - near) * random.random() ** .45
            size = random.uniform(3.0, 4.7)  # half of it, stalk and all: the blade is 9 to 14 cm across
            at = np.array((np.cos(turn), np.sin(turn))) * out
            if all(np.linalg.norm(at - other) > (size + other_size) * .62 for other, other_size in lying):
                lying.append((at, size))
        for k, (at, size) in enumerate(lying):
            turn, which = random.uniform(0, 2 * np.pi), random.integers(4)
            along, across = np.array((np.cos(turn), np.sin(turn))), np.array((-np.sin(turn), np.cos(turn)))
            low = height + OVER + .012 * k  # those over one another do not flicker
            corners = np.array([[(*(at + along * size * a + across * size * b), low + abs(b) * size * random.uniform(.05, .22))
                                 for b in (-1, 0, 1)] for a in (1, -1)])
            corner = np.array((which % 2, which // 2)) * .5
            place = np.array([[corner + .5 * np.array(((b + 1) / 2, (1 - a) / 2)) for b in (-1, 0, 1)] for a in (1, -1)])
            place = corner + .008 + (place - corner) * (.484 / .5)
            for b in (0, 1):
                for three in (((0, b), (1, b), (1, b + 1)), ((0, b), (1, b + 1), (0, b + 1))):
                    points.append([corners[i] for i in three])
                    uv.append([place[i] for i in three])
    return np.array(points), np.array(uv)
