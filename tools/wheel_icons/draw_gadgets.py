"""The gadgets drawn as plain shapes, white on transparent, into png/ where make_icons.py takes them over the SVGs.

    python tools/wheel_icons/draw_gadgets.py

Drawn at 2048 px in a 512 unit box, then shrunk.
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


# the remote mine as the hand holds it: a ball, its light in a ring at the top, a grooved band round its middle. In the
# 512 box: where it is, its radius, and the way its light looks (right, up, to the viewer)
MINE_AT, MINE_R = (192, 320), 186
MINE_LIGHT = (0.545, 0.545, 0.637)
MINE_LAMP = 0.27  # the light's radius, of the ball's


def mine_ball(size):
    """For each pixel of the box, how far up the ball's axis it is (1 at the light) and how far out from the axis."""
    import numpy as np
    k = 512 / size
    x = ((np.arange(size) + 0.5) * k - MINE_AT[0])[None, :] / MINE_R
    y = (MINE_AT[1] - (np.arange(size) + 0.5) * k)[:, None] / MINE_R
    z = np.sqrt(np.clip(1 - x * x - y * y, 0, 1))
    up = x * MINE_LIGHT[0] + y * MINE_LIGHT[1] + z * MINE_LIGHT[2]
    up = np.where(x * x + y * y < 1, up, 0)  # nothing of it past its edge
    return up, np.sqrt(np.clip(1 - up * up, 0, 1))


def mine_marks(size):
    """What is cut out of the ball, as a mask: the ring round its light and the two grooves of its band, all a little
    wider than the model's, or they close up at the wheel's size."""
    up, out = mine_ball(size)
    ring = (up > 0) & (out > MINE_LAMP) & (out < 0.43)
    band = (abs(up) > 0.075) & (abs(up) < 0.205)
    return Image.fromarray(((ring | band) * 255).astype("uint8"))


def mine_light(size):
    up, out = mine_ball(size)
    return Image.fromarray((((up > 0) & (out <= MINE_LAMP)) * 255).astype("uint8"))


def mine_signal(d):
    """The signal that sets it off, going out from its light."""
    x, y = MINE_AT[0] + MINE_LIGHT[0] * MINE_R, MINE_AT[1] - MINE_LIGHT[1] * MINE_R
    for r in (110, 151, 192):
        d.arc([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], 278, 352, fill=255, width=int(23 * S))


def mine():
    im, d = canvas()
    ellipse(d, *MINE_AT, MINE_R)
    im.paste(0, (0, 0), mine_marks(N))
    mine_signal(d)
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
    im,d=canvas()
    # our decryptor: contacts on its head, shoulders, code on the screen, keys, its cord
    for i in range(5): rrect(d,176+i*28,8,190+i*28,60,4)
    rrect(d,164,48,316,100,12)
    poly(d,[(128,84),(352,84),(378,110),(378,196),(362,212),(362,474),(334,502),(146,502),(118,474),(118,212),(102,196),(102,110)])
    rrect(d,138,120,342,262,12,fill=0)
    for r,row in enumerate(((44,24,60),(76,52),(24,44,34))):
        x=158
        for w in row: rrect(d,x,142+r*38,x+w,162+r*38,5); x+=w+18
    for r in range(3):
        for c in range(4): rrect(d,146+c*50,300+r*56,184+c*50,340+r*56,8,fill=0)
    # cord
    p=[(376,150),(404,150)]+[(404+13*math.sin(i*math.pi/2),162+i*9) for i in range(25)]+[(404,390),(362,390)]
    line(d,p,13)
    return im


def phone():
    im,d=canvas()
    # open: the lid with its aerial, the hinge, the keys below; what it shows is left standing in the open screen
    rrect(d,322,8,350,90,14)
    rrect(d,150,48,362,262,30); rrect(d,176,74,336,234,12,fill=0)
    for i,h in enumerate((26,48,72,98)): rrect(d,200+i*30,212-h,218+i*30,212,4)
    rrect(d,136,272,376,300,14)
    poly(d,[(150,310),(362,310),(362,474),(332,504),(180,504),(150,474)])
    for r in range(3):
        for c in range(3): rrect(d,176+c*58,334+r*52,220+c*58,368+r*52,8,fill=0)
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


def star(d,cx,cy,r0,r1,n=8,turn=0):
    poly(d,[(cx+(r0 if i%2==0 else r1)*math.cos(turn+i*math.pi/n),cy+(r0 if i%2==0 else r1)*math.sin(turn+i*math.pi/n)) for i in range(2*n)])


