"""The PC version's guns as xray\\<name>.pcg: the mesh in hand, every bone's matrix for each frame of its animations, the
mesh others hold, and how the console's arms follow the PC's bones. src/game/pc_guns.cpp describes the file."""
import os
import struct

import numpy as np

import models
from sources import game_icons, make_xray

INCH = 0.0254
TURN = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], float)  # the PC's forward, left, up to the console's left, up, forward


class Gun:
    def __init__(self, name, hand, animations, muzzle, shells, world, move):
        """animations: the idles, fire, reload, reload from empty, draw, holster, and barrels up, down and turning.
        muzzle and shells: places from the eye as the first animation starts, inches forward, left and up.
        world: the model others hold, moved by so much up and forward, in metres."""
        self.name, self.hand, self.animations, self.muzzle, self.shells = name, hand, animations, muzzle, shells
        self.world, self.move = world, move


IDLES = ["idle1", "idle2", "idle3"]
GUNS = [
    Gun("p90", "v_pdw90", IDLES + ["fire", "reload", "reload_empty", "draw", "holster"] + ["idle1"] * 3,
        (26, -6.6, -4.7), (9, -6.6, -9), "W_pdw90", (0.0975, -0.06)),
    Gun("minigun", "v_mini", ["idle1", "idle2", "idle2", "fire", "reload", "reload", "draw", "holster", "Spinup", "Spindown", "spin"],
        (32, -5.6, -3.4), (10, -5.6, -6), "w_mini", (-0.015, -0.1)),
    Gun("mp9s", "v_mp9_silenced",
        ["2handed_" + a for a in IDLES + ["fire", "reload_full", "reload_empty", "draw", "holster"] + ["idle1"] * 3],
        (43.3, -4.3, -6), (22, -5, -4), "W_MP9_silenced", (0.06, -0.035)),
]


# --- meshes -----------------------------------------------------------------------------------------------------------


def pack_normals(n):
    n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)
    x, y, z = ((np.round(n[:, k] * ((1 << b - 1) - 1)).astype(int) & (1 << b) - 1).astype(np.uint64) for k, b in enumerate((11, 11, 10)))
    return (x | y << np.uint64(11) | z << np.uint64(22)).astype("<u4")


def long_strip(tris):
    """One strip of runs of triangles that share edges, joined by empty ones."""
    edges = {}
    for i, t in enumerate(tris):
        for k in range(3):
            edges.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used, out = [False] * len(tris), []

    def run(strip, taken):
        while True:
            a, b = strip[-2:]
            edge = (b, a) if len(strip) % 2 else (a, b)  # what the next triangle has
            n = next((i for i in edges.get(edge, ()) if not used[i] and i not in taken), None)
            if n is None:
                return strip, taken
            third = [v for v in tris[n] if v not in (a, b)]
            if len(third) != 1:
                return strip, taken
            strip.append(third[0])
            taken.append(n)

    for i, t in enumerate(tris):
        if used[i]:
            continue
        strip, taken = max((run([t[r], t[(r + 1) % 3], t[(r + 2) % 3]], [i]) for r in range(3)), key=lambda x: len(x[1]))
        for n in taken:
            used[n] = True
        if out:
            out += [out[-1], strip[0]]
            if len(out) % 2:
                out.append(strip[0])
        out += strip
    return out


def record(disc, places, normals, uvs, meshes, number):
    """A console mesh with one group for each texture, and the pictures after it."""
    names = list(dict.fromkeys(name.lower() for name, _ in meshes))
    v = np.zeros((len(places), 7), "<u4")
    v[:, :3] = places[:, :3].astype("<f4").view("<u4")
    v[:, 3], v[:, 4], v[:, 5:] = pack_normals(normals), 0xFFFFFFFF, uvs.astype("<f4").view("<u4")
    strips = []
    for name in names:
        tris = [tuple(number[int(i)] for i in t) for n, found in meshes if n.lower() == name for t in found]
        a, b, c = np.array(tris).T
        if (np.cross(places[b, :3] - places[a, :3], places[c, :3] - places[a, :3]) * normals[a]).sum() < 0:  # to face along them
            tris = [(x, z, y) for x, y, z in tris]
        strips.append(long_strip(list(dict.fromkeys(tris))))
    indices = [i for s in strips for i in s]
    out = struct.pack("<8I", 0x0645584B, 0, len(places), len(indices), len(strips), 0, 0, 0).ljust(0x60, b"\0") + v.tobytes()
    out += b"\0" + np.array(indices, "<u2").tobytes() + b"\0" * 3
    out += b"".join(struct.pack("<HHII", 0, 0xFFFF, len(s) - 2, 0x1E0 if i else 0x007B01E0) for i, s in enumerate(strips))
    out = struct.pack("<I", len(out)) + out + struct.pack("<I", len(names))
    for name in names:
        picture = disc.texture(name)
        data = make_xray.levels(picture.convert("RGB"))
        out += struct.pack("<III", *picture.size, len(data)) + data
    return out


