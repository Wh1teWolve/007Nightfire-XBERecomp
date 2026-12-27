"""The measured corners of the game's consoles, each in a frame of its own: u to the right as one faces it, y up, z towards one."""
import numpy as np
import level
LEVEL, MEANS = level.load()
M = {x.name: x for x in LEVEL.meshes}
T = LEVEL.tex

def group(name, tex, add=480):
    me = M[name]
    return [me.P[t] for tx, fl, tri in me.groups if T[tx][1] == tex for t in tri]

class Frame:

    def __init__(s, o, a):
        s.o = np.array([o[0], 0, o[2]], float)
        s.a = a
        s.u = np.array([np.cos(a), 0, np.sin(a)])
        s.n = np.array([-np.sin(a), 0, np.cos(a)])

    def local(s, p):
        d = np.asarray(p, float) - s.o
        return np.stack([d @ s.u, d[..., 1], d @ s.n], -1)

    def world(s, q):
        q = np.asarray(q, float)
        return s.o + q[..., :1] * s.u + q[..., 1:2] * np.array([0, 1.0, 0]) + q[..., 2:3] * s.n

def screen_frame(name):
    me = M[name]
    for tx, fl, tri in me.groups:
        if T[tx][1].startswith('GENERIC_screen'):
            P = me.P[tri]
            q = P.reshape(-1, 3)
            n = np.cross(P[0, 1] - P[0, 0], P[0, 2] - P[0, 0])
            n[1] = 0
            n /= np.linalg.norm(n)
            mid = np.array([16.8, 1.5, -17.5])
            c = (q.min(0) + q.max(0)) / 2
            if n @ (mid - c) < 0:
                n = -n
            return Frame(c, np.arctan2(-n[0], n[2]))
