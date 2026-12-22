"""Writes the pieces of the Xbox version's level files."""
import struct
import numpy as np

PLANE = 6.103888e-5


def chunk(kind, data, fill=0xff):
    data = bytes(data)
    data += bytes([fill]) * (-len(data) % 4)
    return struct.pack("<I", kind << 24 | len(data) + 4) + data


def walk(m, at=4):
    while at < len(m):
        head, = struct.unpack_from("<I", m, at)
        if not head & 0xffffff:
            break
        yield at, head >> 24, head & 0xffffff
        at += head & 0xffffff


def pack_normals(n):
    q = np.rint(np.clip(n, -1, 1) * [1023, 1023, 511]).astype(np.int64)
    return ((q[:, 0] & 0x7ff) | (q[:, 1] & 0x7ff) << 11 | (q[:, 2] & 0x3ff) << 22).astype(np.uint32)


def strip(tris):
    """Triangles as one strip, joined by empty triangles."""
    edges = {}
    for i, t in enumerate(tris):
        for k in range(3):
            edges.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used = [False] * len(tris)
    out = []

    def take(a, b):
        for i in edges.get((a, b), ()):
            if not used[i]:
                used[i] = True
                return next(v for v in tris[i] if v != a and v != b)
        return None

    for i, t in enumerate(tris):
        if used[i]:
            continue
        best = None
        for k in range(3):  # the start that runs on
            a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
            if best is None or any(not used[j] and j != i for j in edges.get((c, b), ())):
                best = (a, b, c)
        used[i] = True
        s = list(best)
        while True:  # triangle n is (n, n+1, n+2), turned round when n is odd
            p, q = s[-2], s[-1]
            v = take(q, p) if len(s) % 2 else take(p, q)
            if v is None:
                break
            s.append(v)
        if out:
            out += [out[-1], s[0]]
            if len(out) % 2:
                out.append(s[0])
        out += s
    return out


def mesh(name, kind, pos, normal, colour, uv, groups, runs=None):
    """groups: (texture, flags, triangles), or with runs (texture, flags, [(whose, triangles)]). colour is blue, green, red,
    alpha. runs gets (first index, indices, whose): made all the same, the triangles in them are gone."""
    v = np.zeros(len(pos), np.dtype([("p", "<f4", 3), ("n", "<u4"), ("c", "u1", 4), ("t", "<f4", 2)]))
    v["p"], v["n"], v["c"], v["t"] = pos, pack_normals(normal), colour, uv
    index, table, total, empty, before = [], [], 0, 0, None
    for texture, flags, tris in groups:
        if runs is None:
            s = strip(tris)
        else:
            s, some, tris = [], tris, [t for _, of in tris for t in of]
            for whose, of in some:
                one = strip(of)
                if s:
                    s += [s[-1], one[0]]  # the first of the two goes with the run before
                    if len(s) % 2:
                        s.append(one[0])
                    runs[-1][1] += 1
                runs.append([len(index) + len(s), len(one), whose])
                s += one
        index += s
        # the high half: what to set anew, everything for the first group and then what differs from the one before
        change = 0x7b if before is None else (flags ^ before) & 0x0a
        table.append(struct.pack("<HHII", texture, 0xffff, len(s) - 2, change << 16 | flags))
        before = flags
        total += len(s) - 2
        empty += len(s) - 2 - len(tris)
    assert len(pos) < 0xffff
    head = struct.pack("<4siIIIIIIIII", b"\x4b\x58\x45\x06", -1, len(v), len(index), len(groups), total, empty, 0, kind, 0, 0)
    head += name.encode()[:0x1f].ljust(0x34, b"\0")
    return chunk(0x0d, head + v.tobytes() + b"\0\0\0" + np.array(index, "<u2").tobytes() + b"\0\0\0" + b"".join(table))


def bounds(name, flags, pos):
    lo, hi = np.min(pos, 0), np.max(pos, 0)
    c = (lo + hi) / 2
    return chunk(0x04, struct.pack("<iI10f", -1, flags, *c, np.linalg.norm(np.asarray(pos) - c, axis=1).max(), *lo, *hi) + name.encode() + b"\0")


