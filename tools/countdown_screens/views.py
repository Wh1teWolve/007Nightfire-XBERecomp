"""The four small pictures on the camera page: rooms of our own out of boxes and tubes, lit and toned as a security camera has
them. Nothing of the game is in them."""
import math

import moderngl
import numpy as np
from PIL import Image

VERTEX = """#version 330
uniform mat4 view; in vec3 p; in vec3 n; in vec2 m; out vec3 at; out vec3 facing; out vec2 made;
void main() { gl_Position = view * vec4(p, 1); at = p; facing = n; made = m; }"""
PIXEL = """#version 330
uniform vec3 eye; uniform vec4 lamps[8]; uniform int count; uniform float around, fog;
in vec3 at; in vec3 facing; in vec2 made; layout(location=0) out vec4 lit; layout(location=1) out vec4 shape;
void main() {
  vec3 n = normalize(facing), v = normalize(eye - at);
  if (dot(n, v) < 0) n = -n;
  float s = around * (.75 + .25 * n.y);
  for (int i = 0; i < count; i++) {
    vec3 d = lamps[i].xyz - at; float r = length(d); d /= r;
    float a = lamps[i].w / (1 + r * r);
    s += a * (max(dot(n, d), 0) * .9 + .1) + a * .5 * pow(max(dot(reflect(-d, n), v), 0), 24);
  }
  float z = length(eye - at);
  s = mix(s * made.x + made.y, .10, 1 - exp(-z * fog));
  lit = vec4(s, s, s, 1); shape = vec4(n, z);
}"""
SIZE = 456
TONES = np.array([[2, 9, 22], [7, 48, 96], [34, 112, 176], [122, 198, 240], [236, 250, 255]], float)


def unit(v): return v / (np.linalg.norm(v) + 1e-9)


