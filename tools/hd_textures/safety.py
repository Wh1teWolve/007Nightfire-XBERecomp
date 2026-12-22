"""The green escape signs and the fire blankets of the offices, drawn again at the pack's size: the upscaler wobbles the
signs' straight edges, and the blanket's print is letters of a few texels. The signs keep their own two colours and pale
rims; one that has no shapes here has the outlines of the game's picture, only cut clean."""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from keyboards import Board

SCALE = 8  # of the game's texels
RIM = 2.2  # texels at the edge that stay as the game has them: the signs' pale rims
RIGHT, DOWN, FLICKERS = "128x64_158290d6cfc7fc47_DXT1", "128x64_c0f880d465bac4c4_DXT1", "128x64_7674746a72926494_DXT1"
STAIRS, STEP = "128x64_b202b5954cbf0c8f_DXT1", "64x128_bec95921be5c2cc4_DXT1"
SIGNS = {RIGHT, DOWN, FLICKERS, STAIRS, STEP}
BLANKET = "64x128_182233f89a47bd1d_DXT1"
DRAWN = SIGNS | {BLANKET}

# in the game's texels: the doorway, the man who runs out of it, and what the signs have beside him
DOOR = [(11.3, 3.7), (53.6, 3.7), (53.6, 56.9), (52.4, 58.8), (49.6, 61), (6.9, 61), (9, 58), (11.2, 56.4), (11.2, 50.6), (5, 50.6),
        (5, 47.4), (7.6, 43.2), (11.3, 41)]
HEAD = 39.6, 11.6, 4.75, 4.45  # its middle and half its size
LIMBS = [((16.3, 27.4), (21.7, 19.6), (38.6, 19.6), (46, 29.4), (55, 29.4))], 4.3  # both arms by their middle, and how thick
MAN = [[(24, 18), (39, 18), (41, 25), (36.4, 30.6), (36.4, 33), (41.2, 42), (45.6, 50.4), (46.9, 54), (46.2, 55.8), (41.6, 55.8), (39.7, 52),
        (31, 35.6), (29.4, 38.6), (28.7, 46), (27.6, 48.6), (8, 48.7), (7.4, 47.2), (10.6, 44.8), (22.4, 44.8), (23.5, 43.8), (24.9, 37), (25.2, 29.6),
        (28.6, 23), (27.5, 21)],
       [(36.6, 62), (39.6, 57.4), (46.6, 56.9), (45.6, 59.6), (43.6, 62)]]
ARROW = [(59, 25.6), (92, 25.6), (77.6, 11.2), (97.4, 11.2), (118.4, 32.2), (97.4, 53.4), (77.6, 53.4), (92, 39.1), (59, 39.1)]
DOWN_ARROW = [(81.4, 5), (94.7, 5), (94.7, 34), (109.9, 21), (109.9, 37.2), (88.4, 57.4), (66.4, 37.2), (66.4, 21), (81.4, 34)]
STEPS = [(61, 44.6), (74.6, 44.6), (74.6, 31.7), (88.4, 31.7), (88.4, 18.6), (102.1, 18.6), (102.1, 4.8), (115.3, 4.8), (115.3, 19.4),
         (75.6, 58.4), (61, 58.4)]
SHAPES = {RIGHT: (ARROW, 0), DOWN: (DOWN_ARROW, 0), FLICKERS: (DOWN_ARROW, 16), STAIRS: (STEPS, 0)}  # and how far right it all is


def drawn(stem, w, h):
    """where such a sign is white, 0 to 1"""
    beside, right = SHAPES[stem]
    k = SCALE * 4
    image = Image.new("L", (w * k, h * k))
    draw = ImageDraw.Draw(image)

    def places(points):
        return [((x + right) * k, y * k) for x, y in points]

    draw.polygon(places(DOOR), 255)
    draw.polygon(places(beside), 255)
    x, y, wide, tall = HEAD
    draw.ellipse([*places([(x - wide, y - tall)])[0], *places([(x + wide, y + tall)])[0]], 0)
    lines, thick = LIMBS
    for line in lines:
        draw.line(places(line), 0, round(thick * k), "curve")
        for x, y in line[:1]:
            draw.ellipse([*places([(x - thick / 2, y - thick / 2)])[0], *places([(x + thick / 2, y + thick / 2)])[0]], 0)
    for shape in MAN:
        draw.polygon(places(shape), 0)
    return np.asarray(image.resize((w * SCALE, h * SCALE), Image.BOX)).astype(np.float32) / 255


