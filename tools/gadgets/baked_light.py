"""The light of the dish and what stands round it, as plain as the 2002 game has it on its own dish: a corner's colour goes by
which way it faces and how near the ground it is, and nothing else. No shadows, neither here nor in the picture. The game draws
picture times colour times two.
"""
import numpy as np

from make_dish_wreck import unit

# measured on the game's own dish, for what faces -x, +x, down, up, -z and +z
SIDES = np.array([[[.262, .264, .236], [.088, .132, .132]], [[.012, .017, .017], [.350, .354, .318]], [[.140, .208, .208], [.016, .017, .016]]])
LOW = np.array([0., .45, .52, 1.]), np.array([.55, .80, .86, 1.])       # heights in metres, and how much of it there is there


def ways_of(many):
    k = np.arange(many) + .5
    h, a = 1 - 2 * k / many, k * 2.399963
    return np.stack([np.sqrt(1 - h * h) * np.cos(a), h, np.sqrt(1 - h * h) * np.sin(a)], -1)


def corners(p, n, fill=1., cool=1.):
    """The light of a mesh's corners. fill: more for what lies in the dark; cool: how much of its blue the light keeps."""
    n = unit(n.reshape(-1, 3))
    got = sum(n[:, i, None] ** 2 * SIDES[i][(n[:, i] > 0).astype(int)] for i in range(3))
    got = got * np.interp(p.reshape(-1, 3)[:, 1], *LOW)[:, None]
    grey = got.mean(1, keepdims=True)
    got = grey + (got - grey) * cool
    return np.maximum(got + (fill - 1) * .03, .012).reshape(p.shape)
