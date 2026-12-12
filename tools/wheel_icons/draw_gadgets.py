"""The gadgets drawn as plain shapes, white on transparent, into png/ where make_icons.py takes them over the SVGs.

    python tools/wheel_icons/draw_gadgets.py

Drawn at 2048 px in a 512 unit box, then shrunk. The watch is game-icons.net's (delapouite, CC BY 3.0) with a beam.
"""
import math
import os
import sys
from PIL import Image, ImageDraw

N = 2048
S = N / 512.0  # draw in a 512 box


def canvas():
    im = Image.new("L", (N, N), 0)
    return im, ImageDraw.Draw(im)


def P(pts):
    return [(x * S, y * S) for x, y in pts]


def ellipse(d, cx, cy, rx, ry=None, fill=255):
    ry = rx if ry is None else ry
    d.ellipse([(cx - rx) * S, (cy - ry) * S, (cx + rx) * S, (cy + ry) * S], fill=fill)


def rrect(d, x0, y0, x1, y1, r, fill=255):
    d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], radius=r * S, fill=fill)


def line(d, pts, w, fill=255):
    d.line(P(pts), fill=fill, width=int(w * S), joint="curve")
    for x, y in (pts[0], pts[-1]):
        ellipse(d, x, y, w / 2, fill=fill)


def poly(d, pts, fill=255):
    d.polygon(P(pts), fill=fill)


