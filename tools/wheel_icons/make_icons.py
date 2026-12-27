"""Turns the weapon wheel's icons (game-icons.net SVGs, CC BY 3.0, see README.md here) into
src/common/wheel_icons.h: one 64x64 alpha mask per icon, 4 bits a pixel.

    python tools/wheel_icons/make_icons.py [contact-sheet.png]

Only plain <path> elements are read; the black square behind each icon is left out. A PNG in png/ named as the
icon (Pistol.png, Grapple.png...) replaces its SVG: white on transparent, or white on black, any square size.
game/game_icons.py draws most of them from the game's own models instead, into a file the game reads in place of these.
"""
import math
import os
import re
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "src", "common", "wheel_icons.h")
SIZE = 64  # a mask's height; it is twice as wide, so that a long gun need not be a thin line
WIDE = SIZE * 2
DRAWN = 256  # the guns' size before they are fitted
# fitted by area, so a rifle looks as big as a pistol; the rest keep to the square in the middle
GUNS = {"Pistol", "PistolSilenced", "P99", "P99Silenced", "Glock", "Magnum", "GoldenGun", "Dart", "Smg", "SmgSilenced",
        "Uzi", "Rifle", "Bullpup", "Aims", "Samurai", "Crossbow", "Sniper", "CovertSniper", "Shotgun", "Mgl", "Launcher",
        "Torpedo", "Tripbomb", "Explosive", "Hat", "P90", "Mp9Silenced", "Minigun",
        "Famas"}
# fitted by a larger area: long and thin with their silencers, they would be small by the guns' own
ROOMIER = {"SmgSilenced": 1.8, "Mp9Silenced": 1.8}
MODEL_FIRST = {"Mine"}  # drawn in png/ as well, but the game's model wins where there is one
SS = 4  # samples a pixel, each way
CURVE_STEPS = 12

# the wheel's name for each icon, its file, and for a gun drawn corner to corner the turn (degrees, clockwise) that\n# lays it level; a second file is drawn small over its lower left corner
ICONS = [
    ("Melee", "skoll/fist"),
    ("Pistol", "skoll/walther-ppk"),
    ("Glock", "skoll/glock"),
    ("Magnum", "skoll/desert-eagle"),
    ("Smg", "skoll/mp5", 45),
    ("Uzi", "delapouite/uzi"),
    ("Rifle", "skoll/ak47", 45),
    ("Bullpup", "skoll/steyr-aug", 45),
    ("Sniper", "skoll/lee-enfield", 45),
    ("Shotgun", "delapouite/sawed-off-shotgun", 40),
    ("Launcher", "delapouite/missile-launcher", 40),
    ("Grenade", "lorc/grenade"),
    ("Flash", "lorc/flash-grenade"),
    ("Explosive", "delapouite/time-dynamite"),
    ("Camera", "delapouite/photo-camera"),
    ("Watch", "delapouite/watch"),
    ("CarKey", "delapouite/car-key", 0, "lorc/power-lightning"),
    ("Grapple", "lorc/anchor"),
    ("Key", "lorc/key"),
    ("Card", "delapouite/key-card"),
    ("Lighter", "delapouite/lighter"),
    ("Phone", "skoll/smartphone"),
    ("Pen", "lorc/fountain-pen"),
    # these look their best from the game's models; without them they borrow the nearest drawing
    ("PistolSilenced", "skoll/walther-ppk"),
    ("P99", "skoll/glock"),
    ("P99Silenced", "skoll/glock"),
    ("GoldenGun", "skoll/walther-ppk"),
    ("Dart", "skoll/glock"),
    ("SmgSilenced", "skoll/mp5", 45),
    ("Aims", "skoll/steyr-aug", 45),
    ("Samurai", "skoll/steyr-aug", 45),
    ("Crossbow", "skoll/lee-enfield", 45),
    ("CovertSniper", "skoll/lee-enfield", 45),
    ("Mgl", "delapouite/missile-launcher", 40),
    ("Torpedo", "delapouite/missile-launcher", 40),
    ("Tripbomb", "delapouite/time-dynamite"),
    ("P90", "skoll/steyr-aug", 45),  # the PC version's three
    ("Mp9Silenced", "skoll/mp5", 45),
    ("Minigun", "delapouite/missile-launcher", 40),
    ("Famas", "skoll/steyr-aug", 45),
    ("Hat", "lorc/cog"),
    ("Mine", "lorc/cog"),  # drawn: png/Mine.png
    ("Suitcase", "lorc/cog"),  # drawn: png/Suitcase.png
    ("Shaver", "lorc/cog"),  # drawn: png/Shaver.png
    ("Worm", "lorc/cog"),  # drawn: png/Worm.png
    ("Specs", "lorc/cog"),  # drawn: png/Specs.png
    ("Gear", "lorc/cog"),
    ("GrappleGun", "lorc/anchor"),  # drawn: png/GrappleGun.png
]

