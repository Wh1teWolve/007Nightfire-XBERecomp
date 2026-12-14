"""Writes a small level of our own, a container yard, in the PC version's format: to try custom maps with.

    python testmap.py custom_maps/yard.bsp

It has one place to start and nothing to pick up, so custom.py has all of that to add. The level is ours; the pictures on
its walls are named as the PC version has them, and come from your copy of it."""
import struct
import sys
import numpy as np

TOP = 112  # a container's height, in PC units: an inch each
GROUND, WALL, BLOCK, SIDE, LID, STEP, WOOD, PLANK = range(8)
TEXTURES = ["common/floor_asphalt_dark_01_256x256", "common/conc036", "common/concrete_tile_256",
            "common/metal_container232b_sidewall01_128x256", "common/metal_container2_flatwall01_128x128",
            "common/metal_dp_1", "austria/crate_a_side", "austria/wood_plank_floor"]
SUN = np.array([-0.45, 0.38, 0.8])
SUN /= np.linalg.norm(SUN)


def boxes():
    """What stands in the yard: (least corner, greatest corner, sides' picture, top's)."""
    out = [((-1024, -768, -32), (-160, 768, 0), BLOCK, GROUND), ((160, -768, -32), (1024, 768, 0), BLOCK, GROUND),
           ((-160, -768, -32), (160, -448, 0), BLOCK, GROUND), ((-160, 448, -32), (160, 768, 0), BLOCK, GROUND),
           ((-160, -448, -96), (160, 448, -64), BLOCK, BLOCK)]  # the ground, and a sunken way through its middle
    for lo, hi in (((-1056, -800), (-1024, 800)), ((1024, -800), (1056, 800)), ((-1024, -800), (1024, -768)), ((-1024, 768), (1024, 800))):
        out.append(((*lo, -32), (*hi, 288), WALL, BLOCK))
    for lo, hi in (((-192, -448), (-160, 448)), ((160, -448), (192, 448)), ((-160, -480), (160, -448)), ((-160, 448), (160, 480))):
        out.append(((*lo, -96), (*hi, -0.5), BLOCK, BLOCK))  # its sides
    for k in range(5):  # steps down at both ends and out of the middle
        z = -64 + 12 * (k + 1)
        for s in (-1, 1):
            a, b = sorted((s * (320 + 24 * k), s * 448))
            out.append(((-64, a, -64), (64, b, z), BLOCK, STEP))
    out += [((-224, -48, 0), (224, 48, 8), WOOD, PLANK)]  # a bridge over it
    stacks = [(-800, -560, 1, 0), (-800, -400, 1, 0), (-480, -576, 0, 1), (560, -560, 1, 0), (816, -336, 0, 0), (560, -400, 1, 1),
              (-816, 240, 0, 1), (-560, 480, 1, 0), (-560, 320, 1, 0), (448, 512, 0, 0), (640, 304, 1, 1), (832, 560, 0, 0)]
    for x, y, along, two in stacks:
        w, d = (160, 48) if along else (48, 160)
        for k in range(1 + two):
            out.append(((x - w, y - d, TOP * k), (x + w, y + d, TOP * (k + 1)), SIDE, LID))
    # a guard house with two doors, and steps up to its roof
    for lo, hi in (((-736, -128), (-720, 128)), ((-480, -128), (-464, -40)), ((-480, 40), (-464, 128)), ((-720, -128), (-640, -112)),
                   ((-560, -128), (-480, -112)), ((-720, 112), (-480, 128))):
        out.append(((*lo, 0), (*hi, 128), WALL, BLOCK))
    out += [((-480, -40, 100), (-464, 40, 128), WALL, BLOCK), ((-640, -128, 100), (-560, -112, 128), WALL, BLOCK),
            ((-752, -144, 128), (-448, 144, 144), BLOCK, BLOCK)]
    for k in range(12):
        out.append(((-736 + 20 * k, 144, 0), (-716 + 20 * k if k < 11 else -448, 208, 12 * (k + 1)), BLOCK, STEP))
    for x, y, z, size in ((400, 0, 0, 56), (400, 60, 0, 40), (704, 24, 0, 56), (704, 24, 56, 40), (-352, 200, 0, 48), (288, -300, 0, 56),
                          (-320, -240, 0, 56), (-264, -240, 0, 40), (900, 60, 0, 56), (0, 640, 0, 56), (48, -640, 0, 56), (-928, 0, 0, 48)):
        out.append(((x - size / 2, y - size / 2, z), (x + size / 2, y + size / 2, z + size), WOOD, WOOD))
    return [(np.array(a, float), np.array(b, float), s, t) for a, b, s, t in out]


def reaches(lo, hi, p, way, far):
    """How far each point sees that way before a box."""
    out = np.full(len(p), far)
    with np.errstate(divide="ignore", invalid="ignore"):
        for a, b in zip(lo, hi):
            t, u = (a - p) / way, (b - p) / way
            near, end = np.minimum(t, u).max(1), np.maximum(t, u).min(1)
            hit = (near < end) & (end > 0)
            out[hit] = np.minimum(out[hit], np.maximum(near[hit], 0))
    return out