def watch_laser():
    im,d=canvas(); cx,cy=166,256
    # a heavier watch: strap links, toothed ring, hands, the beam from its crown
    for s in(-1,1):
        Y=lambda pts:[(cx+x,cy+s*y) for x,y in pts]
        poly(d,Y([(-84,110),(84,110),(74,168),(-74,168)]))
        poly(d,Y([(-72,178),(72,178),(64,212),(-64,212)])); poly(d,Y([(-62,222),(62,222),(56,246),(-56,246)]))
    ellipse(d,cx,cy,160,fill=0); ellipse(d,cx,cy,150)
    ellipse(d,cx,cy,112,fill=0)
    def bar(a,r0,r1,w,w1=None):
        w1=w if w1 is None else w1; u=(math.cos(a),math.sin(a)); n=(-u[1],u[0])
        poly(d,[(cx+u[0]*r+n[0]*k,cy+u[1]*r+n[1]*k) for r,k in((r0,-w/2),(r1,-w1/2),(r1,w1/2),(r0,w/2))])
    for k in range(12): bar(k*math.pi/6,74 if k%3==0 else 86,102,16 if k%3==0 else 9)
    bar(math.radians(222),-18,62,22,16); bar(math.radians(-72),-22,80,14,10); ellipse(d,cx,cy,14)
    rrect(d,cx+146,cy-26,cx+176,cy+26,8)
    poly(d,[(cx+184,cy-13),(cx+262,cy-7),(cx+262,cy+7),(cx+184,cy+13)])
    star(d,446,cy,64,20,8)
    return im


def grapple_gun():
    im,d=canvas()
    # our grapple gun from the side, as plain shapes: hook, barrel, body, sight, reel, grip
    y=232
    # the hook: two claws in one curve, their points swept back, and a short tip
    poly(d,[(14,y),(52,y-20),(52,y+20)]); rrect(d,48,y-9,140,y+9,0)
    outer=[(52+74*(1-math.cos(math.radians(a))),y+92*math.sin(math.radians(a))) for a in range(-90,91,3)]
    inner=[(78+48*(1-math.cos(math.radians(a))),y+92*math.sin(math.radians(a))) for a in range(90,-91,-3)]
    poly(d,outer+inner)
    rrect(d,84,y-11,140,y+11,4)
    rrect(d,132,y-30,178,y+30,8)                                                          # muzzle
    rrect(d,186,y-21,262,y+21,4)                                                          # barrel
    poly(d,[(270,y-38),(424,y-38),(424,y+44),(258,y+44),(258,y-26)])                      # body
    rrect(d,196,y+30,250,y+44,4)                                                          # rail under
    rrect(d,292,y-60,316,y-34,2); rrect(d,364,y-60,388,y-34,2)                            # sight's rings
    poly(d,[(244,y-112),(280,y-104),(396,y-104),(422,y-114),(440,y-114),(440,y-56),(422,y-56),(396,y-66),(280,y-66),(244,y-58)])
    poly(d,[(330,y+40),(402,y+40),(432,y+196),(424,y+206),(362,y+206),(352,y+196)])       # grip
    line(d,[(330,y+52),(282,y+58),(276,y+92),(298,y+112),(342,y+112)],13)                 # trigger guard
    poly(d,[(304,y+44),(318,y+44),(314,y+74),(304,y+88),(298,y+84),(304,y+70)])
    c=(424,y+6)                                                                           # reel
    ellipse(d,*c,88,fill=0); ellipse(d,*c,78); ellipse(d,*c,58,fill=0); ellipse(d,*c,48)
    for k in range(5):
        a=-math.pi/2+k*2*math.pi/5; ellipse(d,c[0]+29*math.cos(a),c[1]+29*math.sin(a),10.5,fill=0)
    return im


def camera():
    im,d=canvas()
    # a spy's camera, slim and pulled open, a shutter's blades in its lens
    y0,y1=164,374
    poly(d,[(34,y0),(302,y0),(302,y1),(34,y1),(16,y1-18),(16,y0+18)])
    rrect(d,314,y0+8,358,y1-8,0)
    poly(d,[(370,y0),(478,y0),(496,y0+18),(496,y1-18),(478,y1),(370,y1)])
    poly(d,[(398,y0+42),(462,y0+42),(462,y0+72),(398,y0+72)],fill=0)
    poly(d,[(66,128),(152,128),(152,152),(66,152)]); poly(d,[(206,118),(278,118),(278,152),(206,152)])
    cx,cy=159,269
    ellipse(d,cx,cy,92,fill=0); ellipse(d,cx,cy,78)
    r=32; at=lambda k:(cx+r*math.cos(k*math.pi/3),cy+r*math.sin(k*math.pi/3))
    for k in range(6):
        p,q=at(k),at(k+1); u=(p[0]-q[0],p[1]-q[1]); L=math.hypot(*u)
        t=(-(u[0]*(p[0]-cx)+u[1]*(p[1]-cy))/L+math.sqrt(84**2-r*r*3/4))
        d.line(P([q,(p[0]+u[0]/L*t,p[1]+u[1]/L*t)]),fill=0,width=int(9*S))
    poly(d,[at(k) for k in range(6)],fill=0)
    return im


sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

GADGETS = {"Melee": open_hand, "Mine": mine, "Suitcase": suitcase, "Watch": watch_laser, "CarKey": stunner, "Grapple": grapple, "GrappleGun": grapple_gun, "Camera": camera, "Shaver": shaver, "Card": decryptor, "Phone": phone, "Worm": qworm, "Pen": qpen,
           "Specs": qspecs}

if __name__ == "__main__":
    import os
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "png")
    os.makedirs(out, exist_ok=True)
    for k, f in GADGETS.items():
        finish(f()).save(f"{out}/{k}.png")