NUMBER = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def arc_points(x0, y0, rx, ry, phi, large, sweep, x1, y1):
    if rx == 0 or ry == 0:
        return [(x1, y1)]
    rx, ry = abs(rx), abs(ry)
    c, s = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2
    xp, yp = c * dx + s * dy, -s * dx + c * dy
    lam = xp * xp / (rx * rx) + yp * yp / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp
    den = rx * rx * yp * yp + ry * ry * xp * xp
    k = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        k = -k
    cxp, cyp = k * rx * yp / ry, -k * ry * xp / rx
    cx = c * cxp - s * cyp + (x0 + x1) / 2
    cy = s * cxp + c * cyp + (y0 + y1) / 2

    def angle(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t0 = angle(1, 0, (xp - cxp) / rx, (yp - cyp) / ry)
    dt = angle((xp - cxp) / rx, (yp - cyp) / ry, (-xp - cxp) / rx, (-yp - cyp) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    n = max(4, int(abs(dt) / (math.pi / 16)))
    out = []
    for i in range(1, n + 1):
        t = t0 + dt * i / n
        out.append((cx + rx * math.cos(t) * c - ry * math.sin(t) * s, cy + rx * math.cos(t) * s + ry * math.sin(t) * c))
    return out


def parse_path(d):
    """The path's closed outlines, each a list of points."""
    pos = 0
    polys, cur = [], []
    x = y = sx = sy = 0.0
    last_ctrl = None
    cmd = None

    def skip():
        nonlocal pos
        while pos < len(d) and d[pos] in " ,\t\r\n":
            pos += 1

    def num():
        nonlocal pos
        skip()
        m = NUMBER.match(d, pos)
        pos = m.end()
        return float(m.group(0))

    def flag():  # arc flags are one digit, and may be written with no gap
        nonlocal pos
        skip()
        pos += 1
        return int(d[pos - 1])

    while True:
        skip()
        if pos >= len(d):
            break
        if d[pos].isalpha():
            cmd = d[pos]
            pos += 1
        elif cmd is None:
            raise ValueError("path starts with a number")
        rel = cmd.islower()
        C = cmd.upper()
        if C == "Z":
            if cur:
                polys.append(cur)
            cur = []
            x, y = sx, sy
            last_ctrl = None
            continue
        if C == "M":
            nx, ny = num(), num()
            if rel:
                nx, ny = x + nx, y + ny
            if cur:
                polys.append(cur)
            cur = [(nx, ny)]
            x, y = sx, sy = nx, ny
            cmd = "l" if rel else "L"
            last_ctrl = None
        elif C == "L":
            nx, ny = num(), num()
            if rel:
                nx, ny = x + nx, y + ny
            cur.append((nx, ny))
            x, y = nx, ny
            last_ctrl = None
        elif C == "H":
            nx = num()
            x = x + nx if rel else nx
            cur.append((x, y))
            last_ctrl = None
        elif C == "V":
            ny = num()
            y = y + ny if rel else ny
            cur.append((x, y))
            last_ctrl = None
        elif C in "CS":
            if C == "C":
                x1, y1 = num(), num()
                if rel:
                    x1, y1 = x + x1, y + y1
            else:
                if last_ctrl and last_ctrl[0] == "C":
                    x1, y1 = 2 * x - last_ctrl[1], 2 * y - last_ctrl[2]
                else:
                    x1, y1 = x, y
            x2, y2, nx, ny = num(), num(), num(), num()
            if rel:
                x2, y2, nx, ny = x + x2, y + y2, x + nx, y + ny
            for k in range(1, CURVE_STEPS + 1):
                t = k / CURVE_STEPS
                u = 1 - t
                cur.append((u**3 * x + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t**3 * nx,
                            u**3 * y + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t**3 * ny))
            last_ctrl = ("C", x2, y2)
            x, y = nx, ny
        elif C in "QT":
            if C == "Q":
                x1, y1 = num(), num()
                if rel:
                    x1, y1 = x + x1, y + y1
            else:
                if last_ctrl and last_ctrl[0] == "Q":
                    x1, y1 = 2 * x - last_ctrl[1], 2 * y - last_ctrl[2]
                else:
                    x1, y1 = x, y
            nx, ny = num(), num()
            if rel:
                nx, ny = x + nx, y + ny
            for k in range(1, CURVE_STEPS + 1):
                t = k / CURVE_STEPS
                u = 1 - t
                cur.append((u * u * x + 2 * u * t * x1 + t * t * nx, u * u * y + 2 * u * t * y1 + t * t * ny))
            last_ctrl = ("Q", x1, y1)
            x, y = nx, ny
        elif C == "A":
            rx, ry, phi = num(), num(), num()
            large, sweep = flag(), flag()
            nx, ny = num(), num()
            if rel:
                nx, ny = x + nx, y + ny
            cur.extend(arc_points(x, y, rx, ry, phi, large, sweep, nx, ny))
            x, y = nx, ny
            last_ctrl = None
    if cur:
        polys.append(cur)
    return polys


def raster(polys, size, turn=0):
    """Nonzero coverage, size x size, from outlines in a 512 box, turned about its middle and fitted again."""
    n = size * SS
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    pts_all = [[(256 + (px - 256) * c - (py - 256) * s, 256 + (px - 256) * s + (py - 256) * c) for px, py in poly]
               for poly in polys]
    xs_ = [p[0] for poly in pts_all for p in poly]
    ys_ = [p[1] for poly in pts_all for p in poly]
    x0, x1, y0_, y1_ = min(xs_), max(xs_), min(ys_), max(ys_)
    fit = 496.0 / max(x1 - x0, y1_ - y0_)
    ox, oy = 256 - (x0 + x1) / 2 * fit, 256 - (y0_ + y1_) / 2 * fit
    scale = n / 512.0
    edges = []
    for poly in pts_all:
        pts = [((ox + px * fit) * scale, (oy + py * fit) * scale) for px, py in poly]
        for (ax, ay), (bx, by) in zip(pts, pts[1:] + pts[:1]):
            if ay != by:
                edges.append((ax, ay, bx, by))
    e = np.array(edges, dtype=np.float64)
    ax, ay, bx, by = e[:, 0], e[:, 1], e[:, 2], e[:, 3]
    up = ay < by
    y0 = np.minimum(ay, by)
    y1 = np.maximum(ay, by)
    wind = np.where(up, 1, -1)
    img = np.zeros((n, n), dtype=np.float32)
    xs = np.arange(n) + 0.5
    for row in range(n):
        yc = row + 0.5
        hit = (y0 <= yc) & (y1 > yc)
        if not hit.any():
            continue
        t = (yc - ay[hit]) / (by[hit] - ay[hit])
        cx = ax[hit] + t * (bx[hit] - ax[hit])
        w = wind[hit]
        order = np.argsort(cx)
        cx, w = cx[order], w[order]
        acc = np.cumsum(w)
        inside = np.zeros(n, dtype=bool)
        for k in range(len(cx) - 1):
            if acc[k] != 0:
                inside |= (xs >= cx[k]) & (xs < cx[k + 1])
        img[row] = inside
    return img.reshape(size, SS, size, SS).mean(axis=(1, 3))


def load(name):
    path = os.path.join(HERE, "svg", name.replace("/", "__") + ".svg")
    text = open(path, encoding="utf-8").read()
    polys = []
    for m in re.finditer(r"<path([^>]*)>", text):
        attrs = m.group(1)
        d = re.search(r'\sd="([^"]*)"', attrs)
        if not d or d.group(1).replace(" ", "") in ("M00h512v512H0z", "M0,0H512V512H0Z"):
            continue
        fill = re.search(r'fill="([^"]*)"', attrs)
        if fill and fill.group(1).lower() in ("#000", "#000000", "none"):
            continue
        polys.extend(parse_path(d.group(1)))
    return polys


def fitted(img, gun, room=1.0):
    """The drawing on its wide mask: a gun cropped and scaled, the rest as it is in the middle."""
    from PIL import Image
    out = np.zeros((SIZE, WIDE), dtype=np.float32)
    if gun:
        ys, xs = np.nonzero(img > 0.05)
        img = img[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
        h, w = img.shape
        scale = min((WIDE - 4) / w, (SIZE - 4) / h, math.sqrt(0.9 * room * SIZE * SIZE / (w * h)))
        size = (max(1, round(w * scale)), max(1, round(h * scale)))
        img = np.asarray(Image.fromarray(img.astype(np.float32)).resize(size, Image.LANCZOS)).clip(0, 1)
    h, w = img.shape
    y, x = (SIZE - h) // 2, (WIDE - w) // 2
    out[y:y + h, x:x + w] = img
    return out


def read_png(path, size=SIZE):
    from PIL import Image
    im = Image.open(path).convert("RGBA").resize((size, size), Image.LANCZOS)
    a = np.asarray(im, dtype=np.float32) / 255.0
    return a[:, :, 3] if a[:, :, 3].min() < 1.0 else a[:, :, :3].mean(axis=2)


def masks(game=None):
    """Each icon's name, file and picture; game: a folder of pictures drawn from the game's models, which replace SVGs."""
    out = []
    for label, name, *more in ICONS:
        gun = label in GUNS
        size = DRAWN if gun else SIZE
        png = os.path.join(HERE, "png", label + ".png")
        modelled = game and label in MODEL_FIRST and os.path.exists(os.path.join(game, label + ".png"))
        if os.path.exists(png) and not modelled:  # a drawn one wins: its alpha, or its brightness where it has none
            out.append((label, "png/" + label + ".png", fitted(read_png(png, size), gun, ROOMIER.get(label, 1.0))))
            continue
        png = os.path.join(game or HERE, label + ".png")
        if game and os.path.exists(png):
            img, name = read_png(png, size), "the game's model"
        else:
            img = raster(load(name), size, more[0] if more else 0)
        if len(more) > 1:  # the badge: half size, in the corner, cut clear of the icon under it
            half = SIZE // 2
            badge = raster(load(more[1]), half)
            corner = img[SIZE - half:, :half]
            grown = np.maximum.reduce([np.roll(np.roll(badge, dy, 0), dx, 1) for dy in (-2, 0, 2) for dx in (-2, 0, 2)])
            img[SIZE - half:, :half] = np.maximum(corner * (1 - grown), badge)
        out.append((label, name, fitted(img, gun, ROOMIER.get(label, 1.0))))
    return out


def packed(img):
    q = np.clip(np.round(img * 15), 0, 15).astype(np.uint8).flatten()
    return (q[0::2] << 4) | q[1::2]


def write_file(path, made):
    """For src/common/weapon_wheel.cpp: "NFWI", width, height and count, then each icon's name in 24 bytes and its mask."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".part", "wb") as f:
        f.write(b"NFWI" + struct.pack("<3I", WIDE, SIZE, len(made)))
        for label, _, img in made:
            f.write(label.encode().ljust(24, b"\0") + packed(img).tobytes())
    os.replace(path + ".part", path)
    print("wrote", os.path.normpath(path), len(made), "icons")


def write_header(made):
    lines = [
        "// Made by tools/wheel_icons/make_icons.py from game-icons.net (CC BY 3.0): do not edit",
        "#pragma once",
        "#include <cstdint>",
        "",
        "namespace wheel_icons {",
        "",
        f"constexpr int kWidth = {WIDE};  // each icon's; 4 bits a pixel, high nibble first, rows top down",
        f"constexpr int kHeight = {SIZE};",
        "",
        "enum Id : int {",
    ]
    for label, _, _ in made:
        lines.append(f"    k{label},")
    lines += ["    kCount", "};", "", "// as the file of the game's own icons names them", "inline constexpr const char* kNames[kCount] = {"]
    lines += [f'    "{label}",' for label, _, _ in made]
    lines += ["};", "", f"inline const uint8_t kMasks[kCount][{WIDE * SIZE // 2}] = {{"]
    for _, name, img in made:
        mask = packed(img)
        lines.append(f"    // {name}")
        lines.append("    {")
        for k in range(0, len(mask), 32):
            lines.append("        " + ",".join(f"0x{v:02X}" for v in mask[k:k + 32]) + ",")
        lines.append("    },")
    lines += ["};", "", "}  // namespace wheel_icons", ""]
    with open(OUT, "w", newline="\r\n", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print("wrote", os.path.normpath(OUT), len(made), "icons")


def write_sheet(path, made):
    from PIL import Image
    cols = 6
    rows = (len(made) + cols - 1) // cols
    sheet = Image.new("L", (cols * (WIDE + 8), rows * (SIZE + 8)), 40)
    for k, (_, _, img) in enumerate(made):
        tile = Image.fromarray((40 + img * 215).astype(np.uint8))
        sheet.paste(tile, ((k % cols) * (WIDE + 8) + 4, (k // cols) * (SIZE + 8) + 4))
    sheet.resize((sheet.width * 2, sheet.height * 2)).save(path)


def main():
    made = masks()
    write_header(made)
    if len(sys.argv) > 1:
        write_sheet(sys.argv[1], made)


if __name__ == "__main__":
    main()
