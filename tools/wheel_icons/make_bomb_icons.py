"""Bomb Defusal's own icons, drawn as plain shapes: the bomb and the vest, into
src/common/bomb_icons.h. The defuse kit has the Decryptor's of the wheel. The wheel and the buy menu have them.

    python tools/wheel_icons/make_bomb_icons.py [sheet.png]
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", "src", "common", "bomb_icons.h"))
W, H, K = 128, 64, 16  # a mask, and how many times larger it is drawn


class Pen:
    def __init__(self):
        self.im = Image.new("L", (W * K, H * K), 0)
        self.d = ImageDraw.Draw(self.im)

    def box(self, x0, y0, x1, y1, r=0, fill=255):
        self.d.rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], r * K, fill=fill)

    def poly(self, pts, fill=255):
        self.d.polygon([(x * K, y * K) for x, y in pts], fill=fill)

    def disc(self, x, y, r, fill=255):
        self.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=fill)

    def line(self, pts, wide, fill=255):
        self.d.line([(x * K, y * K) for x, y in pts], fill=fill, width=int(wide * K), joint="curve")
        for x, y in (pts[0], pts[-1]):
            self.disc(x, y, wide / 2, fill)


def curve(a, b, c, e, n=24):
    out = []
    for i in range(n + 1):
        t = i / n
        k = ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3)
        out.append(tuple(sum(w * p[j] for w, p in zip(k, (a, b, c, e))) for j in (0, 1)))
    return out


def bomb():
    p = Pen()
    # two charges side by side in their straps, the clock and its keys on top, the wires round to the end
    for y in (34, 47):
        p.box(18, y, 110, y + 12, 4)
        for x in (24, 104):
            p.box(x - 1, y, x, y + 12, 0, 0)
    for x in (32, 90):
        p.box(x - 1.2, 32, x + 7.2, 61, 0, 0)
        p.box(x, 32, x + 6, 61, 1.5)
    p.box(41, 5.5, 87, 41.5, 4, 0)
    p.box(42.5, 7, 85.5, 40, 3)
    p.box(47, 11, 81, 20, 1.5, 0)
    for x, w in ((50, 5), (57.5, 5), (67, 5), (74.5, 3)):
        p.box(x, 13.3, x + w, 17.7, .6)
    p.disc(64.7, 14.3, .8), p.disc(64.7, 16.9, .8)
    for r in range(3):
        for c in range(4):
            p.box(48 + c * 8.7, 23.5 + r * 5.2, 53.8 + c * 8.7, 27 + r * 5.2, .8, 0)
    for lift in (0, 5):
        p.line(curve((85, 14 + lift), (101, 8 + lift), (117 - lift, 14), (113 - lift, 34)), 1.8)
    return p.im


def vest():
    p = Pen()
    left = [(64, 17), (58, 15), (54.5, 4), (46, 4), (45, 16), (39.5, 25), (41, 60), (64, 60)]
    p.poly(left), p.poly([(128 - x, y) for x, y in left])
    p.box(63.3, 17, 64.7, 27, 0, 0)
    p.box(47, 27, 81, 28.2, 0, 0)
    for i in range(3):
        x = 45.5 + i * 12.8
        p.box(x - .9, 34, x + 11.4 + .9, 53.9, 2.4, 0)
        p.box(x, 35, x + 11.4, 53, 1.8)
        p.box(x, 40, x + 11.4, 41, 0, 0)
        p.box(x + 4.5, 38.6, x + 6.9, 43.4, .6)
    return p.im


def main():
    sheet = Image.new("L", (W * 4 * 2, H * 4))
    lines = ["// Made by tools/wheel_icons/make_bomb_icons.py: do not edit", "#pragma once", "#include <cstdint>", "",
             "namespace bomb_icons {", "", "enum Id : int { kBomb, kVest, kCount, kKit = kCount };  // the last with the wheel's Decryptor", "",
             "// as wheel_icons::kMasks: 128x64, 4 bits a pixel, high nibble first, rows top down",
             "inline constexpr uint8_t kMasks[kCount][4096] = {"]
    for i, draw in enumerate((bomb, vest)):
        img = draw().resize((W, H), Image.LANCZOS)
        sheet.paste(img.resize((W * 4, H * 4), Image.LANCZOS), (W * 4 * i, 0))
        q = np.clip(np.round(np.asarray(img) / 17), 0, 15).astype(np.uint8).flatten()
        packed = (q[0::2] << 4) | q[1::2]
        lines.append(f"    // {draw.__name__}")
        lines.append("    {")
        for k in range(0, len(packed), 32):
            lines.append("        " + ",".join(f"0x{v:02X}" for v in packed[k:k + 32]) + ",")
        lines.append("    },")
    lines += ["};", "", "}  // namespace bomb_icons", ""]
    with open(OUT, "w", newline="\r\n", encoding="utf-8") as f:
        f.write("\n".join(lines))
    if len(sys.argv) > 1:
        sheet.save(sys.argv[1])
    print("wrote", OUT)


if __name__ == "__main__":
    main()
