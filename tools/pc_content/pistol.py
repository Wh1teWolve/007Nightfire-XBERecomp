"""The PC version's P99 as xray\\p99.pcp: a mesh for each part of the console's P99 that it stands in for, in that part's
own space, so that the console's arms and animations move it. The PC's has no laser under its barrel, so it
gets the console's, darkened to match. src/game/pc_pistol.cpp describes the file."""
import io
import os
import re
import struct
import subprocess
import tempfile

import numpy as np
from PIL import Image

import guns
import models
from sources import make_xray

# the PC's gun bone to the console's grip: left, up, forward, and how much larger the console's first-person guns are
TURN = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], float) * 0.0254 * 1.537
MOVE = np.array([0, -0.0315, -0.0976])
# where the console has its magazine and its silencer in the grip's space
CLIP = np.array([0.2931, 0.4062, -1.5823])
SILENCER = np.array([-0.0006, 0.1092, 0.1823])
OTHERS = 0.1141 / 0.1812  # the size of the guns others hold
SCENES = 0.8  # and of that the one in the cutscenes
GUN, SILENCED, GOLD, LASER = range(4)  # the textures; the laser has several
# by their slots on its mesh
LASER_PICTURES = {2: b"Plastic_Dark_Smooth", 5: b"P99_LaserSight", 3: b"Metal_Dark_Grooved", 6: b"P99_Laser_Lens"}
LASER_TONE = 0.66
NAMES = "v_p99", "v_silencer"
LARGER = 4
PLATE = 186, 564, 238, 684  # the number on the back, in the enlarged picture
MIDDLE = -0.0002  # the gun's, from side to side
LEVERS = 0.015  # what lies wholly further left than this is on the left side only
PORT = 0.1035, -0.02, 0.042  # above, behind and before: the opening for the shells, on the right side only
MUZZLE = 0.18, np.array([MIDDLE, 0.1061]), 0.0118  # the barrel's end: how far forward, its middle and its radius
MUZZLE_PICTURE = np.array([507, 553]) / 1024, np.array([33, -38]) / 1024
FRONT = 0.14  # what is further forward than this is the gun's front
PLAIN = np.array([0.3, 0.2])  # a place in the picture with nothing on it
WITHIN = np.array([[.6, .2, .2], [.2, .6, .2], [.2, .2, .6], [1 / 3] * 3, [.45, .45, .1], [.1, .45, .45], [.45, .1, .45]])


def connected(tris, places):
    """Triangles that share places, as lists of them."""
    weld = np.unique(np.rint(places * 1e4).astype(int), axis=0, return_inverse=True)[1].ravel()
    group = list(range(weld.max() + 1))

    def root(i):
        while group[i] != i:
            group[i] = i = group[group[i]]
        return i

    for t in tris:
        for v in t[1:]:
            group[root(weld[v])] = root(weld[t[0]])
    out = {}
    for t in tris:
        out.setdefault(root(weld[t[0]]), []).append(t)
    return [np.array(t) for t in out.values()]


def outward(places, normals, tris):
    """Each triangle's own direction. The normals point inwards, as the console keeps them."""
    a, b, c = places[tris].transpose(1, 0, 2)
    n = np.cross(b - a, c - a)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
    return n * np.where((n * normals[tris].sum(1)).sum(1) > 0, -1, 1)[:, None]


def is_there(point, way, places, tris, ways):
    """Whether the gun has a face at that point that looks that way."""
    a, b, c = places[tris].transpose(1, 0, 2)
    off = ((point - a) * ways).sum(1)
    on = point - off[:, None] * ways
    sides = np.stack([(np.cross(v - u, on - u) * ways).sum(1) for u, v in ((a, b), (b, c), (c, a))])
    return ((ways @ way > 0.7) & (np.abs(off) < 0.003) & ((sides >= -1e-9).all(0) | (sides <= 1e-9).all(0))).any()


def both_sides(places, normals, uvs, found):
    """The PC's gun has no right side, which its player never sees: what is missing there, from the left side."""
    places, normals, uvs, found = list(places), list(normals), list(uvs), dict(found)
    for part in ("R_GUN", "R_SLIDE", "R_CLIP"):
        p, n = np.array(places), np.array(normals)
        ways, more = outward(p, n, found[part]), []
        for piece in connected(found[part], p):
            own = p[piece.reshape(-1)]
            if own[:, 0].min() > LEVERS:
                continue
            mirrored = {}
            for tri, way in zip(piece, outward(p, n, piece)):
                q = p[tri] * [-1, 1, 1] + [2 * MIDDLE, 0, 0]
                port = q[:, 1].min() > PORT[0] and q[:, 2].min() > PORT[1] and q[:, 2].max() < PORT[2]
                if port or np.mean([is_there(x, way * [-1, 1, 1], p, found[part], ways) for x in WITHIN @ q]) > 0.5:
                    continue
                for v, place in zip(tri, q):
                    if v not in mirrored:
                        near = own[np.linalg.norm(own - place, axis=1).argmin()]
                        mirrored[v] = len(places)
                        places.append(near if np.linalg.norm(near - place) < 0.0016 else place)  # no gap between the sides
                        normals.append(n[v] * [-1, 1, 1])
                        uvs.append(uvs[v])
                more.append([mirrored[v] for v in tri[::-1]])
        found[part] = np.r_[found[part], np.array(more)]
        found[part] = np.r_[found[part], between(places, normals, uvs, found[part])]
    return np.array(places), np.array(normals), np.array(uvs), found


