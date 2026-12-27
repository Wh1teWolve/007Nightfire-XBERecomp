"""Puts the room's light in the corners' colours: what the level gives the game's own model at that place and turned that way,
the screens' and lamps' light near them, and the shade that the new parts throw on each other. The game does no more than
texture x colour x 2 with it, so what these pictures show is what it would show."""
import math
import numpy as np
import moderngl
import plans
from plans import MEANS

def source(names, only=None, box=None, gap=0.12, inside=None):
    """Places on the game's own models with their light, as our metal has to have it."""
    out = []
    for nm in names:
        me = plans.M[nm]
        for tx, fl, tri in me.groups:
            n = plans.T[tx][1]
            if fl & 65535 not in (480,) and fl != 8061408 or n not in MEANS or n.startswith(('GENERIC_scr',
                    'GENERIC_mack')) or (only and n not in only):
                continue
            k = MEANS[n].mean() / 124 if n not in ('LIGHTbluestrip',) else 1.15
            for t in tri:
                p, c = (me.P[t], me.C[t, :3])
                mid = p.mean(0)
                if box is not None and ((p.max(0) < box[0]).any() or (p.min(0) > box[1]).any()):
                    continue
                f = np.cross(p[1] - p[0], p[2] - p[0])
                a = np.linalg.norm(f) / 2
                if a < 1e-06:
                    continue
                m = me.N[t].mean(0)
                f = f / (2 * a)
                f = f if f @ m > 0 else -f
                g = min(12, max(1, int(math.ceil(math.sqrt(2 * a) / gap))))
                for i in range(g):
                    for j in range(g - i):
                        u, v = ((i + 0.33) / g, (j + 0.33) / g)
                        w = np.array([1 - u - v, u, v])
                        out.append(np.r_[w @ p, f, w @ c * k])
    return np.array(out)

def light(p, n, src, reach=0.22):
    out = np.zeros((len(p), 3))
    for i in range(0, len(p), 1500):
        q, m = (p[i:i + 1500], n[i:i + 1500])
        d = ((q[:, None] - src[None, :, :3]) ** 2).sum(-1)
        f = np.clip(m @ src[:, 3:6].T, 0, 1) ** 2 + 0.004
        d0 = d.min(1, keepdims=True)
        w = np.exp(-(d - d0) / (2 * reach ** 2)) * f
        out[i:i + 1500] = w @ src[:, 6:] / (w.sum(1, keepdims=True) + 1e-12)
    return out

def split(a, most):
    """Long edges halved, the same on both sides of each, so that nothing gapes."""
    p, n, uv, t, f = a
    go = True
    while go:
        e = np.stack([np.linalg.norm(p[:, (i + 1) % 3] - p[:, i], axis=1) for i in range(3)], 1)
        k = e.argmax(1)
        ar = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
        long = (e.max(1) > most) & (ar / e.max(1) > 0.07)
        go = long.any()
        if not go:
            break
        r = np.arange(len(p))
        i, j, l = (k, (k + 1) % 3, (k + 2) % 3)
        new = []
        for x in (p, n, uv, t, f):
            m = (x[r, i] + x[r, j]) / 2
            A = np.stack([x[r, i], m, x[r, l]], 1)[long]
            B = np.stack([m, x[r, j], x[r, l]], 1)[long]
            new.append(np.concatenate([x[~long], A, B]))
        p, n, uv, t, f = new
    return (p, n, uv, t, f)

