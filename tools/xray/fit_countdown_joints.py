"""Make the elbows, knees and ankles of the two Countdown X-ray variants bend like the matching outfit's.

The surface is folded back over itself at the elbows and knees, and neighbouring points there and at the ankle follow
different bones: a bent elbow or foot crumpled. The folds are laid out flat, each joint goes from one bone to the next
evenly along the limb, and all are shaded by their own surface.
"""

from collections import defaultdict
import math
import struct

# (side, upper arm, forearm, thigh, shin, foot, toes): the bones' numbers are three to one in a vertex
SIDES = ((1, 39, 84, 15, 66, 69, 72), (-1, 33, 36, 12, 75, 78, 81))
ONLY = 3  # beside a bone that moves a point alone
ELBOW, ELBOW_REACH = .425, .05
ARM = (.22, .62)
KNEE, KNEE_REACH = -.475, .06
LEG = (-.62, -.33)
ANKLE, ANKLE_REACH = -.915, .03
TOES, TOES_REACH, TOES_TOP = .105, .02, -.955


def share(value, middle, reach):
    t = min(max((value - middle + reach) / (2 * reach), 0), 1)
    return t * t * (3 - 2 * t)


def weighted(vertex, first, second, part):
    """part of the second bone; the greater one comes first, as in the game's own"""
    if part > .5:
        first, second, part = second, first, 1 - part
    if part < .01:
        return vertex[:28] + struct.pack("<BBH", first, ONLY, 65535)
    return vertex[:28] + struct.pack("<BBH", first, second, round((1 - part) * 65535))


def bend_evenly(vertices):
    for i, vertex in enumerate(vertices):
        x, y, z = struct.unpack_from("<3f", vertex)
        first, second = vertex[28:30]
        for side, upper, forearm, thigh, shin, foot, toes in SIDES:
            along = x * side
            if ARM[0] < along < ARM[1] and {first, second} <= {upper, forearm, ONLY}:
                vertices[i] = weighted(vertex, upper, forearm, share(along, ELBOW, ELBOW_REACH))
            elif along > 0 and LEG[0] < y < LEG[1] and {first, second} <= {thigh, shin, ONLY}:
                vertices[i] = weighted(vertex, thigh, shin, share(-y, -KNEE, KNEE_REACH))
            elif along > 0 and y < -.8 and {first, second} <= {shin, foot, toes, ONLY}:
                if y < TOES_TOP and z > TOES - TOES_REACH:
                    vertices[i] = weighted(vertex, foot, toes, share(z, TOES, TOES_REACH))
                else:
                    vertices[i] = weighted(vertex, shin, foot, share(-y, -ANKLE, ANKLE_REACH))


# The folds: their points lie in order along the limb in the picture, not in the mesh. Where each starts and ends there
# and along the limb
ELBOW_U, ELBOW_X = (.5545, .27), (.387, .488)
KNEE_V, KNEE_Y = (-.555, -.205), (-.403, -.55)


def place(vertex):
    return tuple(round(c, 5) for c in struct.unpack_from("<3f", vertex))


def unfold(vertices):
    along = defaultdict(list)  # a place on the picture's seam is there twice
    for vertex in vertices:
        x, y = struct.unpack_from("<2f", vertex)
        u, v = struct.unpack_from("<2f", vertex, 20)
        if .41 < abs(x) < .45 and .38 < y < .47 and ELBOW_U[1] < u < ELBOW_U[0]:
            along[place(vertex)].append((0, (ELBOW_U[0] - u) / (ELBOW_U[0] - ELBOW_U[1])))
        elif abs(x) < .2 and -.5 < y < -.42 and KNEE_V[0] < v < KNEE_V[1]:
            along[place(vertex)].append((1, (v - KNEE_V[0]) / (KNEE_V[1] - KNEE_V[0])))
    for i, vertex in enumerate(vertices):
        found = along.get(place(vertex))
        if not found:
            continue
        axis = found[0][0]
        part = sum(p for _, p in found) / len(found)
        start, end = (ELBOW_X, KNEE_Y)[axis]
        to = start + part * (end - start)
        if axis == 0:
            to = math.copysign(to, struct.unpack_from("<f", vertex)[0])
        vertices[i] = vertex[:4 * axis] + struct.pack("<f", to) + vertex[4 * axis + 4:]


def shade_smoothly(vertices, groups, unpack_normal, pack_normal):
    """The normals of the elbows, knees and feet from the faces around each place, on the side the mesh has them."""
    around = defaultdict(lambda: [0, 0, 0])
    for _, faces, _ in groups:
        for face in faces:
            a, b, c = (struct.unpack_from("<3f", vertices[i]) for i in face)
            p, q = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
            normal = p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]
            for i in face:
                total = around[place(vertices[i])]
                for k in range(3):
                    total[k] += normal[k]

    def unit(v):
        length = math.sqrt(sum(c * c for c in v))
        return [c / length for c in v] if length > 1e-12 else None

    agree = 0
    chosen = []
    for i, vertex in enumerate(vertices):
        x, y, _ = struct.unpack_from("<3f", vertex)
        new = unit(around[place(vertex)]) if place(vertex) in around else None
        if not new:
            continue
        old = unpack_normal(struct.unpack_from("<I", vertex, 12)[0])
        agree += sum(a * b for a, b in zip(old, new))
        if .36 < abs(x) < .51 and y > .35 or abs(x) < .2 and -.57 < y < -.38 or y < -.84:
            chosen.append((i, new))
    side = 1 if agree > 0 else -1
    for i, new in chosen:
        vertices[i] = vertices[i][:12] + struct.pack("<I", pack_normal([side * c for c in new])) + vertices[i][16:]


def fit_joints(vertices, groups, unpack_normal, pack_normal):
    unfold(vertices)
    bend_evenly(vertices)
    shade_smoothly(vertices, groups, unpack_normal, pack_normal)
