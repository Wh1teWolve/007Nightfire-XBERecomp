"""What the body tools work on: a character's x-ray body as vertices, triangles by group and pictures, and the console's
own mesh and pictures it goes with. All of it comes from the player's own discs."""
import struct

import numpy as np
from PIL import Image

import models

TURN = 2 * np.pi

# each console mesh's level and its count of vertices and indices
MESHES = {
    "zoe_party": ("01000097", (1870, 4150)), "kiko_tokyo": ("01000093", (2042, 4520)), "reporter": ("010000e5", (2034, 4603)),
    "business_a": ("010000e9", (2169, 4738)), "business_b": ("010000e9", (1878, 4185)),
    "dominique": ("01000097", (1937, 4478)), "dominique_b": ("01000097", (2209, 5146)),
    "dominique_party": ("01000097", (2267, 5028)), "dominique_jacket": ("010000e9", (2481, 5752)),
    "partygirl01": ("01000097", (1661, 3694)), "partygirl02": ("01000097", (1541, 3482)),
    "partygirl03": ("01000097", (1589, 3527)), "partygirl04": ("01000097", (1721, 3894)),
    "servant": ("01000093", (1909, 4234)),
    "kiko_party": ("01000097", (1922, 4363)), "kiko_party_b": ("01000097", (2371, 5424)),
    "kiko_combat": ("0100011d", (3000, 6413)), "kiko_combat_b": ("0100011d", (3775, 8744)),
}

# the names of the pictures in each one's texture slots
SLOTS = {
    "kiko_tokyo": ("Kikoface6", "neweyelash2", "kikotonguesmall", "Kikoeye", "Kikoarmsandlegs", "Kiko_jacket2", "skin",
        "grey", "Generic_black", "kikohand", "Kikohair1", "Kikolonghair6", "Kikolonghair3"),
    "kiko_party": ("Kikoface6", "neweyelash2", "kikotonguesmall", "Kikoeye", "Kikodress2", "Kikoface5", "lowerdress",
        "kikoarmtemp", "kikofeet", "kikohand2", "Generic_black", "Kikohair1", "Kikolonghair6", "Kikolonghair3"),
    "dominique": ("dom_facetexture", "neweyelash2", "domeye", "kikotonguesmall", "dominique_body", "domhair_fans",
        "Domhands", "domlegs", "domfeet_temp2", "dom_longhair2", "diamond", "necklace", "pendant"),
    "dominique_party": ("Zoe_head_2563", "Zoe_lashes", "partygirl04_eyeball", "kikotonguesmall", "zoe_Arms_n_Legs2", "",
        "zoe_partydress_red2", "zoe_partydress_spec", "zoe_reflect3", "zoe_hand_64"),
    "zoe_party": ("Zoe_head_2563", "Zoe_lashes", "partygirl04_eyeball", "kikotonguesmall", "zoe_Arms_n_Legs2",
        "zoe_partydress_red2", "zoe_hand_64"),
    "partygirl04": ("partygirl04_head04", "Zoe_lashes", "partygirl04_eyeball", "kikotonguesmall", "partygirl04_dress",
        "female_chest", "female_back", "female_Arms_n_Legs", "female_hand_128", "partygirl04_hair", "partygirl04_hair2",
        "partygirl04_feet"),
    "partygirl01": ("partygirl01_head01", "Zoe_lashes", "Jackal_eyeball", "kikotonguesmall", "female_Arms_n_Legs",
        "partygirl01_dress", "female_chest", "female_back", "female_hand_128", "Partygirl01_hair", "Partygirl01_necklace"),
    "partygirl02": ("partygirl02_head02", "Zoe_lashes", "eyeball_brown2", "kikotonguesmall", "partygirl02_dress",
        "female_Arms_n_Legs", "partygirl02_shoe", "partygirl02_hair", "female_chest", "female_back", "female_hand_128"),
    "partygirl03": ("partygirl03_head", "partygirl03_hair", "partygirl04_feet", "female_Arms_n_Legs",
        "partygirl03_dress", "partygirl03_chest", "partygirl03_back", "female_hand_128", "Zoe_lashes", "partygirl04_eyeball",
        "kikotonguesmall"),
    "reporter": ("Reporter_head", "Zoe_lashes", "servant2_eye", "kikotonguesmall", "Reporter_feet",
        "Reporter_Arms_n_Legs", "Reporter_torso", "female_hand", "Reporter_glasses"),
    "business_a": ("Businessgirl_a_head2", "neweyelash2", "servant2_eye", "kikotonguesmall2", "new_jacket", "sleeve",
        "domhair2", "business_skirt", "domunder", "domhair", "business_legs", "business_hands", "domfeet_temp2"),
    "business_b": ("Business_b_head", "neweyelash2", "domeye", "kikotonguesmall", "hair", "female_hand_128",
        "Business_b_jacket", "Business_b_chest", "Business_b_armsandlegs", "businesshair", "grey", "Generic_black"),
    "dominique_jacket": ("dom_facetexture", "neweyelash2", "domeye", "kikotonguesmall", "dom_jacket2", "dom_skirt",
        "dom_refect", "domhair_fans", "domlegs", "dom_longhair2", "Dom_hands", "dom_boots"),
    "servant": ("servantface_newhair2", "neweyelash2", "servanteye", "kikotonguesmall", "servant_bod256", "servanthands",
        "servant_legs", "servant_feet", "platforms", "hair_toggle", "servant_whisp", "servant_whisp2", "underdress"),
    "dominique_b": ("dom_facetexture", "neweyelash2", "domeye", "kikotonguesmall", "dominique_body", "", "",
        "domhair_fans", "Domhands", "domlegs", "domfeet_temp2", "dom_longhair2", "diamond", "necklace", "pendant"),
    "kiko_party_b": ("Kikoface6", "neweyelash2", "kikotonguesmall", "Kikoeye", "Kikodress2", "Kikoface5", "", "",
        "lowerdress", "", "kikoarmtemp", "kikofeet", "kikohand2", "Generic_black", "Kikohair1", "Kikolonghair6",
        "Kikolonghair3"),
}