class Shade:
    """How much of the half sphere over a place other new parts leave open, by pictures of depth from all round."""

    def __init__(s):
        s.c = moderngl.create_standalone_context()
        s.pr = s.c.program(vertex_shader='#version 330\nuniform mat4 m; in vec3 p; void main(){gl_Position=m*vec4(p,1);}',
                fragment_shader='#version 330\nvoid main(){}')
        s.S = 2048
        s.t = s.c.depth_texture((s.S, s.S))
        s.f = s.c.framebuffer(depth_attachment=s.t)

    def __call__(s, tri, p, n, count=110):
        lo, hi = (tri.reshape(-1, 3).min(0), tri.reshape(-1, 3).max(0))
        c, r = ((lo + hi) / 2, np.linalg.norm(hi - lo) / 2 + 0.05)
        vb = s.c.buffer(((tri - c) / r).astype('f4').tobytes())
        va = s.c.vertex_array(s.pr, [(vb, '3f', 'p')])
        got = np.zeros(len(p))
        al = np.zeros(len(p))
        q = (p - c) / r
        for i in range(count):
            y = 1 - 2 * (i + 0.5) / count
            a = i * 2.399963
            d = np.array([math.sqrt(1 - y * y) * math.cos(a), y, math.sqrt(1 - y * y) * math.sin(a)])
            h = np.array([0, 1, 0]) if abs(y) < 0.9 else np.array([1, 0, 0])
            u = np.cross(h, d)
            u /= np.linalg.norm(u)
            v = np.cross(d, u)
            M = np.eye(4)
            M[0, :3], M[1, :3], M[2, :3] = (u, v, -d)
            s.pr['m'].write(M.T.astype('f4').tobytes())
            s.f.use()
            s.c.enable(moderngl.DEPTH_TEST)
            s.c.disable(moderngl.CULL_FACE)
            s.f.clear(depth=1.0)
            va.render()
            z = np.frombuffer(s.t.read(), 'f4').reshape(s.S, s.S)
            co = n @ d
            k = co > 0.02
            o = q[k] + n[k] * (0.0022 / r)
            x = ((o @ u + 1) / 2 * s.S).astype(int).clip(0, s.S - 1)
            w = ((o @ v + 1) / 2 * s.S).astype(int).clip(0, s.S - 1)
            dz = (-(o @ d) + 1) / 2
            # what is far away shades less
            gap = (dz - z[w, x]) * 2 * r
            vis = np.where(gap < 0.016, 1.0, np.clip(gap / 0.9, 0, 1) ** 1.0)
            got[k] += co[k] * vis
            al[k] += co[k]
        return got / np.maximum(al, 1e-09)

def glow(p, n, lamps, share=1.0):
    """Light of flat bright things: each a grid of places, its way, its size and its colour."""
    out = np.zeros((len(p), 3))
    for q, m, area, c in lamps:
        for x in q:
            d = x - p
            r2 = (d ** 2).sum(1) + 0.004
            d /= np.sqrt(r2)[:, None]
            out += (np.clip((n * d).sum(1), 0, 1) * np.clip(-d @ m, 0, 1) / (math.pi * r2) * area)[:, None] * np.array(c)
    return out * share

def screen_lamp(pl, s, c, k=5):
    x0, y0, x1, y1 = s
    g = [(x0 + (x1 - x0) * (i + 0.5) / k, y0 + (y1 - y0) * (j + 0.5) / k) for i in range(k) for j in range(k)]
    return (pl(g, 0.01), pl.n, (x1 - x0) * (y1 - y0) / k ** 2, c)
TONE = np.array([1.02, 1.1, 0.93]) * 1.3
_s = None

def finish(a, world, src, lamps, most=0.45, gain=1.0, floor=0.28, extra=None, reach=0.22):
    """Baked arrays: places and normals in the world, texels, colours."""
    global _s
    _s = _s or Shade()
    p, n, uv, t, f = split(a, most)
    q, m = (p.reshape(-1, 3), n.reshape(-1, 3))
    wq, wm = (world(q), world(m, True))
    occ = wq.reshape(-1, 3, 3) if extra is None else np.concatenate([wq.reshape(-1, 3, 3), extra])
    ao = _s(occ, wq, wm)
    ao = floor + (1 - floor) * ao
    c = light(wq, wm, src, reach) * TONE * gain * ao[:, None] + glow(wq, wm, lamps) * np.sqrt(ao)[:, None]
    c *= t.reshape(-1)[:, None]
    g = f.reshape(-1, 3)
    c = np.where(g >= 0, g, c)
    return (wq, wm, uv.reshape(-1, 2), np.clip(c, 0, 255))
