"""Repair the neck material in the two local Countdown XRM2 exports.

Pass an existing X-ray asset directory and a separate output directory.
This tool only writes the two repaired exports and uses no bundled art.
"""

import argparse
import hashlib
import math
from pathlib import Path
import struct
import tempfile

NAMES = ("kiko_combat.pcxray.xrm", "kiko_combat_b.pcxray.xrm")
# These vertices form the back and sides of the existing neck join.
NECK_VERTICES = frozenset(range(48, 62))


def triangles(strip):
    return [
        (b, a, c) if i & 1 else (a, b, c)
        for i, (a, b, c) in enumerate(zip(strip, strip[1:], strip[2:]))
        if a != b and b != c and a != c
    ]


def pack_strip(faces):
    strip = []
    for a, b, c in faces:
        if strip:
            strip.extend((strip[-1], a))
            if len(strip) & 1:
                strip.append(a)
        strip.extend((a, b, c))
    assert triangles(strip) == faces
    return strip


def repair(payload):
    magic, use, _, _, _, record_size = struct.unpack_from("<4s5I", payload)
    if magic != b"XRM2" or use != 4:
        raise ValueError("Expected the PC X-ray variant of the local export")
    record = payload[24:24 + record_size]
    vertex_count, index_count, group_count = struct.unpack_from("<3I", record, 8)
    if vertex_count != 1930 or group_count != 12:
        raise ValueError("Unrecognized mesh layout")
    index_start = 0x60 + vertex_count * 32 + 3
    table_start = index_start + index_count * 2 + 3
    if table_start + 12 * group_count != len(record):
        raise ValueError("Unrecognized XRM2 record length")
    material_count, eye_material, _, head_material = struct.unpack_from("<4i", payload, 24 + record_size)
    if (material_count, eye_material, head_material) != (12, 0, 2):
        raise ValueError("Unrecognized material layout")

    indices = struct.unpack_from(f"<{index_count}H", record, index_start)
    entries, strips = [], []
    offset = 0
    for i in range(group_count):
        start = table_start + i * 12
        entry = bytearray(record[start:start + 12])
        count = struct.unpack_from("<I", entry, 4)[0] + 2
        entries.append(entry)
        strips.append(indices[offset:offset + count])
        offset += count
    if offset != index_count or not all(i < vertex_count for i in indices) or entries[2][11]:
        raise ValueError("Unexpected index or bone palette layout")

    eye = triangles(strips[0])
    head = triangles(strips[2])
    is_neck = lambda face: set(face) <= NECK_VERTICES
    neck = [face for face in eye if is_neck(face)]
    if not neck and sum(map(is_neck, head)) == 12:
        return payload
    if len(neck) != 12 or set().union(*map(set, neck)) != NECK_VERTICES or any(map(is_neck, head)):
        raise ValueError("Expected exactly 12 original neck triangles")
    # Keep the original winding, weights, positions, UVs and texture payload.
    strips[0] = pack_strip([face for face in eye if not is_neck(face)])
    strips[2] = pack_strip(head + neck)
    for i in (0, 2):
        struct.pack_into("<I", entries[i], 4, len(strips[i]) - 2)
    flat = [i for strip in strips for i in strip]
    header = bytearray(record[:index_start])
    struct.pack_into("<I", header, 12, len(flat))
    body = (header + struct.pack(f"<{len(flat)}H", *flat)
            + record[table_start - 3:table_start] + b"".join(entries))
    return payload[:20] + struct.pack("<I", len(body)) + body + payload[24 + record_size:]


# Height, width scale, depth scale and depth shift. The clothing shell is
# a silhouette reference. Keep the original height, hands, head and shoes.
SILHOUETTE = (
    (-.76, 1.00, 1.00, .000),
    (-.63, 1.02, 1.05, .006),
    (-.49, 1.05, 1.02, .014),
    (-.40, 1.07, 1.00, .011),
    (-.25, 1.04, 1.00, .002),
    (-.11, 1.05, 1.00, .000),
    ( .03, 1.02, 1.00, .000),
    ( .16, 1.00, 1.00, .000),
    ( .24,  .98,  .97, -.003),
    ( .32,  .96,  .95, -.004),
    ( .37,  .98, 1.00, .000),
    ( .415, 1.00, 1.00, .000),
)

NECK_REPAIRED_HASHES = {
    "c6b89273bea3879da021878c817cde01593a702a939dcb0b1d648229cfda17c9",
    "61ed455d7af8857ceb1a7a9861a49603687509c8c143b46ce255c355f078bc4e",
}