def light(lo, hi, p, n):
    """The sun, where nothing is before it, and the sky, less of it in corners."""
    p = p + n * 1.0 + 0.013
    direct = max(n @ SUN, 0) * (reaches(lo, hi, p, SUN, 1e5) >= 1e5)
    open_, total = np.zeros(len(p)), 0.0
    for k in range(40):  # ways spread evenly over the sphere
        z, a = 1 - (k + 0.5) / 20, k * 2.39996
        way = np.array([np.cos(a) * np.sqrt(1 - z * z), np.sin(a) * np.sqrt(1 - z * z), z])
        share = way @ n
        if share > 0.05:
            open_ += share * np.minimum(reaches(lo, hi, p, way, 320.0) / 320, 1) * (0.6 + 0.4 * max(z, 0))
            total += share
    return np.clip(direct[:, None] * [150, 132, 104] + (open_ / total)[:, None] * [66, 74, 90] + 10, 0, 255)


def main(out):
    stand = boxes()
    lo, hi = np.array([b[0] for b in stand]), np.array([b[1] for b in stand])
    planes, verts, indices, faces, axes, sides, brushes, lights = [], [], [], [], [], [], [], b""
    for a, b, side, top in stand:
        brushes.append((0x902, len(sides), 6))
        for k in range(3):
            for s in (-1, 1):
                n = np.eye(3)[k] * s
                u, v = [(1, 2), (0, 2), (0, 1)][k]
                at = b[k] if s > 0 else a[k]
                c = np.zeros((4, 3))
                c[:, k] = at
                c[:, u] = [a[u], b[u], b[u], a[u]]
                c[:, v] = [a[v], a[v], b[v], b[v]]
                if np.cross(c[1] - c[0], c[2] - c[0]) @ n < 0:
                    c = c[::-1]
                tex = top if k == 2 and s > 0 else side
                st = np.zeros((2, 4))
                st[0, u], st[1, v] = 1, -1
                if tex in (WOOD, SIDE) and not (tex == SIDE and k == 2):  # the picture once over a crate, its height over a container
                    w, h = {WOOD: (128, 128), SIDE: (256, 128)}[tex]
                    if tex == WOOD:
                        st[0, u] = w / (b[u] - a[u])
                    st[1, v] = -h / (b[v] - a[v])
                    st[0, 3], st[1, 3] = -st[0, u] * a[u], -st[1, v] * b[v]
                lm = np.zeros((2, 4))
                lm[0, u], lm[1, v] = 1 / 16, 1 / 16
                i0, j0 = np.floor(c[:, u].min() / 16 + 1e-3), np.floor(c[:, v].min() / 16 + 1e-3)
                w, h = int(np.ceil(c[:, u].max() / 16 - 1e-3) - i0) + 1, int(np.ceil(c[:, v].max() / 16 - 1e-3) - j0) + 1
                i, j = np.meshgrid(np.arange(w), np.arange(h))
                p = np.zeros((w * h, 3))
                p[:, k] = at
                p[:, u] = np.clip((i.ravel() + i0) * 16, a[u] + 0.5, b[u] - 0.5)
                p[:, v] = np.clip((j.ravel() + j0) * 16, a[v] + 0.5, b[v] - 0.5)
                faces.append((len(planes), len(verts), 4, len(indices), 6, 0, tex, 0, len(axes), len(axes) + 1, 0xffffff00, len(lights)))
                lights += np.rint(light(lo, hi, p, n)).astype(np.uint8).tobytes()
                sides.append((len(faces) - 1, len(planes)))
                planes.append((*n, n @ c[0], k))
                axes += [st, lm]
                verts += list(c)
                indices += [0, 1, 2, 0, 2, 3]
    planes.append((0, 0, 1, -10000.0, 2))
    names = lambda words: b"".join(w.encode().ljust(64, b"\0") for w in words)
    entities = ('{\n"classname" "worldspawn"\n"message" "Container Yard"\n"skydome" "sky_dome_tokyo_day"\n"skyterrain" "sky_terrain_tokyo_day"\n}\n'
                '{\n"classname" "info_player_start"\n"origin" "0 -600 40"\n"angles" "0 90 0"\n}\n').encode() + b"\0"
    box = (*lo.min(0), *hi.max(0))
    lumps = [entities, b"".join(struct.pack("<4fi", *p) for p in planes), names(TEXTURES), names(["wld_lightmap"]),
             np.array(verts, "<f4").tobytes(), np.zeros((len(verts), 3), "<f4").tobytes(), np.array(indices, "<u4").tobytes(), b"\xff",
             struct.pack("<3i6f", len(planes) - 1, -2, -1, *box), np.array(faces, "<u4").tobytes(), lights,
             struct.pack("<2i6f4I", 2, 0, *[0] * 6, 0, 0, 0, 0) + struct.pack("<2i6f4I", 1, 0, *box, 0, len(faces), 0, len(brushes)),
             np.arange(len(faces), dtype="<u4").tobytes(), np.arange(len(brushes), dtype="<u4").tobytes(),
             struct.pack("<6f8i", *box, 0, 0, 0, 0, 0, 1, 0, len(faces)), np.array(brushes, "<i4").tobytes(), np.array(sides, "<i4").tobytes(),
             np.array(axes, "<f4").tobytes()]
    data, table = b"", b""
    for x in lumps:
        data += b"\0" * (-len(data) % 4)
        table += struct.pack("<2I", 148 + len(data), len(x))
        data += x
    open(out, "wb").write(struct.pack("<I", 42) + table + data)
    print(len(stand), "boxes,", len(lights) // 3, "points of light,", len(data), "bytes")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