def between(places, normals, uvs, tris):
    """Faces from the left side's open edges to the right side's, for the front, which its player never sees either."""
    p, n = np.array(places), np.array(normals)
    number = {}
    weld = np.array([number.setdefault(tuple(np.rint(x * 2000).astype(int)), len(number)) for x in p])
    edges, ways = {}, outward(p, n, tris)
    for tri, way in zip(tris, ways):
        a, b, c = tri
        if np.cross(p[b] - p[a], p[c] - p[a]) @ way < 0:
            b, c = c, b
        for u, v in ((a, b), (b, c), (c, a)):
            edges.setdefault(frozenset((weld[u], weld[v])), []).append((u, v))
    open_ones = [e[0] for k, e in edges.items() if len(e) == 1 and len(k) == 2]
    ends = np.array([[p[u], p[v]] for u, v in open_ones])
    out = []
    for u, v in open_ones:
        if min(p[u][0], p[v][0]) < 0.003:
            continue
        there = p[[v, u]] * [-1, 1, 1] + [2 * MIDDLE, 0, 0]  # the other side's goes the other way
        apart = np.linalg.norm(ends - there, axis=2).max(1)
        if apart.min() > 0.0016:
            continue
        q = [p[v], p[u], *ends[apart.argmin()][::-1]]
        way = np.cross(q[1] - q[0], q[2] - q[0])
        if np.linalg.norm(way) < 1e-9:
            continue
        way /= np.linalg.norm(way)
        if is_there(np.mean(q, 0), way, p, tris, ways):
            continue
        first = len(places)
        places += q
        normals += [-way] * 4
        if way[2] < 0.7 or min(x[2] for x in q) < FRONT:
            uvs += [uvs[v], uvs[u], uvs[u], uvs[v]]
        elif min(x[2] for x in q) > MUZZLE[0]:
            uvs += [MUZZLE_PICTURE[0] + (x[:2] - MUZZLE[1]) / MUZZLE[2] * MUZZLE_PICTURE[1] for x in q]
        else:
            uvs += [PLAIN] * 4
        out += [[first, first + 2, first + 1], [first, first + 3, first + 2]]  # the PC's way round
    return np.array(out, int).reshape(-1, 3)


SMALL_TILE = 64  # Real-ESRGAN's tile size for a second try: less video memory, where its own choice crashes on some GPUs
esrgan_failed = False  # once it has failed twice it is not tried again


def esrgan_run(esrgan, a, b, *more):
    run = subprocess.run([os.path.join(esrgan, "realesrgan-ncnn-vulkan.exe"), "-i", a, "-o", b, "-n", "realesrgan-x4plus", *more],
                         capture_output=True)
    return run.returncode


def enlarged(picture, esrgan):
    """Four times the size, by Real-ESRGAN if its folder is given. If it fails, once more with small tiles; if that fails too, the
    picture stays the size it is, with a warning, and the rest is made all the same."""
    global esrgan_failed
    size = picture.width * LARGER, picture.height * LARGER
    if not esrgan:
        return picture.resize(size, Image.LANCZOS)
    if esrgan_failed:
        return picture
    with tempfile.TemporaryDirectory() as d:
        a, b = os.path.join(d, "a.png"), os.path.join(d, "b.png")
        picture.save(a)
        code = esrgan_run(esrgan, a, b)
        if code:
            print(f"warning: the upscaler failed (exit {code}), trying again with tiles of {SMALL_TILE}", flush=True)
            code = esrgan_run(esrgan, a, b, "-t", str(SMALL_TILE))
        if code:
            print(f"warning: the upscaler failed again (exit {code}): the PC pistol keeps its own textures, not HD ones", flush=True)
            esrgan_failed = True
            return picture
        return Image.open(b).convert("RGB").resize(size, Image.LANCZOS)


