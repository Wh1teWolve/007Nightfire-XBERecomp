"""Fit the two Countdown X-ray variants using their matching local outfit exports."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
import math
from pathlib import Path
import struct
import tempfile

from fit_countdown_joints import fit_joints
from fix_countdown_neck import (
    NAMES, match_proportions, pack_strip, ramp, remap_normal, repair, triangles,
)


@dataclass
class Mesh:
    identity: tuple
    header: bytes
    vertices: list
    groups: list

    @classmethod
    def read(cls, data):
        magic, use, source_v, source_i, signature, size = struct.unpack_from("<4s5I", data)
        if magic != b"XRM2":
            raise ValueError("Expected a local XRM2 export")
        record = data[24:24 + size]
        nv, ni, ng = struct.unpack_from("<3I", record, 8)
        start = 96 + 32 * nv + 3
        table = start + 2 * ni + 3
        if len(record) != table + 12 * ng:
            raise ValueError("Unexpected mesh record length")
        vertices = [record[96+32*i:128+32*i] for i in range(nv)]
        strip = struct.unpack_from(f"<{ni}H", record, start)
        texture_offset = 24 + size
        if struct.unpack_from("<I", data, texture_offset)[0] != ng:
            raise ValueError("Unexpected group mapping")
        materials = struct.unpack_from(f"<{ng}i", data, texture_offset + 4)
        texture_offset += 4*(ng + 1)
        texture_count = struct.unpack_from("<I", data, texture_offset)[0]
        texture_offset += 4
        textures = []
        for _ in range(texture_count):
            length = struct.unpack_from("<I", data, texture_offset + 8)[0] + 12
            textures.append(data[texture_offset:texture_offset + length])
            texture_offset += length
        groups = []
        offset = 0
        for i, material in enumerate(materials):
            entry = record[table + 12*i:table + 12*(i+1)]
            count = 2 + struct.unpack_from("<I", entry, 4)[0]
            groups.append((entry, triangles(strip[offset:offset+count]), textures[material]))
            offset += count
        if offset != ni or texture_offset != len(data):
            raise ValueError("Unexpected group layout")
        return cls((use, source_v, source_i, signature), record[:96], vertices, groups)

    def write(self):
        index_data, table, textures = [], [], []
        for entry, faces, texture in self.groups:
            strip = pack_strip(faces)
            index_data.extend(strip)
            table.append(entry[:4] + struct.pack("<I", len(strip)-2) + entry[8:])
            textures.append(texture)
        head = bytearray(self.header)
        struct.pack_into("<3I", head, 8, len(self.vertices), len(index_data), len(table))
        body = (head + b"".join(self.vertices) + b"\0"*3
                + struct.pack(f"<{len(index_data)}H", *index_data) + b"\0"*3 + b"".join(table))
        count = len(textures)
        return (struct.pack("<4s5I", b"XRM2", *self.identity, len(body)) + body
                + struct.pack(f"<I{count}iI", count, *range(count), count) + b"".join(textures))


def position(vertex):
    return struct.unpack_from("<3f", vertex)


def neck_loop(vertices, faces):
    # Weld the UV duplicates only for finding the physical boundary.
    edges = Counter()
    reps = {}
    for face in faces:
        keys = [tuple(round(c*10000) for c in position(vertices[i])) for i in face]
        for k, i in zip(keys, face):
            reps.setdefault(k, i)
        for a, b in zip(keys, keys[1:] + keys[:1]):
            if a != b:
                edges[tuple(sorted((a, b)))] += 1
    links = defaultdict(list)
    for (a, b), count in edges.items():
        if count == 1:
            links[a].append(b)
            links[b].append(a)
    for start in sorted(links, key=lambda k: k[1]):
        loop = [start]
        previous, current = None, start
        while len(links[current]) == 2:
            next_key = next(k for k in links[current] if k != previous)
            if next_key == start:
                if len(loop) == 12 and all(4600 < k[1] < 5250 and abs(k[0]) < 520 for k in loop):
                    return [reps[k] for k in loop]
                break
            if next_key in loop:
                break
            loop.append(next_key)
            previous, current = current, next_key
    raise ValueError("Expected a closed 12-point neck opening")


def angular_ring(vertices, ring):
    points = [position(vertices[i]) for i in ring]
    mid_x = sum(p[0] for p in points) / len(points)
    mid_z = sum(p[2] for p in points) / len(points)
    return sorted((math.atan2(p[0]-mid_x, p[2]-mid_z), i) for p, i in zip(points, ring))


def bridge(vertices, head, body):
    # Map the collar strip to a clean skin area of the original head
    # atlas. Keep its vertices separate so the head and body UVs stay exact.
    def collar_row(ring, v):
        row = []
        for angle, vertex in angular_ring(vertices, ring):
            record = vertices[vertex]
            uv = ((164 + 11*math.sin(angle))/256, v/256)
            row.append((angle, len(vertices)))
            vertices.append(record[:20] + struct.pack("<2f", *uv) + record[28:])
        return row

    top = collar_row(head, 244)
    low = collar_row(body, 250)
    faces = []
    a = b = 0
    while a < len(top) or b < len(low):
        next_a = top[a+1][0] if a+1 < len(top) else top[0][0]+2*math.pi
        next_b = low[b+1][0] if b+1 < len(low) else low[0][0]+2*math.pi
        h, l = top[a % len(top)][1], low[b % len(low)][1]
        if b == len(low) or (a < len(top) and next_a <= next_b):
            faces.append((h, top[(a+1) % len(top)][1], l))
            a += 1
        else:
            faces.append((h, low[(b+1) % len(low)][1], l))
            b += 1
    return faces


def vertex_key(vertex):
    return tuple(round(c*100000) for c in position(vertex))


def leg_membership(mesh, groups):
    # Use the connected shells below the crotch. Several inner vertices
    # cross the center line and some even carry the opposite thigh weight.
    for cutoff in (-.09, -.12, -.155):
        links = defaultdict(set)
        for group in groups:
            for face in mesh.groups[group][1]:
                keys = [vertex_key(mesh.vertices[i]) for i in face if position(mesh.vertices[i])[1] < cutoff]
                for key in keys:
                    links[key].update(keys)
        components = []
        seen = set()
        for start in links:
            if start in seen:
                continue
            stack = [start]
            seen.add(start)
            for key in stack:
                for neighbor in links[key] - seen:
                    stack.append(neighbor)
                    seen.add(neighbor)
            components.append(stack)
        large = sorted(components, key=len, reverse=True)[:2]
        if len(large) == 2 and all(len(component) > 40 for component in large):
            sides = [1 if sum(p[0] for p in component) > 0 else -1 for component in large]
            if sides[0] != sides[1]:
                return {p: side for component, side in zip(large, sides) for p in component}
    raise ValueError("Could not separate the left and right leg surfaces")


def leg_side(vertex, membership):
    return membership.get(vertex_key(vertex), 1 if position(vertex)[0] >= 0 else -1)


def section(mesh, groups, height, side=0, membership=None):
    points = []
    for group in groups:
        for face in mesh.groups[group][1]:
            vertices = [mesh.vertices[i] for i in face]
            if side and sum(leg_side(v, membership) for v in vertices)*side < 0:
                continue
            coords = [position(v) for v in vertices]
            for a, b in zip(coords, coords[1:] + coords[:1]):
                if (a[1] > height) != (b[1] > height):
                    t = (height-a[1])/(b[1]-a[1])
                    points.append(((a[0]+t*(b[0]-a[0]))*side, a[2]+t*(b[2]-a[2])))
    if not points:
        raise ValueError(f"No silhouette data at height {height}")
    x, z = zip(*points)
    return min(x), max(x), min(z), max(z)


def profile(source, donor):
    # Height samples sit below the crotch join. Measure each thigh as its
    # own surface, including parts that cross the center line in the input.
    heights = (-.81, -.75, -.67, -.59, -.51, -.43, -.35, -.27, -.20, -.155, -.085)
    source_sides = leg_membership(source, range(4, 9))
    donor_sides = leg_membership(donor, (2, 4, 8))
    legs = {}
    for side in (-1, 1):
        rings = [(-.86, (1., 0., 1., 0.))]
        for height in heights[:-1]:
            inner, outer, rear, front = section(source, range(4, 9), height, side, source_sides)
            dst_inner, dst_outer, dst_rear, dst_front = section(donor, (2, 4, 8), height, side, donor_sides)
            # Match the inner gap to the leather. Leave a small layer of
            # room inside the outer edge for the clothing.
            if -.205 <= height <= -.15:
                dst_inner += .002  # compensate for interpolation across the sparse upper-thigh edges
            sx = (dst_outer-.002-dst_inner)/(outer-inner)
            sz = (dst_front-dst_rear)/(front-rear)
            rings.append((height, (sx, dst_inner-sx*inner, sz, dst_rear-sz*rear)))
        rings.append((heights[-1], (1., 0., 1., 0.)))
        legs[side] = rings

    hips = [(-.155, (0.,))]
    for height in (-.11, -.065, -.025, .015, .055, .095):
        rear = section(source, (4, 5), height)[2]
        target = section(donor, (2, 4, 8), height)[2]
        hips.append((height, (target+.001-rear,)))
    hips.append((.14, (0.,)))
    return legs, hips, source_sides


def interpolate(rings, height, neutral):
    for (low, a), (high, b) in zip(rings, rings[1:]):
        if low <= height <= high:
            t, slope = ramp(height, low, high)
            return tuple(v+t*(w-v) for v,w in zip(a,b)), tuple(slope*(w-v) for v,w in zip(a,b))
    return neutral, (0.,)*len(neutral)


def fit_lower_body(vertex, curves):
    x, y, z, normal = struct.unpack_from("<fffI", vertex)
    if not -.86 < y < .14:
        return vertex
    legs, hips, membership = curves
    side = leg_side(vertex, membership)
    (sx, shift_x, sz, shift_z), (dx, dox, dz, doz) = interpolate(legs[side], y, (1., 0., 1., 0.))
    (rear_offset,), (d_rear,) = interpolate(hips, y, (0.,))
    rear, rear_slope = ramp(z, -.029, -.087)
    normal = remap_normal(normal, sx, sz + rear_offset*rear_slope,
                          x*dx + side*dox, z*dz + doz + rear*d_rear)
    tail = bytearray(vertex[16:])
    if vertex_key(vertex) in membership:
        wrong, right = (12, 15) if side > 0 else (15, 12)
        for at in (12, 13):
            if tail[at] == wrong:
                tail[at] = right
    return struct.pack("<fffI", x*sx + side*shift_x, y,
                       z*sz + shift_z + rear*rear_offset, normal) + tail


def lift_collar(vertex):
    x, y, z, normal = struct.unpack_from("<fffI", vertex)
    if not .27 < y < .505 or abs(x) > .21:
        return vertex
    up, dy = ramp(y, .27, .475)
    across, dx = ramp(abs(x), .21, .075)
    # Raise the torso below the existing neck. The original head stays exact.
    height = .016 * up * across
    nx, ny, nz = unpack_normal(normal)
    ny /= 1 + .016 * dy * across
    nx -= .016 * up * math.copysign(1, x) * dx * ny
    return struct.pack("<fffI", x, y+height, z, pack_normal((nx, ny, nz))) + vertex[16:]


def unpack_normal(word):
    def component(shift, magnitude):
        raw = (word >> shift) & (2*magnitude + 1)
        return (raw if raw <= magnitude else raw - 2*(magnitude+1))/magnitude
    return tuple(component(shift, scale) for shift, scale in ((0, 1023), (11, 1023), (22, 511)))


def pack_normal(vector):
    length = math.sqrt(sum(x*x for x in vector))
    if length <= 1e-8:
        return 0
    return sum((round(x/length*scale) & (2*scale+1)) << shift
               for x, (shift, scale) in zip(vector, ((0,1023),(11,1023),(22,511))))


def texel(texture, x, y):
    w, h = struct.unpack_from("<2I", texture)
    x, y = x % w, y % h
    offset = 12 + 8*((y//4)*(w//4) + x//4)
    if len(texture) < 12 + w*h//2:
        raise ValueError("Expected a DXT1 shoe texture")
    a, b, indices = struct.unpack_from("<HHI", texture, offset)
    colors = [(c >> 11 << 3, (c >> 5 & 63) << 2, (c & 31) << 3) for c in (a,b)]
    code = (indices >> (2*((y%4)*4 + x%4))) & 3
    if code < 2:
        return colors[code]
    if a <= b and code == 3:
        return (0,0,0)
    k = (1 if code == 2 else 2) if a > b else 1
    d = 3 if a > b else 2
    return tuple(((d-k)*u+k*v)//d for u,v in zip(*colors))


def repair_heels(vertices, groups, donor):
    _, shoe_faces, shoe_texture = groups[6]
    shoe = {i for face in shoe_faces for i in face}
    lower_leg = {i for face in groups[3][1] for i in face}
    seam = {vertex_key(vertices[i]) for i in shoe} & {vertex_key(vertices[i]) for i in lower_leg}
    for side, shin, foot in ((1,66,69), (-1,75,78)):
        points = [position(vertices[i]) for i in shoe if position(vertices[i])[0]*side > 0]
        heel = [q for q in points if q[1] < -.927 and q[2] < -.037]
        toe = [q for q in points if q[1] < -.993 and q[2] > .065]
        ankle = [position(vertices[i]) for i in lower_leg
                 if vertex_key(vertices[i]) in seam and position(vertices[i])[0]*side > 0]
        if not heel or not toe or len({tuple(q) for q in ankle}) != 6:
            raise ValueError("Unexpected ankle or heel geometry")
        center = lambda ring: tuple(sum(q[i] for q in ring)/len(ring) for i in range(3))
        hx, hy, hz = center(heel)
        tx, ty, tz = center(toe)
        ax, ay, az = center(ankle)
        yaw = -math.atan2(tx-hx, tz-hz)
        pitch = math.atan2(ty-hy, math.hypot(tx-hx, tz-hz))
        sy, cy = math.sin(yaw), math.cos(yaw)
        sp, cp = math.sin(pitch), math.cos(pitch)

        def turned(point):
            x, y, z = (point[i]-origin for i,origin in enumerate((ax,ay,az)))
            x, z = cy*x+sy*z, cy*z-sy*x
            return ax+x, ay+cp*y-sp*z, az+sp*y+cp*z

        drop = -1 - min(turned(q)[1] for q in toe)
        boot_toe = max(z for x,y,z in map(position, donor.vertices) if x*side > 0 and y < -.94)
        forefoot_start = .036
        forefoot_scale = (boot_toe-forefoot_start)/(max(turned(q)[2] for q in toe)-forefoot_start)
        heel_keys = {tuple(round(c*100000) for c in q) for q in heel}
        heel_ids = {i for i in shoe if vertex_key(vertices[i]) in heel_keys}
        shaft = {i for face in shoe_faces if heel_ids.intersection(face) for i in face} - heel_ids
        if not shaft:
            raise ValueError("The heel tip is disconnected")
        top_x, _, top_z = center([turned(position(vertices[i])) for i in shaft])
        tip_x, _, tip_z = center([turned(q) for q in heel])

        def shape(point):
            weight, _ = ramp(point[1], -.75, -.902)
            target = turned(point)
            x, y, z = (a+weight*(b-a+(drop if i == 1 else 0))
                       for i,(a,b) in enumerate(zip(point,target)))
            front, _ = ramp(z, forefoot_start, .08)
            z += front*(forefoot_scale-1)*max(0., z-forefoot_start)
            low, _ = ramp(point[1], -.942, -.975)
            toe_box, _ = ramp(point[2], .038, .071)
            # Restore the level sole and toe-box thickness after pitching the shoe.
            y += low*toe_box*(max(-1.,point[1])-y)
            return x, y, z

        join = defaultdict(list)
        for i,v in enumerate(vertices):
            point = position(v)
            if point[0]*side <= 0 or point[1] >= -.75:
                continue
            x, y, z = shape(point)
            at_heel_tip = vertex_key(v) in heel_keys
            if at_heel_tip:
                x, y, z = x + top_x-tip_x, -1., z + top_z-tip_z-.005
            normal = unpack_normal(struct.unpack_from("<I",v,12)[0])
            # Use the local inverse transpose for the rolled foot and shin blend.
            cols = []
            base = shape(point)
            for axis in range(3):
                q = list(point)
                q[axis] += .00002
                cols.append(tuple((a-b)/.00002 for a,b in zip(shape(q),base)))
            cross = lambda a,b: (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
            cofactors = [cross(cols[(k+1)%3],cols[(k+2)%3]) for k in range(3)]
            n = tuple(sum(normal[k]*cofactors[k][j] for k in range(3)) for j in range(3))
            tail = bytearray(v[16:])
            foot_weight, _ = ramp(point[1], -.813, -.923)
            weights = (shin,foot,1-foot_weight) if foot_weight < .5 else (foot,shin,foot_weight)
            if point[1] < -.795:
                struct.pack_into("<BBH",tail,12,weights[0],weights[1],round(weights[2]*65535))
            if i in shoe and vertex_key(v) in seam:
                w,h = struct.unpack_from("<2I",shoe_texture)
                u,t = struct.unpack_from("<2f",tail,4)
                px,py = int((u%1)*w),int((t%1)*h)
                target = (182,137,104)
                options = [(a,b) for a in range(px-4,px+5) for b in range(py-4,py+5)
                           if 0 <= a < w and 0 <= b < h]
                a,b = min(options, key=lambda p: sum(abs(c-r) for c,r in zip(texel(shoe_texture,*p),target))
                          + 3*(abs(p[0]-px)+abs(p[1]-py)))
                struct.pack_into("<2f",tail,4,math.floor(u)+(a+.5)/w,math.floor(t)+(b+.5)/h)
            vertices[i] = struct.pack("<fffI",x,y,z,pack_normal(n)) + tail
            if vertex_key(v) in seam:
                join[vertex_key(v)].append((i, unpack_normal(pack_normal(n))))
        for records in join.values():
            normal = pack_normal(tuple(sum(n[j] for _,n in records) for j in range(3)))
            for i,_ in records:
                v = vertices[i]
                vertices[i] = v[:12] + struct.pack("<I",normal) + v[16:]


def refine_ankles(vertices, groups):
    """Add bend support and smooth through both sides of the material seam."""
    affected = (3, 6)
    bottom = -.942
    top = -.754
    for limit in (.034, .025):
        midpoint = {}
        for group in affected:
            entry, faces, texture = groups[group]
            refined = []
            for face in faces:
                local = [face]
                for i,j in zip(face, face[1:] + face[:1]):
                    a,b = vertices[i],vertices[j]
                    pa,pb = position(a),position(b)
                    if not (bottom < min(pa[1],pb[1]) and max(pa[1],pb[1]) < top
                            and pa[0]*pb[0] > 0 and math.dist(pa,pb) > limit):
                        continue
                    edge = tuple(sorted((i,j)))
                    if edge not in midpoint:
                        point = tuple((x+y)*.5 for x,y in zip(pa,pb))
                        na,nb = (unpack_normal(struct.unpack_from("<I",v,12)[0]) for v in (a,b))
                        normal = pack_normal(tuple(x+y for x,y in zip(na,nb)))
                        uv = tuple((x+y)*.5 for x,y in zip(
                            struct.unpack_from("<2f",a,20),struct.unpack_from("<2f",b,20)))
                        totals = defaultdict(int)
                        for v in (a,b):
                            first,second,weight = struct.unpack_from("<BBH",v,28)
                            totals[first] += weight
                            totals[second] += 65535-weight
                        ranked = sorted(totals, key=lambda joint: (-totals[joint],joint))
                        first, second = ranked[:2] if len(ranked)>1 else (ranked[0],3)
                        weight = round(65535*totals[first]/(totals[first]+totals[second]))
                        midpoint[edge] = len(vertices)
                        vertices.append(struct.pack("<fffIIffBBH",*point,normal,
                                                    struct.unpack_from("<I",a,16)[0],*uv,first,second,weight))
                    middle = midpoint[edge]
                    for k,tri in enumerate(local):
                        if i in tri and j in tri:
                            idx = tri.index(i)
                            assert tri[(idx+1)%3] == j
                            other = tri[(idx+2)%3]
                            local[k:k+1] = [(i,middle,other),(middle,j,other)]
                            break
                refined.extend(local)
            groups[group] = (entry,refined,texture)

    links = defaultdict(set)
    duplicates = defaultdict(set)
    for group in affected:
        for face in groups[group][1]:
            keys = [vertex_key(vertices[i]) for i in face]
            for i,key in zip(face,keys):
                duplicates[key].add(i)
            for a,b in zip(keys,keys[1:]+keys[:1]):
                if a != b:
                    links[a].add(b)
                    links[b].add(a)
    for _ in range(2):
        points = {k: position(vertices[min(ids)]) for k,ids in duplicates.items()}
        for key,ids in duplicates.items():
            x,y,z = points[key]
            if not bottom < y < top or not links[key]:
                continue
            start,_ = ramp(y,top,-.83)
            stop,_ = ramp(y,bottom,-.9)
            # Round the heel cord and instep above the rigid shoe platform.
            weight = .17*start*stop
            if weight <= 0:
                continue
            offsets = [tuple(q-p for q,p in zip(points[j],(x,y,z))) for j in sorted(links[key])]
            distances = [1/max(.006,math.sqrt(sum(v*v for v in d))) for d in offsets]
            mean = [sum(w*d[i] for w,d in zip(distances,offsets))/sum(distances) for i in range(3)]
            fitted = (x + .55*weight*mean[0], y + .4*weight*mean[1], z + weight*mean[2])
            for i in ids:
                vertices[i] = struct.pack("<3f",*fitted) + vertices[i][12:]


def round_ankle_profile(vertices, groups, identity, header):
    # Bathgirl's layered ankle tapers into the instep. Carry that progression
    # higher for a heel, while leaving its shaft, forefoot and floor contacts.
    # Profile measured from the side-view reference, aligned at the sole.
    target = (
        (-.943, -.061, .097), (-.93, -.063, .085),
        (-.92, -.065, .074), (-.91, -.067, .059),
        (-.90, -.069, .047), (-.89, -.070, .040),
        (-.88, -.071, .034), (-.87, -.069, .029),
        (-.86, -.063, .024), (-.85, -.059, .019),
        (-.84, -.060, .014), (-.83, -.061, .010),
        (-.82, -.063, .007), (-.81, -.066, .004),
    )
    mesh = Mesh(identity, header, vertices, groups)
    affected = (3,6)
    membership = leg_membership(mesh, range(3,8))
    profiles = {}
    for side in (-1,1):
        rings = [(-.953, (1.,0.))]
        for height, rear, front in target:
            _,_,lo,hi = section(mesh, affected, height, side, membership)
            if hi-lo < .025:
                raise ValueError("Ankle cross-section is too narrow")
            span = (front-rear)/(hi-lo)
            rings.append((height,(span,rear-span*lo)))
        rings.append((-.785,(1.,0.)))
        profiles[side] = rings
    selected = {i for g in affected for f in groups[g][1] for i in f}
    for i in selected:
        v = vertices[i]
        x,y,z = position(v)
        if not -.953 < y < -.785:
            continue
        (scale, shift), (slope, shift_slope) = interpolate(
            profiles[leg_side(v, membership)], y, (1.,0.))
        cap = [(height, (rear, front)) for height,rear,front in target]
        fitted_z = z*scale+shift
        rear, front = -math.inf, math.inf
        for (lo, limits), (hi, further) in zip(cap, cap[1:]):
            if lo <= y <= hi:
                t = (y-lo)/(hi-lo)
                rear, front = (a+t*(b-a) for a,b in zip(limits,further))
                break
        normal = remap_normal(struct.unpack_from("<I",v,12)[0],1,scale,0,z*slope+shift_slope)
        vertices[i] = struct.pack("<fffI",x,y,min(front,max(rear,fitted_z)),normal) + v[16:]



def rgb565(color):
    r,g,b = color
    return (round(r*31/255) << 11) | (round(g*63/255) << 5) | round(b*31/255)


def bc1_block(colors):
    # Pick endpoints in luminance order, then fit each color to the palette.
    order = lambda rgb: 3*rgb[0] + 6*rgb[1] + rgb[2]
    first = rgb565(max(colors, key=order))
    last = rgb565(min(colors, key=order))
    first,last = max(first,last),min(first,last)
    if first == last:
        return struct.pack("<HHI",first,last,0)

    def decode(word):
        return (word >> 11 << 3, (word >> 5 & 63) << 2, (word & 31) << 3)

    a,b = decode(first),decode(last)
    colors4 = (a,b,tuple((2*x+y)//3 for x,y in zip(a,b)),tuple((x+2*y)//3 for x,y in zip(a,b)))
    bits = 0
    for i,rgb in enumerate(colors):
        choice = min(range(4),key=lambda j: sum((x-y)**2 for x,y in zip(rgb,colors4[j])))
        bits |= choice << (2*i)
    return struct.pack("<HHI",first,last,bits)


def blend_ankle_skin(vertices, groups):
    _, leg_faces, leg_texture = groups[3]
    _, shoe_faces, _ = groups[6]
    lw,lh = struct.unpack_from("<2I",leg_texture)
    shoe_keys = {vertex_key(vertices[i]) for face in shoe_faces for i in face}
    colors = defaultdict(list)
    for i in sorted({i for face in leg_faces for i in face}):
        v = vertices[i]
        key = vertex_key(v)
        if key in shoe_keys:
            u,t = struct.unpack_from("<2f",v,20)
            colors[key].append(texel(leg_texture,math.floor(u*lw),math.floor(t*lh)))
    # Both textures get the same BC1-representable skin tone at the join.
    samples = [rgb for values in colors.values() for rgb in values]
    if not samples:
        raise ValueError("Missing ankle skin samples")
    packed = rgb565(tuple(sum(rgb[c] for rgb in samples)/len(samples) for c in range(3)))
    tone = (packed >> 11 << 3, (packed >> 5 & 63) << 2, (packed & 31) << 3)
    tones = dict.fromkeys(colors,tone)
    edges = set()
    for face in shoe_faces:
        keys = [vertex_key(vertices[i]) for i in face]
        edges.update(tuple(sorted((a,b))) for a,b in zip(keys,keys[1:]+keys[:1])
                     if a != b and a in tones and b in tones)
    if len(edges) < 12:
        raise ValueError("Missing ankle boundary")
    seam = []
    for a,b in sorted(edges):
        origin = tuple(x/100000 for x in a)
        edge = tuple((y-x)/100000 for x,y in zip(a,b))
        seam.append((origin,edge,sum(x*x for x in edge),tones[a],tones[b]))

    def ankle_tone(point):
        best = math.inf
        rgb = (0,0,0)
        for origin,edge,dot,a,b in seam:
            delta = tuple(x-y for x,y in zip(point,origin))
            t = min(1.,max(0.,sum(x*y for x,y in zip(delta,edge))/dot))
            distance = sum((x-t*y)**2 for x,y in zip(delta,edge))
            if distance < best:
                best = distance
                rgb = tuple(x+t*(y-x) for x,y in zip(a,b))
        return math.sqrt(best),rgb

    for group in (3,6):
        entry,faces,texture = groups[group]
        w,h = struct.unpack_from("<2I",texture)
        edits = {}
        for face in faces:
            rows = [vertices[i] for i in face]
            points = [position(v) for v in rows]
            if min(q[1] for q in points) > -.795 or max(q[1] for q in points) < -.904:
                continue
            uv = [(u*w,t*h) for u,t in (struct.unpack_from("<2f",v,20) for v in rows)]
            (ax,ay),(bx,by),(cx,cy) = uv
            denom = (by-cy)*(ax-cx) + (cx-bx)*(ay-cy)
            if abs(denom) < 1e-8:
                continue
            for y in range(math.floor(min(ay,by,cy)),math.ceil(max(ay,by,cy))):
                for x in range(math.floor(min(ax,bx,cx)),math.ceil(max(ax,bx,cx))):
                    u = ((by-cy)*(x+.5-cx)+(cx-bx)*(y+.5-cy))/denom
                    v = ((cy-ay)*(x+.5-cx)+(ax-cx)*(y+.5-cy))/denom
                    if min(u,v,1-u-v) < -.04:
                        continue
                    point = tuple(u*a+v*b+(1-u-v)*c for a,b,c in zip(*points))
                    distance,target = ankle_tone(point)
                    f,_ = ramp(distance,.046 if group == 3 else .039,.013)
                    if f <= 0:
                        continue
                    key = (x%w,y%h)
                    if key not in edits or edits[key][0] < f:
                        original = texel(texture,*key)
                        edits[key] = (f,tuple(round(a+f*(b-a)) for a,b in zip(original,target)))
        # Rasterize the exact UV edge as well. A thin UV triangle may miss
        # every pixel center even when its interpolation touches the join.
        for face in faces:
            for i,j in zip(face,face[1:]+face[:1]):
                if tuple(sorted((vertex_key(vertices[i]),vertex_key(vertices[j])))) not in edges:
                    continue
                a = struct.unpack_from("<2f",vertices[i],20)
                b = struct.unpack_from("<2f",vertices[j],20)
                count = max(1,math.ceil(4*math.hypot((b[0]-a[0])*w,(b[1]-a[1])*h)))
                for step in range(count+1):
                    t = step/count
                    px = (a[0]+t*(b[0]-a[0]))*w
                    py = (a[1]+t*(b[1]-a[1]))*h
                    for x in range(math.floor(px-.9),math.ceil(px+.9)):
                        for y in range(math.floor(py-.9),math.ceil(py+.9)):
                            if math.hypot(x+.5-px,y+.5-py) <= 1.05:
                                edits[x%w,y%h] = (1,tone)
        # Update only touched blocks and their mip texels. Leave the straps'
        # original compressed blocks alone everywhere outside the blend.
        data = bytearray(texture)
        offset = 12
        while edits and min(w,h) >= 4:
            level_size = w*h//2
            level = struct.pack("<3I",w,h,level_size)+bytes(data[offset:offset+level_size])
            for bx,by in {(x//4,y//4) for x,y in edits}:
                block = [(bx*4+i%4,by*4+i//4) for i in range(16)]
                pixels = [edits[q][1] if q in edits else texel(level,*q) for q in block]
                ix = offset + 8*(by*(w//4)+bx)
                data[ix:ix+8] = bc1_block(pixels)
            offset += level_size
            if offset >= len(data):
                break
            next_edits = {}
            for x,y in {(x//2,y//2) for x,y in edits}:
                source = [(2*x+i%2,2*y+i//2) for i in range(4)]
                pixels = [edits[q][1] if q in edits else texel(level,*q) for q in source]
                next_edits[x,y] = (1,tuple(round(sum(rgb[c] for rgb in pixels)/4) for c in range(3)))
            edits = next_edits
            w,h = w//2,h//2
        groups[group] = (entry,faces,bytes(data))


def round_heel_forefoot(vertices, groups):
    # The reference forefoot has a deeper sole under the ball and a
    # rounded toe cap. Preserve the heel post and keep the sole on the floor.
    for i in {i for g in (3,6) for face in groups[g][1] for i in face}:
        v=vertices[i]
        x,y,z=position(v)
        if z <= -.087 or y >= -.867:
            continue
        def shape(y,z):
            heel_clearance,_=ramp(z,-.014,.045)
            taper,_=ramp(z,.132,.073)
            underside,_=ramp(y,-.918,-.952)
            weight=heel_clearance*taper*underside
            tip,_=ramp(z,.109,.147)
            floor,_=ramp(y,-.978,-1.)
            cup_y,_ = ramp(y,-.867,-.90)
            cup_bottom,_ = ramp(y,-.974,-.937)
            cup_back,_ = ramp(z,-.018,-.064)
            cup = cup_y*cup_bottom*cup_back
            arch,_ = ramp(z,-.032,.023)
            arch_front,_ = ramp(z,.072,.020)
            arch_depth,_ = ramp(y,-.91,-.953)
            return (max(-1., y-.030*weight-.012*arch*arch_front*arch_depth),
                    z-.010*weight-.007*cup+tip*(.012-.007*floor))
        new_y,new_z=shape(y,z)
        e=.00002
        a,b=shape(y+e,z)
        c,d=shape(y,z+e)
        # Match the original shading after warping the sagittal profile.
        ny,nz=unpack_normal(struct.unpack_from("<I",v,12)[0])[1:]
        nx=unpack_normal(struct.unpack_from("<I",v,12)[0])[0]
        dy_y,dz_y=(a-new_y)/e,(b-new_z)/e
        dy_z,dz_z=(c-new_y)/e,(d-new_z)/e
        det=dy_y*dz_z-dy_z*dz_y
        normal=struct.unpack_from("<I",v,12)[0]
        if det > .1:
            normal=pack_normal((nx,(dz_z*ny-dz_y*nz)/det,(dy_y*nz-dy_z*ny)/det))
        vertices[i]=struct.pack("<fffI",x,new_y,new_z,normal)+v[16:]


def weld_ankle_collar(vertices, groups):
    """Move the exposed shoe collar to the calf mesh and weld its rim."""
    leg_entry, leg_faces, leg_texture = groups[3]
    shoe_entry, shoe_faces, shoe_texture = groups[6]
    leg_by_position = defaultdict(list)
    for i in sorted({i for face in leg_faces for i in face}):
        leg_by_position[vertex_key(vertices[i])].append(i)
    shoe_keys = {vertex_key(vertices[i]) for face in shoe_faces for i in face}
    seam = sorted(leg_by_position.keys() & shoe_keys)
    if len(seam) != 24:
        raise ValueError("Unexpected ankle boundary")
    # Build one indexed collar on both sides of the old material boundary.
    # A shared skin patch avoids interpolating across the two old UV islands.
    boundary = set(seam)
    collar = []
    remap = {}
    keep = {3: [], 6: []}
    w,h = struct.unpack_from("<2I",leg_texture)
    for group, faces in ((3,leg_faces),(6,shoe_faces)):
        for face in faces:
            keys = [vertex_key(vertices[i]) for i in face]
            if not boundary.intersection(keys):
                keep[group].append(face)
                continue
            moved = []
            for i,key in zip(face,keys):
                if key not in remap:
                    v = vertices[leg_by_position[key][0]] if key in boundary else vertices[i]
                    x,y,z = position(v)
                    # This area of the original calf atlas is bare skin.
                    uv = ((12 + 5*min(1.,max(-1.,z/.07)))/w,
                          (151 + 2*min(1.,max(-1.,(y+.865)/.035)))/h)
                    remap[key] = len(vertices)
                    vertices.append(v[:20]+struct.pack("<2f",*uv)+v[28:])
                moved.append(remap[key])
            collar.append(tuple(moved))
    if not collar:
        raise ValueError("Missing ankle collar")
    groups[3] = (leg_entry,keep[3]+collar,leg_texture)
    groups[6] = (shoe_entry,keep[6],shoe_texture)
    shared = {key: remap[key] for key in seam}

    # Verify the original ankle perimeter has two incident triangles per
    # edge using actual vertex indices, rather than a position-based weld.
    rim_ids = set(shared.values())
    incidence = Counter(tuple(sorted((a,b))) for face in groups[3][1]
                        for a,b in zip(face,face[1:]+face[:1])
                        if a in rim_ids and b in rim_ids)
    if len(incidence) != len(rim_ids) or any(n != 2 for n in incidence.values()):
        raise ValueError("The welded ankle rim is not manifold")

    # Relax a continuous neighborhood across the old rim. UV duplicates at
    # the edge of the shoe material follow the same physical points.
    links = defaultdict(set)
    duplicates = defaultdict(set)
    nearby_faces = []
    for group in (3,6):
        for face in groups[group][1]:
            if min(position(vertices[i])[1] for i in face) < -.955:
                continue
            keys = [vertex_key(vertices[i]) for i in face]
            nearby_faces.append(keys)
            for i,key in zip(face,keys):
                duplicates[key].add(i)
            for a,b in zip(keys,keys[1:]+keys[:1]):
                if a != b:
                    links[a].add(b)
                    links[b].add(a)
    points = {k: position(vertices[min(ids)]) for k,ids in duplicates.items()}
    distance = {k: min(math.dist(q,points[r]) for r in seam) for k,q in points.items()}
    for gain in (.36,-.18,.36,-.18,.30):
        updated = points.copy()
        for key,q in points.items():
            f,_ = ramp(distance[key],.058,.012)
            if not f or not links[key]:
                continue
            neighbors = [points[k] for k in sorted(links[key])]
            delta = [sum(a[i]-q[i] for a in neighbors)/len(neighbors) for i in range(3)]
            updated[key] = tuple(x+gain*f*d*w for x,d,w in zip(q,delta,(.75,.42,1.)))
        points = updated
    normals = defaultdict(lambda: [0.,0.,0.])
    for face in nearby_faces:
        a,b,c = [points[k] for k in face]
        u = [x-y for x,y in zip(b,a)]
        v = [x-y for x,y in zip(c,a)]
        # Xbox winding points inward.
        normal = (u[2]*v[1]-u[1]*v[2],u[0]*v[2]-u[2]*v[0],u[1]*v[0]-u[0]*v[1])
        for key in face:
            for i,x in enumerate(normal):
                normals[key][i] += x
    for key,ids in duplicates.items():
        f,_ = ramp(distance[key],.049,.011)
        if not f:
            continue
        normal = normals[key]
        length = math.sqrt(sum(x*x for x in normal))
        if length < 1e-8:
            continue
        old = unpack_normal(struct.unpack_from("<I",vertices[min(ids)],12)[0])
        value = pack_normal(tuple(a+f*(b/length-a) for a,b in zip(old,normal)))
        for i in ids:
            vertices[i] = struct.pack("<fffI",*points[key],value) + vertices[i][16:]


def soften_arch(vertices, groups):
    for i in {i for g in (3,6) for face in groups[g][1] for i in face}:
        v = vertices[i]
        x,y,z = position(v)
        if not -.989 < y < -.897 or not -.043 < z < .142:
            continue
        arch = math.exp(-((z-.024)/.046)**2 - ((y+.947)/.027)**2)
        vamp = math.exp(-((z-.072)/.041)**2 - ((y+.938)/.031)**2)
        # Fill the heel-seat curve and roll the underside into the ball.
        y = max(-1.,y+.006*vamp-.006*arch)
        z -= .005*arch
        vertices[i] = struct.pack("<3f",x,y,z) + v[12:]


def fit(source, donor):
    if source.identity[0] != 4 or donor.identity[0] != 3 or source.identity[1:] != donor.identity[1:]:
        raise ValueError("The outfit and X-ray exports must match the same base mesh")
    if len(source.groups) != 12 or len(donor.groups) != 13:
        raise ValueError("Unexpected material groups")
    curves = profile(source, donor)
    vertices = []
    groups = []
    mappings = ({}, {})

    def take(mesh, group, faces=None):
        entry, original, texture = mesh.groups[group]
        faces = original if faces is None else faces
        mapping = mappings[mesh is donor]
        for i in sorted({i for face in faces for i in face}):
            if i not in mapping:
                mapping[i] = len(vertices)
                v = mesh.vertices[i]
                vertices.append(v if mesh is donor else lift_collar(fit_lower_body(v, curves)))
        groups.append((entry, [tuple(mapping[i] for i in face) for face in faces], texture))

    for i in (0, 1):
        take(donor, i)
    head = [face for face in donor.groups[3][1] if all(position(donor.vertices[i])[1] > .46 for i in face)]
    take(donor, 3, head)
    for i in range(4, 9):
        take(source, i)
    for i in range(9, 13):
        take(donor, i)
    repair_heels(vertices, groups, donor)
    refine_ankles(vertices, groups)
    round_ankle_profile(vertices, groups, source.identity, source.header)
    round_heel_forefoot(vertices, groups)
    blend_ankle_skin(vertices, groups)
    soften_arch(vertices, groups)
    weld_ankle_collar(vertices, groups)
    top = neck_loop(vertices, groups[2][1])
    bottom = neck_loop(vertices, groups[3][1])
    groups[2][1].extend(bridge(vertices, top, bottom))
    fit_joints(vertices, groups, unpack_normal, pack_normal)
    return Mesh(source.identity, source.header, vertices, groups)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Local originals, with both PC and PC X-ray files")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error("Use a separate output directory")
    exports = {}
    for name in NAMES:
        body = Mesh.read(match_proportions(repair((args.source/name).read_bytes())))
        donor = Mesh.read((args.source/name.replace(".pcxray.", ".pc.")).read_bytes())
        exports[name] = fit(body, donor).write()
    args.output.mkdir(parents=True, exist_ok=True)
    for name, result in exports.items():
        with tempfile.NamedTemporaryFile(dir=args.output, delete=False) as temp:
            temp.write(result)
        Path(temp.name).replace(args.output/name)
        print(args.output/name)


if __name__ == "__main__":
    main()
