"""The PC version's characters on the Xbox version's: each PC mesh stretched to its console character and skinned from
the nearest of its vertices, so the game animates it as its own. Dressed (.pc), in underwear for the x-ray glasses
(.pcxray), as a skeleton (.bones) with its pistol (.gun), and the console's own girls undressed (.xray)."""
import os
import struct

import numpy as np
from PIL import Image

import models
from sources import make_xray

XBOX_XRAY, SKELETON, GUN, PC_BODY, PC_XRAY, PC_SKELETON, FIGHTER = range(7)  # what a file is used for


# --- pictures ---------------------------------------------------------------------------------------------------------


def picture(disc, name):
    i = disc.texture(name)
    if i.mode == "P":
        i = i.convert("RGBA" if "transparency" in i.info else "RGB")
    size = tuple(min(1 << max(2, round(np.log2(x))), 512) for x in i.size)
    return i if size == i.size else i.resize(size, Image.LANCZOS)


def lighter(i):  # a black gun on a black jacket
    return i.convert("RGB").point(lambda v: min(255, int(255 * (v / 255) ** 0.55)))


def see_through(i):  # some are all one faint alpha, which the PC didn't draw with
    if "A" not in i.getbands():
        return False
    low, high = i.getchannel("A").getextrema()
    return low < 128 <= high