def without_number(picture):
    """The gun without the plate that says 007 on its back: what is left and right of it, drawn across."""
    a = np.asarray(picture).astype(float)
    k = picture.width / 1024
    left, top, right, bottom = (int(round(v * k)) for v in PLATE)
    side = max(int(6 * k), 1)
    rows = slice(top, bottom)
    ends = [a[rows, x - side:x + side].mean(1) for x in (left, right)]
    smooth = np.ones(int(16 * k) | 1) / (int(16 * k) | 1)
    pad = len(smooth) // 2
    ends = [np.stack([np.convolve(np.pad(e[:, c], pad, "edge"), smooth, "valid") for c in range(3)], -1) for e in ends]
    t = np.linspace(0, 1, right - left)[None, :, None]
    fill = ends[0][:, None] * (1 - t) + ends[1][:, None] * t
    fill += np.random.default_rng(7).normal(0, 1.2, fill.shape[:2])[..., None]
    y, x = np.mgrid[0:bottom - top, 0:right - left]
    edge = np.minimum(np.minimum(y, bottom - top - 1 - y), np.minimum(x, right - left - 1 - x)) / (5 * k)
    share = np.clip(edge, 0, 1)[..., None]
    a[rows, left:right] = fill * share + a[rows, left:right] * (1 - share)
    return Image.fromarray(np.clip(a, 0, 255).astype("u1"))


def gold(picture):
    """The gun in gold: its light and dark, spread out, from brown to pale yellow."""
    a = np.asarray(picture).astype(float)
    y = a @ [0.299, 0.587, 0.114]
    y = np.clip((y - np.percentile(y, 1)) / (np.percentile(y, 97) - np.percentile(y, 1)), 0, 1) ** 0.7
    ramp = np.array([[40, 24, 4], [150, 102, 24], [214, 164, 56], [255, 226, 140]], float)
    out = np.stack([np.interp(y, [0, 0.4, 0.75, 1], ramp[:, c]) for c in range(3)], -1)
    red = (a[..., 0] > 60) & (a[..., 0] > 2 * a[..., 1])  # the mark that it is cocked
    out[red] = a[red]
    return Image.fromarray(out.astype("u1"))


def mesh(places, normals, uvs, groups, two_sided=False):
    """A console mesh: groups of (texture, triangles)."""
    state = 0x1E8 if two_sided else 0x1E0
    number = {v: i for i, v in enumerate(sorted({int(i) for _, t in groups for i in t.reshape(-1)}))}
    used = list(number)
    p, n = places[used], normals[used]
    v = np.zeros((len(used), 7), "<u4")
    v[:, :3] = p.astype("<f4").view("<u4")
    v[:, 3], v[:, 4], v[:, 5:] = guns.pack_normals(n), 0xFFFFFFFF, uvs[used].astype("<f4").view("<u4")
    strips = []
    for _, tris in groups:
        t = [tuple(number[int(i)] for i in x) for x in tris]
        a, b, c = np.array(t).T
        if (np.cross(p[b] - p[a], p[c] - p[a]) * n[a]).sum() < 0:
            t = [(x, z, y) for x, y, z in t]
        strips.append(guns.long_strip(list(dict.fromkeys(t))))
    indices = [i for s in strips for i in s]
    out = struct.pack("<8I", 0x0645584B, 0, len(used), len(indices), len(strips), 0, 0, 0).ljust(0x60, b"\0") + v.tobytes()
    out += b"\0" + np.array(indices, "<u2").tobytes() + b"\0" * 3
    out += b"".join(struct.pack("<HHII", groups[i][0], 0xFFFF, len(s) - 2, state if i else 0x007B0000 | state) for i, s in enumerate(strips))
    return struct.pack("<I", len(out)) + out


