"""Fit the RetroWars character and arm meshes to Nightfire's animated multiplayer rigs."""

from collections import Counter, defaultdict
import re
import struct
from types import SimpleNamespace

import numpy as np
from PIL import Image

import game_icons
import retro_pictures
import xboxmap
from make_xray import levels
from retro_mesh import Archive


def skeleton(centre, sides, wrist):
    """Nightfire's bones, by the shader constants its vertices name them with, for RetroWars' of the same place."""
    names = "pelvis", "spine", "spine1", "spine2", "neck", "head"
    limbs = "thigh", "calf", "foot", "toe0", "clavicle", "upperarm", "forearm", "hand"
    bones = dict(zip(names, centre), wrist=wrist)
    for side, numbers in zip("lr", sides):
        bones.update((f"{side}_{limb}", n) for limb, n in zip(limbs, numbers))
    return bones


# the wrist: how far out it is on Nightfire's bind mesh, metres
DRAKE = skeleton((0x00, 0x1B, 0x1E, 0x21, 0x21, 0x42),
                 ((0x0F, 0x12, 0x15, 0x18, 0x2D, 0x2A, 0x33, 0x36), (0x03, 0x06, 0x09, 0x0C, 0x24, 0x27, 0x3C, 0x3F)), .78)
ALURA = skeleton((0x03, 0x1E, 0x21, 0x24, 0x2A, 0x00),
                 ((0x06, 0x09, 0x0C, 0x12, 0x27, 0x2D, 0x3C, 0x3F), (0x0F, 0x15, 0x18, 0x1B, 0x33, 0x36, 0x42, 0x45)), .66)
# its name here, RetroWars' model and team colours, the Nightfire character it moves as, its number in src/game/xray.cpp
FIGHTERS = (
    ("sniper", "char02", "g", "Mp_drake", 7, DRAKE),
    ("medic", "char04", "p", "Mp_alura_combat", 8, ALURA),
    ("engineer", "char05", "p", "Mp_drake", 9, DRAKE),
)
# Nightfire's first-person arms, all four the same: the forearm, the hand, and the thumb's and fingers' three bones each
ARMS = {"l": (0x00, 0x06, ((0x27, 0x2A, 0x2D), (0x1E, 0x21, 0x24), (0x0C, 0x0F, 0x12), (0x15, 0x18, 0x1B), (0x30, 0x33, 0x36))),
        "r": (0x3C, 0x3F, ((0x57, 0x5A, 0x5D), (0x7E, 0x81, 0x84), (0x45, 0x48, 0x4B), (0x4E, 0x51, 0x54), (0x87, 0x8A, 0x8D)))}
HAND_MODELS = ("malewhite", "maleblack", "femwhite", "femblack")


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


class Donor:
    def __init__(self, data, at):
        nv, ni, ng = struct.unpack_from("<3I", data, at + 8)
        if struct.unpack_from("<I", data, at + 0x1C)[0] != 1:
            raise ValueError("the Nightfire character donor is not skinned")
        self.head = data[at:at + 0x60]
        self.shape = nv, ni
        self.vertices = np.frombuffer(data, "<u4", nv * 8, at + 0x60).reshape(nv, 8)
        self.positions = self.vertices[:, :3].copy().view("<f4")
        self.hash = fnv(self.vertices.tobytes())
        index_at = at + 0x60 + nv * 32 + 3
        indices = np.frombuffer(data, "<u2", ni, index_at)
        groups = index_at + 2 * ni + 3
        self.palette = np.zeros(nv, np.uint8)
        start, palette = 0, 0
        for g in range(ng):
            entry = groups + g * 12
            count = struct.unpack_from("<I", data, entry + 4)[0] + 2
            palette = data[entry + 11] or palette
            self.palette[indices[start:start + count]] = palette
            start += count
        if start != ni or not palette:
            raise ValueError("the Nightfire character donor has no complete bone palette")

    def bones(self):
        """Each vertex's two bones, by the shader constants that hold them, and the first's share."""
        word = self.vertices[:, 7]
        return word & 0xFF, word >> 8 & 0xFF, (word >> 16) / 0xFFFF

    def near(self, points):
        """Find the donor's skin weights at the same place in its bind pose."""
        valid = np.flatnonzero(self.palette)
        matches = []
        for start in range(0, len(points), 256):
            distances = ((points[start:start + 256, None] - self.positions[valid]) ** 2).sum(2)
            matches.extend(valid[distances.argmin(1)])
        return np.array(matches)


