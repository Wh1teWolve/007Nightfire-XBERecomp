"""Countdown's screens, ours in place of the level's: the pages (pages.py) on their glass, in the monitor room and its twin, the
security room, the server room and on the camera consoles; and the cracks that shots leave in them (cracks.py).

    python tools/countdown_screens/make_screens.py [--look <folder for the pages as pictures>]

Writes src/data/countdown_screens.pcg, which src/game/countdown_screens.cpp draws. Nothing of the game goes into it: the
camera page has a hole, where the game draws the picture that the level has. Needs numpy, Pillow, moderngl and Windows's
Bahnschrift."""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "chart_table")]
import cracks  # noqa: E402
import pages  # noqa: E402
from make_table import record  # noqa: E402

GLASS = 106, 107, 112       # how bright a page is: 128 is as it was drawn
LIVE = 128, 128, 128
STATIC, STATIC_RED = (58, 112, 140), (140, 46, 38)
PICTURE = 76, 122, 148      # the level's camera picture, turned to the pages' blue
ADDED = 0x007B01C2          # a group's states: its light added, no depth written
OVER = .001                 # metres from one layer to the next

# where the level has each glass, in its mesh's own space: from the upper left as one faces it, clockwise
CONSOLE = (.2718, .1975, .0102), (-.2702, .1969, .0100), (-.2697, -.1961, -.0664), (.2723, -.1955, -.0661)
SHOWS = [       # as src/game/countdown_screens.cpp has them
    # the monitor room: the wall's middle, the console, the small one
    ("launch", ((35.7884, 3.2896, 32.6430), (35.7945, 3.2901, 33.8346), (36.1104, 2.4673, 33.8326), (36.1043, 2.4668, 32.6410))),
    ("radar", ((36.4787, 2.1016, 32.6192), (36.4795, 2.1043, 33.8583), (36.4776, .9793, 33.8603), (36.4837, .9772, 32.6208))),
    ("locks", ((36.2806, 1.3802, 31.7969), (36.3750, 1.3808, 32.3306), (36.2998, .9877, 32.3443), (36.2054, .9871, 31.8106))),
    # its twin: the wall's middle, left and right, the small one, the console
    ("launch", ((-30.9946, 3.2901, 33.8346), (-30.9884, 3.2896, 32.6430), (-31.3043, 2.4668, 32.6410), (-31.3105, 2.4673, 33.8326))),
    ("sky", ((-30.9946, 3.2901, 35.5516), (-30.9884, 3.2896, 34.3600), (-31.3043, 2.4668, 34.3580), (-31.3105, 2.4673, 35.5496))),
    ("target", ((-30.9946, 3.2901, 32.1009), (-30.9884, 3.2896, 30.9093), (-31.3043, 2.4668, 30.9073), (-31.3105, 2.4673, 32.0989))),
    ("locks", ((-31.5750, 1.3808, 32.3306), (-31.4806, 1.3802, 31.7969), (-31.4055, .9871, 31.8106), (-31.4998, .9877, 32.3443))),
    ("radar", ((-31.6796, 2.1043, 33.8583), (-31.6787, 2.1016, 32.6192), (-31.6838, .9772, 32.6208), (-31.6776, .9793, 33.8603))),
    # the consoles, wherever they stand
    ("camera", CONSOLE), ("power", CONSOLE), ("power_off", CONSOLE),
    # the security room: the desk's middle, the four that hang
    ("sky", ((-62.5515, 1.3903, 40.4099), (-62.5512, 1.3897, 39.8679), (-62.4748, .9967, 39.8684), (-62.4751, .9973, 40.4104))),
    ("target", ((-62.2950, 2.7151, 41.5364), (-62.4841, 2.7151, 41.1652), (-62.6004, 2.4075, 41.2245), (-62.4113, 2.4075, 41.5957))),
    ("plan", ((-62.3290, 2.7151, 40.7014), (-62.4084, 2.7151, 40.2925), (-62.5366, 2.4075, 40.3174), (-62.4571, 2.4075, 40.7263))),
    ("silo", ((-62.3658, 2.7151, 39.8282), (-62.3658, 2.7151, 39.4116), (-62.4964, 2.4075, 39.4116), (-62.4964, 2.4075, 39.8282))),
    ("signal", ((-62.4270, 2.7151, 38.9611), (-62.3192, 2.7151, 38.5587), (-62.4453, 2.4075, 38.5249), (-62.5531, 2.4075, 38.9273))),
    # the server room: the three that hang, the desk's
    ("camera", ((47.5216, 3.1430, 36.5739), (47.1192, 3.1430, 36.4661), (47.0854, 2.8354, 36.5922), (47.4878, 2.8354, 36.7001))),
    ("plan", ((48.3887, 3.1430, 36.5128), (47.9721, 3.1430, 36.5128), (47.9721, 2.8354, 36.6433), (48.3887, 2.8354, 36.6433))),
    ("signal", ((49.1964, 3.1430, 36.4419), (48.8252, 3.1430, 36.6310), (48.8845, 2.8354, 36.7474), (49.2557, 2.8354, 36.5582))),
    ("locks", ((49.2430, 2.3908, 36.8112), (48.7010, 2.3914, 36.8115), (48.7006, 1.9984, 36.7351), (49.2425, 1.9978, 36.7348))),
]
CROP = .72      # how much of the level's picture shows, from its top: the rest is a stretched floor