def sign(stem, small):
    """white on green: what is more white than green becomes white, along a line drawn smooth between the texels"""
    rgb = small[..., :3].astype(np.float32)
    h, w = rgb.shape[:2]
    red = rgb[..., 0]
    white = np.clip((red - 20) / 215, 0, 1)
    size = (w * SCALE, h * SCALE)
    cover = Image.fromarray(white, "F").resize(size, Image.BICUBIC)
    cover = np.asarray(cover)
    # a little wider than a texel, for stairs on the slopes, but not so wide that corners go
    soft = np.asarray(Image.fromarray(np.clip(cover * 255, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(SCALE * 0.42))) / 255
    mask = np.clip((soft - 0.5) * SCALE * 0.9 + 0.5, 0, 1)[..., None]
    if stem in SHAPES:
        mask = drawn(stem, w, h)[..., None]
    inner = rgb[4:-4, 4:-4].reshape(-1, 3)
    green = np.median(inner[inner[:, 0] < 60], 0)
    out = green + (np.array([250, 252, 250]) - green) * mask
    ys, xs = np.mgrid[0:size[1], 0:size[0]] / SCALE
    edge = np.minimum.reduce([xs, ys, w - xs, h - ys])
    if stem == FLICKERS:  # its left has the end of another
        edge = np.minimum(edge, np.where(xs < 18.4, 0, RIM))
    share = np.clip((RIM - edge) / 0.5, 0, 1)[..., None]
    own = np.stack([np.asarray(Image.fromarray(rgb[..., c], "F").resize(size, Image.BICUBIC)) for c in range(3)], -1)
    out += (own - out) * share
    return np.dstack([out, np.full(out.shape[:2], 255, np.float32)])


def blanket(small, big):
    b = Board(small, big, SCALE)
    red, print_ = np.array([176, 14, 6]), np.array([236, 230, 226])

    def dark(box, radius=0.0):
        b.box(box, red * 0.82, radius)

    # the old print goes under the bag's red, which falls off downwards as it does beside it
    for y in range(30, 103):
        side = np.median(np.concatenate([small[y, 12:15, :3], small[y, 56:58, :3]]).astype(np.float32), 0)
        b.box((16.2, y, 55.4, y + 1.05), side)
    b.text(34.6, 36.1, "FIRE", 9.4, print_, 1.18)
    b.text(34.6, 45.2, "BLANKET", 6.2, print_, 0.93)
    b.box((19, 51.4, 53, 52.4), print_ * 0.72)
    # two pictures of what to do, each with its words at the left
    for top in (54.6, 65.2):
        b.box((17.4, top, 54, top + 9), print_, 0.5)
        for i in range(4):
            dark((19, top + 1.4 + 1.75 * i, 33.5 - 2.6 * (i == 3), top + 2.1 + 1.75 * i))
    # pulling the blanket out of its bag
    dark((37, 56.4, 43.4, 62.2), 0.6)
    b.box((38.2, 58.3, 42.2, 61.2), print_, 0.3)
    b.box((39.2, 55.6, 41.2, 58.6), print_ * 0.9, 0.4)
    for x in (45.6, 48.6):
        dark((x, 55.8, x + 1.5, 61.6), 0.7)
    dark((45.6, 60.4, 52, 62), 0.6)
    b.draw.ellipse([v * b.k for v in (50, 56, 52.4, 58.4)], fill=tuple(int(v) for v in red * 0.82))
    # and laying it over a pan
    dark((37.4, 70.2, 47, 72.4), 0.8)
    dark((46.4, 70.4, 52.4, 71.4), 0.4)
    b.draw.polygon([v * b.k for v in (38.2, 69.6, 40, 67.2, 42.2, 66.4, 44.6, 67.2, 46.4, 69.6)], fill=tuple(int(v) for v in red * 0.82))
    # lines of print, and the box of small print under them
    for i, right in enumerate((53.4, 54, 52.2, 53.8)):
        b.box((18, 75.6 + 2.35 * i, right, 76.9 + 2.35 * i), print_ * 0.96)
    b.box((17.8, 85.4, 54.4, 101), print_, 0.5)
    b.text(36, 88, "INSTRUCTIONS", 2.1, red * 0.82)
    for i, right in enumerate((52, 50.4, 52.4, 48.6, 51.6, 41)):
        dark((20, 90.6 + 1.62 * i, right, 91.2 + 1.62 * i))
    out = b.done()
    # the light on the bag lies over its print as well
    light = small[..., :3].astype(np.float32).mean(-1)
    rows = np.concatenate([light[:, 12:15], light[:, 56:58]], 1).mean(1)
    h, w = out.shape[:2]
    shade = np.interp((np.arange(h) + 0.5) / SCALE, np.arange(len(rows)) + 0.5, rows / max(rows[30:103].mean(), 1))
    ys, xs = np.mgrid[0:h, 0:w] / SCALE
    inside = (xs > 16.4) & (xs < 55) & (ys > 31) & (ys < 102)
    gain = np.where(inside, np.clip(0.75 + 0.25 * shade[:, None], 0.86, 1.08), 1)
    out[..., :3] *= gain[..., None]
    return out


def redraw(stem, small, big):
    """big, drawn again if it is one of these; small is the game's own."""
    if stem in SIGNS:
        return sign(stem, small)
    if stem == BLANKET:
        return blanket(small, big)
    return big
