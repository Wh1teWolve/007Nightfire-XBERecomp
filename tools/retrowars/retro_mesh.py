"""Read the SMF/TMF and CHF mesh records used by the RetroWars asset viewer."""

import collections
import re
import struct

import numpy as np


TEXTURE_PATTERN = re.compile(rb'[\w() /\\.-]+\.(?:dds|tga|bmp)\x00', re.I)


def texture_index(root):
    return {p.relative_to(root).as_posix().lower(): p.relative_to(root).as_posix()
            for p in (root / "Texture").rglob("*")
            if p.suffix.lower() in {".dds", ".tga", ".bmp"}}

def string(data, offset, size=128):
    return data[offset:offset+size].split(b'\0', 1)[0].decode('latin1')


def uint(data, p):
    return struct.unpack_from('<I', data, p)[0]


def material_paths(data, start, end, textures):
    # A material stores a flag, a 128-byte name, a color and a 128-byte texture field.
    # Padding in those fields contains stale exporter strings.
    records = []
    for match in TEXTURE_PATTERN.finditer(data, start, end):
        for pos in range(match.start(), match.end()-4):
            rec = pos-133
            if rec < start or data[rec] != 1:
                continue
            name = string(data, rec+1)
            if not name or not all(32 <= ord(c) < 127 for c in name):
                continue
            path = 'Texture/' + string(data, pos).replace('\\','/')
            if path.lower() in textures:
                records.append((rec, textures[path.lower()]))
                break
    if not records:
        return []
    first = records[0][0]
    while first >= start+305 and data[first-305] == 1 and uint(data, first-4) == 0:
        first -= 305
    subcount = uint(data,first-4) if first>=4 else 0
    if 0 < subcount < 128 and first + subcount*305 <= end:
        values = dict(records)
        return [values.get(first+i*305,'') for i in range(subcount)]
    return [path for _,path in records]


class Mesh:
    def __init__(self, data, offset, end, textures):
        self.name = string(data, offset)
        self.parent = string(data, offset + 128)
        nv, nf = struct.unpack_from('<II', data, offset + 256)
        p = offset + 264
        verts = np.ndarray((nv, 7), '<f4', data, p)
        self.xyz = verts[:, :3].copy()
        self.normals = verts[:, 3:6].copy()
        p += nv * 28 + nf * 12
        faces = np.ndarray((nf, 8), '<u2', data, p)
        self.indices = faces[:, :3]
        self.material = faces[:, 4]
        assert self.indices.max() < nv, self.name
        p += nf * 16
        self.weights = collections.defaultdict(list)
        skinned = data[p]
        p += 1
        if skinned:
            for vi in range(nv):
                kind, count = struct.unpack_from('<II', data, p)
                p += 8
                for _ in range(count):
                    weight, bone = struct.unpack_from('<fI', data, p + 128)
                    self.weights[bone].append((vi, weight if kind else 1))
                    p += 160
        self.light_uv = None
        self.uv = np.zeros((nf, 3, 2), dtype='f')
        if data[p] == 1:
            p += 1
            uv_indices = np.ndarray((nf, 3), '<u2', data, p)
            p += nf * 6
            n_uv = uint(data, p)
            coords = np.ndarray((n_uv, 3), '<f4', data, p + 4)
            if uv_indices.max() < n_uv:
                self.uv = coords[uv_indices, :2].copy()
            second = p + 4 + n_uv * 14
            if second < end and data[second] == 1 and second + 5 + nf*6 < end:
                indices = np.ndarray((nf, 3), '<u2', data, second+1)
                count_offset = second + 1 + nf*6
                count = uint(data,count_offset)
                if indices.max() < count and count_offset+4+count*12 <= end:
                    coords = np.ndarray((count,3), '<f4', data, count_offset+4)
                    self.light_uv = coords[indices,:2].copy()
        self.textures = material_paths(data, p, end, textures)
        self.weights = {bone: (np.array(ids, dtype=int), np.array(weights, dtype='f'))
                        for bone, pairs in self.weights.items() for ids, weights in [zip(*pairs)]}

class Archive:
    def __init__(self, root, stem, textures):
        self.file = 'Animation/' + stem + '.chf'
        self.data = b = (root / self.file).read_bytes()
        count = uint(b, 15)
        offsets = [23 + 492 * i for i in range(count)]
        self.names = [string(b, o) for o in offsets]
        self.lookup = {n.lower(): i for i, n in enumerate(self.names)}
        self.parents = [self.lookup.get(string(b, o + 128).lower(), -1) for o in offsets]
        self.bind = np.stack([np.ndarray((4, 4), '<f4', b, o+256).T for o in offsets])
        self.clips = {}
        for m in re.finditer(re.escape(struct.pack('<I', count) + b'\0Bip01\0'), b):
            o = m.start() - 136
            if o > offsets[-1] and re.fullmatch(r'[\w .-]+', string(b, o)):
                self.clips[string(b, o)] = o
        start = 23 + 492 * count
        end = min(self.clips.values())
        mesh_offsets = set()
        lower = b[:end].lower()
        for parent in set(self.names + ['NULL']):
            key = parent.encode('latin1') + b'\0'
            pos = start
            while (pos := lower.find(key.lower(), pos, end)) >= 0:
                o = pos - 128
                pos += len(key)
                if o < start or not re.fullmatch(r'[\w() .-]{1,90}', string(b, o)):
                    continue
                nv, nf = struct.unpack_from('<II', b, o + 256)
                if 0 < nv < 65536 and 0 < nf and o + 264 + nv*28 + nf*28 < end:
                    fc = np.ndarray((nf, 8), '<u2', b, o+264+nv*28+nf*12)
                    if fc[:, :3].max() < nv:
                        mesh_offsets.add(o)
        ordered = sorted(mesh_offsets) + [end]
        self.meshes = {string(b, o).lower(): Mesh(b, o, e, textures) for o, e in zip(ordered, ordered[1:])}
        assert len(self.meshes) == uint(b, start-4), (stem, len(self.meshes))