def image_for(root, textures, path, skin):
    key = path.lower()
    variant = re.sub(r"_b(?=_(?:01|02)\.|\.)", "_" + skin, key)
    if not path:
        return Image.new("RGB", (4, 4), (160, 155, 150))
    with Image.open(root / textures.get(variant, path)) as source:
        image = source.convert("RGB")
    image.thumbnail((1024, 1024), Image.Resampling.LANCZOS)
    # XRM's Xbox texture loader expects power-of-two dimensions.
    size = tuple(max(4, 1 << (n - 1).bit_length()) for n in image.size)
    return image.resize(size, Image.Resampling.LANCZOS)


def turn(a, b):
    """The smallest rotation that takes direction a to direction b, for rows."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v = np.cross(a, b)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return (np.eye(3) + k + k @ k / (1 + a @ b)).T


def bone_names(archive):
    return [n.lower().removeprefix("bip01_") for n in archive.names]


def pose(points, normals, weights, names, moves, bones):
    """Vertices moved with their bones, and the word that hangs each on its two heaviest in Nightfire.

    moves: a bone's matrix, for rows, the point it holds and where that goes. bones: Nightfire's bone for it."""
    place, facing, shares = np.zeros(points.shape), np.zeros(points.shape), np.zeros((len(points), 256))
    for bone, (ids, share) in weights.items():
        matrix, pivot, to = moves[names[bone]]
        turned = normals[ids] @ np.linalg.inv(matrix).T
        turned /= np.maximum(np.linalg.norm(turned, axis=1, keepdims=True), 1e-9)
        np.add.at(place, ids, ((points[ids] - pivot) @ matrix + to) * share[:, None])
        np.add.at(facing, ids, turned * share[:, None])
        np.add.at(shares[:, bones[names[bone]]], ids, share)
    order = np.argsort(-shares, 1, kind="stable")[:, :2]
    two = np.take_along_axis(shares, order, 1)
    order[two[:, 1] == 0, 1] = order[two[:, 1] == 0, 0]  # the game reads the second's place even for no share of it
    first = np.rint(two[:, 0] / np.maximum(two.sum(1), 1e-9) * 0xFFFF).astype(np.uint32)
    return place, facing, order[:, 0].astype(np.uint32) | order[:, 1].astype(np.uint32) << 8 | first << 16


def body_parts(meshes, archive, donor, bones):
    """The meshes posed as Nightfire's bind mesh stands, with its arms straight out, each vertex on its own bones.

    bones: Nightfire's bone for each of RetroWars', as in FIGHTERS. The skin follows RetroWars' weights both into this
    pose and in the game, so a pouch moves with the belt it hangs on and an elbow bends where the sleeve has its folds."""
    def to_game(v):
        return v[..., [0, 2, 1]] * [1, 1, -1]

    main, other, first = donor.bones()

    def between(a, b):
        """Where two of the donor's bones meet: its vertices that hang on both."""
        return donor.positions[((main == a) & (other == b) | (main == b) & (other == a)) &
                               (first > .25) & (first < .75)].mean(0)

    names = bone_names(archive)
    joints = dict(zip(names, to_game(archive.bind[:, :3, 3])))
    # the donor's arms: the joint is under the skin that meets there
    shoulder = np.mean([between(bones[s + "_clavicle"], bones[s + "_upperarm"])[1] for s in "lr"]) - .045
    ground = donor.positions[:, 1].min()
    low = min(m.xyz[:, 2].min() for m in meshes)
    size = (shoulder - ground) / (joints["l_upperarm"][1] - low)
    feet = [i for i, n in enumerate(names) if n.endswith(("foot", "toe0"))]
    soles = np.concatenate([to_game(m.xyz[m.weights[i][0]])[:, 2] for m in meshes for i in feet if i in m.weights])
    theirs = donor.positions[np.isin(main, [bones[s + b] for s in "lr" for b in ("_foot", "_toe0")]), 2]
    shift = np.array([0, ground - low * size, (theirs.min() + theirs.max() - (soles.min() + soles.max()) * size) / 2])

    moves = defaultdict(lambda: (np.eye(3) * size, np.zeros(3), shift))
    bones = dict(bones)
    for s, sign in (("l", 1), ("r", -1)):
        at = [joints[s + n] for n in ("_upperarm", "_forearm", "_hand")]
        start = at[0] * size + shift
        elbow = np.array([between(bones[s + "_upperarm"], bones[s + "_forearm"])[0], *start[1:]])
        wrist = np.array([sign * bones["wrist"], *start[1:]])
        along = np.array([sign, 0., 0.])
        upper = turn(at[1] - at[0], along)
        lower = upper @ turn((at[2] - at[1]) @ upper, along)
        moves[s + "_upperarm"] = upper * [np.linalg.norm(elbow - start) / np.linalg.norm(at[1] - at[0]), size, size], at[0], start
        for name in ("_forearm", "_foretwist", "_foretwist1", "_foretwist2"):
            moves[s + name] = lower * [np.linalg.norm(wrist - elbow) / np.linalg.norm(at[2] - at[1]), size, size], at[1], elbow
            bones[s + name] = bones[s + "_forearm"]
        for name in ("_hand", "_finger0"):
            moves[s + name] = lower * size, at[2], wrist
            bones[s + name] = bones[s + "_hand"]
    for mesh in meshes:
        yield mesh, *pose(to_game(mesh.xyz), to_game(mesh.normals), mesh.weights, names, moves, bones)


