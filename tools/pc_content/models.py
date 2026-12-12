"""The PC version's models (.mdl: Half-Life's, version 14) and the Xbox version's meshes (KXE)."""
import struct

import numpy as np

# --- the PC's ---------------------------------------------------------------------------------------------------------


def euler(x, y, z):
    sx, cx, sy, cy, sz, cz = np.sin(x), np.cos(x), np.sin(y), np.cos(y), np.sin(z), np.cos(z)
    return np.array([[cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz],
                     [cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz], [-sy, sx * cy, cx * cy]])


def text(b, at, size):
    return b[at:at + size].split(b"\0")[0].decode("latin1")


class PcModel:
    """Bones, animations and vertices, in inches, Z up."""

    def __init__(self, b):
        self.b = b
        count, at = self.word(0x8C), self.word(0x90)
        # each bone: name, parent, rest (place, then angles), the scale of its animations' numbers
        self.bones = [(text(b, o, 32), self.word(o + 32), struct.unpack_from("<6f", b, o + 64), struct.unpack_from("<6f", b, o + 88))
                      for o in range(at, at + count * 112, 112)]
        count, at = self.word(0xA4), self.word(0xA8)
        self.animations = {}
        for o in range(at, at + count * 188, 188):
            numbers = struct.unpack_from("<37i", b, o + 36)
            self.animations.setdefault(text(b, o, 32), dict(fps=struct.unpack_from("<f", b, o + 32)[0], frames=numbers[5], data=numbers[22]))
        self.textures = [text(b, self.word(0xB8) + i * 0x88 + 0x40, 64) for i in range(self.word(0xB4))]
        n = self.word(0xFC)
        floats = lambda field, wide: np.frombuffer(b, "<f4", n * wide, self.word(field)).reshape(n, wide)
        self.places, self.normals = floats(0x108, 4)[:, :3].copy(), floats(0x10C, 4)[:, :3]
        self.uvs, self.weights = floats(0x110, 2).copy(), floats(0x118, 4)
        slots = np.frombuffer(b, "u1", n * 4, self.word(0x11C)).reshape(n, 4)
        indices = np.frombuffer(b, "<u2", self.word(0x100), self.word(0x104)).astype(np.int64)
        # body part: its models, each a name and meshes of (texture, triangles)
        self.parts, self.vertex_bones = {}, np.zeros((n, 4), int)
        for p in range(self.word(0xCC)):
            o = self.word(0xD0) + p * 76
            models, _, first = struct.unpack_from("<3I", b, o + 64)
            self.parts[text(b, o, 64)] = [self.read_model(first + m * 0x84, slots, indices) for m in range(models)]
        self.vertex_bones[self.weights == 0] = 0

    def word(self, at):
        return struct.unpack_from("<i", self.b, at)[0]

    def read_model(self, o, slots, indices):
        meshes = []
        for k in range(24):
            e = self.word(o + 0x24 + 4 * k)
            if not e:
                continue
            texture, count, at = struct.unpack_from("<3I", self.b, e)
            for r in range(at, at + count * 32, 32):
                palette = np.array(list(self.b[r:r + 24]) + [255] * 232)
                start, size, low, high = struct.unpack_from("<4H", self.b, r + 24)
                self.vertex_bones[low:high + 1] = palette[slots[low:high + 1]]
                meshes.append((texture, indices[start:start + size].reshape(-1, 3)))
        return text(self.b, o, 64), meshes

    def meshes(self):
        """(texture, triangles) of all parts that have any."""
        return [(self.textures[t], tris) for models in self.parts.values() for _, meshes in models for t, tris in meshes if len(tris)]

    def pick(self, wanted):
        """The meshes of some (body part, model) pairs."""
        out = []
        for part, name in wanted:
            out += next(meshes for model, meshes in self.parts[part] if model.lower() == name.lower())
        return out

    def pose(self, animation, frame):
        """Each bone's place and angles at a frame: Half-Life's packed runs of numbers."""
        b, out = self.b, []
        for i, (_, _, rest, scale) in enumerate(self.bones):
            at = self.animations[animation]["data"] + i * 12
            offsets, row = struct.unpack_from("<6H", b, at), []
            for j in range(6):
                v = rest[j]
                if offsets[j]:
                    a, k = at + offsets[j], frame
                    while k >= b[a + 1]:
                        if not b[a + 1]:
                            raise ValueError(f"{animation} has no frame {frame}")
                        k -= b[a + 1]
                        a += 2 + b[a] * 2
                    v += struct.unpack_from("<h", b, a + 2 + 2 * min(k, b[a] - 1))[0] * scale[j]
                row.append(v)
            out.append(row)
        return np.array(out)

    def world(self, pose):
        out = []
        for (_, parent, _, _), v in zip(self.bones, pose):
            m = np.eye(4)
            m[:3, :3], m[:3, 3] = euler(*v[3:6]), v[:3]
            out.append(m if parent < 0 else out[parent] @ m)
        return np.array(out)

    def rest(self):
        return self.world(np.array([v for _, _, v, _ in self.bones]))