def collision(tris, normals, material, leaf=80, span=24.0):
    """tris (n, 3, 3), their normals and one material byte each."""
    tris, normals, material = np.asarray(tris, float), np.asarray(normals, float), np.asarray(material, np.uint8)
    mid = (tris.min(1) + tris.max(1)) / 2
    nodes, blocks, rows, order = [], bytearray(), [], []

    def build(ids):
        me = len(nodes)
        nodes.append(None)
        t = tris[ids]
        lo, hi = t.min((0, 1)), t.max((0, 1))
        c = mid[ids]
        spread = np.ptp(c, axis=0)
        if len(ids) > leaf or ((hi - lo).max() > span and len(ids) > 12):
            axis = int(spread.argmax())
            o = np.argsort(c[:, axis], kind="stable")
            left = build(ids[o[:len(ids) // 2]])
            right = build(ids[o[len(ids) // 2:]])
            nodes[me] = (lo, left, right, hi, 0, 0, np.zeros(3), 0.0)
            return me
        centre = (lo + hi) / 2
        scale = max((hi - lo).max() / 2 / 32000, 1e-6)
        block = len(blocks) // 64
        data, seen, start = [], {}, len(order)

        def put(key):
            if key not in seen:
                seen[key] = len(data)
                data.extend(key)
            return seen[key]
        for i in ids:
            q = np.rint((tris[i] - centre) / scale).astype(int)
            n = np.rint(normals[i] / PLANE).astype(int).clip(-32767, 32767)
            real = q * scale + centre
            d = -float((real @ (n * PLANE)).mean())
            rows.append([put(tuple(p)) for p in q.tolist()] + [put(tuple(n.tolist()) + struct.unpack("<2h", struct.pack("<f", d)))])
            order.append(i)
        raw = np.array(data, "<i2").tobytes()
        blocks.extend(raw + bytes(-len(raw) % 64))
        nodes[me] = (lo, -1, start, hi, len(order), block, centre, scale)
        return me

    build(np.arange(len(tris)))
    assert len(tris) < 32768 and len(blocks) // 64 < 65536
    body = bytes(blocks)
    for lo, l, r, hi, end, block, c, s in nodes:
        body += struct.pack("<3f2h3fhH4f", *lo, l, r, *hi, end, block, *c, s)
    body += np.array(rows, "<u2").tobytes() + material[order].tobytes()
    head = struct.pack("<IHHII12x", 5, len(nodes), len(tris), len(blocks) // 64, len(body))
    return chunk(0x2e, head + body)


def track(keys):
    """What a thing moves along: places and turns, about the up axis if no other is given."""
    return chunk(0x19, b"".join(struct.pack("<7f", *p, *(-np.sin(a / 2) * np.asarray(axis[0] if axis else (0, 1, 0), float)), -np.cos(a / 2)) for p, a, *axis in keys))


def instance(model, ident, kind, pos, rot, props, rest=None, track=None):
    if rest is None:
        half = rot[1] / 2
        rest = struct.pack("<7f", 0, -np.sin(half), 0, np.cos(half), 1, 1, 1) + (bytes(8) if track is None else struct.pack("<HHI", *track))
    return struct.pack("<HHiI6f", model & 0xffff, 0, ident, kind, *pos, *rot) + rest + struct.pack("<I", len(props)) + b"".join(struct.pack("<2I", *p) for p in props)


def paths(points, links, corners, walls):
    """The computer players' network, points 8 cm above the floor with links that go both ways, and the lines they do not
    cross when they walk straight."""
    d = struct.pack("<II", 8, 2)
    for name, flags, at, pairs, node, link in (
            (b"Default Navigation", 0x80000002, points, links, "4567ab89ded6fc3dded6fc3dded6fc3dce8a4602df9b57136745230110325476", "ded6fc3d"),
            (b"Level Boundary", 1, corners, walls, "", "6745230167452301")):
        d += name.ljust(0x80, b"\0") + struct.pack("<I32xII", flags, len(at), 8) + bytes(range(8))
        for i, p in enumerate(at):
            d += struct.pack("<IIII4f", i, 0, 0x87654321, 0x9abcdef0, *p, 1) + bytes.fromhex(node)
        d += struct.pack("<I", len(pairs))
        for i, (a, b) in enumerate(pairs):
            d += struct.pack("<IIHH", i, 0, a, b) + bytes.fromhex(link)
    return chunk(0x05, d)


def to565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.int32)
    return ((c[..., 0] * 31 + 127) // 255 << 11) | ((c[..., 1] * 63 + 127) // 255 << 5) | ((c[..., 2] * 31 + 127) // 255)


def from565(v):
    return np.stack([(v >> 11 & 31) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31], -1)


def dxt1(rgb, hole=None, four=False):
    """An RGB picture as DXT1; hole marks the see-through pixels."""
    h, w = rgb.shape[:2]
    if h < 4 or w < 4:
        pad = (0, max(0, 4 - h)), (0, max(0, 4 - w))
        rgb = np.pad(rgb, (*pad, (0, 0)), mode="edge")
        hole = None if hole is None else np.pad(hole, pad, mode="edge")
        h, w = rgb.shape[:2]
    cells = lambda a, *n: a.reshape(h // 4, 4, w // 4, 4, *n).swapaxes(1, 2).reshape(-1, 16, *n)
    px = cells(rgb.astype(np.float64), 3)
    cut = np.zeros(px.shape[:2], bool) if hole is None else cells(hole)
    solid = np.where(cut, 0.0, 1.0)
    count = np.maximum(solid.sum(1), 1)[:, None]
    mean = (px * solid[..., None]).sum(1) / count
    px = np.where(cut[..., None], mean[:, None], px)
    d = px - mean[:, None]
    cov = np.einsum("nki,nkj->nij", d, d)
    axis = np.ones((len(px), 3))
    for _ in range(8):
        axis = np.einsum("nij,nj->ni", cov, axis)
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-9
    t = np.einsum("nki,ni->nk", d, axis)
    c0, c1 = to565(mean + axis * t.max(1, keepdims=True)), to565(mean + axis * t.min(1, keepdims=True))
    three = cut.any(1)  # the three colour form has a see-through entry, and wants the smaller end first
    swap = np.where(three, c0 > c1, c0 < c1)
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    a, b = from565(c0), from565(c1)
    three |= c0 == c1
    if four:  # beside an alpha of its own there are always four
        three[:] = False
    m = three[:, None]
    pal = np.stack([a, b, np.where(m, (a + b) / 2, (2 * a + b) / 3), np.where(m, 1e6, (a + 2 * b) / 3)], 1)
    idx = ((px[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1)
    idx[cut] = 3
    out = np.zeros(len(px), np.dtype([("a", "<u2"), ("b", "<u2"), ("i", "<u4")]))
    out["a"], out["b"], out["i"] = c0, c1, (idx.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1)
    return out.tobytes()


def dxt5(rgb, alpha):
    h, w = alpha.shape
    if h < 4 or w < 4:
        pad = (0, max(0, 4 - h)), (0, max(0, 4 - w))
        rgb, alpha = np.pad(rgb, (*pad, (0, 0)), mode="edge"), np.pad(alpha, pad, mode="edge")
        h, w = alpha.shape
    a = np.rint(alpha.reshape(h // 4, 4, w // 4, 4).swapaxes(1, 2).reshape(-1, 16)).clip(0, 255)
    # six steps between the ends, and nothing and all
    inner = np.where((a > 0) & (a < 255), a, np.nan)
    none = np.isnan(inner).all(1)
    inner[none] = 128
    lo, hi = np.nanmin(inner, 1), np.nanmax(inner, 1)
    steps = np.stack([lo, hi] + [(lo * (5 - k) + hi * k) / 5 for k in range(1, 5)] + [np.zeros(len(a)), np.full(len(a), 255.0)], 1)
    which = abs(a[:, :, None] - steps[:, None]).argmin(-1).astype(np.uint64)
    bits = (which << (3 * np.arange(16, dtype=np.uint64))).sum(1)
    out = np.zeros(len(a), np.dtype([("a", "<u8"), ("c", "<u8")]))
    out["a"] = lo.astype(np.uint64) | hi.astype(np.uint64) << np.uint64(8) | bits << np.uint64(16)
    out["c"] = np.frombuffer(dxt1(rgb, four=True), "<u8")
    return out.tobytes()


def cutout(name, rgba):
    """A picture with holes, (h, w, 4): its edges keep their softness, and the holes take the colour next to them. Twice as
    fine where it is small, or its edges show the steps of its pixels."""
    from PIL import Image
    h, w = rgba.shape[:2]
    rgb, alpha = rgba[..., :3].astype(np.float64), rgba[..., 3].astype(np.float64)
    weight = (alpha / 255) ** 2
    colour, sure = rgb * weight[..., None], weight.copy()
    while True:  # from the nearest solid pixels outwards
        empty = sure < 1e-3
        if not empty.any() or empty.all():
            break
        near_c, near_w = np.zeros_like(colour), np.zeros_like(sure)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            s = np.roll(sure, (dy, dx), (0, 1))
            near_c += np.roll(colour, (dy, dx), (0, 1))
            near_w += s
        fill = empty & (near_w > 1e-3)
        colour[fill] = near_c[fill] / near_w[fill][:, None]
        sure[fill] = 1
    full = colour / np.maximum(sure, 1e-3)[..., None]
    while max(h, w) <= 128:
        big = lambda x: np.asarray(Image.fromarray(np.pad(x, 8, mode="wrap").astype(np.float32)).resize(((w + 16) * 2, (h + 16) * 2), Image.BICUBIC))[16:-16, 16:-16]
        full = np.stack([big(full[..., k]) for k in range(3)], -1).clip(0, 255)
        alpha = ((big(alpha) - 127.5) * 1.5 + 127.5).clip(0, 255)
        h, w = h * 2, w * 2
    data, levels = b"", 0
    while True:
        data += dxt5(full, alpha)
        levels += 1
        if min(alpha.shape) <= 4 or levels == 7:
            break
        half = lambda x: (x[::2, ::2] + x[1::2, ::2] + x[::2, 1::2] + x[1::2, 1::2]) / 4
        full, alpha = half(full), half(alpha)
    return packed(name, data, w, h, 4, levels)


def texture(name, rgb, hole=None, mark=b""):
    """The texture chunk and its row of the texture table. mark: what the first bytes of the picture are to be."""
    h, w = rgb.shape[:2]
    data, levels, a, c = b"", 0, rgb.astype(np.float64), None if hole is None else hole.astype(np.float64)
    while True:
        data += dxt1(a, None if c is None else c > 0.5)
        levels += 1
        if min(a.shape[:2]) <= 4 or levels == 7:
            break
        half = lambda x: (x[::2, ::2] + x[1::2, ::2] + x[::2, 1::2] + x[1::2, 1::2]) / 4
        a, c = half(a), None if c is None else half(c)
    return packed(name, mark + data[len(mark):], w, h, int(hole is not None), levels)


def packed(name, data, w, h, kind, levels):
    """kind: 0 DXT1, 1 with holes, 4 DXT5"""
    head = struct.pack("<4siIIIIIIIIII", b"\x4b\x58\x54\x06", -1, len(data) + 127, w, h, kind, levels, 0, 4 if kind == 4 else 1, 1, 0, 0)
    # the name sits at +0x34 of the picture's head, the pixels at +0x58
    head = (head + bytes(4) + name.encode()[:0x1f]).ljust(0x58, b"\0")
    row = struct.pack("<BBHHHi", 0x10 if kind else 0, 0, w - 1, h - 1, 1, -1)
    return chunk(0x18, head + data + bytes(127)), row  # room for the game to line the pixels up on 128 bytes
