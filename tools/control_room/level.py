"""Phoenix Base, Countdown's third part and Sub Pen out of your own copy of the game: their meshes, with their light, and how bright its textures are on the whole."""
import glob
import os
import struct
import sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [os.path.join(REPO, 'tools', 'hd_textures'), os.path.join(REPO, 'tools', 'wheel_icons', 'game')]
import textures as T
import game_icons
KEPT = os.path.join(REPO, '.local', 'control_room')
# each level's file and the meshes that tell it
PHOENIX, COUNTDOWN = ('level.bin', b'stealthship', b'screenc'), ('countdown.bin', b'stealthship', b'Controlroom_chairs')
SUB_PEN = ('sub_pen.bin', b'b4comdesk2', b'Clongsilverpanel1')

def start(M):
    for i in range(0, 64, 4):
        if M[i:i + 4] == b'\x14\x00\x00\x0e':
            return i

def walk(M):
    at = start(M)
    while at is not None and at + 4 <= len(M):
        h, = struct.unpack_from('<I', M, at)
        s = h & 16777215
        if s < 4:
            break
        yield (at + 4, h >> 24, s - 4)
        at += s

class O:
    pass

def unpack_normal(p):
    p = p.astype(np.int64)
    x, y, z = (p & 2047, p >> 11 & 2047, p >> 22 & 1023)
    x = np.where(x >= 1024, x - 2048, x)
    y = np.where(y >= 1024, y - 2048, y)
    z = np.where(z >= 512, z - 1024, z)
    return np.c_[x / 1023, y / 1023, z / 511]

def texs(M):
    for c, ty, cs in walk(M):
        if ty != 24:
            continue
        m = M.find(b'KXT\x06', c - 4, c + 64)
        r = m < 0
        q = c if r else m
        yield (struct.unpack_from('<H', M, c)[0] if r and M[c + 2:c + 4] == b'TD' else None, M[q + 52:q + 88].split(b'\x00')[0].decode('latin1'), q)

def section(M):
    s = O()
    s.tex = [(r, n, q) for r, n, q in texs(M)]
    s.meshes = []
    for c, ty, cs in walk(M):
        if ty == 13:
            h = M.find(b'KXE\x06', c - 8, c + 64)
            me = O()
            s.meshes.append(me)
            me.at = c
            me.ok = False
            me.name = '?'
            if h < 0:
                continue
            _, _, nv, ni, ng, tt, em, z, ki = struct.unpack_from('<4siIIIIIII', M, h)
            me.name = M[h + 44:h + 76].split(b'\x00')[0].decode('latin1')
            me.nv, me.ng, me.ki = (nv, ng, ki)
            me.groups = []
            st = 32 if ki == 1 else 28
            e = h + 96 + nv * st
            if not nv or e + 3 + 2 * ni + 3 + 12 * ng > len(M):
                continue
            V = np.frombuffer(M, np.uint8, nv * st, h + 96).reshape(nv, st)
            me.P = V[:, :12].copy().view('<f4').astype(float)
            me.N = -unpack_normal(V[:, 12:16].copy().view('<u4')[:, 0])
            me.C = V[:, 16:20][:, [2, 1, 0, 3]].astype(float)
            me.UV = V[:, st - 8:st].copy().view('<f4').astype(float)
            ix = np.frombuffer(M, '<u2', ni, e + 3).astype(int)
            g0 = e + 3 + 2 * ni + 3
            at = 0
            me.ok = True
            for g in range(ng):
                tx, a, cnt, fl = struct.unpack_from('<HHII', M, g0 + 12 * g)
                s2 = ix[at:at + cnt + 2]
                at += cnt + 2
                tri = []
                for k in range(len(s2) - 2):
                    a_, q, r = map(int, s2[k:k + 3])
                    if len({a_, q, r}) < 3 or max(a_, q, r) >= nv:
                        continue
                    tri.append((q, a_, r) if k % 2 else (a_, q, r))
                me.groups.append((tx, fl, np.array(tri, int).reshape(-1, 3)))
    return s

def unpack(assets):
    """The levels as the game's own code unpacks them, kept in .local."""
    os.makedirs(T.CACHE, exist_ok=True)
    os.makedirs(KEPT, exist_ok=True)
    game_icons.CACHE = T.CACHE
    game_icons.make_blob(os.path.join(assets, 'default.xbe'))
    exe = game_icons.build_unpacker()
    left = [PHOENIX, COUNTDOWN, SUB_PEN]
    for archive in sorted(glob.glob(os.path.join(assets, 'eurocom', 'filesys.d[0-9][0-9]'))):
        for b in T.unpacked(archive, exe):
            for one in [x for x in left if x[1] in b and x[2] in b]:
                with open(os.path.join(KEPT, one[0]), 'wb') as f:
                    f.write(b)
                left.remove(one)
            if not left:
                return
    sys.exit('not in %s: %s' % (assets, ', '.join(x[0] for x in left)))

def load(which=PHOENIX):
    file = os.path.join(KEPT, which[0])
    if not os.path.exists(file):
        sys.exit('first: make_room.py --assets <your copy of the game, unpacked>')
    with open(file, 'rb') as f:
        b = f.read()
    # the mean colour of each texture
    means = {t.name: T.picture(t)[..., :3].reshape(-1, 3).mean(0) for t in map(lambda parts: T.Texture(*parts), T.in_file(b))}
    # the package's parts: a size and a kind each; the level itself is the one with its meshes
    at, count = struct.unpack_from('<II', b)
    for i in range(count):
        size, = struct.unpack_from('<I', b, 32 + 14 * i)
        if size > 65536 and b.find(which[1], at, at + size) >= 0 and (start(b[at:at + 64]) is not None):
            return (section(b[at:at + size]), means)
        at += size
    sys.exit('not the level: ' + file)