# --- the Xbox's -------------------------------------------------------------------------------------------------------

HEADER = 0x60


def signed(v, bits):
    v = v & ((1 << bits) - 1)
    return np.where(v >= 1 << (bits - 1), v - (1 << bits), v)


def unpack_normals(v):
    v = v.astype(np.int64)
    return np.stack([signed(v, 11) / 1023, signed(v >> 11, 11) / 1023, signed(v >> 22, 10) / 511], 1)


def pack_normals(n):
    n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)
    x, y = (np.clip(np.rint(n[:, k] * 1023), -1023, 1023).astype(np.int64) & 0x7FF for k in (0, 1))
    z = np.clip(np.rint(n[:, 2] * 511), -511, 511).astype(np.int64) & 0x3FF
    return (x | (y << 11) | (z << 22)).astype(np.uint32)


class BoxMesh:
    """A skinned mesh: 8 words a vertex (place, normal, colour, uv, two bones and the first's weight), and groups of
    (12 bytes: texture slot, ..., triangles, ..., bone palette; one strip)."""

    def __init__(self, b, at):
        self.vertices, self.indices, groups = struct.unpack_from("<3I", b, at + 8)
        self.header = b[at:at + HEADER]
        self.bytes = b[at + HEADER:at + HEADER + self.vertices * 32]
        self.raw = np.frombuffer(self.bytes, "<u4").reshape(-1, 8).copy()
        self.places = self.raw[:, :3].copy().view(np.float32).astype(float)
        table = at + HEADER + self.vertices * 32
        indices = np.frombuffer(b, "<u2", self.indices, table + 3).astype(np.int64)
        table += 6 + self.indices * 2
        self.groups, p = [], 0
        for g in range(groups):
            entry = b[table + 12 * g:table + 12 * g + 12]
            size = struct.unpack_from("<I", entry, 4)[0] + 2
            self.groups.append((entry, [int(i) for i in indices[p:p + size]]))
            p += size

    def slot(self, g):
        return struct.unpack_from("<H", self.groups[g][0])[0]


def with_count(entry, strip):
    e = bytearray(entry)
    struct.pack_into("<I", e, 4, len(strip) - 2)
    return bytes(e)


def triangles(strip):
    return [(strip[k], strip[k + 1], strip[k + 2]) if k % 2 == 0 else (strip[k + 1], strip[k], strip[k + 2])
            for k in range(len(strip) - 2)
            if strip[k] != strip[k + 1] and strip[k + 1] != strip[k + 2] and strip[k] != strip[k + 2]]


def strip_of(tris):
    """Triangles, wound as a strip's even ones, as one strip joined by empty triangles."""
    s = []
    for t in tris:
        if s:
            s += [s[-1]]
            if len(s) % 2 == 0:  # the next must start on an even place
                s += [t[0]]
            s += [t[0]]
        s += t
    return s


def nearest(points, queries, sides=True):
    """The point nearest to each query; with sides, none from the other side's arm or leg."""
    out = np.empty(len(queries), np.int64)
    for i in range(0, len(queries), 512):
        q = queries[i:i + 512]
        d = ((q[:, None, :] - points[None]) ** 2).sum(-1)
        if sides:
            d += 1e3 * ((q[:, None, 0] * points[None, :, 0] < 0) & (np.abs(q[:, None, 0]) > 0.015) & (np.abs(points[None, :, 0]) > 0.015))
        out[i:i + 512] = d.argmin(1)
    return out


def welded(places, grain):
    """A number for each place that vertices share."""
    return np.unique(np.rint(places * grain).astype(np.int64), axis=0, return_inverse=True)[1].ravel()