def quad(corners, colour, image, over, part=(0, 0, 1, 1), uv=(0, 0, 1, 1)):
    """A part of a glass, across and down it, with that part of a picture."""
    tl, tr, br, bl = (np.array(c, float) for c in corners)
    at = lambda u, v: (tl * (1 - u) + tr * u) * (1 - v) + (bl * (1 - u) + br * u) * v
    n = np.cross(tr - tl, tl - bl)
    n /= np.linalg.norm(n)
    pick = np.array([(0, 1), (1, 1), (1, 0), (0, 1), (1, 0), (0, 0)])
    inside = lambda box: np.c_[box[0] + (box[2] - box[0]) * pick[:, 0], box[1] + (box[3] - box[1]) * pick[:, 1]]
    p = np.array([at(u, v) + n * over for u, v in inside(part)])
    return record(p.reshape(-1, 3, 3), np.tile(n, (2, 3, 1)), inside(uv).astype(float), np.tile(colour, (6, 1)), image)[0]


def added(made):
    size, = struct.unpack_from("<I", made)
    if made[size:size + 4] != struct.pack("<I", 0x007B01E0): sys.exit("the record is not as it was")
    return made[:size] + struct.pack("<I", ADDED) + made[size + 4:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, "src", "data", "countdown_screens.pcg"))
    ap.add_argument("--look", help="also the pages, as pictures in this folder")
    args = ap.parse_args()
    dots = iter(range(1024))

    def black():
        # a picture each of its own to begin with, for the game to draw in: black but for a dot
        im = Image.new("RGB", (32, 32))
        im.putpixel(divmod(next(dots) * 4 % 1024, 32), (0, 0, 8))
        return im

    nothing, shown, data = Image.new("RGB", (4, 4)), set(), b"CDS1"
    for i, (name, corners) in enumerate(SHOWS):
        first = name not in shown
        shown.add(name)
        page = pages.picture(name) if first else nothing
        if first and args.look: page.resize([v * 2 for v in pages.SIZES[name]], Image.LANCZOS).save(os.path.join(args.look, name + ".png"))
        data += quad(corners, GLASS, page, 0)
        data += added(quad(corners, LIVE, black() if first else nothing, 2 * OVER))
        data += added(quad(corners, STATIC_RED if name == "power_off" else STATIC, black() if not i else nothing, 3 * OVER))
    w, h = pages.SIZES["camera"]
    x, y, wide, high = pages.PICTURE
    for name, corners in SHOWS:
        if name == "camera": data += quad(corners, PICTURE, nothing, OVER, (x / w, y / h, (x + wide) / w, (y + high) / h), (0, 0, 1, CROP))
    # what a shot leaves (src/game/screen_breaks.cpp): only the pictures are used
    broken = [*cracks.pictures(), cracks.dead()]
    for name, im in zip(("crack_light", "crack_dark", "dead"), broken):
        data += quad(CONSOLE, LIVE, im.convert("RGB"), 0)
        if args.look: im.save(os.path.join(args.look, name + ".png"))
    with open(args.out, "wb") as f: f.write(data)
    print(args.out, len(data), "bytes")


if __name__ == "__main__":
    main()