def numbered(meshes):
    used = sorted({int(i) for _, t in meshes for i in t.reshape(-1)})
    return used, {v: i for i, v in enumerate(used)}


def in_hand(disc, gun):
    """The file up to the mesh others hold, and what the arms need: places, weights and bones."""
    m = models.PcModel(disc.model(gun.hand))
    meshes = m.meshes()
    used, number = numbered(meshes)
    places, weights, bones = m.places[used], m.weights[used], m.vertex_bones[used]
    to = np.eye(4)
    to[:3, :3] = TURN * INCH
    back, rest = np.linalg.inv(to), np.linalg.inv(m.rest())
    places = np.c_[places, np.ones(len(used))] @ to.T
    normals = -(m.normals[used] @ TURN.T)
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-9
    skinned = np.c_[places[:, :3], normals, weights].astype("<f4")
    out = b"PCG3" + record(disc, places, normals, m.uvs[used], meshes, number)
    out += struct.pack("<I", len(used)) + skinned.tobytes() + bones.astype("u1").tobytes()
    bone = [b[0] for b in m.bones].index("R_GUN")
    to_rest = np.linalg.inv(m.world(m.pose(gun.animations[0], 0))[bone] @ rest[bone])
    for place in (gun.muzzle, gun.shells):
        out += struct.pack("<I3f", bone, *(to @ to_rest @ np.array([*place, 1]))[:3])
    out += struct.pack("<II", len(m.bones), len(gun.animations))
    for name in gun.animations:
        a = m.animations[name]
        frames = np.array([to @ (m.world(m.pose(name, f)) @ rest) @ back for f in range(a["frames"])])
        out += struct.pack("<If", a["frames"], a["fps"]) + frames[:, :, :3, :].astype("<f4").tobytes()
    return out, m, skinned, bones.astype("u1")


def in_others_hands(disc, gun):
    m = models.PcModel(disc.model(gun.world))
    meshes = m.meshes()
    bones = (m.world(m.pose(next(iter(m.animations)), 0)) @ np.linalg.inv(m.rest()))[m.vertex_bones[:, 0]]
    lie = np.array([[0, 0, 1.0], [-1, 0, 0], [0, -1, 0]])
    places = np.einsum("vij,vj->vi", bones, np.c_[m.places, np.ones(len(m.places))])[:, :3] @ lie.T * INCH + np.array([0, *gun.move])
    normals = -np.einsum("vij,vj->vi", bones[:, :3, :3], m.normals) @ lie.T
    used, number = numbered(meshes)
    places[:, 0] -= (places[used, 0].min() + places[used, 0].max()) / 2
    return record(disc, places[used], normals[used], m.uvs[used], meshes, number)


# --- the console's arms -----------------------------------------------------------------------------------------------

ARMS = "010000f9", 1014, 2211  # a level with Bond's arms, and their mesh
# what each of their bones hangs from (with 0x80: and a brother follows), the middle 26 bytes before the places at rest
ARM_TREE = bytes.fromhex("ff808182838485838788838a8b838d8e83909180939495969795999a959c9d959fa095a2a38295a6a6a6a6a6a6")
REST = 0x57  # from there to the first bone's place, each 28 bytes after the last
SHADER_CONSTANTS = 0x1B5208, 53  # in default.xbe: the vertex constant each of a palette's bones goes in

FINGER = ["Finger2", "Finger21", "Finger22", "Finger3", "Finger31", "Finger32", "Finger4", "Finger41", "Finger42",
          "Finger1", "Finger11", "Finger12", "Finger0", "Finger01", "Finger02"]
ARM = ["UpperArm", "Forearm", "Hand"] + FINGER  # the PC's names for an arm's 18 bones, in the console's order
TIPS = (6, 9, 12, 15, 18)
NEXT = {1: 2, 2: 3, 3: 4, **{i: i + 1 for i in range(4, 18) if i not in TIPS}}


def unit(v):
    return v / np.linalg.norm(v)


