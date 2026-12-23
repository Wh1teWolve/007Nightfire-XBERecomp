"""The menus' pictures of the fighters and maps, in the style of Nightfire's own: a fighter's head and shoulders before
the gun barrel of the character list and the scope of the bot page, both turned gray, and RetroWars' briefing picture of a
map in a ring of light."""

import struct

import numpy as np
from PIL import Image


MENUS = "07000048.bin"  # the archive entry with Nightfire's menu pictures
# its portraits of the red team, which has the most: 128x64 for the list, 128x128 for the bot page
CARDS = (0x3000152, 0x3000153, 0x3000157, 0x3000159, 0x300015A, 0x300015B, 0x300015C, 0x300015D, 0x300015E, 0x300015F,
         0x3000160, 0x3000161, 0x3000162, 0x3000163, 0x3000165, 0x3000166, 0x3000167, 0x3000169, 0x300016A, 0x3000197)
SCOPES = (0x3000108, 0x3000109, 0x300010C, 0x300010E, 0x300010F, 0x3000110, 0x3000111, 0x3000112, 0x3000113, 0x3000114,
          0x3000115, 0x3000116, 0x3000118, 0x3000119, 0x300011A, 0x300011B, 0x300011D, 0x300011E, 0x3000148, 0x3000149)
GRAY = np.array((0.94, 0.98, 1.0))
FINE = 8  # drawn this much larger, then made smaller
WIDE = 0.55  # metres across a portrait, and more on the card for a wide head, as with a helmet
HEAD = 0.33  # the share of the card a head takes at most
AWAY = 1.7  # the camera's distance
# the scope's circle, in the picture's pixels
MIDDLE, RADIUS = (64.0, 64.5), 56.5

# the number of a map's briefing in Texture\BackgroundLoading_engNN1.dds to 4, and the left, top and side of the square
# shown of its 1024x768
BRIEFINGS = {
    "Artifact": (40, 60, 110, 540), "BERINGIA": (37, 30, 90, 560), "Bloc": (22, 30, 90, 560),
    "BlocHalloween": (24, 40, 100, 500), "BlueStorm": (33, 60, 110, 540), "CADORO": (13, 30, 80, 560),
    "ColdCave": (31, 40, 80, 560), "Harbor_ELIA": (10, 40, 90, 560), "KHALI": (23, 30, 80, 560),
    "KHYBER": (17, 30, 90, 560), "Ravello_2nd_st": (6, 30, 90, 560), "RedClover": (30, 40, 90, 540),
    "MARIEN": (12, 30, 80, 560),
}


def of_the_console(data, number, size):
    """One of the menus' pictures, its pixels in the Xbox's order: the bits of x and y in turn."""
    at = data.find(b"KXT\x06" + struct.pack("<I", number)) + 0x58
    if at < 0x58 or struct.unpack_from("<2I", data, at - 0x4C) != size:
        raise ValueError(f"the Nightfire menus do not have picture {number:X}")
    x, y = np.meshgrid(np.arange(size[0]), np.arange(size[1]))
    bits = size[1].bit_length() - 1
    order = sum((x >> k & 1) << 2 * k | (y >> k & 1) << 2 * k + 1 for k in range(bits)) | (x >> bits) << 2 * bits
    return np.frombuffer(data, "u1", size[0] * size[1] * 4, at).reshape(-1, 4)[order][..., 2::-1].astype(float)