class Room:
    """Quads and tubes, each so bright and with so much light of its own; lamps: a place and a strength each."""

    def __init__(s, fog=.012, around=.16):
        s.v, s.lamps, s.fog, s.around = [], [], fog, around

    def quad(s, a, b, c, d, al=.6, own=0):
        a, b, c, d = (np.array(x, float) for x in (a, b, c, d))
        n = unit(np.cross(b - a, c - a))
        for q in (a, b, c, a, c, d): s.v.append([*q, *n, al, own])

    def box(s, x0, y0, z0, x1, y1, z1, al=.6, own=0):
        for z in (z0, z1): s.quad((x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z), al, own)
        for x in (x0, x1): s.quad((x, y0, z0), (x, y0, z1), (x, y1, z1), (x, y1, z0), al, own)
        for y in (y1, y0): s.quad((x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1), al, own)

    def turned(s, c, axis, outline, al=.7, own=0, n=40):
        """outline: (how far along the axis, radius) one after another."""
        c, a = np.array(c, float), unit(np.array(axis, float))
        u = unit(np.cross(a, [0, 1, 0] if abs(a[1]) < .9 else [1, 0, 0]))
        t = np.linspace(0, 2 * math.pi, n + 1)
        d = np.cos(t)[:, None] * u + np.sin(t)[:, None] * np.cross(a, u)
        for (h0, r0), (h1, r1) in zip(outline, outline[1:]):
            for i in range(n):
                places = [c + a * h + d[k] * r for h, r, k in ((h0, r0, i), (h0, r0, i + 1), (h1, r1, i + 1), (h1, r1, i))]
                normals = [(d[k] * (h1 - h0) - a * (r1 - r0)) / (math.hypot(h1 - h0, r1 - r0) + 1e-9) for k in (i, i + 1, i + 1, i)]
                for k in (0, 1, 2, 0, 2, 3): s.v.append([*places[k], *normals[k], al, own])

    def rail(s, p, q, r=.03, al=.8, own=0):
        d = np.array(q, float) - np.array(p, float)
        s.turned(p, d, [(0, r), (np.linalg.norm(d), r)], al, own, 8)

    def guard(s, x, z, face=0, al=.35, armed=False):
        c, sn = math.cos(face), math.sin(face)
        at = lambda a, b: (x + a * c - b * sn, z + a * sn + b * c)
        for k in (-1, 1):
            p, q = at(k * .11, .10 * k), at(k * .09, 0)
            s.rail((p[0], 0, p[1]), (q[0], .86, q[1]), .085, al)
            p, q = at(k * .24, 0), at(k * .29, .12)
            s.rail((p[0], 1.42, p[1]), (q[0], .86, q[1]), .06, al)
            if armed:
                r = at(k * .12, .5)
                s.rail((q[0], 1.15, q[1]), (r[0], 1.22, r[1]), .05, al)
        s.turned((x, .82, z), (0, 1, 0), [(0, .15), (.25, .17), (.52, .22), (.62, .17), (.68, .07), (.72, .07)], al, 0, 16)
        s.turned((x, 1.50, z), (0, 1, 0), [(0, .02), (.04, .08), (.12, .115), (.20, .10), (.26, .05), (.28, .0)], al * 1.5, 0, 16)
        if armed:
            a, b = at(0, .42), at(0, .95)
            s.rail((a[0], 1.24, a[1]), (b[0], 1.24, b[1]), .035, .2)

    def hall(s, w, h, d, al=.45):
        for y, k in ((0, 1), (h, .5)): s.quad((-w, y, 0), (w, y, 0), (w, y, d), (-w, y, d), al * k)
        s.quad((-w, 0, d), (w, 0, d), (w, h, d), (-w, h, d), al * .8)
        for x in (-w, w): s.quad((x, 0, 0), (x, 0, d), (x, h, d), (x, h, 0), al * .8)

    def seen(s, eye, at, zoom):
        """How bright each pixel is, 0 to 1, its edges drawn out a little and its corners darker."""
        gl = moderngl.create_standalone_context()
        w = SIZE * 2
        program = gl.program(vertex_shader=VERTEX, fragment_shader=PIXEL)
        many = gl.framebuffer([gl.renderbuffer((w, w), 4, samples=4, dtype="f4") for _ in range(2)], gl.depth_renderbuffer((w, w), samples=4))
        one = gl.framebuffer([gl.renderbuffer((w, w), 4, dtype="f4") for _ in range(2)])
        eye = np.array(eye, float)
        ahead = unit(np.array(at, float) - eye)
        right = unit(np.cross(ahead, [0, 1, 0]))
        up, near, far = np.cross(right, ahead), .05, 300
        view = np.eye(4)
        view[:3, :3] = right, up, -ahead
        view[:3, 3] = -view[:3, :3] @ eye
        flat = np.array([[2 * zoom, 0, 0, 0], [0, 2 * zoom, 0, 0], [0, 0, -(far + near) / (far - near), -2 * far * near / (far - near)], [0, 0, -1, 0]])
        program["view"].write((flat @ view).T.astype("f4").tobytes())
        program["eye"].value, program["around"].value, program["fog"].value, program["count"].value = tuple(eye), s.around, s.fog, len(s.lamps)
        program["lamps"].write(np.array(s.lamps + [(0, 0, 0, 0)] * (8 - len(s.lamps)), "f4").tobytes())
        shapes = gl.vertex_array(program, [(gl.buffer(np.array(s.v, "f4").tobytes()), "3f 3f 2f", "p", "n", "m")])
        many.use()
        many.clear(.03, .03, .03, 1)
        gl.enable(gl.DEPTH_TEST)
        shapes.render()
        gl.copy_framebuffer(one, many)
        lit, shape = (np.frombuffer(one.read(components=4, attachment=i, dtype="f4"), "f4").reshape(w, w, 4)[::-1].astype(float) for i in (0, 1))
        gl.release()
        away = np.log(np.where(shape[..., 3] < .1, 60, shape[..., 3]))
        edges = sum(np.abs(np.roll(q, -1, ax) - np.roll(q, 1, ax)) * k for ax in (0, 1) for q, k in ((away, 4.05), *((shape[..., i], .55) for i in range(3))))
        edges = np.clip(edges - .25, 0, 1)
        corners = sum(np.clip((away - blur(away, r)) * 2.2, 0, .45) for r in (6, 20))
        a = 1 - np.exp(-lit[..., 0] * (1 - corners) * 1.55)
        a += edges * .20 * (1 - a) + edges * a * .15
        return a.reshape(SIZE, 2, SIZE, 2).mean((1, 3))


