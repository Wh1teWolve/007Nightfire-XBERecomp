"""Dominique's ribs and jewellery. The console's blue dress hands over from the chest's bone to the back's within four
centimetres, right under the breast: when she leans or turns, that place shears. Here it does so along the whole of the
ribs. src/game/xray.cpp (EaseRibs) does the same to the dress itself."""
import numpy as np
from PIL import Image

from .mesh import Box, SLOTS, pictures
from .repair import finer, smooth

# belly, back, chest and the upper chest's second bone, as each outfit numbers them
SPINE = {"dominique": (6, 9, 12, 21), "dominique_b": (6, 9, 12, 21), "dominique_jacket": (15, 27, 9, 39)}
LOW, FRONT, BACK = 0.18, 0.31, 0.39  # from where to where the chest takes over: under the breasts, and at the back
JOINED = 0.78  # where the belly's own way from bone to bone has got to at LOW


def share(b, v, bone):
    w = b.V[v, 7].astype(np.int64)
    first = (w >> 16) / 65535
    return np.where((w & 255) == bone, first, 0) + np.where((w >> 8 & 255) == bone, 1 - first, 0)


def ease(b):
    belly, back, chest, upper = SPINE[b.n]

    def long(P, N):
        return LOW - 0.02 < P[:, 1].mean() < BACK - 0.04 and np.abs(P[:, 0]).max() < 0.14 and max(
            np.linalg.norm(P - np.roll(P, 1, 0), axis=1)) > 0.016

    for _ in range(3):
        finer(b, long)
    v = np.unique(np.concatenate([b.T[g].ravel() for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]))
    own = [share(b, v, q) for q in (belly, back, chest, upper)]
    y = b.P[v, 1]
    v = v[(sum(own) > 0.995) & (y > LOW - 0.01) & (y < BACK)]
    x, y, z = b.P[v].T
    old = share(b, v, back) + 2 * (share(b, v, chest) + share(b, v, upper))  # 0 the belly, 1 the back, 2 the chest
    behind = smooth((np.degrees(np.arctan2(np.abs(x), z)) - 70) / 40)
    high = FRONT + (BACK - FRONT) * behind
    along = np.clip((y - LOW) / (high - LOW), 0, 1)
    come = smooth((y - LOW + 0.01) / 0.025)
    way = old + (JOINED + (2 - JOINED) * along - old) * come
    second = share(b, v, upper) * smooth((y - high) / 0.025)  # only where the back has no more share
    w = []
    for i in range(len(v)):
        if way[i] < 1:
            pair, first = (back, belly), way[i]
        elif way[i] < 1.999 or second[i] <= 0:
            pair, first = (chest, back), way[i] - 1
        else:
            pair, first = (chest, upper), 1 - second[i]
        w.append(int(round(min(first, 1) * 65535)) << 16 | pair[1] << 8 | pair[0])
    b.put(v, w=np.array(w, np.uint32))


def together(b, groups):
    """Groups drawn as one, the first: their pictures side by side in a new one. For solid ones alone."""
    own = pictures(b.n)
    pics = [Image.fromarray(np.asarray(b.pics[b.gt[g]] if b.gt[g] >= 0 else own[b.slot[g]])[..., :3]) for g in groups]
    side = max(max(p.size) for p in pics)
    wide = np.hstack([np.asarray(p.resize((side, side), Image.BICUBIC)) for p in pics])
    T = []
    for k, g in enumerate(groups):
        v, at = np.unique(b.T[g], return_inverse=True)
        u = b.U[v] - np.floor(b.U[v].min(0) + 0.001)
        assert u.max() < 1.01
        u = np.clip(u, 0.5 / side, 1 - 0.5 / side)
        u[:, 0] = (u[:, 0] + k) / len(groups)
        new = b.add(b.P[v], b.N[v], u, b.V[v, 7], b.V[v, 4])
        T.append(new[at.reshape(-1, 3)])
        b.T[g] = b.T[g][:0]
    b.T[groups[0]], b.gt[groups[0]] = np.vstack(T), len(b.pics)
    b.art[len(b.pics)] = wide.astype(float)
    b.dirty.add(len(b.pics))
    b.pics = list(b.pics) + [wide]
    b.tex = b.tex + [(wide.shape[1], wide.shape[0], b"")]


def jewellery(b):
    """The necklace, its pendant and the strands her earrings hang on, whose groups the body had taken. The game draws no
    more groups than the outfit has, so the body's parts go to empty ones; where there are none (her plainer blue dress)
    they share one, and so do the pendant and the earrings' stones."""
    worn = Box(b.n)
    group = {SLOTS[b.n][slot]: g for g, slot in enumerate(worn.slot) if slot < len(SLOTS[b.n])}
    if "necklace" not in group:
        return
    necklace, pendant, stones = (group[k] for k in ("necklace", "pendant", "diamond"))
    free = [g for g in range(len(b.T)) if not len(b.T[g]) and b.gt[g] < 0 and b.slot[g] == 4]
    if len(free) >= 2:
        for g, to in zip((necklace, pendant), free):
            b.T[to], b.gt[to] = b.T[g], b.gt[g]
        kept = (necklace, pendant)
    else:
        together(b, (pendant, necklace))  # the hips and the waist, which lie there
        hips, picture = b.T[pendant], b.gt[pendant]
        b.T[pendant], b.gt[pendant] = worn.T[pendant], -1
        together(b, (stones, pendant))
        b.T[pendant], b.gt[pendant] = hips, picture
        kept = (necklace,)
    for g in kept:
        b.T[g], b.gt[g] = worn.T[g], -1