def arm_moves(meshes, archive, donor):
    """What takes each bone of the first-person arms to Nightfire's, as pose() has it, and Nightfire's bone for it.

    RetroWars' point sideways with curled fingers, Nightfire's straight ahead with the thumbs up."""
    main, _, _ = donor.bones()

    def end(bone, along, far=False):
        points = donor.positions[main == bone]
        reach = points @ along
        return points[reach >= np.quantile(reach, .75) if far else reach <= np.quantile(reach, .25)].mean(0)

    names = bone_names(archive)
    joints = dict(zip(names, archive.bind[:, :3, 3]))
    moves, bones, ahead = {}, {}, np.array([0., 0., 1.])
    for s, (forearm, hand, fingers) in ARMS.items():
        mine = [[joints[f"{s}_finger{k}{n}"] for n in ("", "1", "2", "nub")] for k in range(5)]
        theirs = []
        for three in fingers:
            along = donor.positions[main == three[2]].mean(0) - donor.positions[main == three[0]].mean(0)
            along /= np.linalg.norm(along)
            theirs.append([*(end(b, along) for b in three), end(three[2], along, True)])
        wrist = end(hand, ahead)

        def frame(start, knuckles):
            out = knuckles[2] - start
            across = knuckles[1] - knuckles[4]
            out, length = out / np.linalg.norm(out), np.linalg.norm(out)
            across = across - across @ out * out
            across, width = across / np.linalg.norm(across), np.linalg.norm(across)
            return np.array([out, across, np.cross(out, across)]), length, width

        a, length, width = frame(joints[s + "_hand"], [f[0] for f in mine])
        b, longer, wider = frame(wrist, [f[0] for f in theirs])
        size = (longer / length + wider / width) / 2
        turned = a.T @ b
        moves[s + "_hand"] = a.T @ np.diag([longer / length, wider / width, size]) @ b, joints[s + "_hand"], wrist
        bones[s + "_hand"] = hand

        arm = np.concatenate([m.xyz for m in meshes if not m.weights])
        arm = arm[arm[:, 0] * joints[s + "_hand"][0] > 0]
        side = np.sign(joints[s + "_hand"][0])
        start = np.array([(arm[:, 0] * side).min() * side, *joints[s + "_hand"][1:]])
        theirs_arm = donor.positions[(donor.positions[:, 0] > 0) == (wrist[0] > 0)]
        far = theirs_arm[theirs_arm[:, 2] < theirs_arm[:, 2].min() + .02]
        far = (far.min(0) + far.max(0)) / 2
        straight = turned @ turn((joints[s + "_hand"] - start) @ turned, wrist - far)
        out = (wrist - far) / np.linalg.norm(wrist - far)
        stretch = np.linalg.norm(wrist - far) / np.linalg.norm(joints[s + "_hand"] - start) / size
        matrix = straight * size @ (np.eye(3) + (stretch - 1) * np.outer(out, out))
        for name in ("_forearm", "_foretwist", "_foretwist1", "_foretwist2"):
            moves[s + name], bones[s + name] = (matrix, joints[s + "_hand"], wrist), forearm

        for k, (three, p, q) in enumerate(zip(fingers, mine, theirs)):
            so_far = turned
            for n, bone in enumerate(three):
                name = f"{s}_finger{k}{n or ''}"
                so_far = so_far @ turn((p[n + 1] - p[n]) @ so_far, q[n + 1] - q[n])
                out = (q[n + 1] - q[n]) / np.linalg.norm(q[n + 1] - q[n])
                stretch = np.linalg.norm(q[n + 1] - q[n]) / np.linalg.norm(p[n + 1] - p[n]) / size
                moves[name] = so_far * size @ (np.eye(3) + (stretch - 1) * np.outer(out, out)), p[n], q[n]
                bones[name] = bone
    return moves, bones