def picture(b, name):
    """A DXT1 texture of the console's, by its name."""
    at = next(m.start() for m in re.finditer(b"KXT\x06", b) if b[m.start() + 0x34:m.start() + 0x54].split(b"\0")[0] == name)
    w, h = struct.unpack_from("<2I", b, at + 12)
    size = w * h // 2
    head = b"DDS " + struct.pack("<7I44x", 124, 0x81007, h, w, size, 0, 1) + struct.pack("<II4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0)
    dds = head + struct.pack("<5I", 0x1000, 0, 0, 0, 0) + b[at + 88:at + 88 + size]
    return Image.open(io.BytesIO(dds)).convert("RGB")


def laser(level):
    """The laser under the console's barrel: places, normals, uvs, its triangles by the slot of their picture, and the
    pictures."""
    b = level.data
    at = next(m.start() - 0x2C for m in re.finditer(b"LaserSight\0", b) if b[m.start() - 0x2C:m.start() - 0x28] == b"KXE\x06")
    vertices, indices, groups = struct.unpack_from("<3I", b, at + 8)
    raw = np.frombuffer(b, "<u4", vertices * 7, at + 0x60).reshape(-1, 7)
    places, uvs = raw[:, :3].copy().view("<f4").astype(float), raw[:, 5:].copy().view("<f4").astype(float)
    table = at + 0x60 + vertices * 28 + 1
    strip = np.frombuffer(b, "<u2", indices, table).astype(int)
    table += indices * 2 + 5
    tris, p = {}, 0
    for g in range(groups):
        slot, _, count = struct.unpack_from("<HHI", b, table + 12 * g)
        own = [int(i) for i in strip[p:p + count + 2]]
        p += count + 2
        if slot in LASER_PICTURES:  # the groups after these are its shine
            tris[slot] = np.array(models.triangles(own))
    return places, models.unpack_normals(raw[:, 3]), uvs, tris, [picture(b, n) for n in LASER_PICTURES.values()]


def toned(p):
    """A picture of the console's laser, as dark as the PC's frame beside it. Its red light stays."""
    a = np.asarray(p).astype(float)
    grey = a.mean(-1, keepdims=True)
    red = np.clip((a[..., :1] - a[..., 1:].max(-1, keepdims=True) - 20) / 40, 0, 1)
    dark = np.minimum(grey * LASER_TONE, 42 + (grey * LASER_TONE - 42) * 0.4)  # and its bright edges held back
    return Image.fromarray(np.clip(dark * (1 - red) + a * red, 0, 255).astype("u1"))


def parts(disc):
    m = models.PcModel(disc.model("v_p99"))
    bones = [b[0] for b in m.bones]
    back = np.linalg.inv(m.rest()[bones.index("R_GUN")])
    places = (np.c_[m.places, np.ones(len(m.places))] @ back.T)[:, :3] @ TURN.T + MOVE
    normals = -(m.normals @ back[:3, :3].T) @ TURN.T
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-9
    of = np.array([bones[b] for b in m.vertex_bones[np.arange(len(places)), m.weights.argmax(1)]])
    found = {}
    for name, tris in m.meshes():
        for t in tris:
            if len(set(of[t])) == 1 and of[t[0]] in ("R_GUN", "R_SLIDE", "R_PORT", "R_CLIP", "SILENCER"):
                found.setdefault(of[t[0]], []).append(t)
    found = {k: np.array(v) for k, v in found.items()}
    return both_sides(places, normals, m.uvs, found)


def make(disc, level, out, esrgan=None):
    """level is one of the Xbox version's with the P99 in it."""
    places, normals, uvs, found = parts(disc)
    grip, trigger = [], []
    for piece in connected(np.r_[found["R_GUN"], found["R_PORT"]], places):
        lo, hi = places[piece.reshape(-1)].min(0), places[piece.reshape(-1)].max(0)
        (trigger if is_trigger(lo, hi) else grip).append(piece)
    grip, slide, clip, silencer = np.concatenate(grip), found["R_SLIDE"], found["R_CLIP"], found["SILENCER"]
    at, facing, across, tris, laser_pictures = laser(level)
    others = [(GUN, np.concatenate([grip, slide, clip] + trigger))]
    # culled, the guns others hold show their insides
    meshes = [mesh(places, normals, uvs, [(GUN, grip)]), mesh(places, normals, uvs, [(GUN, slide)]),
              mesh(places, normals, uvs, [(GUN, np.concatenate(trigger))]),
              mesh(places - CLIP, normals, uvs, [(GUN, clip)]),
              mesh(places - SILENCER, normals, uvs, [(SILENCED, silencer)]),
              mesh(places * OTHERS, normals, uvs, others, True), mesh(places * OTHERS, normals, uvs, others + [(SILENCED, silencer)], True),
              mesh(places * OTHERS * SCENES, normals, uvs, others, True),
              mesh(at, facing, across, [(LASER + i, tris[slot]) for i, slot in enumerate(LASER_PICTURES)])]
    pictures = [enlarged(disc.texture(n).convert("RGB"), esrgan) for n in NAMES]
    pictures[GUN] = without_number(pictures[GUN])
    pictures += [gold(pictures[GUN])] + [toned(enlarged(p, esrgan)) for p in laser_pictures]
    data = b"PCP1" + struct.pack("<I", len(pictures))
    for p in pictures:
        levels = make_xray.levels(p)
        data += struct.pack("<III", *p.size, len(levels)) + levels
    with open(os.path.join(out, "p99.pcp"), "wb") as f:
        f.write(data + struct.pack("<I", len(meshes)) + b"".join(meshes))
    return pictures


def with_laser(xbox):
    """A level of the Xbox version's that has the P99 with its laser."""
    for level in xbox.packages.values():
        if any(level.data[m.start() - 0x2C:m.start() - 0x28] == b"KXE\x06" for m in re.finditer(b"LaserSight\0", level.data)):
            return level
    raise SystemExit("the P99 is not in the Xbox game files")


def is_trigger(lo, hi):
    """It hangs in the middle of the guard, thinner than the frame."""
    return hi[0] - lo[0] < 0.02 and lo[1] > -0.01 and hi[1] < 0.07 and lo[2] > -0.05 and hi[2] < 0.06
