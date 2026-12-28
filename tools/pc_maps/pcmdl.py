"""Nightfire PC .mdl (v14, MDLZ): bodyparts, models, meshes in model space (T-pose, Z up)."""
import struct
import numpy as np

def load(path):
    b = open(path, "rb").read()
    I32 = lambda o: struct.unpack_from("<I", b, o)[0]
    ntex, texidx = I32(0xB4), I32(0xB8)
    texs = [b[texidx + i * 0x88 + 0x40: texidx + i * 0x88 + 0x80].split(b"\0")[0].decode() for i in range(ntex)]
    nv, ni = I32(0xFC), I32(0x100)
    idx_at, pos_at, uv_at = I32(0x104), I32(0x108), I32(0x110)
    P = np.frombuffer(b, np.float32, nv * 4, pos_at).reshape(nv, 4)[:, :3].copy()
    U = np.frombuffer(b, np.float32, nv * 2, uv_at).reshape(nv, 2).copy()
    IDX = np.frombuffer(b, np.uint16, ni, idx_at).astype(np.int64)
    parts = {}
    nb, bi = I32(0xCC), I32(0xD0)
    for p in range(nb):
        o = bi + p * 76
        pname = b[o:o + 64].split(b"\0")[0].decode()
        nm, base, mi = struct.unpack_from("<3I", b, o + 64)
        models = []
        for m in range(nm):
            mo = mi + m * 0x84
            mname = b[mo:mo + 64].split(b"\0")[0].decode()
            meshes = []
            for k in range(24):
                e = I32(mo + 0x24 + 4 * k)
                if not e:
                    continue
                tex, n, rp = struct.unpack_from("<3I", b, e)
                for r in range(n):
                    start, count, v0, v1 = struct.unpack_from("<4H", b, rp + r * 0x20 + 0x18)
                    meshes.append((tex, IDX[start:start + count].reshape(-1, 3)))
            models.append((mname, meshes))
        parts[pname] = models
    return dict(tex=texs, P=P, U=U, parts=parts)



def turned(a):
    """The matrix of turns about x, y and z, in this order."""
    (a, b, c), (x, y, z) = np.cos(a), np.sin(a)
    return np.array([[b * c, x * y * c - a * z, a * y * c + x * z], [b * z, x * y * z + a * c, a * y * z - x * c], [-y, x * b, a * b]])


def places(b, anim=None, frame=0):
    """Where a model's bones are, (turn, place) of each: as it was made, or at a frame of a sequence."""
    count, at = struct.unpack_from("<2I", b, 0x8C)
    out = []
    for i in range(count):
        o = at + 112 * i
        parent, = struct.unpack_from("<i", b, o + 32)
        value, scale = np.array(struct.unpack_from("<6f", b, o + 64)), struct.unpack_from("<6f", b, o + 88)
        if anim is not None:
            for k, off in enumerate(struct.unpack_from("<6H", b, anim + 12 * i)):
                if off:  # runs of (values kept, frames they last), then the values
                    at_run, left = anim + 12 * i + off, frame
                    while b[at_run + 1] and left >= b[at_run + 1]:
                        left -= b[at_run + 1]
                        at_run += 2 + 2 * b[at_run]
                    value[k] += struct.unpack_from("<h", b, at_run + 2 + 2 * min(left, max(b[at_run] - 1, 0)))[0] * scale[k]
        r, p = turned(value[3:]), value[:3]
        if parent >= 0:
            r, p = out[parent][0] @ r, out[parent][0] @ p + out[parent][1]
        out.append((r, p))
    return out


def bodies(path):
    """How many models a file's first part has to choose from, by its body number."""
    b = open(path, "rb").read()
    return struct.unpack_from("<I", b, struct.unpack_from("<I", b, 0xD0)[0] + 64)[0]