def around(a, far):
    """The sum of the values up to far away."""
    a = np.pad(np.pad(a, far).cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    n = 2 * far + 1
    return a[n:, n:] - a[:-n, n:] - a[n:, :-n] + a[:-n, :-n]


def behind(data, numbers, size):
    """What is behind the people of these pictures, in gray: at each place the brightest few of those that are plain red
    there, as black hair is too, and where a person always stands, the nearest of the rest blurred."""
    a = np.stack([of_the_console(data, n, size) for n in numbers])
    red = np.where((a[..., 1] < a[..., 0] * .12 + 5) & (a[..., 2] < a[..., 0] * .12 + 5), a[..., 0], np.nan)
    red = np.sort(np.nan_to_num(red, nan=-1), 0)[-3]
    y, x = np.mgrid[:size[1], :size[0]]
    x, y = np.abs(x - size[0] / 2), np.abs(y - size[1] / 2)
    known = red >= np.where((x < size[0] * .27) & (np.hypot(x, y) < size[0] * .42), 40, 0)
    ragged = around((~known).astype(float), 1) > .5
    out = np.where(known, red, 0)
    some, far = known.astype(float), 1
    filled = out.copy()
    while not known.all():
        total, share = around(np.where(some > 0, out, 0), far), around(some, far)
        new = ~known & (share > 1e-3)
        filled[new] = total[new] / share[new]
        known |= new
        far += 1
    for _ in range(2):  # hair and helmets leave ragged edges there
        wide = np.pad(filled, 2, "edge")
        near = np.stack([wide[2 + j:2 + j + size[1], 2 + i:2 + i + size[0]] for j in range(-2, 3) for i in range(-2, 3)])
        filled = np.where(ragged, np.median(near, 0) * .5 + near.mean(0) * .5, filled)
    return filled


def smooth_normals(places, triangles):
    faces = np.cross(places[triangles[:, 1]] - places[triangles[:, 0]], places[triangles[:, 2]] - places[triangles[:, 0]])
    _, same = np.unique(np.round(places, 4), axis=0, return_inverse=True)
    same = same.ravel()
    faces *= np.where(faces[:, 2:] < 0, -1, 1)  # towards the camera, the only side it sees
    total = np.zeros((same.max() + 1, 3))
    for k in range(3):
        np.add.at(total, same[triangles[:, k]], faces)
    total /= np.maximum(np.linalg.norm(total, axis=1, keepdims=True), 1e-9)
    return total[same]


def person(parts, load_image, size, head_top, wide=WIDE):
    """The body in its rest pose from the front, lit from above: colours and how much of each pixel it covers. head_top:
    how far down its highest point is, as a share of the picture's width; wide: metres across it."""
    width, height = size[0] * FINE, size[1] * FINE
    colours, depths = np.zeros((height, width, 3)), np.full((height, width), -np.inf)
    top = max(places[:, 1].max() for _, places, *_ in parts)
    lamp = np.array((-.45, .62, .64)) / np.linalg.norm((-.45, .62, .64))
    for mesh, places, *_ in parts:
        triangles = mesh.indices.astype(int)
        normals = smooth_normals(places, triangles)
        near = AWAY / (AWAY - places[:, 2])
        eye = top - wide * .3
        x = places[:, 0] * near * width / wide + width / 2
        y = ((top - eye) - (places[:, 1] - eye) * near) * width / wide + head_top * width
        screen = np.column_stack((x, y))
        textures = [np.asarray(load_image(t).convert("RGB")).astype(float) for t in mesh.textures]
        for ids, uv, slot in zip(triangles, mesh.uv, mesh.material):
            points = screen[ids]
            edges = (points[1:] - points[0]).T
            if abs(np.linalg.det(edges)) < 1e-6:
                continue
            lo, hi = np.maximum(points.min(0).astype(int), 0), np.minimum(points.max(0).astype(int) + 1, (width, height))
            if (lo >= hi).any():
                continue
            x, y = (v.ravel() for v in np.meshgrid(np.arange(lo[0], hi[0]), np.arange(lo[1], hi[1])))
            shares = (np.column_stack((x, y)) + .5 - points[0]) @ np.linalg.inv(edges).T
            weights = np.column_stack((1 - shares.sum(1), shares))
            z = weights @ places[ids, 2]
            keep = (weights.min(1) >= -1e-6) & (z > depths[y, x])
            if not keep.any():
                continue
            x, y, weights = x[keep], y[keep], weights[keep]
            texture = textures[min(int(slot), len(textures) - 1)]
            at = (weights @ uv) % 1 * texture.shape[1::-1] - .5
            low = np.floor(at).astype(int)
            part = at - low
            mixed = 0
            for i in (0, 1):
                for j in (0, 1):
                    share = np.abs(1 - i - part[:, 0]) * np.abs(1 - j - part[:, 1])
                    mixed = mixed + share[:, None] * texture[(low[:, 1] + j) % len(texture), (low[:, 0] + i) % texture.shape[1]]
            n = weights @ normals[ids]
            n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
            light = .50 + .85 * np.maximum(n @ lamp, 0) + .20 * np.maximum(n[:, 2], 0)
            shine = .16 * np.maximum(n @ (lamp + (0, 0, 1)) / np.linalg.norm(lamp + (0, 0, 1)), 0) ** 18
            colours[y, x] = mixed * light[:, None] + 255 * shine[:, None]
            depths[y, x] = z[keep]
    covered = np.isfinite(depths)
    small = [np.asarray(Image.fromarray(plane.astype("f4")).resize(size, Image.BOX))
             for plane in (covered, *np.moveaxis(colours, -1, 0))]
    share = small[0]
    colours = np.stack(small[1:], -1) / np.maximum(share, 1e-3)[..., None]
    return np.where(colours > 150, 150 + 80 * (1 - np.exp(-(colours - 150) / 80)), colours), share


def from_middle(size=(128, 128)):
    y, x = np.mgrid[:size[1], :size[0]]
    return np.hypot(x + .5 - MIDDLE[0], y + .5 - MIDDLE[1])


def save(picture, path):
    """As the menu reads it: plain colours, as the console's own portraits have. (Packed as DXT1, four colours to a block of
    4x4 left faces this small in squares.)"""
    rgb = np.asarray(picture.convert("RGB")).astype("<u4")
    data = (0xFF000000 | rgb[..., 0] << 16 | rgb[..., 1] << 8 | rgb[..., 2]).astype("<u4").tobytes()
    path.write_bytes(struct.pack("<4s3I", b"XRP2", *picture.size, len(data)) + data)


def picture(colours):
    return Image.fromarray(np.clip(colours, 0, 255).round().astype(np.uint8))


class Portraits:
    def __init__(self, menus):
        self.card = behind(menus, CARDS, (128, 64))[..., None] * GRAY * .8
        self.scope = behind(menus, SCOPES, (128, 128))[..., None] * GRAY * .8

    def make(self, parts, load_image):
        """The character list's picture and the bot page's."""
        parts = list(parts)
        _, head, *_ = parts[2]
        wide = max(WIDE, np.ptp(head[:, 0]) / HEAD)
        colours, share = person(parts, load_image, (128, 64), .02, wide)
        edge = np.zeros((64, 128))
        edge[2:62, 2:126] = 1  # the black edge all of them have
        card = (colours * share[..., None] + self.card * (1 - share[..., None])) * edge[..., None]

        colours, share = person(parts, load_image, (128, 128), .10)
        away = from_middle()
        low = np.clip((np.mgrid[:128, :128][0] - 52) / 8, 0, 1)  # the shoulders end at the circle, which lights them
        share = share * (1 - low * (1 - np.clip(RADIUS + 1.5 - away, 0, 1)))
        glow = low * np.exp(-np.maximum(RADIUS - away, 0) / 3.0) * .65
        colours = colours + (255 * GRAY - colours) * glow[..., None]
        return picture(card), picture(colours * share[..., None] + self.scope * (1 - share[..., None]))


def briefing(root, name):
    """RetroWars' picture of the map, 1024x768 in four, or None."""
    whole = Image.new("RGB", (1024, 1024))
    for n in range(4):
        path = root / "Texture" / f"BackgroundLoading_eng{BRIEFINGS[name][0]}{n + 1}.dds"
        if not path.is_file():
            return None
        with Image.open(path) as part:
            whole.paste(part.convert("RGB").resize((512, 512)), (n % 2 * 512, n // 2 * 512))
    return whole


def map_dial(whole, name):
    """The map's picture for the menu's dial: bright inside a ring of light, dark around it."""
    _, left, top, side = BRIEFINGS[name]
    scene = whole.crop((left, top, left + side, top + side)).resize((128, 128), Image.LANCZOS)
    a = np.asarray(scene).astype(float)
    away = from_middle()
    inside = np.clip(RADIUS + .5 - away, 0, 1)
    bright = np.percentile(a[away < RADIUS].max(1), 96)
    a = np.clip(a * min(max(225 / max(bright, 1), 1), 2.0), 0, 255)
    tone = a[away < RADIUS].mean(0)
    tone = (tone / tone.max()) ** 1.8
    y, x = np.mgrid[:128, :128]
    around = np.arctan2(y - MIDDLE[1], x - MIDDLE[0])
    strong = .55 + .45 * np.cos(2 * (around + 2.3))  # the light runs stronger at two sides
    line = np.exp(-((away - RADIUS) / .8) ** 2) * strong
    halo = np.where(away < RADIUS, np.exp(-(RADIUS - away) / 5.5) * .42, np.exp(-(away - RADIUS) / 3.0) * .30) * strong
    a = a * (inside + (1 - inside) * .24)[..., None]
    for light, colour in ((halo, 255 * tone), (line, 255 * (tone * .6 + .4))):
        a = a + (colour - a) * light[..., None]
    return picture(a)
