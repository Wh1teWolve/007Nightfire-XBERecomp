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

