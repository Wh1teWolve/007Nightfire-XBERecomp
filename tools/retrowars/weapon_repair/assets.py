from pathlib import Path
import os
import base64
import collections
import re
import struct
import xml.etree.ElementTree as ET
from functools import lru_cache

import numpy as np

ROOT = Path(os.environ.get("RETROWAR_ASSET_ROOT", r"C:\Program Files (x86)\NextWar\RetroWar"))
TEXTURES = {p.relative_to(ROOT).as_posix().lower(): p.relative_to(ROOT).as_posix()
            for p in (ROOT / "Texture").rglob("*") if p.suffix.lower() in {".dds", ".tga", ".bmp"}}
TEXTURE_PATTERN = re.compile(rb'[\w() /\\.-]+\.(?:dds|tga|bmp)\x00', re.I)


def string(data, offset, size=128):
    return data[offset:offset+size].split(b'\0', 1)[0].decode('latin1')


def uint(data, p):
    return struct.unpack_from('<I', data, p)[0]


def packed(array, dtype='<f4'):
    return base64.b64encode(np.ascontiguousarray(array, dtype=dtype)).decode()


def material_paths(data, start, end):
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
            if path.lower() in TEXTURES:
                records.append((rec, TEXTURES[path.lower()]))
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
    def __init__(self, data, offset, end):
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
        self.textures = material_paths(data, p, end)
        self.weights = {bone: (np.array(ids, dtype=int), np.array(weights, dtype='f'))
                        for bone, pairs in self.weights.items() for ids, weights in [zip(*pairs)]}

    def export(self):
        return dict(name=self.name, xyz=packed(self.xyz), normal=packed(self.normals),
                    idx=packed(self.indices, '<u2'), uv=packed(self.uv),
                    material=packed(self.material, '<u2'), textures=self.textures)


class Archive:
    def __init__(self, stem, controller):
        self.file = 'Animation/' + stem + '.chf'
        self.controller = 'Data/' + controller + 'person_controller.xml'
        self.data = b = (ROOT / self.file).read_bytes()
        count = uint(b, 15)
        offsets = [23 + 492 * i for i in range(count)]
        self.names = [string(b, o) for o in offsets]
        self.lookup = {n.lower(): i for i, n in enumerate(self.names)}
        self.parents = [self.lookup.get(string(b, o + 128).lower(), -1) for o in offsets]
        self.bind = np.stack([np.ndarray((4, 4), '<f4', b, o+256).T for o in offsets])
        self.local = np.stack([np.ndarray((4, 4), '<f4', b, o+384).T for o in offsets])
        self.inverse = np.linalg.pinv(self.bind)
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
        self.meshes = {string(b, o).lower(): Mesh(b, o, e) for o, e in zip(ordered, ordered[1:])}
        assert len(self.meshes) == uint(b, start-4), (stem, len(self.meshes))
        root = ET.parse(ROOT / self.controller)
        self.groups = {g.get('name'): [m.get('value') for m in g.findall('Mesh')]
                       for g in root.findall('.//MeshGroup/Group')}
        self.settings = {s.get('name'): [s.get('type'), float(s.get('framespeed', 1))]
                         for s in root.findall('.//AnimationSetting/Setting')}
        self.actions = collections.defaultdict(list)
        def walk(node, trail):
            name, value = node.get('name'), node.get('value')
            if value:
                target = name if name in self.groups else '*'
                path = trail if target != '*' else trail + [name]
                self.actions[target].append([' / '.join(path), value])
            for child in node:
                walk(child, trail + ([name] if name and name != 'Sequence' else []))
        walk(root.find('.//AnimationHierachy'), [])

    @lru_cache(maxsize=12)
    def motion(self, clip):
        b = self.data
        p = self.clips[clip] + 140
        tracks = {}
        duration = 0
        for i in range(len(self.names)):
            unused = b[p]
            p += 1
            if unused:
                continue
            name = string(b, p, 64)
            p += 68
            track = []
            for width in (4, 5, 4):
                n = uint(b, p)
                p += 4
                keys = np.ndarray((n, width), '<f4', b, p)
                p += n * width * 4
                track.append(keys)
                if n:
                    duration = max(duration, float(keys[-1, -1]))
            tracks[self.lookup.get(name.lower(), i)] = track
        times = np.linspace(0, duration, max(2, min(240, int(duration * 30) + 1)))
        world = np.zeros((len(self.names), len(times), 4, 4), dtype='f')
        for i, parent in enumerate(self.parents):
            matrix = self.local[i]
            if i in tracks and all(len(k) for k in tracks[i]):
                components = []
                for channel, keys in enumerate(tracks[i]):
                    values = keys[:, :-1].copy()
                    if channel == 1:
                        for j in range(1, len(values)):
                            if np.dot(values[j-1], values[j]) < 0:
                                values[j] *= -1
                    components.append(np.array([np.interp(times, keys[:, -1], v) for v in values.T]).T)
                pos, quat, scale = components
                quat /= np.maximum(np.linalg.norm(quat, axis=1, keepdims=True), 1e-8)
                x, y, z, w = quat.T
                matrix = np.tile(np.eye(4), (len(times), 1, 1))
                matrix[:, :3, :3] = np.array([
                    [1-2*(y*y+z*z), 2*(x*y+z*w), 2*(x*z-y*w)],
                    [2*(x*y-z*w), 1-2*(x*x+z*z), 2*(y*z+x*w)],
                    [2*(x*z+y*w), 2*(y*z-x*w), 1-2*(x*x+y*y)]]).transpose(2,0,1) * scale[:,None,:]
                matrix[:, :3, 3] = pos
            world[i] = world[parent] @ matrix if parent >= 0 and parent < i else matrix
        return duration, world @ self.inverse[:, None]

    def animate(self, names, clip):
        duration, transforms = self.motion(clip)
        parts = []
        for name in names:
            mesh = self.meshes[name.lower()]
            homogeneous = np.column_stack([mesh.xyz, np.ones(len(mesh.xyz), 'f')])
            frames = np.zeros((transforms.shape[1], len(mesh.xyz), 3), dtype='f')
            if mesh.weights:
                for bone, (ids, weights) in mesh.weights.items():
                    frames[:, ids] += (homogeneous[ids] @ transforms[bone, :, :3, :].transpose(0,2,1)) * weights[:,None]
            else:
                bone = self.lookup.get(mesh.parent.lower())
                if bone is None:
                    frames[:] = mesh.xyz
                else:
                    frames[:] = homogeneous @ transforms[bone, :, :3, :].transpose(0,2,1)
            parts.append(packed(frames))
        return dict(duration=duration, frames=transforms.shape[1], parts=parts)


ARCHIVES = {v: Archive(stem, person) for v, stem, person in
            [('first', '1st_motion01', 'first'), ('third', '3rd_motion', 'third')]}