# --- pictures ---------------------------------------------------------------------------------------------------------


def dxt1(data, w, h):
    """The first level of a picture, as RGBA."""
    wide, high = max(w // 4, 1), max(h // 4, 1)
    blocks = np.frombuffer(bytes(data[:wide * high * 8]), [("c0", "<u2"), ("c1", "<u2"), ("i", "<u4")])
    a, b = colours(blocks["c0"]), colours(blocks["c1"])
    four = (blocks["c0"] > blocks["c1"])[:, None]
    palette = np.stack([a, b, np.where(four, (2 * a + b) // 3, (a + b) // 2), np.where(four, (a + 2 * b) // 3, 0)], 1)
    rgb = texels(palette, blocks["i"], wide, high)
    return np.concatenate([rgb, np.full(rgb.shape[:2] + (1,), 255)], 2).astype(np.uint8)[:h, :w]


def dxt3(data, w, h):
    """The same of one with four bits of see-through a texel."""
    wide, high = max(w // 4, 1), max(h // 4, 1)
    each = np.frombuffer(data[:wide * high * 16], np.uint8).reshape(-1, 16)
    blocks = np.frombuffer(each[:, 8:].tobytes(), [("c0", "<u2"), ("c1", "<u2"), ("i", "<u4")])
    a, b = colours(blocks["c0"]), colours(blocks["c1"])
    rgb = texels(np.stack([a, b, (2 * a + b) // 3, (a + 2 * b) // 3], 1), blocks["i"], wide, high)
    low = each[:, :8]
    alpha = np.stack([low & 15, low >> 4], 2).reshape(-1, 16) * 17
    alpha = alpha.reshape(high, wide, 4, 4).transpose(0, 2, 1, 3).reshape(high * 4, wide * 4)
    return np.dstack([rgb, alpha]).astype(np.uint8)[:h, :w]


def colours(c):
    c = c.astype(np.int32)
    return np.stack([(c >> 11 & 31) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31], 1)


def texels(palette, chosen, wide, high):
    chosen = (chosen[:, None] >> (2 * np.arange(16))) & 3
    out = np.take_along_axis(palette, chosen[..., None].astype(np.int64), 1)
    return out.reshape(high, wide, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(high * 4, wide * 4, 3)


class Console:
    """The console's meshes and pictures, read when asked for."""

    def __init__(self, xbox):
        self.xbox, self.boxes, self.found = xbox, {}, {}

    def __getstate__(self):
        """What another process needs: everything read, without the levels."""
        for name in SLOTS:
            self.mesh(name), self.pictures(name)
        return dict(xbox=None, boxes=self.boxes, found=self.found)

    def place(self, name):
        level, counts = MESHES[name]
        package = self.xbox.level(level)
        return package, package.mesh(*counts)

    def mesh(self, name):
        if name not in self.boxes:
            package, at = self.place(name)
            self.boxes[name] = models.BoxMesh(package.data, at)
        return self.boxes[name]

    def pictures(self, name):
        """By texture slot: each name's last picture before the mesh."""
        if name not in self.found:
            package, mesh_at = self.place(name)
            data, by_name = package.data, {}
            for at, w, h in package.textures():
                by_name.setdefault(models.text(data, at + 0x34, 32), []).append((at, w, h))
            out = {}
            for slot, wanted in enumerate(SLOTS[name]):
                copies = by_name.get(wanted, [])
                copies = [c for c in copies if c[0] < mesh_at] or copies
                if copies:
                    at, w, h = copies[-1]
                    size, levels, kind = (struct.unpack_from("<I", data, at + k)[0] for k in (8, 0x14, 0x18))
                    decode = dxt3 if levels == 4 or kind == 4 and size > w * h else dxt1
                    out[slot] = decode(data[at + 0x58:at + 0x58 + w * h], w, h)
            self.found[name] = out
        return self.found[name]


console = None  # the Console of this run


def use(what):
    """what: the Xbox version's levels, or a Console."""
    global console
    console = what if isinstance(what, Console) else Console(what)
    return console


def pictures(name):
    return console.pictures(name)


def plain(colour):
    return np.full((4, 4, 4), (*colour, 255), np.uint8)


# --- bodies -----------------------------------------------------------------------------------------------------------


def unpack(n):
    v = models.unpack_normals(n)
    return v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-9)


def parts(V):
    """Places, normals and picture places of packed vertices."""
    return V[:, :3].copy().view("f4").astype(float), unpack(V[:, 3]), V[:, 5:7].copy().view("f4").astype(float)


def tris(strip):
    return np.array(models.triangles([int(i) for i in strip]), int).reshape(-1, 3)


class Mesh:
    """V: packed vertices; P, N, U: their places, normals and picture places. By group: e the entry, slot, T the
    triangles, gt the number of its own picture (pics) or -1 for the console's."""

    def take(self, box, gt, pics):
        self.V, self.nv = box.raw.copy(), len(box.raw)
        self.e, self.T = [bytes(e) for e, _ in box.groups], [tris(s) for _, s in box.groups]
        self.slot, self.gt, self.pics = [struct.unpack_from("<H", e)[0] for e in self.e], gt, pics
        self.P, self.N, self.U = parts(self.V)


class Box(Mesh):
    """A console character as she is dressed."""

    def __init__(self, name):
        box = console.mesh(name)
        self.take(box, [-1] * len(box.groups), [])


class File:
    """An .xrm file's parts."""

    def __init__(self, data):
        self.magic, self.use, self.nv, self.ni, self.key, size = struct.unpack_from("<4s5I", data, 0)
        self.box = models.BoxMesh(data[24:24 + size] + b"\0" * 64, 0)
        p = 24 + size
        count = struct.unpack_from("<I", data, p)[0]
        self.gt = list(struct.unpack_from(f"<{count}i", data, p + 4))
        p += 4 + 4 * count
        count = struct.unpack_from("<I", data, p)[0]
        p += 4
        self.pictures = []
        for _ in range(count):
            w, h, size = struct.unpack_from("<3I", data, p)
            self.pictures.append((w, h, data[p + 12:p + 12 + size]))
            p += 12 + size

    def packed(self, V, groups):
        """The file again with other vertices and (entry, strip) groups."""
        strips = np.array([i for _, s in groups for i in s], "<u2")
        head = bytearray(self.box.header)
        struct.pack_into("<3I", head, 8, len(V), len(strips), len(groups))
        entries = b"".join(models.with_count(e, s) for e, s in groups)
        mesh = bytes(head) + V.astype("<u4").tobytes() + b"\0" * 3 + strips.tobytes() + b"\0" * 3 + entries
        out = struct.pack("<4s5I", self.magic, self.use, self.nv, self.ni, self.key, len(mesh)) + mesh
        out += struct.pack(f"<I{len(self.gt)}iI", len(self.gt), *self.gt, len(self.pictures))
        return out + b"".join(struct.pack("<3I", w, h, len(d)) + d for w, h, d in self.pictures)


class Body(Mesh):
    """An x-ray body from its file."""

    def __init__(self, data):
        self.file = File(data)
        self.take(self.file.box, self.file.gt, [dxt1(d, w, h) for w, h, d in self.file.pictures])
        self.nv = self.file.nv


def boundary(P, triangles):
    """The loops of open edges, as lists of vertices; what lies within a millimetre is one place."""
    where = models.welded(P, 1000)
    vertex = {}
    for i, w in enumerate(where):
        vertex.setdefault(w, i)
    count = {}
    for t in triangles:
        a = [where[i] for i in t]
        for i in range(3):
            edge = tuple(sorted((a[i], a[(i + 1) % 3])))
            count[edge] = count.get(edge, 0) + 1
    beside = {}
    for (a, b), n in count.items():
        if n == 1 and a != b:
            beside.setdefault(a, []).append(b)
            beside.setdefault(b, []).append(a)
    loops, seen = [], set()
    for start in beside:
        if start in seen:
            continue
        loop = [start]
        seen.add(start)
        while True:
            following = [w for w in beside[loop[-1]] if w not in seen]
            if not following:
                break
            loop.append(following[0])
            seen.add(following[0])
        loops.append([vertex[w] for w in loop])
    return loops