def dxt1(i):
    """Every level, with holes where the picture is see-through."""
    out, (w, h) = b"", i.size
    colours, alpha = i.convert("RGB"), i.getchannel("A") if see_through(i) else None
    while True:
        blocks = np.frombuffer(make_xray.dxt1(np.asarray(colours.resize((w, h), Image.BOX))),
                               [("c0", "<u2"), ("c1", "<u2"), ("i", "<u4")]).copy()
        if alpha:
            holes = np.asarray(alpha.resize((w, h), Image.BOX)) < 100
            holes = np.pad(holes, ((0, max(0, 4 - h)), (0, max(0, 4 - w))), mode="edge")
            rows, columns = holes.shape
            holes = holes.reshape(rows // 4, 4, columns // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
            for k in np.nonzero(holes.any(1))[0]:
                # with the ends the other way round, 3 is a hole and 2 the colour between
                old = [int(blocks["i"][k]) >> 2 * j & 3 for j in range(16)]
                blocks["c0"][k], blocks["c1"][k] = blocks["c1"][k], blocks["c0"][k]
                blocks["i"][k] = sum((3 if holes[k][j] else (1, 0, 2, 2)[old[j]]) << 2 * j for j in range(16))
        out += blocks.tobytes()
        if w == h == 1:
            return out
        w, h = max(w // 2, 1), max(h // 2, 1)


def box_texture(package, number):
    """One of a package's textures, by its place in it."""
    at, w, h = package.textures()[number]
    blocks = np.frombuffer(package.data, [("c", "<u2", 2), ("i", "<u4")], w * h // 16, at + 0x58)
    c = blocks["c"].astype(np.int32)
    ends = np.stack([(c >> 11 & 31) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31], -1)
    a, b = ends[:, 0], ends[:, 1]
    four = (c[:, 0] > c[:, 1])[:, None]
    colours = np.stack([a, b, np.where(four, (2 * a + b) // 3, (a + b) // 2), np.where(four, (a + 2 * b) // 3, 0)], 1)
    chosen = blocks["i"].astype(np.int64)[:, None] >> 2 * np.arange(16) & 3
    texels = colours[np.arange(len(blocks))[:, None], chosen]
    return texels.reshape(h // 4, w // 4, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(h, w, 3)


# --- files ------------------------------------------------------------------------------------------------------------


def fingerprint(data):  # what the game knows the mesh by
    h = 2166136261
    for c in data:
        h = (h ^ c) * 16777619 & 0xFFFFFFFF
    return h


def write(path, use, box, vertices, groups, pictures, textures=None):
    """textures: the picture of each group, -1 to keep the console's."""
    strips = np.array([i for _, s in groups for i in s], "<u2")
    head = bytearray(box.header)
    struct.pack_into("<3I", head, 8, len(vertices), len(strips), len(groups))
    mesh = bytes(head) + vertices.astype("<u4").tobytes() + b"\0" * 3 + strips.tobytes() + b"\0" * 3 + b"".join(e for e, _ in groups)
    textures = list(range(len(pictures))) if textures is None else textures
    out = struct.pack("<4s5I", b"XRM2", use, box.vertices, box.indices, fingerprint(box.bytes), len(mesh)) + mesh
    out += struct.pack(f"<I{len(textures)}iI", len(textures), *textures, len(pictures))
    for p in pictures:
        data = dxt1(p)
        out += struct.pack("<3I", *p.size, len(data)) + data
    with open(path, "wb") as f:
        f.write(out)


# --- fitting ----------------------------------------------------------------------------------------------------------


def fitted(places, used, box):
    """The PC's space (inches, Z up, -Y forward) to a console character's (metres, Y up, Z forward). Both stand with
    their arms out, so the reach gives the width's scale and the fingertips' height the rest's: hair would spoil a fit
    by full height."""

    def landmarks(a):
        reach = np.abs(a[:, 0]).max()
        return reach, a[np.abs(a[:, 0]) > 0.95 * reach, 1].mean(), a[:, 1].min()

    out = np.stack([places[:, 0], places[:, 2], -places[:, 1]], 1)
    (reach, tips, soles), (box_reach, box_tips, box_soles) = landmarks(out[used]), landmarks(box)
    tall = (box_tips - box_soles) / (tips - soles)
    out = out * [box_reach / reach, tall, tall]
    out[:, 1] += box_soles - soles * tall
    a, b = (p[np.abs(p[:, 0]) > 0.6 * box_reach][:, 2] for p in (out[used], box))
    out[:, 2] += (b.max() + b.min() - a.max() - a.min()) / 2  # the arms' middle
    return out


def vertices_of(meshes):
    return np.unique(np.concatenate([t.ravel() for _, t in meshes]))


def face_normals(places, tris):
    return np.cross(places[tris[:, 1]] - places[tris[:, 0]], places[tris[:, 2]] - places[tris[:, 0]])


def shared(places, values):
    """Sums over the vertices at one place, so that no seam shows."""
    where = models.welded(places, 2000)
    total = np.zeros((where.max() + 1, *values.shape[1:]))
    np.add.at(total, where, values)
    return total[where]


def summed(size, tris, values):
    out = np.zeros((size, *values.shape[1:]))
    for k in range(3):
        np.add.at(out, tris[:, k], values)
    return out


def words(a):
    return a.astype(np.float32).view(np.uint32)


def floats(a):
    return a.copy().view(np.float32).astype(float)


def convert(disc, box, pc, fit, wanted, rigid=False, without=(), gown=None, bare=None):
    """Some of a PC model's meshes as the console mesh's. rigid: all of it moves with one bone. gown: "worn" or "off",
    for the characters whose console mesh wears a long one, "off" with what gives the legs their weights."""
    places = fitted(pc.places, vertices_of(pc.pick(fit)), box.places)
    meshes = {}
    for t, tris in pc.pick(wanted):
        if len(tris) and pc.textures[t].lower() not in without:
            meshes.setdefault(pc.textures[t], []).append(tris)
    meshes = {name: np.concatenate(t) for name, t in meshes.items()}
    tris = np.concatenate(list(meshes.values()))
    used = np.unique(tris)
    if rigid:
        source = np.full(len(used), models.nearest(box.places, places[used].mean(0, keepdims=True))[0])
    else:
        source = models.nearest(box.places, places[used], sides=gown != "worn")
    faces = face_normals(places, tris)
    normals = shared(places, summed(len(places), tris, faces))
    console = models.unpack_normals(box.raw[source, 3])
    sign = 1
    if not rigid:  # wound as the console's are
        all_console = np.zeros_like(places)
        all_console[used] = console
        sign = 1 if (np.einsum("ij,ij->i", faces, all_console[tris].sum(1)) > 0).mean() >= 0.5 else -1
    # hair drawn on both sides: its faces cancel out, so the console's normal
    area = shared(places, summed(len(places), tris, np.linalg.norm(faces, axis=1)))
    length = np.linalg.norm(normals[used], axis=1)
    flat = (length < 0.35 * area[used]) & (not rigid)
    out = np.zeros((len(used), 8), np.uint32)
    out[:, :3] = words(places[used])
    out[:, 3] = models.pack_normals(np.where(flat[:, None], console, normals[used] / (length[:, None] + 1e-9) * sign))
    out[:, 4], out[:, 7] = box.raw[source, 4], box.raw[source, 7]
    if gown == "off":
        out[:, 7] = bare.weights(places[used], out[:, 7], box)
    out[:, 5:7] = words(pc.uvs[used])
    number = np.zeros(len(places), np.int64)
    number[used] = np.arange(len(used))
    names = sorted(meshes, key=lambda n: see_through(picture(disc, n)))
    groups = []
    for k, name in enumerate(names):
        t = number[meshes[name]]
        strip = models.strip_of([tuple(int(v) for v in x) for x in (t[:, [0, 2, 1]] if sign < 0 else t)])
        hole = 0x10 if see_through(picture(disc, name)) else 0
        groups.append((struct.pack("<HHIHBB", 0, 0xFFFF, len(strip) - 2, 480 | hole, (0 if k else 123) | hole, 0 if k else 1), strip))
    return out, groups, names


class BareLegs:
    """A long skirt's weights pull bare legs to each other, so the legs take theirs from a character in trousers, bone
    for bone."""

    def __init__(self, donor):
        self.donor, self.bones = donor, self.leg_bones(donor)

    @staticmethod
    def weighted(box):
        w = box.raw[:, 7].astype(np.int64)
        return w & 255, w >> 8 & 255, (w >> 16) / 65535

    def leg_bones(self, box):
        """Thigh, calf, foot and toes of each side, then the pelvis."""
        first, second, weight = self.weighted(box)
        own = [(b, (first == b) & (weight > 0.9)) for b in np.unique(first)]
        middles = [(b, box.places[m].mean(0)) for b, m in own if m.sum() > 4]
        out = {}
        for side in (-1, 1):
            leg = sorted(((p[1], b) for b, p in middles if p[1] < -0.15 and p[0] * side > 0.05), reverse=True)
            assert len(leg) == 4, leg
            out.update({(side, k): b for k, (_, b) in enumerate(leg)})
        count = np.zeros(256)
        for thigh in (out[-1, 0], out[1, 0]):
            for u, v in ((first, second), (second, first)):
                np.add.at(count, v[(u == thigh) & (box.places[:, 1] > -0.3)], 1)
        count[list(out.values())] = 0
        out["pelvis"] = int(count.argmax())
        return out

    def weights(self, places, old, box):
        first, second, _ = self.weighted(self.donor)
        to = self.leg_bones(box)
        bone = np.full(256, to["pelvis"])
        for k, b in self.bones.items():
            bone[b] = to[k]
        low = np.nonzero(places[:, 1] < -0.06)[0]
        source = models.nearest(self.donor.places, places[low])
        out = old.copy()
        share = self.donor.raw[source, 7].astype(np.int64) & 0xFFFF0000
        out[low] = (bone[first[source]] | bone[second[source]] << 8 | share).astype(np.uint32)
        return out


# --- Kiko's gown ------------------------------------------------------------------------------------------------------

KIKO_UNDERWEAR = ["kikodress_underwear", "kikolowerdress_underwear"]
KIKO_GOWN = {"kiko_party": (4, 6), "kiko_party_b": (4, 8, 6, 9)}  # its texture slots: upper, lower, then their sheen


def without_gown(disc, box, pc, slots, dressed, undressed_parts, bare):
    """Her console model is the PC's, so all but the gown stays and the PC's underwear takes the gown's place."""
    others = {pc.textures[t].lower() for t, _ in pc.pick(undressed_parts)} - set(KIKO_UNDERWEAR)
    new, body, names = convert(disc, box, pc, dressed, undressed_parts, without=others, gown="off", bare=bare)
    assert [n.lower() for n in names] == KIKO_UNDERWEAR, names
    gone = [g for g in range(len(box.groups)) if box.slot(g) in slots]
    first = [next(g for g in gone if box.slot(g) == s) for s in slots[:2]]
    kept = np.unique(np.concatenate([s for g, (_, s) in enumerate(box.groups) if g not in gone]))
    # its edges onto the console's arms, neck and feet
    apart = np.linalg.norm(floats(new[:, :3])[:, None] - box.places[kept][None], axis=2)
    joined, to = apart.min(1) < 0.004, kept[apart.argmin(1)]
    for column in (0, 1, 2, 3, 7):
        new[joined, column] = box.raw[to[joined], column]
    groups, textures = [], []
    for g, (entry, strip) in enumerate(box.groups):
        textures.append(first.index(g) if g in first else -1)
        if g in first:
            strip = [i + len(box.raw) for i in body[textures[-1]][1]]
        elif g in gone:
            strip = [strip[0]] * 3
        groups.append((models.with_count(entry, strip), strip))
    return np.vstack([box.raw, new]), groups, names, textures


# --- the girls --------------------------------------------------------------------------------------------------------


def slot_triangles(box):
    out = {}
    for g, (_, strip) in enumerate(box.groups):
        tris = models.triangles(strip)
        if tris:
            out.setdefault(box.slot(g), []).append(np.array(tris))
    return {s: np.concatenate(t) for s, t in out.items()}


def head_line(places):
    return places[:, 1].max() - 0.12 * np.ptp(places[:, 1])


def head_pieces(places, tris):
    """The triangles of the pieces that lie wholly on the head. One picture can serve both the head and the clothes: the
    crown of Kiko's hair in Tokyo has the plain black of her shoes."""
    if not len(tris):
        return []
    piece = models.welded(places, 2000)
    corners = piece[np.asarray(tris)]
    while True:  # each piece by its least vertex
        least = corners.min(1)
        to = np.arange(piece.max() + 1)
        np.minimum.at(to, corners.ravel(), np.repeat(least, 3))
        if (to[corners] == corners).all():
            break
        corners = to[corners]
    low = np.full(piece.max() + 1, np.inf)
    np.minimum.at(low, corners[:, 0], places[np.asarray(tris)][..., 1].min(1))
    return [tuple(int(i) for i in t) for t, at in zip(tris, low[corners[:, 0]]) if at > head_line(places)]


def sort_slots(box):
    """The console's slots that stay (the head's and the hands'), and the clothes': most triangles first, but those with
    a piece of the head last, as it needs their picture."""
    p, slots = box.places, slot_triangles(box)
    reach = np.abs(p[:, 0]).max()

    def stays(tris):
        v = np.unique(tris)
        return p[v, 1].mean() > head_line(p) or np.abs(p[v, 0]).mean() > 0.75 * reach

    def has_neck(tris):
        return ((np.abs(p[tris][..., 0]).max(1) < 0.085) & (p[tris][..., 1].min(1) > 0.44)).any()

    stay = {s for s, t in slots.items() if stays(t)}
    clothes = sorted(set(slots) - stay, key=lambda s: (len(head_pieces(p, slots[s])) > 0, -len(slots[s])))
    bare = [s for s in clothes if not has_neck(slots[s])]
    return stay, bare if len(bare) > 1 else clothes


def open_edges(places, tris):
    """The loops of edges with a triangle on one side alone, each as vertices in order."""
    where = models.welded(places, 1000)
    vertex = dict(reversed([(w, i) for i, w in enumerate(where)]))
    count = {}
    for t in tris:
        a = [where[i] for i in t]
        for k in range(3):
            edge = tuple(sorted((a[k], a[(k + 1) % 3])))
            count[edge] = count.get(edge, 0) + 1
    beside = {}
    for (a, b), n in count.items():
        if n == 1 and a != b:
            beside.setdefault(a, []).append(b)
            beside.setdefault(b, []).append(a)
    seen = set()
    for start in beside:
        if start in seen:
            continue
        loop = [start]
        while loop[-1] not in seen:
            seen.add(loop[-1])
            loop += [w for w in beside[loop[-1]] if w not in seen][:1]
        yield [vertex[w] for w in loop]


def neck_opening(places, tris):
    """The open edge round the neck: the widest one on the middle line, as vertices in order."""
    best = 0, None
    for loop in open_edges(places, tris):
        p = places[loop]
        if (len(loop) > 6 and abs(p[:, 0].mean()) < 0.03 and p[:, 1].mean() > 0.44 and np.ptp(p[:, 2]) > 0.05
                and np.ptp(p[:, 0]) > best[0]):
            best = np.ptp(p[:, 0]), loop
    return best[1]


def texels_at(pixels, uv):
    h, w = pixels.shape[:2]
    return pixels[(uv[:, 1] % 1 * h).astype(int) % h, (uv[:, 0] % 1 * w).astype(int) % w]


def toned(i, gain):
    """Its skin, and not its cloth, by that much lighter."""
    a = np.asarray(i.convert("RGB")).astype(float)
    skin = np.clip((a[..., 0] - a[..., 2]) / 50, 0, 1)[..., None]
    return Image.fromarray(np.clip(a * (1 + skin * (gain - 1)), 0, 255).astype(np.uint8))


def put_body(box, pc, stay, slot_of):
    """The console mesh with its clothes swapped for the PC's underwear body."""
    body = next(meshes for name, meshes in pc.parts["skeleton"] if name.endswith("_underwear"))
    places = fitted(pc.places, vertices_of(body), box.places)  # by the whole body, the head too
    meshes = [(pc.textures[t], tris[pc.places[tris][:, :, 2].max(1) < 66])  # without hair pins
              for t, tris in body if pc.textures[t] in slot_of]
    palettes, palette = np.zeros(len(box.places), int), 0  # the one a group sets lasts until the next
    for entry, strip in box.groups:
        palette = entry[11] or palette
        palettes[strip] = palette
    tris = np.concatenate([t for _, t in meshes])
    normals = shared(places, summed(len(places), tris, face_normals(places, tris)))
    vertices, strips = [box.raw.copy()], {}
    for name, tris in meshes:
        used = np.unique(tris)
        common = np.bincount(palettes[models.nearest(box.places, places[used])]).argmax()
        ids = np.nonzero(palettes == common)[0]
        source = ids[models.nearest(box.places[ids], places[used])]
        console = np.zeros_like(places)
        console[used] = models.unpack_normals(box.raw[source, 3])
        along = np.einsum("ij,ij->i", face_normals(places, tris), console[tris].sum(1)) > 0
        same_way = 2 * along.sum() >= len(tris)
        length = np.linalg.norm(normals[used], axis=1, keepdims=True)
        v = np.zeros((len(used), 8), np.uint32)
        v[:, :3] = words(places[used])
        v[:, 3] = models.pack_normals(normals[used] / (length + 1e-9) * (1 if same_way else -1))
        v[:, 4], v[:, 7] = box.raw[source, 4], box.raw[source, 7]
        v[:, 5:7] = words(pc.uvs[used])
        number = np.zeros(len(places), np.int64)
        number[used] = np.arange(len(used)) + sum(len(x) for x in vertices)
        vertices.append(v)
        wound = number[tris if same_way else tris[:, [0, 2, 1]]]
        strips.setdefault(slot_of[name], []).extend(tuple(int(i) for i in t) for t in wound)
    groups, textures, order = [], [], list(slot_of.values())
    for g, (entry, strip) in enumerate(box.groups):
        texture = -1
        if box.slot(g) in strips:  # the slot's first group draws the body
            texture = order.index(box.slot(g))
            strip = models.strip_of(strips.pop(box.slot(g)))
        elif box.slot(g) not in stay:
            strip = models.strip_of(head_pieces(box.places, models.triangles(strip))) or [strip[0]] * 3
        groups.append((models.with_count(entry, strip), strip))
        textures.append(texture)
    return np.vstack(vertices), groups, textures


def join_wrists(box, v, groups, textures):
    """The body's arms onto the console's hands, whose edges lie a little off their ends and move with other bones: each
    arm's end goes to its hand's edge with the hand's bones and normals, the forearm following, and a band of the arm's
    picture closes what is left between the two."""
    turn = 2 * np.pi
    palettes, palette = [], 0
    for entry, _ in groups:
        palette = entry[11] or palette
        palettes.append(palette)
    tris = [models.triangles(s) for _, s in groups]

    def edge(p, side, of_body):
        """The open edge at one wrist, in order round the arm: its vertices, their angles and their group."""
        own = [g for g, t in enumerate(textures) if (t >= 0) == of_body and tris[g]]
        corners = np.unique(np.concatenate([np.array(tris[g]).ravel() for g in own]))
        found = [e for e in open_edges(p, [t for g in own for t in tris[g]])
                 if len(e) > 4 and (p[e][:, 0] * side).min() > 0.7 * np.abs(p[:, 0]).max()]
        if len(found) != 1:
            return None
        # another part's vertex can stand for a place
        loop = np.array([corners[np.linalg.norm(p[corners] - p[i], axis=1).argmin()] for i in found[0]])
        middle = p[loop].mean(0)
        angles = np.arctan2(p[loop][:, 1] - middle[1], p[loop][:, 2] - middle[2])
        order = np.argsort(angles, kind="stable")
        return loop[order], angles[order], next(g for g in own if (np.array(tris[g]) == loop[0]).any())

    def closest(angles, at):
        return np.abs(np.angle(np.exp(1j * (angles[None] - at[:, None])))).argmin(1)

    for side in (1, -1):
        p = floats(v[:, :3])
        arm, hand = edge(p, side, True), edge(p, side, False)
        if arm is None or hand is None or palettes[arm[2]] != palettes[hand[2]]:
            continue
        (arm, arm_at, group), (hand, hand_at, _) = arm, hand
        end = p[arm].copy()
        around = np.r_[hand_at - turn, hand_at, hand_at + turn]
        move = np.stack([np.interp(arm_at, around, np.tile(p[hand][:, k], 3)) for k in range(3)], 1) - end
        # the forearm follows, less and less up to the elbow
        mine = np.arange(len(box.places), len(v))
        apart = np.linalg.norm(p[mine][:, None] - end[None], axis=2)
        share = 1 / (apart + 1e-3) ** 2
        pull = np.clip(1 - apart.min(1) / 0.16, 0, 1)
        p[mine] += share / share.sum(1, keepdims=True) @ move * (pull * pull * (3 - 2 * pull))[:, None]
        for k, h in enumerate(hand[closest(hand_at, arm_at)]):
            same = mine[apart[:, k] < 1e-4]
            p[same] = end[k] + move[k]
            v[same, 3], v[same, 7] = v[h, 3], v[h, 7]
        v[mine, :3] = words(p[mine])
        # the band, on the arm's end and the hand's edge again with the arm's picture
        again = v[hand].copy()
        again[:, 4:7] = v[arm[closest(arm_at, hand_at)], 4:7]
        first, tops, lows = len(v), len(hand), len(arm)
        v = np.vstack([v, again])
        p, normals = floats(v[:, :3]), models.unpack_normals(v[:, 3])
        i = j = 0
        while i < tops or j < lows:
            top, low = first + i % tops, int(arm[j % lows])
            next_top = hand_at[(i + 1) % tops] + turn * ((i + 1) // tops)
            next_low = arm_at[(j + 1) % lows] + turn * ((j + 1) // lows)
            if j >= lows or (i < tops and next_top <= next_low):
                i += 1
                t = top, first + i % tops, low
            else:
                j += 1
                t = top, int(arm[j % lows]), low
            face = np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])
            if np.linalg.norm(face) > 1e-9:
                tris[group].append(t if face @ normals[list(t)].sum(0) > 0 else (t[0], t[2], t[1]))
        strip = models.strip_of(tris[group])
        groups[group] = models.with_count(groups[group][0], strip), strip
    return v


def match_arms(v, groups, textures, pictures, hand_texture):
    """The arms' pictures take the colours of the console's hands at the wrist, and lose them towards the elbow."""
    p, uv = floats(v[:, :3]), floats(v[:, 5:7])
    reach = np.abs(p[:, 0]).max()
    tris = [np.array(models.triangles(s), int).reshape(-1, 3) for _, s in groups]

    def soft(pixels, at):  # the mean of a few texels
        h, w = pixels.shape[:2]
        return np.mean([texels_at(pixels, at + [i / w, j / h]) for i in (-1, 0, 1) for j in (-1, 0, 1)], axis=0)

    hands = np.unique(np.concatenate([t.ravel() for t, k in zip(tris, textures) if k < 0]))
    hands = hands[np.abs(p[hands, 0]) > 0.6 * reach]
    for k in sorted({k for k in textures if k >= 0}):
        own = np.concatenate([t for t, at in zip(tris, textures) if at == k])
        used = np.unique(own)
        used = used[np.abs(p[used, 0]) > 0.6 * reach]
        if not len(used):
            continue
        apart = np.linalg.norm(p[used][:, None] - p[hands][None], axis=2)
        joined = apart.min(1) < 1e-4
        if not joined.any():
            continue
        wrist, beside = used[joined], hands[apart.argmin(1)[joined]]
        pixels = np.asarray(pictures[k].convert("RGB")).astype(float)
        h, w = pixels.shape[:2]
        gain = np.clip(soft(hand_texture.astype(float), uv[beside]) / np.maximum(soft(pixels, uv[wrist]), 1), 0.65, 1.35)
        elbow, end = 0.5 * reach, np.abs(p[wrist, 0]).mean()
        total, count, elsewhere = np.zeros((h, w, 3)), np.zeros((h, w)), np.zeros((h, w), bool)
        for t in own:
            corners = uv[t] * [w, h] - 0.5
            low, high = np.floor(corners.min(0) - 1).astype(int), np.ceil(corners.max(0) + 1).astype(int)
            x, y = np.meshgrid(np.arange(low[0], high[0] + 1), np.arange(low[1], high[1] + 1))
            m = np.vstack([corners.T, np.ones(3)])
            size = abs(np.linalg.det(m))
            if size < 1e-9:
                continue
            share = np.einsum("ij,jkl->ikl", np.linalg.inv(m), np.stack([x, y, np.ones_like(x)]).astype(float))
            longest = np.linalg.norm(corners - np.roll(corners, 1, 0), axis=1).max()
            inside = share.min(0) > -1.5 / max(size / longest, 1.5)  # and a texel round it
            if not inside.any():
                continue
            share = np.clip(share[:, inside], 0, 1)
            at = (share / share.sum(0)).T @ p[t]
            rows, columns = y[inside] % h, x[inside] % w
            if np.abs(at[:, 0]).max() < elbow:
                elsewhere[rows, columns] = True
                continue
            near = np.clip((np.abs(at[:, 0]) - elbow) / (end - elbow), 0, 1)
            near = near * near * (3 - 2 * near)
            weight = 1 / (((at[:, None, 1:] - p[wrist][None, :, 1:]) ** 2).sum(-1) + 2e-5)
            np.add.at(total, (rows, columns), 1 + (weight @ gain / weight.sum(1, keepdims=True) - 1) * near[:, None])
            np.add.at(count, (rows, columns), 1)
        mine = (count > 0) & ~elsewhere
        pixels[mine] *= total[mine] / count[mine][:, None]
        pictures[k] = Image.fromarray(np.clip(pixels, 0, 255).round().astype(np.uint8))
    return pictures


def undressed(disc, box, pc, names, head_texture, hand_texture):
    """The console's head and hands on the PC's body: the collar drawn up to the head's edge, a band of skin between
    them, the arms joined to the hands, and the body's skin in the head's tone."""
    stay, clothes = sort_slots(box)
    v, groups, textures = put_body(box, pc, stay, dict(zip(names, clothes)))
    p, uv = floats(v[:, :3]), floats(v[:, 5:7])
    tris = [models.triangles(s) for _, s in groups]
    skin = textures.index(0)

    def in_order(loop):
        middle = p[loop].mean(0)
        angles = np.arctan2(p[loop][:, 0] - middle[0], p[loop][:, 2] - middle[2])
        return [loop[i] for i in np.argsort(angles, kind="stable")], np.sort(angles)

    def along(loop, angles, values, at):
        turn = 2 * np.pi
        return np.stack([np.interp(at, np.r_[angles - turn, angles, angles + turn], np.tile(values[loop][:, k], 3))
                         for k in range(3)], 1)

    is_head = [struct.unpack_from("<H", entry)[0] == 0 for entry, _ in groups]
    head, head_at = in_order(neck_opening(p, [t for g, h in enumerate(is_head) if h for t in tris[g]]))
    body, body_at = in_order(neck_opening(p, [t for g, x in enumerate(textures) if x >= 0 for t in tris[g]]))
    # the collar most of the way to the head's edge, what is near it following
    collar = p[body].copy()
    move = (along(head, head_at, p, body_at) - collar) * 0.6
    mine = np.arange(len(box.places), len(v))
    apart = np.linalg.norm(p[mine][:, None] - collar[None], axis=2)
    pull = np.clip(1 - apart.min(1) / 0.07, 0, 1)
    p[mine] += move[apart.argmin(1)] * (pull * pull * (3 - 2 * pull))[:, None]
    v[mine, :3] = words(p[mine])
    # the collar's normals half the head's, so the light runs over the join
    normals = models.unpack_normals(v[:, 3])
    normals /= np.linalg.norm(normals, axis=1, keepdims=True) + 1e-9
    for j, i in enumerate(body):
        same = mine[np.linalg.norm(p[mine] - p[i], axis=1) < 1e-4]
        n = normals[i] + along(head, head_at, normals, body_at[j:j + 1])[0]
        v[same, 3] = models.pack_normals(n[None])[0]
        normals[same] = n / np.linalg.norm(n)
    # the band's one colour: a plain bit of the body's skin
    skin_tris = np.array(tris[skin])
    used = np.unique(skin_tris)
    used = used[p[used][:, 1] > 0.36]
    colours = texels_at(np.asarray(picture(disc, names[0]).convert("RGB")).astype(float), uv[used])
    is_skin = (colours[:, 0] - colours[:, 2] > 30) & (colours[:, 0] > 110)
    body_tone = np.median(colours[is_skin], axis=0)
    plain = used[is_skin][np.abs(colours[is_skin] - body_tone).sum(1).argmin()]
    # the collar's texels can lie on the texture's background: drawn in a little
    own = [i for i in mine if any(np.linalg.norm(p[i] - p[j]) < 1e-4 for j in body)]
    drawn_in = uv.copy()
    for i in own:
        beside = [j for j in np.unique(skin_tris[(skin_tris == i).any(1)]) if j not in own]
        if beside:
            drawn_in[i] = uv[i] + 0.15 * (uv[beside].mean(0) - uv[i])
    v[own, 5:7] = words(drawn_in[own])
    # the band, on vertices of its own at the two edges
    edges = v[head + body].copy()
    edges[:, 5:7] = v[plain, 5:7]
    first, tops, lows = len(v), len(head), len(body)
    v, p, normals = np.vstack([v, edges]), np.vstack([p, p[head + body]]), np.vstack([normals, normals[head + body]])
    band, i, j = [], 0, 0
    while i < tops or j < lows:
        top, low = first + i % tops, first + tops + j % lows
        next_top = head_at[(i + 1) % tops] + 2 * np.pi * ((i + 1) // tops)
        next_low = body_at[(j + 1) % lows] + 2 * np.pi * ((j + 1) // lows)
        if j >= lows or (i < tops and next_top <= next_low):
            i += 1
            t = top, first + i % tops, low
        else:
            j += 1
            t = top, first + tops + j % lows, low
        outward = np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]) @ normals[list(t)].sum(0) > 0
        band.append(t if outward else (t[0], t[2], t[1]))
    strip = models.strip_of(tris[skin] + band)
    groups[skin] = models.with_count(groups[skin][0], strip), strip
    v = join_wrists(box, v, groups, textures)
    gain = np.clip(np.median(texels_at(head_texture.astype(float), uv[head]), axis=0) / body_tone, 0.6, 1.5)
    pictures = [toned(picture(disc, n), gain) for n in names]
    return v, groups, textures, match_arms(v, groups, textures, pictures, hand_texture)


# --- who is who -------------------------------------------------------------------------------------------------------


class Character:
    def __init__(self, meshes, name, model, body, head=None, underwear=None, skeleton=None, gun=None):
        """meshes: the console's, each by its (vertices, indices)."""
        self.meshes, self.name, self.model = meshes, name, model
        self.dressed = [("body", body)] + ([("heads", head)] if head else [])
        self.underwear, self.skeleton, self.gun = underwear, skeleton, gun


CHARACTERS = [
    Character([(1661, 3694)], "partygirl01", "party_girl_01", "party_girl_01_reference", underwear="party_girl_01_underwear"),
    Character([(1541, 3482)], "partygirl02", "party_girl_02", "party_girl_02_reference", underwear="party_girl_02_underwear"),
    Character([(1589, 3527)], "partygirl03", "party_girl_03", "party_girl_03_reference", underwear="party_girl_03_underwear"),
    Character([(1721, 3894)], "partygirl04", "party_girl_01", "party_girl_01_reference", underwear="party_girl_01_underwear"),
    Character([(1909, 4234)], "servant", "servant_girl_01", "servant_girl_01_reference", underwear="servant_girl_01_underwear"),
    Character([(1858, 4140)], "bathgirl", "bath_girl", "bath_girl"),
    Character([(1922, 4363)], "kiko_party", "kiko_party", "kiko_party", underwear="kiko_party_underwear"),
    Character([(2371, 5424)], "kiko_party_b", "kiko_party", "kiko_party", underwear="kiko_party_underwear"),
    Character([(3000, 6413)], "kiko_combat", "kiko_combat", "kiko_combat", underwear="kiko_party_underwear"),
    Character([(3775, 8744)], "kiko_combat_b", "kiko_combat", "kiko_combat", underwear="kiko_party_underwear"),
    Character([(1937, 4478)], "dominique", "dominique", "dominique", skeleton="dominique_skeleton"),
    Character([(2209, 5146)], "dominique_b", "dominique", "dominique", skeleton="dominique_skeleton"),
    *(Character([m], f"castleguard{n}", "castle_guard", "castle_guard_body_lod0", f"castle_guard_head{n}_lod0",
                skeleton="castle_guard_skeleton_reference", gun="castle_guard_glock_lod0")
      for m, n in (((1437, 3211), 1), ((1436, 3219), 3), ((1359, 3076), 2))),
    *(Character([m], f"guest{n}", "party_guy", "party_guy", f"party_guy_head_{n}", skeleton="party_guy_skeleton")
      for m, n in (((1257, 2876), 1), ((1259, 2887), 2))),
    Character([(1417, 3277)], "drake", "drake", "drake"),
    Character([(1523, 3435)], "drake_suit", "drake_suit", "drake_suit", skeleton="drake_suit_skeleton"),
    Character([(1663, 3687)], "rook", "rook", "rook", skeleton="rook_skeleton"),
    Character([(1553, 3591)], "bond_tux", "NEW_bond", "NEW_bond_tux", "NEW_bond_head"),
    Character([(1654, 3698)], "mayhew", "mayhew", "mayhew_lod0", skeleton="mayhew_skeleton"),
    Character([(1789, 3663), (1793, 3683), (1804, 3661), (1790, 3651)], "security", "security_guard", "security_guard_lod0",
              skeleton="security_guard_skeleton"),
    *(Character(m, "blackops", "black_ops", "black_ops_lod0", f"black_ops_head_{n}_lod0", skeleton="black_ops_skeleton")
      for m, n in (([(1924, 3946), (1923, 3946)], 1), ([(2210, 4429)], 2))),
    *(Character([m], "snowguard", "snow_guard", "snow_troop_body_lod0", f"snow_troop_head_0{n}_lod0",
                skeleton="snowguard_skeleton_REFERENCE")
      for m, n in (((1482, 3136), 1), ((1533, 3366), 2), ((1550, 3419), 3))),
    *(Character(m, "yakuza", "yakuza", f"yakuza_body_{c}_lod0", f"yakuza_head_0{n}_lod0", skeleton="skeleton_REFERENCE")
      for m, c, n in (([(1602, 3472)], "vest", 4), ([(1577, 3388)], "vest", 1), ([(1688, 3547), (2123, 4404)], "coat", 2))),
    *(Character([m], "phoenix", "phoenix_elite", "pheonix_elite_lod0", f"pheonix_elite_head_{n}_lod0",
                skeleton="pheonix_elite_skeleton")
      for m, n in (((1720, 3790), 1), ((1716, 3758), 2), ((1590, 3571), 3))),
    Character([(2079, 4266)], "ninja", "ninja", "ninja", skeleton="ninja_skeleton"),
    Character([(1146, 2418), (1061, 2214)], "hazmat", "hazmat_heavy", "hazmat_heavy_lod0", skeleton="hazmat_heavy_skeleton"),
    Character([(1480, 3333)], "sniper", "commando", "commando_lod0", "commando_head_2_lod0", skeleton="commando_skeleton"),
]
BY_COUNT = ("security", "blackops", "snowguard", "yakuza", "phoenix", "hazmat")  # named with their vertex count
GOWNS = ("kiko_party", "kiko_party_b", "dominique", "dominique_b")
TROUSERS = (3000, 6413)  # Kiko's combat suit

# the girls whose console heads go on the PC's bodies: a level with them, their head's and hands' textures there, the underwear's
GIRLS = {
    "partygirl01": ("01000097", 242, 210, ("underwear_girl_01_skin", "underwear_girl_01_bra")),
    "partygirl02": ("01000097", 259, 210, ("underwear_girl_02_skin", "underwear_girl_02_bra")),
    "partygirl03": ("01000097", 269, 210, ("underwear_girl_03_skin", "underwear_girl_03_bra")),
    "partygirl04": ("01000097", 202, 210, ("underwear_girl_01_skin", "underwear_girl_01_bra")),
    "servant": ("01000093", 293, 296, ("servant_skin_underwear", "servant_dress_underwear")),
}

# the PC's multiplayer Q and Zoe, each on the console fighter nearest in build
FIGHTERS = [("mp_q", "player/MP_Q/MP_q", 0x2000857), ("mp_zoe", "player/MP_Zoe/mp_zoe", 0x200089C)]
FIGHTERS_LEVEL = "010000f9"


def copies(xbox, key):
    """Each distinct copy of a console mesh in the missions."""
    seen = {}
    for p in xbox.missions():
        for o in p.meshes():
            if struct.unpack_from("<2I", p.data, o + 8) == key:
                box = models.BoxMesh(p.data, o)
                seen.setdefault(box.bytes, box)
    return list(seen.values())


def make(disc, xbox, out):
    bare = BareLegs(copies(xbox, TROUSERS)[0])
    pcs = {}
    for c in CHARACTERS:
        if c.model not in pcs:
            pcs[c.model] = models.PcModel(disc.model(c.model))
        for key in c.meshes:
            for n, box in enumerate(copies(xbox, key)):
                base = c.name + (str(key[0]) if c.name in BY_COUNT else "") + (f"_{n}" if n else "")
                print("character", base, flush=True)
                make_one(disc, box, pcs[c.model], c, os.path.join(out, base), bare)
    for name, (level, head, hands, names) in GIRLS.items():
        package, c = xbox.level(level), next(c for c in CHARACTERS if c.name == name)
        print("x-ray view of", name, flush=True)
        box = models.BoxMesh(package.data, package.mesh(*c.meshes[0]))
        v, groups, textures, pictures = undressed(disc, box, pcs[c.model], names, box_texture(package, head),
                                             box_texture(package, hands))
        write(os.path.join(out, name + ".xray.xrm"), XBOX_XRAY, box, v, groups, pictures, textures)


NECK = frozenset(range(48, 62))  # the vertices round the back and the sides of Kiko's neck, in her combat model


def neck_with_head(groups):
    """The PC model gives those of the neck the eyes' picture, which shows as a seam under the head: the head's instead."""
    def faces(strip):
        each = [(b, a, c) if i & 1 else (a, b, c) for i, (a, b, c) in enumerate(zip(strip, strip[1:], strip[2:]))]
        return [f for f in each if len(set(f)) == 3]

    def strip_of(some):
        strip = []
        for a, b, c in some:
            if strip:
                strip += [strip[-1], a]
                if len(strip) & 1:
                    strip.append(a)
            strip += [a, b, c]
        return strip

    eyes, head = 0, 2
    neck = [f for f in faces(groups[eyes][1]) if set(f) <= NECK]
    if len(neck) != 12:
        raise ValueError(f"Kiko's neck has {len(neck)} faces, not 12")
    now = {eyes: strip_of([f for f in faces(groups[eyes][1]) if f not in neck]), head: strip_of(faces(groups[head][1]) + neck)}
    fixed = []
    for i, (entry, strip) in enumerate(groups):
        if i in now:
            strip, entry = now[i], bytearray(entry)
            struct.pack_into("<I", entry, 4, len(strip) - 2)
        fixed.append((bytes(entry), strip))
    return fixed


def make_one(disc, box, pc, c, base, bare):
    long = c.name in GOWNS
    off = dict(gown="off", bare=bare) if long else {}

    def save(kind, use, wanted, change=lambda i: i, **how):
        v, groups, names = convert(disc, box, pc, c.dressed, wanted, **how)
        if c.name.startswith("kiko_combat") and kind == "pcxray":
            groups = neck_with_head(groups)
        write(f"{base}.{kind}.xrm", use, box, v, groups, [change(picture(disc, n)) for n in names])

    save("pc", PC_BODY, c.dressed, gown="worn" if long else None)
    if c.underwear:
        save("pcxray", PC_XRAY, [("skeleton", c.underwear)], **off)
    if c.skeleton:
        save("bones", SKELETON if c.gun else PC_SKELETON, [("skeleton", c.skeleton)], **off)
    if c.gun:
        save("gun", GUN, [("weapons", c.gun)], lighter, rigid=True)
    if c.name in KIKO_GOWN:
        v, groups, names, textures = without_gown(disc, box, pc, KIKO_GOWN[c.name], c.dressed, [("skeleton", c.underwear)], bare)
        write(base + ".xray.xrm", XBOX_XRAY, box, v, groups, [picture(disc, n) for n in names], textures)


def fit_combat(out):
    """Kiko's x-ray model in Countdown fitted to her outfit's own proportions, and joined at the neck and the ankles."""
    import fit_countdown_model as fitting  # in tools/xray, as make_xray is

    fitted = {}
    try:
        for name in fitting.NAMES:
            with open(os.path.join(out, name), "rb") as f:
                body = fitting.Mesh.read(fitting.match_proportions(fitting.repair(f.read())))
            with open(os.path.join(out, name.replace(".pcxray.", ".pc.")), "rb") as f:
                fitted[name] = fitting.fit(body, fitting.Mesh.read(f.read())).write()
    except (ValueError, AssertionError, OSError) as e:  # another edition's models: they stay as they are
        print("Kiko's x-ray model stays as made:", e)
        return
    for name, data in fitted.items():
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)


def make_fighters(disc, xbox, out):
    package = xbox.level(FIGHTERS_LEVEL)
    for name, model, number in FIGHTERS:
        print("fighter", name, flush=True)
        pc, box = models.PcModel(disc.model(model)), models.BoxMesh(package.data, package.mesh_numbered(number))
        body = next([(part, found[0][0])] for part, found in pc.parts.items() if found and found[0][1])
        v, groups, names = convert(disc, box, pc, body, body)
        write(os.path.join(out, name + ".fighter.xrm"), FIGHTER, box, v, groups, [picture(disc, n) for n in names])


def make_textures(disc, out):
    """What fits the console's models as it is."""
    for console, pc in make_xray.SWAPS.items():
        i = disc.picture(pc)
        with open(os.path.join(out, console + ".xry"), "wb") as f:
            f.write(b"XRY1" + struct.pack("<II", *i.size) + make_xray.levels(i))