def arm_parts(meshes, archive, donor):
    """The first-person arms, joint for joint on Nightfire's, so that they close round its guns as its own do."""
    moves, bones = arm_moves(meshes, archive, donor)
    names = bone_names(archive)
    joints = dict(zip(names, archive.bind[:, :3, 3]))
    for mesh in meshes:
        weights = mesh.weights
        if not weights:  # a sleeve, which its file hangs whole on the forearm
            weights = {names.index(s + "_foretwist"): (np.flatnonzero((mesh.xyz[:, 0] > 0) == (joints[s + "_hand"][0] > 0)), np.ones(1))
                       for s in ARMS}
            weights = {bone: (ids, np.ones(len(ids))) for bone, (ids, _) in weights.items() if len(ids)}
        place, facing, hung = pose(mesh.xyz, mesh.normals, weights, names, moves, bones)
        if not mesh.weights:
            hung = donor.vertices[donor.near(place), 7]
        yield mesh, place, facing, hung


def rims(tris):
    """The open edges of a mesh, as rings of vertices."""
    edges = Counter(tuple(sorted(e)) for t in tris for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])))
    beside = defaultdict(list)
    for (a, b), n in edges.items():
        if n == 1:
            beside[a].append(b)
            beside[b].append(a)
    found, seen = [], set()
    for start in beside:
        ring = []
        while start is not None and start not in seen:
            seen.add(start)
            ring.append(start)
            start = next((n for n in beside[start] if n not in seen), None)
        if len(ring) > 2:
            found.append(ring)
    return found