def blur(a, r):
    for _ in range(2):
        for ax in (0, 1):
            p = np.pad(a, [(r + 1, r) if i == ax else (0, 0) for i in (0, 1)], mode="edge").cumsum(ax)
            n = 2 * r + 1
            a = (np.take(p, range(n, p.shape[ax]), ax) - np.take(p, range(0, p.shape[ax] - n), ax)) / n
    return a


def toned(a, seed):
    """In the pages' blue, with the camera's own noise and lines."""
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE * 2 - 1
    a = np.clip(a * 1.05, 0, 1.2)
    a = a + blur(np.clip(a - .6, 0, 1), 9) * .8
    a = a * (1.06 - .38 * (x * x + y * y) / 1.3) + np.random.default_rng(seed).normal(0, .014, a.shape)
    a *= (1 - .09 * (np.arange(SIZE) // 2 % 3 == 0))[:, None]
    t = np.clip(a, 0, 1) * 4
    i = np.minimum(t.astype(int), 3)
    k = (t - i)[..., None]
    return Image.fromarray((TONES[i] * (1 - k) + TONES[i + 1] * k).clip(0, 255).astype(np.uint8))


def corridor():
    r = Room(fog=.03, around=.07)
    for y, al in ((0, .45), (3, .3)): r.quad((-1.7, y, -2), (1.7, y, -2), (1.7, y, 26), (-1.7, y, 26), al)
    for x in (-1.7, 1.7): r.quad((x, 0, -2), (x, 0, 26), (x, 3, 26), (x, 3, -2), .5)
    r.box(-1.7, 0, 26, 1.7, 3, 26.1, .4)
    r.box(-.7, 0, 25.9, .7, 2.3, 26, .7)
    r.box(-.25, 2.45, 25.85, .25, 2.65, 25.95, .2, 1.2)
    for z in range(0, 26, 4):
        for x in (-1.7, 1.42): r.box(x, 0, z, x + .28, 3, z + .4, .75)
        r.box(-1.7, 2.74, z, 1.7, 3, z + .4, .75)
        r.box(-.9, 2.95, z + 1.6, .9, 2.99, z + 2.8, .2, 1.25)
        for x in (-1.69, 1.64): r.box(x, .25, z + .6, x + .05, .33, z + 3.8, .3, .55)
    for x in (-.62, .62): r.box(x - .03, 0, -2, x + .03, .01, 26, .9, .18)
    r.lamps = [(0, 2.7, 2.2 + 4 * i, 5.5) for i in range(6)]
    r.guard(.5, 5.3, 2.9, .10, True)
    return r.seen((-1.0, 2.62, .7), (.25, 1.25, 6.2), .86)


def lift():
    r = Room(around=.10)
    r.hall(4, 3.4, 8, .5)
    r.box(-1.6, 0, 7.6, 1.6, 2.75, 7.99, .35)
    for x in (-1.35, .03): r.box(x, 0, 7.5, x + 1.32, 2.5, 7.62, .8)
    for x in (-1.05, .35): r.box(x, .4, 7.46, x + .7, 2.1, 7.5, .6)
    r.box(-.45, 2.86, 7.6, .45, 3.16, 7.99, .15)
    for x0, x1 in ((-.18, 0), (.08, .2)): r.box(x0, 2.93, 7.55, x1, 3.09, 7.6, .2, 1.6)
    r.box(1.9, 1.1, 7.9, 2.2, 1.6, 7.99, .8)
    r.box(1.98, 1.36, 7.86, 2.12, 1.5, 7.9, .2, 1.6)
    for x in (-4, 3.7):
        for z in (3, 6.4): r.box(x, 0, z, x + .3, 3.4, z + .4, .7)
    for i in range(12): r.box(-1.6 + i * .27, .005, 6.9, -1.47 + i * .27, .01, 7.3, .95, .2)
    r.box(-1, 3.32, 4.4, 1, 3.38, 4.8, .2, 1.3)
    r.lamps = [(0, 3.0, 4.6, 9), (0, 2.4, 6.9, 1.5)]
    r.guard(-2.7, 6.7, 3.14, .7)
    return r.seen((2.9, 3.05, .9), (-.4, 1.25, 7.6), .92)


def servers():
    r, rng = Room(around=.10), np.random.default_rng(4)
    r.hall(6, 3.6, 20, .5)
    for x in (-4.6, -1.5, 1.6, 4.7):
        for i in range(9):
            z = 1.2 + i * 1.9
            r.box(x - .55, 0, z, x + .55, 2.5, z + 1.8, .3)
            for q in (x - .56, x + .56):
                for k in range(9):
                    r.box(q - .01, .25 + k * .25, z + .12, q + .01, .29 + k * .25, z + 1.68, .6)
                    for m in range(5):
                        if rng.random() < .62:
                            at = z + .2 + m * .28
                            r.box(q - .02, .33 + k * .25, at, q + .02, .40 + k * .25, at + .13, .3, 1.5 if rng.random() < .4 else .6)
    for z in (3, 8, 13, 18):
        for x in (-3, 0, 3.2): r.box(x - .12, 3.5, z - 1.4, x + .12, 3.56, z + 1.4, .2, 1.3)
    r.lamps = [(0, 3.2, 3, 5), (0, 3.2, 8, 6), (0, 3.2, 13, 6), (-3, 3.2, 5, 5), (3.2, 3.2, 5, 5), (3.2, 3.2, 11, 5)]
    return r.seen((.1, 3.25, -.8), (.1, 1.0, 6.5), .74)


def gate():
    r, rng = Room(around=.10), np.random.default_rng(2)
    r.quad((-60, 0, -10), (60, 0, -10), (60, 0, 90), (-60, 0, 90), .4)
    xs = np.linspace(-190, 190, 110)
    ys = 13 * (.55 + .45 * np.sin(xs * .09 + 2)) + rng.uniform(0, 13 * .18, 110)
    for a, b, p, q in zip(xs, xs[1:], ys, ys[1:]): r.quad((a, 0, 70), (b, 0, 70), (b, q, 70), (a, p, 70), .25)
    for i in range(-8, 9):
        x = i * 2.4
        if abs(x) < 3: continue
        r.rail((x, 0, 14), (x, 3, 14), .06, .9)
        r.rail((x, 3, 14), (x, 3.4, 13.7), .04, .9)
    for a, b in ((-19.2, -4.8), (4.8, 19.2)):
        for y in (.3, 1.2, 2.1, 3.0): r.rail((a, y, 14), (b, y, 14), .022, .9)
        for i in range(60):
            x = a + (b - a) * i / 60
            r.rail((x, .1, 14), (min(x + 1.1, b), 3, 14), .009, .5)
    for x in (-4.4, 4.4):
        r.box(x - .35, 0, 13.5, x + .35, 3.6, 14.3, .75)
        r.box(x - .2, 3.6, 13.7, x + .2, 3.9, 14.1, .2, 1.6)
    r.rail((-4.1, 1.05, 13.4), (4.0, 1.05, 13.4), .09, .9, .1)
    for i in range(6): r.box(-3.6 + i * 1.3, .95, 13.28, -3.0 + i * 1.3, 1.15, 13.32, .1)
    r.box(5.6, 0, 10.4, 8.4, 2.6, 13, .6)
    r.box(5.4, 2.6, 10.2, 8.6, 2.8, 13.2, .7)
    r.box(5.58, 1.1, 10.9, 5.62, 2.1, 12.5, .2, 1.3)
    r.box(6, 1.1, 10.36, 8, 2.1, 10.4, .2, 1.1)
    for x in (-3.2, 3.2): r.quad((x - .06, .01, -5), (x + .06, .01, -5), (x + .06, .01, 60), (x - .06, .01, 60), .9, .12)
    r.guard(3.4, 11.4, 3, .6)
    for x in (-11, 12):
        r.rail((x, 0, 22), (x, 9, 22), .12, .7)
        r.box(x - .9, 9, 21.7, x + .9, 9.6, 22.2, .4)
        r.box(x - .8, 9.05, 21.6, x + .8, 9.5, 21.7, .2, 1.7)
    r.lamps = [(-14, 18, -6, 900), (-3.4, 4.6, 10.6, 14), (3.4, 4.6, 10.4, 14)]
    return r.seen((-6.5, 6.6, -1.5), (1.6, 1.0, 14), .80)
