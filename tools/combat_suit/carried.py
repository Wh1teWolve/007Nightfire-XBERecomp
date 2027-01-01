"""What carries the suit's straps, buckles and pockets: each of the console's triangles under them is a bone, and so is each
stiff piece, whose turn and place come from eight spots of the cloth around it. src/game/xray.cpp makes their matrices as
he is drawn; the file says what they are after its pictures."""
import struct

import numpy as np

# a vertex names its bones by the shader's constants: these, for the first places of a palette
CONSTANTS = [0] + list(range(3, 55, 3)) + list(range(60, 94, 3)) + list(range(126, 190, 3))
MOST = 50  # bones to a draw
SOFT = 0.012  # metres: this near a crease a point goes with both its sides
AROUND = [(u, v) for u in (-1, 0, 1) for v in (-1, 0, 1) if u or v]


def unit(v):
    return v / (np.linalg.norm(v, axis=-1, keepdims=True) + 1e-12)


def triangle(places, corners):
    """A triangle's own space: its rows and origin."""
    a, b, c = (places[k] for k in corners)
    return np.stack([b - a, c - a, unit(np.cross(b - a, c - a))]), a


def stiff(places, spots):
    """The turn and place of a stiff piece from its spots, and how high each of them stands over their middle."""
    p = np.einsum("sk,skj->sj", spots["shares"], places[spots["corners"]])
    across, along = np.array(AROUND, float).T
    middle = p.mean(0)
    x, y = unit(across @ (p - middle)), unit(along @ (p - middle))
    total, rest = unit(x + y), unit(x - y)  # square again, the skew shared between both ways
    x, y = unit(total + rest), unit(total - rest)
    out = np.cross(x, y) * spots["side"]
    return np.stack([x, y, out]), middle, (p - middle) @ out


def block(draws, places, centre):
    """The file's end: for each draw its bones, ("triangle", corners) or ("stiff", spots)."""
    out = struct.pack("<4sI", b"WORN", len(draws))
    for bones in draws:
        out += struct.pack("<I", len(bones))
        for kind, what in bones:
            if kind == "triangle":
                rows, origin = triangle(places, what)
                out += struct.pack("<I3I12f", 0, *map(int, what), *np.linalg.inv(rows).ravel(), *(origin - centre))
                continue
            rows, origin, heights = stiff(places, what)
            out += struct.pack("<If12f", 1, what["side"], *rows.T.ravel(), *(origin - centre))
            for corners, shares, height in zip(what["corners"], what["shares"], heights):
                out += struct.pack("<3I4f", *map(int, corners), *shares, height)
    return out