def between_rims(a, b):
    """The triangles between two rings of points that lie close together: (ring, number) for each corner."""
    n, m = len(a), len(b)
    apart = np.linalg.norm(a[:, None] - b[None], axis=2)
    i, j = np.unravel_index(apart.argmin(), apart.shape)

    def length(way):
        return sum(np.linalg.norm(a[(i + k) % n] - b[(j + way * round(k * m / n)) % m]) for k in range(n))

    way = min((1, -1), key=length)
    ups, downs, out = 0, 0, []
    while ups < n or downs < m:
        here, there = (i + ups) % n, (j + way * downs) % m
        after, beyond = (here + 1) % n, (there + way) % m
        if downs == m or ups < n and apart[after, there] <= apart[here, beyond]:
            out.append(((0, here), (0, after), (1, there)))
            ups += 1
        else:
            out.append(((0, here), (1, beyond), (1, there)))
            downs += 1
    return out


def closed(parts):
    """The hands without holes: each finger joined to the glove round it, which only touch in RetroWars and part as they
    bend, and every surface with an inside."""
    parts = list(parts)
    joined = []
    for mesh, *_ in parts:
        places, first, number = np.unique(mesh.xyz.round(3), axis=0, return_index=True, return_inverse=True)
        joined.append([first[ring] for ring in rims(number.ravel()[mesh.indices])])
    for x, (mesh, place, facing, hung) in enumerate(list(parts)):
        for y, (other, there, turned, on) in enumerate(list(parts[:len(joined)])):
            if y >= x:
                continue
            for mine in joined[x]:
                a = mesh.xyz[mine]
                for theirs in joined[y]:
                    b = other.xyz[theirs]
                    if np.linalg.norm(a.mean(0) - b.mean(0)) > .25 * np.ptp(a, 0).max():
                        continue
                    tris = np.array([[n + r * len(a) for r, n in t] for t in between_rims(a, b)])
                    # the band has the finger's skin, from where each of its corners is nearest
                    corner = {}
                    for t, tri in enumerate(mesh.indices):
                        for k in range(3):
                            corner.setdefault(tuple(mesh.xyz[tri[k]].round(3)), (mesh.uv[t, k], mesh.material[t]))
                    skin = [corner[tuple(p.round(3))] for p in a]
                    skin += [skin[np.linalg.norm(a - p, axis=1).argmin()] for p in b]
                    band = SimpleNamespace(xyz=np.concatenate([a, b]), indices=tris, uv=np.array([[skin[n][0] for n in t] for t in tris]),
                                           material=np.array([skin[t[0]][1] for t in tris]), textures=mesh.textures)
                    parts.append((band, np.concatenate([place[mine], there[theirs]]), np.concatenate([facing[mine], turned[theirs]]),
                                  np.concatenate([hung[mine], on[theirs]])))
    for mesh, place, facing, hung in parts:
        yield mesh, place, facing, hung
        inside = SimpleNamespace(indices=mesh.indices[:, [0, 2, 1]], uv=mesh.uv[:, [0, 2, 1]], material=mesh.material, textures=mesh.textures)
        yield inside, place, -facing, hung