def section(y):
    for lower, upper in zip(SILHOUETTE, SILHOUETTE[1:]):
        if lower[0] <= y <= upper[0]:
            height = upper[0] - lower[0]
            t = (y - lower[0]) / height
            ease = t * t * (3 - 2 * t)
            slope = 6 * t * (1 - t) / height
            delta = [b - a for a, b in zip(lower[1:], upper[1:])]
            return (
                [a + ease * d for a, d in zip(lower[1:], delta)],
                [slope * d for d in delta],
            )
    return (1, 1, 0), (0, 0, 0)


def remap_normal(word, sx, sz, dx, dz, dz_dx=0):
    widths = (11, 11, 10)
    scales = (1023, 1023, 511)

    def decode(shift, bits, scale):
        raw = (word >> shift) & ((1 << bits) - 1)
        return (raw - (1 << bits) if raw & (1 << (bits - 1)) else raw) / scale

    x, y, z = (decode(shift, bits, scale)
               for shift, bits, scale in zip((0, 11, 22), widths, scales))
    # Inverse transpose of the local silhouette transform.
    z /= sz
    x = (x - dz_dx*z) / sx
    y -= dx * x + dz * z
    length = math.sqrt(x*x + y*y + z*z)
    if not length:
        return word
    return sum((round(value / length * scale) & ((1 << bits) - 1)) << shift
               for value, shift, bits, scale in zip((x, y, z), (0, 11, 22), widths, scales))


def match_proportions(payload):
    if hashlib.sha256(payload).hexdigest() not in NECK_REPAIRED_HASHES:
        raise ValueError("Proportion pass needs one of the original or neck-only local exports")
    result = bytearray(payload)
    vertex_count = struct.unpack_from("<I", payload, 24 + 8)[0]
    for i in range(vertex_count):
        at = 24 + 0x60 + i * 32
        x, y, z, normal = struct.unpack_from("<fffI", payload, at)
        if abs(x) > .3 or not SILHOUETTE[0][0] < y < SILHOUETTE[-1][0]:
            continue
        (sx, sz, shift), (dsx, dsz, ds) = section(y)
        struct.pack_into("<fffI", result, at, x * sx, y, z * sz + shift,
                         remap_normal(normal, sx, sz, x * dsx, z * dsz + ds))
    return bytes(result)



def ramp(value, start, end):
    t = min(1., max(0., (value - start) / (end - start)))
    return t*t*(3 - 2*t), 6*t*(1-t)/(end-start)


def match_nose(payload):
    result = bytearray(payload)
    vertex_count = struct.unpack_from("<I", payload, 24 + 8)[0]
    for i in range(vertex_count):
        at = 24 + 0x60 + i * 32
        x, y, z, normal = struct.unpack_from("<fffI", payload, at)
        if abs(x) >= .033 or not .565 < y < .622 or z <= .093:
            continue
        across, slope_x = ramp(abs(x), .015, .033)
        lower, slope_lower = ramp(y, .565, .583)
        upper, slope_upper = ramp(y, .622, .598)
        strength = .59 * (1-across) * lower * upper
        if not strength:
            continue
        depth = z - .093
        dz_dx = .59 * math.copysign(slope_x, x) * lower * upper * depth
        dz_dy = -.59 * (1-across) * (slope_lower*upper + lower*slope_upper) * depth
        # The depth warp also tilts the face normals around the bridge.
        new_normal = remap_normal(normal, 1, 1-strength, 0, dz_dy, dz_dx)
        struct.pack_into("<fffI", result, at, x, y, z-strength*depth, new_normal)
    return bytes(result)



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--match-proportions", action="store_true")
    parser.add_argument("--match-face", action="store_true")
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error("Use a separate output directory")
    exports = {name: repair((args.source / name).read_bytes()) for name in NAMES}
    if args.match_face and any(hashlib.sha256(payload).hexdigest() not in NECK_REPAIRED_HASHES
                               for payload in exports.values()):
        parser.error("Face pass needs the original or neck-only local exports")
    if args.match_proportions:
        exports = {name: match_proportions(payload) for name, payload in exports.items()}
    if args.match_face:
        exports = {name: match_nose(payload) for name, payload in exports.items()}
    args.output.mkdir(parents=True, exist_ok=True)
    for name, result in exports.items():
        with tempfile.NamedTemporaryFile(dir=args.output, delete=False) as temp:
            temp.write(result)
        Path(temp.name).replace(args.output / name)
        print(args.output / name)


if __name__ == "__main__":
    main()
