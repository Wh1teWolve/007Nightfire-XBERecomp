"""Cracks in a screen's glass, drawn here: four of them, two by two in a picture. Each is two pictures, the light its edges catch, which
is added to the screen, and what it takes away: the hole, the glass in splinters round it and a shadow along the edges."""
import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

FINE = 2        # drawn so many times as large


def way(rng, x, y, a, length, step):
    """A crack's course: straight for a while, then a little aside."""
    out, turn = [(x, y)], 0
    while length > 0:
        s = min(step * rng.uniform(.5, 1.6), length)
        turn = .5 * turn + rng.normal(0, .07)
        a += turn if rng.random() < .8 else rng.normal(0, .22)
        x, y, length = x + s * math.cos(a), y + s * math.sin(a), length - s
        out.append((x, y))
    return out


def crack(seed, side):
    rng = np.random.default_rng(seed)
    n = side * FINE
    light, dark = Image.new("L", (n, n)), Image.new("L", (n, n))
    on, off = ImageDraw.Draw(light), ImageDraw.Draw(dark)
    px = lambda p: (p[0] * n, p[1] * n)

    def draw(points, wide, bright, to=.35):
        k = len(points)
        for i, (p, q) in enumerate(zip(points, points[1:])):
            t = i / max(k - 1, 1)
            b = bright * (1 - (1 - to) * t) * rng.uniform(.45, 1.1)
            w = max(1, round(wide * (1 - .6 * t) * FINE))
            off.line([(v + w * .8 + .7) for v in px(p)] + [(v + w * .8 + .7) for v in px(q)], fill=int(150 * (1 - .5 * t)), width=w + 1)
            on.line([*px(p), *px(q)], fill=int(min(b, 1) * 255), width=w)

    # the long ones, all round but not evenly, some that split
    count = int(rng.integers(8, 12))
    angles = np.sort((np.arange(count) + rng.uniform(-.38, .38, count)) / count * 2 * math.pi + rng.uniform(0, 6))
    spokes = []
    for a in angles:
        long = rng.uniform(.30, .60) if rng.random() < .62 else rng.uniform(.10, .24)
        line = way(rng, .5, .5, a, long, .035)
        spokes.append(line)
        if long > .28 and rng.random() < .6:
            at = int(len(line) * rng.uniform(.3, .6))
            p, q = line[at - 1], line[at]
            b = math.atan2(q[1] - p[1], q[0] - p[0]) + rng.choice([-1, 1]) * rng.uniform(.25, .6)
            draw(way(rng, *q, b, long * rng.uniform(.25, .5), .03), 1.1, .55, .15)
    # the splinters between them, near the hole: some clouded, some dark
    reach = lambda line, r: next((p for p in line if math.dist(p, (.5, .5)) >= r), line[-1])
    rings = [0, rng.uniform(.022, .03), rng.uniform(.05, .07), rng.uniform(.10, .15)]
    cloud, shade = Image.new("L", (n, n)), Image.new("L", (n, n))
    haze, gloom = ImageDraw.Draw(cloud), ImageDraw.Draw(shade)
    for i, line in enumerate(spokes):
        near = spokes[(i + 1) % count]
        gap = (angles[(i + 1) % count] - angles[i]) % (2 * math.pi)
        if gap > 1.5: continue
        for k in range(1, 4):
            if rng.random() > (1, .97, .75, .42)[k]: continue
            jog = rng.uniform(.8, 1.2, 2)
            a, b = reach(line, rings[k] * jog[0]), reach(near, rings[k] * jog[1])
            c, d = reach(line, rings[k - 1]), reach(near, rings[k - 1])
            cell = [px(p) for p in (a, b, d, c)]
            haze.polygon(cell, fill=int(rng.uniform(0, (0, 80, 44, 22)[k])))
            gloom.polygon(cell, fill=int(rng.uniform(.1, 1) * (0, 185, 88, 48)[k]))
            m = (a[0] + b[0]) / 2 + rng.normal(0, .003), (a[1] + b[1]) / 2 + rng.normal(0, .003)
            draw([a, m, b], 1.2 if k < 3 else .9, (0, .85, .6, .4)[k], .9)
    for line in spokes: draw(line, 1.7, .95, .12)
    # crushed glass about the hole
    for _ in range(46):
        a, r = rng.uniform(0, 2 * math.pi), abs(rng.normal(0, .016)) + .006
        p = .5 + r * math.cos(a), .5 + r * math.sin(a)
        draw(way(rng, *p, a + rng.normal(0, .8), rng.uniform(.004, .016), .006), 1, rng.uniform(.3, 1), .6)
    hole = [px((.5 + r * math.cos(a), .5 + r * math.sin(a))) for a, r in zip(np.linspace(0, 2 * math.pi, 11, endpoint=False), rng.uniform(.0055, .0095, 11))]
    y, x = np.mgrid[0:n, 0:n] / n - .5
    far = np.hypot(x, y)
    dim = np.asarray(shade.filter(ImageFilter.GaussianBlur(.6 * FINE))).astype(float)
    off.polygon(hole, fill=255)
    on.polygon(hole, fill=0)
    taken = np.maximum(np.asarray(dark.filter(ImageFilter.GaussianBlur(.5 * FINE))).astype(float), dim) + 110 * np.exp(-(far / .028) ** 2)
    given = np.asarray(light.filter(ImageFilter.GaussianBlur(.35 * FINE))).astype(float)
    given += .22 * np.asarray(light.filter(ImageFilter.GaussianBlur(2.5 * FINE))).astype(float) + np.asarray(cloud).astype(float) * (given < 8)
    edge = np.clip((.495 - np.maximum(abs(x), abs(y))) / .05, 0, 1)
    down = lambda v: Image.fromarray((v * edge).clip(0, 255).astype(np.uint8)).resize((side, side), Image.LANCZOS)
    return down(given), down(taken)


def pictures(side=2048):
    """The light and what is taken away, white and black."""
    light, dark = Image.new("L", (side, side)), Image.new("L", (side, side))
    for i, seed in enumerate((3, 11, 26, 42)):
        given, taken = crack(seed, side // 2)
        at = i % 2 * side // 2, i // 2 * side // 2
        light.paste(given, at), dark.paste(taken, at)
    return light, dark.resize((side // 2, side // 2), Image.LANCZOS)


def dead(side=128):
    """A screen with nothing on it any more: nearly black, with a little of the room on the glass."""
    y, x = np.mgrid[0:side, 0:side] / side
    sheen = np.exp(-((x + .55 * y - .52) / .16) ** 2) * .5 + np.exp(-((x + .55 * y - .92) / .05) ** 2) * .25
    a = 13 + 12 * (1 - y) + 15 * sheen
    return Image.fromarray((a[..., None] * np.array([.62, .82, 1.])).clip(0, 255).astype(np.uint8))