def write_mesh(path, donor, use, parts, load_image):
    vertices, batches, pictures = [], defaultdict(list), {}
    for mesh, positions, normals, *bones in parts:
        with_normals = np.linalg.norm(normals, axis=1, keepdims=True)
        normals = -normals / np.maximum(with_normals, 1e-8)
        nearest = donor.near(positions)
        for slot in np.unique(mesh.material):
            tex = mesh.textures[min(int(slot), len(mesh.textures) - 1)] if mesh.textures else ""
            if tex not in pictures:
                pictures[tex] = len(pictures)
            mask = mesh.material == slot
            ids, uv = mesh.indices[mask], mesh.uv[mask]
            # RetroWars' triangles all go round the same way; by their normals a few would face inwards and leave holes
            ids, uv = ids[:, [0, 2, 1]], uv[:, [0, 2, 1]]
            palettes = donor.palette[nearest[ids]]
            for palette in np.unique(palettes[:, 0]):
                keep = palettes[:, 0] == palette
                tri, coords = ids[keep], uv[keep]
                corners = np.column_stack((tri.ravel(), coords.reshape(-1, 2)))
                corners, remap = np.unique(corners, axis=0, return_inverse=True)
                point = corners[:, 0].astype(int)
                chosen = nearest[point]
                if (donor.palette[chosen] != palette).any():
                    valid = np.flatnonzero(donor.palette == palette)
                    for i in np.flatnonzero(donor.palette[chosen] != palette):
                        chosen[i] = valid[np.argmin(np.sum((positions[point[i]] - donor.positions[valid]) ** 2, axis=1))]
                raw = donor.vertices[chosen].copy()
                raw[:, :3] = positions[point].astype("<f4").view("<u4")
                raw[:, 3] = xboxmap.pack_normals(normals[point])
                if bones:
                    raw[:, 7] = bones[0][point]
                raw[:, 5:7] = corners[:, 1:].astype("<f4").view("<u4")
                first = sum(len(v) for v in vertices)
                vertices.append(raw)
                batches[pictures[tex], int(palette)].extend((remap.reshape(-1, 3) + first).tolist())
    raw = np.concatenate(vertices).astype("<u4")
    if len(raw) >= 65536:
        raise ValueError(f"{path.name} has too many skinned vertices")
    indices, groups, binding = [], [], []
    total, empty = 0, 0
    for (texture, palette), triangles in sorted(batches.items()):
        strip = xboxmap.strip([t for t in triangles if len(set(t)) == 3])
        if not strip:
            continue
        change = 0x7B if not groups else 0
        count = len(strip) - 2
        groups.append(struct.pack("<HHIBBBB", 0, 0xFFFF, count, 0xE0, 1, change, palette))
        total += count
        empty += count - len(triangles)
        indices.extend(strip)
        binding.append(texture)
    header = bytearray(donor.head)
    struct.pack_into("<5I", header, 8, len(raw), len(indices), len(groups), total, max(0, empty))
    record = (header + raw.tobytes() + b"\0" * 3 + np.asarray(indices, "<u2").tobytes() +
              b"\0" * 3 + b"".join(groups))
    out = bytearray(struct.pack("<4s5I", b"XRM2", use, *donor.shape, donor.hash, len(record)))
    out.extend(record)
    out.extend(struct.pack(f"<{len(binding) + 2}I", len(binding), *binding, len(pictures)))
    for tex in pictures:
        image = load_image(tex)
        data = levels(image)
        out.extend(struct.pack("<3I", *image.size, len(data)))
        out.extend(data)
    path.write_bytes(out)


def build_fighters(root, textures, archives, output):
    output.mkdir(parents=True, exist_ok=True)
    source = Archive(root, "3rd_motion", textures)
    first = Archive(root, "1st_motion01", textures)
    donor = archives.read("07000026.bin")
    portraits = retro_pictures.Portraits(archives.read(retro_pictures.MENUS))
    offsets = {name: at for at, name, _ in game_icons.records(donor)}
    for name, character, skin, model, use, bones in FIGHTERS:
        print(f"== {name.title()}", flush=True)
        body = Donor(donor, offsets[model])
        meshes = [source.meshes[f"{character}_{part}"] for part in "blh"] + [source.meshes["knuckle_01"]]

        def image(path):
            return image_for(root, textures, path, skin)

        parts = list(body_parts(meshes, source, body, bones))
        write_mesh(output / f"rw_{name}.fighter.xrm", body, use, parts, image)
        for suffix, picture in zip(("", "_round"), portraits.make(parts, image)):
            retro_pictures.save(picture, output / f"rw_{name}{suffix}.xrp")
        hands = [first.meshes[m] for m in ("hand_l", "hand_r", "hand_01", "finger")]
        for variant in HAND_MODELS:
            rig = Donor(donor, offsets[f"Bond_hands_{variant}"])
            parts = closed(arm_parts(hands, first, rig))
            write_mesh(output / f"rw_{name}.{variant}.xrm", rig, use, parts, image)