class ConsoleArms:
    def __init__(self, xbox):
        level, vertices, indices = ARMS
        package = xbox.level(level)
        at = package.mesh(vertices, indices)
        mesh = models.BoxMesh(package.data, at)
        tree = package.data.index(ARM_TREE)
        # the mesh is the other way round from the places at rest
        self.joints = -np.array([struct.unpack_from("<3f", package.data, tree + REST + 28 * i) for i in range(len(ARM_TREE))])
        raw = np.frombuffer(mesh.bytes, "u1").reshape(-1, 32)
        share = raw[:, 30:32].copy().view("<u2").ravel() / 65535.0
        self.weights = np.c_[share, 1 - share]
        self.places = mesh.places
        with open(os.path.join(xbox.assets, "default.xbe"), "rb") as f:
            xbe = f.read()
        constants = struct.unpack_from(f"<{SHADER_CONSTANTS[1]}i", xbe, game_icons.file_at(game_icons.xbe_sections(xbe), SHADER_CONSTANTS[0]))
        slot = {(c + 0x60) & 255: i for i, c in enumerate(constants)}
        palettes = at + models.HEADER + vertices * 32 + 6 + indices * 2 + 12 * len(mesh.groups)
        self.bones = np.full((vertices, 2), -1)
        for entry, strip in mesh.groups:
            if entry[11]:
                palette = package.data[palettes + (entry[11] - 1) * 0x36:][:0x36]
            for v in set(strip):
                self.bones[v] = [palette[slot[raw[v, 28]]], palette[slot[raw[v, 29]]]]

    def tip(self, bone):
        """From a fingertip's joint to the farthest of its own vertices."""
        q = self.places[((self.bones == bone) & (self.weights > 0.5)).any(1)] - self.joints[bone]
        return farthest(q, unit(self.joints[bone] - self.joints[bone - 1]))


def farthest(q, along):
    end = q[(q @ along) > np.percentile(q @ along, 80)].mean(0)
    return unit(end) * (q @ unit(end)).max()


def frames(joints, tips):
    """For an arm's 18 joints: the axes of each (along it, across the palm, out of it), and its length."""
    p = dict(enumerate(joints, 1))
    across = p[13] - p[10]
    out = unit(np.cross(unit(p[4] - p[3]), across))
    axes, lengths = {}, {}
    for i in range(1, 19):
        d = p[NEXT[i]] - p[i] if i in NEXT else tips[i]
        lengths[i] = np.linalg.norm(d)
        d = d / lengths[i]
        side = out if i >= 16 else across
        y = unit(side - d * (side @ d))
        axes[i] = np.c_[d, y, np.cross(d, y)]
    return axes, lengths


def fit_arms(console, m, skinned, bones):
    """For each of the console arms' 37 bones the PC's bone it goes with, and what takes a point from its joint to that
    bone's place at rest."""
    rest, names = m.rest(), [b[0] for b in m.bones]
    vertices, weights = skinned[:, :3], skinned[:, 6:10]

    def place(name):
        return TURN @ rest[names.index(name)][:3, 3] * INCH

    def own(bone):
        return vertices[((bones == bone) & (weights > 0.5)).any(1)]

    def tip(name):
        i = names.index(name)
        return farthest(own(i) - place(name), unit(TURN @ rest[i][:3, 0]))

    out = [None] * 37
    for side, letter in enumerate("LR"):
        first = side * 18
        pc = [None] + [f"Bip01 {letter} {x}" for x in ARM]
        joints = [place(n) for n in pc[1:]]
        # the PC's sleeve has a bone of its own: along it, not the PC's forearm
        sleeve, hand = own(names.index(letter + "_Arm_bone")), place(f"Bip01 {letter} Hand")
        along = np.linalg.svd(sleeve - sleeve.mean(0))[2][0]
        along = along * np.sign(along @ (hand - sleeve.mean(0)))
        long = -((sleeve - hand) @ along).min()
        joints[1] = joints[2] - along * long
        joints[0] = joints[1] - along * long * 0.7
        pc[1] = pc[2] = letter + "_Arm_bone"
        theirs, their_lengths = frames([console.joints[first + i] for i in range(1, 19)], {i: console.tip(first + i) for i in TIPS})
        ours, our_lengths = frames(joints, {i: tip(pc[i]) for i in TIPS})
        ratio = {i: our_lengths[i] / their_lengths[i] for i in ours}
        for i in ours:
            turn = ours[i] @ np.diag([ratio[i], ratio[3], ratio[3]]) @ theirs[i].T
            out[first + i] = names.index(pc[i]), np.c_[turn, joints[i - 1]]
    out[0] = out[1]
    return b"ARMS" + struct.pack("<II", 2, 37) + b"".join(struct.pack("<I12f", bone, *matrix.reshape(-1)) for bone, matrix in out)


def make(disc, xbox, out):
    console = ConsoleArms(xbox)
    for gun in GUNS:
        print("gun", gun.name, flush=True)
        data, m, skinned, bones = in_hand(disc, gun)
        with open(os.path.join(out, gun.name + ".pcg"), "wb") as f:
            f.write(data + in_others_hands(disc, gun) + fit_arms(console, m, skinned, bones))