def moves(path, sequence, stands):
    """How a model's bones move in a sequence from where they are as it stands: its frames a second, and of each frame the
    (turn, place) of each bone. None if it has no such sequence."""
    b = open(path, "rb").read()
    I32 = lambda o: struct.unpack_from("<I", b, o)[0]
    count, at = I32(0xA4), I32(0xA8)
    known = {b[at + 188 * i:at + 188 * i + 32].split(b"\0")[0].decode("latin1").lower(): at + 188 * i for i in range(count)}
    if sequence.lower() not in known:
        return None
    o = known[sequence.lower()]
    still = places(b, I32(known.get(stands.lower(), next(iter(known.values()))) + 124))
    frames = []
    for f in range(max(I32(o + 56), 1)):
        frames.append([(r1 @ r0.T, p1 - r1 @ r0.T @ p0) for (r0, p0), (r1, p1) in zip(still, places(b, I32(o + 124), f))])
    return struct.unpack_from("<f", b, o + 32)[0], frames


def prop(path, sequence, body, skin, whose=None):
    """What a level shows of a model that stands in it: [(texture, shader, corners (n, 3, 3), normals, uv)]. whose gets of
    each of these the bone every corner goes with most."""
    b = open(path, "rb").read()
    I32 = lambda o: struct.unpack_from("<I", b, o)[0]
    text = lambda o: b[o:o + 64].split(b"\0")[0].decode("latin1").strip().lower()
    m = load(path)
    count, at = I32(0xA4), I32(0xA8)
    anims = {b[at + 188 * i:at + 188 * i + 32].split(b"\0")[0].decode("latin1").lower(): I32(at + 188 * i + 124) for i in range(count)}
    made, now = places(b), places(b, anims.get(sequence.lower(), next(iter(anims.values()), None)))
    nv = I32(0xFC)
    normals = np.frombuffer(b, np.float32, nv * 4, I32(0x10C)).reshape(nv, 4)[:, :3].astype(float)
    weights = np.frombuffer(b, np.float32, nv * 4, I32(0x118)).reshape(nv, 4)
    own = np.frombuffer(b, np.uint8, nv * 4, I32(0x11C)).reshape(nv, 4)
    moves = []
    for (r0, p0), (r1, p1) in zip(made, now):
        r = r1 @ r0.T
        moves.append((r, p1 - r @ p0))
    refs, families, table = I32(0xC0), I32(0xC4), I32(0xC8)
    out = []
    for i in range(I32(0xCC)):
        o = I32(0xD0) + 76 * i
        models, base, first = struct.unpack_from("<3I", b, o + 64)
        mo = first + (body // max(base, 1)) % models * 0x84
        for k in range(24):
            e = I32(mo + 0x24 + 4 * k)
            if not e:
                continue
            tex, n, rp = struct.unpack_from("<3I", b, e)
            if tex < refs and skin < families:
                tex, = struct.unpack_from("<H", b, table + 2 * (skin * refs + tex))
            for q in range(rp, rp + n * 0x20, 0x20):
                bones = b[q:q + 24]
                start, many = struct.unpack_from("<2H", b, q + 24)
                ids = np.frombuffer(b, np.uint16, many // 3 * 3, I32(0x104) + 2 * start).astype(int)
                p, nrm = np.zeros((len(ids), 3)), np.zeros((len(ids), 3))
                for j in range(4):
                    for which in np.unique(own[ids, j]):
                        some = (own[ids, j] == which) & (weights[ids, j] > 0)
                        if which >= 24 or not some.any():
                            continue
                        r, t = moves[bones[which] if bones[which] < len(moves) else 0]
                        w = weights[ids[some], j][:, None]
                        p[some] += (m["P"][ids[some]] @ r.T + t) * w
                        nrm[some] += normals[ids[some]] @ r.T * w
                if whose is not None:
                    most = own[ids, weights[ids].argmax(1)]
                    whose.append(np.array([bones[w] if w < 24 and bones[w] < len(moves) else 0 for w in most]).reshape(-1, 3))
                out.append((text(I32(0xB8) + tex * 0x88 + 64), text(I32(0xB8) + tex * 0x88), p.reshape(-1, 3, 3), nrm.reshape(-1, 3, 3), m["U"][ids].reshape(-1, 3, 2)))
    return out
