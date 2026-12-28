"""Draws the pictures of Infection, One in the Chamber, Sharpshooter and Bomb Defusal for the mode menu, on dials like Gun Game's.

    python tools/mode_icon/make_round_icons.py [--preview FOLDER]

Writes src/game/infection_picture.h (a knife over a biohazard sign, on a green dial) and src/game/chamber_picture.h (the
golden gun with one round, on a gold dial), src/game/sharpshooter_picture.h (a scope's cross, on a blue one) and
src/game/bomb_picture.h (bomb.png, the fork's own bomb, on a red one). Every other shape is drawn here. make_sharpshooter.py puts two guns over that cross from your own game files.
"""
import argparse
import math
import os

import numpy as np
from PIL import Image, ImageDraw

import make_icon as gg

FINE, SIDE, MIDDLE = gg.FINE, gg.SIDE, gg.MIDDLE


def dial(dark_out, dark_in, light_in, glow, line, faint):
    """Gun Game's dial in other colours."""
    y, x = np.mgrid[:FINE, :FINE]
    r = np.hypot(x - MIDDLE, y - MIDDLE) / MIDDLE
    inside = np.clip((gg.DIAL - r) * 60, 0, 1)[..., None]
    img = gg.between(dark_out, (dark_out[0] // 4, dark_out[1] // 4, dark_out[2] // 4), np.clip(r / 1.4, 0, 1)) * (1 - inside)
    img += gg.between(light_in, dark_in, np.clip(r / gg.DIAL, 0, 1) ** 0.9) * inside
    ring = np.exp(-((r - gg.DIAL) / 0.07) ** 2) * 0.8 + np.exp(-((r - gg.DIAL) / 0.018) ** 2)
    img += ring[..., None] * np.array(glow) * 0.8
    edge = np.exp(-((r - gg.DIAL) / 0.012) ** 2)[..., None]
    img = img * (1 - edge) + np.array(line) * edge
    im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).convert("RGBA")
    rings = Image.new("RGBA", im.size)
    d = ImageDraw.Draw(rings)
    for part in (0.70, 0.52, 0.36):
        s = part * MIDDLE
        d.ellipse((MIDDLE - s, MIDDLE - s, MIDDLE + s, MIDDLE + s), outline=faint + (70,), width=4)
        for dx, dy in ((s, 0), (-s, 0), (0, s), (0, -s)):
            d.ellipse((MIDDLE + dx - 5, MIDDLE + dy - 5, MIDDLE + dx + 5, MIDDLE + dy + 5), fill=faint + (120,))
    im.alpha_composite(rings)
    return im


def biohazard(size=1000):
    """The sign: three crescents round a ring, cut by a smaller ring, in white on clear."""
    big = 4 * size
    m = Image.new("L", (big, big))
    d = ImageDraw.Draw(m)
    c = big / 2
    R, off, cut, cut_off = 0.27 * big, 0.17 * big, 0.205 * big, 0.235 * big
    for k in range(3):
        a = -math.pi / 2 + k * 2 * math.pi / 3
        x, y = c + off * math.cos(a), c + off * math.sin(a)
        d.ellipse((x - R, y - R, x + R, y + R), fill=255)
    for k in range(3):  # each crescent's hollow
        a = -math.pi / 2 + k * 2 * math.pi / 3
        x, y = c + cut_off * math.cos(a), c + cut_off * math.sin(a)
        d.ellipse((x - cut, y - cut, x + cut, y + cut), fill=0)
    ring, width, hub = 0.21 * big, 0.045 * big, 0.06 * big
    d.ellipse((c - ring - width, c - ring - width, c + ring + width, c + ring + width), outline=255, width=int(width * 2))
    d.ellipse((c - hub, c - hub, c + hub, c + hub), fill=0)
    for k in range(3):  # the gaps where the crescents meet the middle
        a = math.pi / 2 + k * 2 * math.pi / 3
        x, y = c + 0.12 * big * math.cos(a), c + 0.12 * big * math.sin(a)
        d.line((c, c, c + 0.2 * big * math.cos(a), c + 0.2 * big * math.sin(a)), fill=0, width=int(0.022 * big))
    m = m.resize((size, size), Image.LANCZOS)
    im = Image.new("RGBA", m.size, (230, 230, 230, 0))
    im.putalpha(m)
    return im


def knife(length=1000):
    """A combat knife, point to the right: blade, guard, grip, pommel."""
    big = 4
    w, h = length * big, length * big // 4
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    mid = h / 2
    blade = [(0.42 * w, mid - 0.30 * h), (0.80 * w, mid - 0.30 * h), (0.99 * w, mid - 0.02 * h), (0.86 * w, mid + 0.12 * h),
             (0.62 * w, mid + 0.30 * h), (0.42 * w, mid + 0.30 * h)]
    d.polygon(blade, fill=(235, 235, 235, 255))
    d.polygon([(0.44 * w, mid - 0.27 * h), (0.79 * w, mid - 0.27 * h), (0.93 * w, mid - 0.06 * h), (0.44 * w, mid - 0.06 * h)],
              fill=(255, 255, 255, 255))  # the bright edge
    d.rectangle((0.38 * w, mid - 0.48 * h, 0.43 * w, mid + 0.48 * h), fill=(200, 200, 200, 255))  # guard
    d.rounded_rectangle((0.08 * w, mid - 0.22 * h, 0.39 * w, mid + 0.22 * h), radius=0.08 * h, fill=(150, 150, 150, 255))
    for x in np.linspace(0.12, 0.34, 6):  # the grip's rings
        d.rectangle((x * w, mid - 0.22 * h, x * w + 0.012 * w, mid + 0.22 * h), fill=(110, 110, 110, 255))
    d.ellipse((0.02 * w, mid - 0.26 * h, 0.12 * w, mid + 0.26 * h), fill=(190, 190, 190, 255))  # pommel
    return im.resize((length, length // 4), Image.LANCZOS)


def bullet(high=1000):
    """One round standing: the case and its rim, the head round on top."""
    big = 4
    w, h = high * big * 3 // 10, high * big
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    case_top, rim = 0.42 * h, 0.06 * h
    d.rectangle((0.08 * w, case_top, 0.92 * w, h - rim), fill=(225, 225, 225, 255))
    d.rectangle((0.02 * w, h - rim, 0.98 * w, h), fill=(205, 205, 205, 255))
    d.rectangle((0.08 * w, h - rim - 0.03 * h, 0.92 * w, h - rim), fill=(170, 170, 170, 255))  # the groove
    d.rectangle((0.12 * w, case_top, 0.30 * w, h - rim - 0.04 * h), fill=(255, 255, 255, 255))  # light down its side
    head = [(0.08 * w, case_top)]
    for k in range(41):
        t = k / 40
        x = 0.08 * w + 0.84 * w * t
        head.append((x, case_top - 0.36 * h * math.sin(math.pi * t) ** 0.6))
    d.polygon(head, fill=(245, 245, 245, 255))
    d.line((0.08 * w, case_top, 0.92 * w, case_top), fill=(160, 160, 160, 255), width=int(0.012 * h))
    return im.resize((w // big, h // big), Image.LANCZOS)


def infection():
    im = dial((10, 26, 6), (10, 46, 8), (54, 120, 22), (130, 255, 70), (220, 255, 200), (200, 255, 170))
    sign = gg.toned(gg.sized(biohazard(), 560, 560), (8, 30, 2), (60, 130, 20))
    gg.put(im, sign, MIDDLE, MIDDLE, (150, 255, 80), 10, 0.9)
    blade = knife().rotate(38, expand=True, resample=Image.BICUBIC)
    blade = gg.toned(gg.sized(blade, 560, 560), (120, 130, 125), (255, 255, 255))
    gg.put(im, blade, MIDDLE + 6, MIDDLE + 4, (210, 255, 170), 22, 0.9)
    return im.convert("RGB")


def chamber():
    im = gg.dial()
    gun = gg.toned(gg.sized(gg.golden_gun(), 420, 290), (214, 128, 0), (255, 232, 120))
    gg.put(im, gun, MIDDLE - 10, MIDDLE + 120, (255, 214, 90), 26, 0.8)
    one = gg.toned(gg.sized(bullet(), 130, 290), (150, 80, 0), (255, 240, 150))
    gg.put(im, one, MIDDLE + 60, MIDDLE - 170, (255, 230, 120), 18, 1.0)
    return im.convert("RGB")


def sharpshooter():
    im = dial((4, 14, 30), (6, 26, 58), (22, 78, 140), (80, 180, 255), (215, 240, 255), (170, 215, 255))
    big = Image.new("RGBA", im.size)
    d = ImageDraw.Draw(big)
    white, r = (235, 246, 255, 255), 262
    d.ellipse((MIDDLE - r, MIDDLE - r, MIDDLE + r, MIDDLE + r), outline=white, width=24)
    for a in range(4):
        x, y = round(math.cos(a * math.pi / 2)), round(math.sin(a * math.pi / 2))
        d.line((MIDDLE + x * 110, MIDDLE + y * 110, MIDDLE + x * 345, MIDDLE + y * 345), fill=white, width=24)
    gg.put(im, big, MIDDLE, MIDDLE, (90, 190, 255), 10, 0.8)
    return im


def bomb():
    im = dial((26, 6, 4), (50, 10, 6), (132, 34, 18), (255, 90, 50), (255, 225, 205), (255, 180, 150))
    one = gg.sized(Image.open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "bomb.png")).convert("RGBA"), 700, 560)
    px = np.asarray(one).astype(float)
    px[..., :3] = np.clip(px[..., :3] * 1.75 + 14, 0, 255)  # it is a dark thing, and small there
    one = Image.fromarray(px.astype(np.uint8), "RGBA")
    gg.put(im, one, MIDDLE, MIDDLE, (255, 200, 150), 18, 0.8)
    return im.convert("RGB")


def write(im, name, file=None, by="make_round_icons.py"):
    px = np.asarray(im.resize((SIDE, SIDE), Image.LANCZOS)).astype(int).reshape(-1, 3)
    words = px[:, 0] << 16 | px[:, 1] << 8 | px[:, 2]
    lines = [f"// Made by tools/mode_icon/{by}: do not edit", "#pragma once", "#include <cstdint>", "",
             f"namespace {name}_picture {{", "", f"constexpr uint32_t kSide = {SIDE};",
             "inline constexpr uint32_t kColours[] = {  // red, green, blue, rows top down"]
    lines += ["    " + " ".join(f"0x{w:06X}," for w in words[k:k + 12]) for k in range(0, len(words), 12)]
    lines += ["};", "", f"}}  // namespace {name}_picture", ""]
    with open(os.path.join(gg.REPO, "src", "game", f"{file or name + '_picture'}.h"), "w", newline="\n", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", help="a folder for pictures of what was made, as the menu enlarges them")
    args = ap.parse_args()
    for name, draw in (("infection", infection), ("chamber", chamber), ("sharpshooter", sharpshooter), ("bomb", bomb)):
        picture = draw().convert("RGB")
        write(picture, name)
        if args.preview:
            small = picture.resize((SIDE, SIDE), Image.LANCZOS)
            small.resize((gg.SHOWN, gg.SHOWN), Image.BILINEAR).save(os.path.join(args.preview, f"{name}.png"))


if __name__ == "__main__":
    main()