def rotated(pts, cx, cy, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return [(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c) for x, y in pts]


def bolt(d, x, y, k, fill=255):
    pts = [(30, 0), (8, 44), (26, 44), (12, 90), (52, 34), (32, 34), (50, 0)]
    poly(d, [(x + px * k, y + py * k) for px, py in pts], fill)


def stunner():
    im, d = canvas()
    # key fob at the bottom, blade pointing up; the shock beside it
    cx = 200
    rrect(d, cx - 85, 260, cx + 85, 490, 70)
    ellipse(d, cx, 445, 20, fill=0)  # ring hole
    ellipse(d, cx - 34, 320, 26, fill=0)  # buttons
    ellipse(d, cx + 34, 380, 26, fill=0)
    ellipse(d, cx - 34, 320, 14)
    ellipse(d, cx + 34, 380, 14)
    poly(d, [(cx - 24, 272), (cx - 24, 60), (cx, 30), (cx + 24, 60), (cx + 24, 272)])  # blade
    for y in (110, 160, 210):
        poly(d, [(cx + 24, y), (cx + 24, y + 22), (cx + 6, y + 11)], fill=0)  # teeth notches
    bolt(d, 300, 70, 2.6)
    return im


def grapple():
    im, d = canvas()
    # the phone it is hidden in
    rrect(d, 14, 20, 50, 130, 16)  # aerial
    rrect(d, 14, 80, 190, 492, 34)
    rrect(d, 40, 114, 164, 244, 12, fill=0)  # screen
    for row in range(3):
        for col in range(3):
            rrect(d, 40 + col * 46, 282 + row * 60, 72 + col * 46, 318 + row * 60, 8, fill=0)
    # the hook beside it, claws up
    cx, top, r, w = 358, 150, 46, 34
    line(d, [(cx, top - 10), (cx, 474)], 38)  # shank
    for sgn in (-1, 1):  # from the shank's head, up and out, then down to a barb
        pts = [(cx + sgn * r * (1 - math.cos(a)), top - r * 1.5 * math.sin(a)) for a in [i * math.pi / 20 for i in range(21)]]
        line(d, pts + [(pts[-1][0], top + 60)], w)
        x = pts[-1][0]
        poly(d, [(x - 36, top + 56), (x + 36, top + 56), (x, top + 136)])
    return im


def mine():
    im, d = canvas()
    # the remote mine from the front, its light, and the signal that sets it off
    cx, cy = 216, 300
    for k in range(8):  # what it grips by
        t = math.radians(22.5 + 45 * k)
        line(d, [(cx + 150 * math.cos(t), cy + 150 * math.sin(t)), (cx + 184 * math.cos(t), cy + 184 * math.sin(t))], 34)
    ellipse(d, cx, cy, 160)
    ellipse(d, cx, cy, 112, fill=0)
    ellipse(d, cx, cy, 92)
    ellipse(d, cx, cy, 44, fill=0)
    ellipse(d, cx, cy, 24)
    for r in (70, 130):
        d.arc([(370 - r) * S, (146 - r) * S, (370 + r) * S, (146 + r) * S], 272, 358, fill=255, width=int(30 * S))
    ellipse(d, 376, 140, 22)
    return im


def suitcase():
    im, d = canvas()
    # the Ronin: a case, its gun up
    rrect(d, 70, 270, 442, 480, 28)
    rrect(d, 70, 356, 442, 368, 0, fill=0)  # where it opens
    for x in (150, 330):
        rrect(d, x, 340, x + 32, 386, 6)
        rrect(d, x + 8, 350, x + 24, 376, 4, fill=0)  # catches
    rrect(d, 200, 180, 250, 280, 8)  # post
    rrect(d, 130, 90, 300, 200, 30)  # gun
    for y in (104, 152):
        rrect(d, 280, y, 460, y + 34, 8)  # its two barrels
    return im


def shaver():
    im, d = canvas()
    poly(d, [(150, 480), (118, 250), (150, 190), (290, 190), (322, 250), (290, 480)])  # body
    rrect(d, 110, 100, 330, 180, 40)  # foil head
    for x in range(140, 310, 30):
        rrect(d, x, 118, x + 12, 162, 6, fill=0)  # foil slits
    rrect(d, 195, 280, 245, 380, 20, fill=0)  # switch
    rrect(d, 207, 300, 233, 340, 10)
    cx, cy = 412, 120  # the flash it really is
    star = []
    for i in range(16):
        r = 100 if i % 2 == 0 else 40
        a = i * math.pi / 8
        star.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    poly(d, star)
    return im


def decryptor():
    im, d = canvas()
    rrect(d, 120, 40, 392, 472, 40)
    rrect(d, 150, 74, 362, 210, 16, fill=0)  # screen
    for i, x in enumerate((180, 228, 276, 324)):  # code being found
        if i < 3:
            ellipse(d, x + 8, 142, 16)
        else:
            rrect(d, x - 6, 158, x + 22, 168, 4)
    for r in range(3):
        for c in range(3):
            rrect(d, 160 + c * 70, 240 + r * 70, 212 + c * 70, 288 + r * 70, 12, fill=0)
    return im


def qworm():
    im, d = canvas()
    ellipse(d, 256, 256, 220)
    ellipse(d, 256, 256, 56, fill=0)
    ellipse(d, 256, 256, 36)
    ellipse(d, 256, 256, 16, fill=0)
    # the worm crawling over the disc, cut out
    pts = [(70 + 360 * t, 380 + 34 * math.sin(t * math.pi * 4)) for t in [i / 60 for i in range(61)]]
    line(d, pts, 60, fill=0)
    line(d, pts[2:-6], 34)
    ellipse(d, pts[-6][0] + 4, pts[-6][1], 28)  # head
    ellipse(d, pts[-6][0] + 10, pts[-6][1] - 6, 6, fill=0)
    return im


def qpen():
    im, d = canvas()
    y = 330
    rrect(d, 16, y - 26, 330, y + 26, 24)  # barrel
    poly(d, [(326, y - 26), (400, y - 6), (400, y + 6), (326, y + 26)])  # tip
    rrect(d, 46, y - 46, 200, y - 30, 8)  # clip
    rrect(d, 46, y - 46, 62, y - 20, 6)
    rrect(d, 190, y - 26, 200, y + 26, 0, fill=0)  # cap line
    dy = 190  # the dart it fires, flying right
    poly(d, [(330, dy - 10), (450, dy - 5), (500, dy), (450, dy + 5), (330, dy + 10)])
    poly(d, [(290, dy - 40), (346, dy - 8), (346, dy + 8), (290, dy + 40), (310, dy)])
    for k, x0 in enumerate((150, 110, 170)):
        yy = dy + (k - 1) * 38
        rrect(d, x0, yy - 6, x0 + 100 - k * 10, yy + 6, 6)
    return im


def qspecs():
    im, d = canvas()
    y = 280
    for sgn in (-1, 1):
        cx = 256 + sgn * 112
        lens = [(cx - 96, y - 62), (cx + 96, y - 62), (cx + 86, y + 30), (cx + 40, y + 76), (cx - 40, y + 76), (cx - 86, y + 30)]
        poly(d, lens)
        d.line(P(lens + [lens[0]]), fill=255, width=int(16 * S), joint="curve")
        for k, off in enumerate((-40, 6)):  # glints across the lens
            w = 22 if k == 0 else 12
            poly(d, rotated([(cx + off - w, y - 70), (cx + off + w, y - 70), (cx + off + w, y + 84), (cx + off - w, y + 84)], cx, y, 32), fill=0)
        poly(d, lens, fill=None) if False else None
    for sgn in (-1, 1):  # re-close the lens rims after the glint cuts
        cx = 256 + sgn * 112
        lens = [(cx - 96, y - 62), (cx + 96, y - 62), (cx + 86, y + 30), (cx + 40, y + 76), (cx - 40, y + 76), (cx - 86, y + 30)]
        d.line(P(lens + [lens[0]]), fill=255, width=int(18 * S), joint="curve")
    rrect(d, 30, y - 80, 482, y - 46, 14)  # brow bar
    line(d, [(36, y - 64), (6, y - 30)], 22)  # temples
    line(d, [(476, y - 64), (506, y - 30)], 22)
    return im


def open_hand():
    im, d = canvas()
    # a raised hand, fingers together and tipped to the left, thumb out to the right; solid, with straight edges
    cx, cy, tilt = 290, 270, -38

    def part(pts, fill=255):
        poly(d, rotated(pts, cx, cy, tilt), fill)

    part([(150, 250), (362, 250), (372, 400), (330, 470), (196, 470), (150, 400)])  # palm
    for x0, top in ((150, 120), (204, 70), (258, 80), (312, 130)):  # fingers, side by side
        w = 50
        part([(x0, 262), (x0, top + 14), (x0 + 10, top), (x0 + w - 10, top), (x0 + w, top + 14), (x0 + w, 262)])
    for x in (202, 256, 310):  # the seams between them
        part([(x - 3, 250), (x - 3, 120), (x + 3, 120), (x + 3, 250)], fill=0)
    part([(345, 340), (398, 270), (416, 262), (432, 272), (432, 292), (382, 410), (345, 440)])  # thumb
    return im

def finish(im, size=256):
    a = im.resize((size, size), Image.LANCZOS)
    w = Image.new("L", (size, size), 255)
    return Image.merge("RGBA", (w, w, w, a))


def watch_laser():
    import make_icons
    import numpy as np
    a = make_icons.raster(make_icons.load("delapouite/watch"), int(N * 0.62))
    im = Image.new("L", (N, N), 0)
    w = Image.fromarray((a * 255).astype("uint8"))
    im.paste(w, (0, int(N * 0.19)))
    d = ImageDraw.Draw(im)
    y = 256 + 2
    poly(d, [(306, y - 13), (462, y - 6), (462, y + 6), (306, y + 13)])  # the beam out of the crown
    cx = 448
    star = []
    for i in range(12):
        r = 58 if i % 2 == 0 else 20
        a2 = i * math.pi / 6
        star.append((cx + r * math.cos(a2), y + r * math.sin(a2)))
    poly(d, star)
    return im


sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

GADGETS = {"Melee": open_hand, "Mine": mine, "Suitcase": suitcase, "Watch": watch_laser, "CarKey": stunner, "Grapple": grapple, "Shaver": shaver, "Card": decryptor, "Worm": qworm, "Pen": qpen,
           "Specs": qspecs}

if __name__ == "__main__":
    import os
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "png")
    os.makedirs(out, exist_ok=True)
    for k, f in GADGETS.items():
        finish(f()).save(f"{out}/{k}.png")
