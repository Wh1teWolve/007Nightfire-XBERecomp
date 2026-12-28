"""The console's hands on the PC's arms: the hand's picture without its sleeve's shadow, the forearm's last stretch built
anew, and the arm's picture in the hand's own colours at the wrist."""
import numpy as np
from PIL import Image

import characters
import models
from . import mesh
from .mesh import File, TURN, boundary, dxt1, tris, unpack

# each woman's hand picture, by its place in the level
PICTURE = dict(kiko_tokyo=253, servant=296, dominique=283, dominique_b=283, dominique_party=210, dominique_jacket=342,
               business_a=313, business_b=287, reporter=291, partygirl01=210, partygirl02=210, partygirl03=210, partygirl04=210,
               kiko_party=222, kiko_party_b=222)
TOP = dict(kiko_tokyo=0.72, servant=0.785)  # how far out, of their reach, the arms built anew may be cut


def hand_picture(name):
    package, _ = mesh.console.place(name)
    at, w, h = package.textures()[PICTURE[name]]
    return dxt1(package.data[at + 0x58:at + 0x58 + w * h // 2], w, h)[..., :3].astype(float)


def at(pixels, uv):
    h, w = pixels.shape[:2]
    return pixels[(uv[..., 1] % 1 * h).astype(int) % h, (uv[..., 0] % 1 * w).astype(int) % w]


def soft(pixels, uv):
    h, w = pixels.shape[:2]
    return np.mean([at(pixels, uv + np.array([i / w, j / h])) for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)


def split(file):
    """Vertices, places, picture places, and each group's triangles."""
    V = file.box.raw.copy()
    return V, V[:, :3].copy().view("f4").astype(float), V[:, 5:7].copy().view("f4").astype(float), [tris(s) for _, s in file.box.groups]


def without_shadow(name, data):
    """Some hands' pictures are dark along one edge, a sleeve's shadow: the vertices there go to the plain skin beside it."""
    if name not in ("kiko_tokyo", "dominique_jacket", "business_a"):
        return data
    file = File(data)
    V, P, U, T = split(file)
    reach = np.abs(P[:, 0]).max()
    groups = [g for g, t in enumerate(T) if file.gt[g] < 0 and len(t) and (P[t][..., 0].min(1) > 0.62 * reach).any()]
    if name == "kiko_tokyo":
        groups = [g for g in groups if file.box.slot(g) == 9]
    own = np.unique(file.box.groups[groups[0]][1])
    if name == "kiko_tokyo":
        for v in own:
            t = float(U[v, 1]) - 2
            if t < 0.2:
                V[v, 6] = np.float32(2 + 0.145 + max(t, 0) * 0.2).view(np.uint32)
    else:
        column = hand_picture(name).mean((0, 2))
        good = np.nonzero(column > 0.93 * np.median(column))[0].max() / len(column)
        base = np.floor(U[own][:, 0].min() + 0.05)
        for v in own:
            t = float(U[v, 0] - base)
            if t > good - 0.06:
                V[v, 5] = np.float32(base + good - 0.06 + (t - good + 0.06) * 0.06 / (1.02 - good + 0.06)).view(np.uint32)
    return file.packed(V, file.box.groups)


def pack(n):
    n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)
    q = np.rint(n * [1023, 1023, 511]).astype(np.int64)
    return ((q[:, 0] & 2047) | ((q[:, 1] & 2047) << 11) | ((q[:, 2] & 1023) << 22)).astype(np.uint32)


def cut_at(X, T, side, top):
    """The furthest place under which the arm ends in one whole ring clear of the wrist."""
    xs = np.unique(np.round([X[i, 0] * side for t in T for i in t], 3))
    reach = abs(X[:, 0]).max()
    for c in xs[(xs > 0.42 * reach) & (xs < top * reach)][::-1]:
        kept = [t for t in T if (X[list(t), 0] * side).max() <= c + 1e-3]
        rings = [q for q in boundary(X, kept) if len(q) > 4 and (X[q, 0] * side).min() > 0.3 * reach]
        if len(rings) == 1 and np.ptp(X[rings[0], 0]) < 0.03:
            return c + 1e-3
    raise ValueError("no whole ring round the arm")


def around(angles, values, at_, per=0):
    """Values given round a ring, asked for at other angles; a whole turn adds PER."""
    at_ = np.asarray(at_)
    k = np.floor((at_ - angles[0]) / TURN)
    q = at_ - k * TURN
    a, v = np.r_[angles, angles[0] + TURN], np.vstack([values, values[0] + per])
    return np.stack([np.interp(q, a, v[:, c]) for c in range(values.shape[1])], 1) + k[:, None] * per


def new_forearms(name, data, cut=0.56, columns=14, bend=0.042):
    """The forearm is cut back to a whole ring; from there rings of the same points lead to the hand's own edge points,
    sharing them exactly, so nothing can open, and the bend is spread over them."""
    if name not in TOP:
        return data
    file = File(data)
    V, X, U, T = split(file)
    N, reach = unpack(V[:, 3]), abs(X[:, 0]).max()
    T = [[tuple(int(i) for i in t) for t in ts] for ts in T]
    whole = [list(t) for t in T]
    body = [g for g, k in enumerate(file.gt) if k >= 0]
    hand_faces = [t for g, k in enumerate(file.gt) if k < 0 for t in T[g]]
    hand = np.unique(np.array(hand_faces))
    base, added, changed = len(V), [], set()

    def emit(places, normals, uv, bones, colour):
        first = base + sum(len(r) for r in added)
        r = np.zeros((len(places), 8), np.uint32)
        r[:, :3] = places.astype("f4").view(np.uint32)
        r[:, 3], r[:, 4] = normals if normals.ndim == 1 else pack(normals), colour
        r[:, 5:7], r[:, 7] = uv.astype("f4").view(np.uint32), bones
        added.append(r)
        return list(range(first, first + len(places)))

    def close(ring):
        return ring + [ring[0]]

    def nearest_of(pool, ring):
        return [int(pool[np.linalg.norm(X[pool] - X[v], axis=1).argmin()]) for v in ring]

    def in_order(ring):
        middle = X[ring].mean(0)
        a = np.arctan2(X[ring, 1] - middle[1], X[ring, 2] - middle[2])
        order = np.argsort(a)
        return [ring[i] for i in order], a[order], middle

    for side in (1, -1):
        g = max(body, key=lambda g: sum((X[list(t), 0] * side).min() > cut * reach for t in whole[g]))
        limit = cut_at(X, whole[g], side, TOP[name])
        keep = [t for t in whole[g] if (X[list(t), 0] * side).max() <= limit]
        kept, own = set(keep), np.unique(np.array(keep))
        hands = [q for q in boundary(X, hand_faces) if len(q) > 4 and (X[q, 0] * side).min() > 0.7 * reach]
        arms = [q for q in boundary(X, keep) if len(q) > 4 and (X[q, 0] * side).min() > 0.3 * reach]
        if len(hands) != 1 or len(arms) != 1:
            raise ValueError(f"{name}'s wrist isn't one ring on one ring")
        A, aA, cA = in_order(nearest_of(own, arms[0]))
        H, aH, cH = in_order(nearest_of(hand, hands[0]))
        # the arm's picture round it, unwrapped: one turn is one repeat, or none
        vA = U[A].copy()
        ro = int(np.argmax(np.ptp(U[A], axis=0)))
        al, w = 1 - ro, vA[:, ro]
        d = np.diff(np.r_[w, w[0]])
        d -= np.rint(d)
        per = np.zeros(2)
        per[ro] = round(d.sum())
        vA[:, ro] = w[0] + np.r_[0, np.cumsum(d[:-1])]
        fore = int(np.bincount([int(q) & 255 for q in V[A, 7]]).argmax())

        def bones(v):
            v = int(v)
            return [(v & 255, (v >> 16) / 65535), ((v >> 8) & 255, 1 - (v >> 16) / 65535)]

        # the hand's share at its edge
        wH = np.array([[min(1, sum(s for b, s in bones(q) if b not in (fore, 3)))] for q in V[H, 7]])
        of_hand = [b for q in V[H, 7] for b, _ in bones(q) if b not in (fore, 3)]
        wrist = max(set(of_hand), key=of_hand.count)
        far = np.linalg.norm(cH - cA)
        steps = (0.36, 0.64, 0.74, 0.83, 0.92)
        if far < 0.06:  # close to the hand: the old end ring shares in the bend as well, evenly
            steps = (0.5,)
            q = np.clip(1 - far / bend, 0, 1)
            q = q * q * (3 - 2 * q)
            for v, a in zip(A, around(aH, wH, aA)[:, 0] * q):
                same = own[np.linalg.norm(X[own] - X[v], axis=1) < 1e-4]
                V[same, 7] = (int(round((1 - a) * 65535)) << 16) | (wrist << 8) | fore
        start, colour = aA[0], V[A[0], 4]
        rows = [(emit(X[close(A)], V[close(A), 3], np.vstack([vA, vA[0] + per]), V[close(A), 7], colour), np.r_[aA, aA[0] + TURN])]
        # the picture along the arm at the hand's edge, from the arm's old end
        old = np.unique(np.array(whole[g]))
        old = old[(X[old, 0] * side) > 0.6 * reach]
        uH = U[nearest_of(old, H), al].mean()
        angles = start + np.arange(columns + 1) * TURN / columns
        for s in steps:
            e = 1 - (1 - s) ** 1.35
            places = cA + (cH - cA) * s + around(aA, X[A] - cA, angles) * (1 - e) + around(aH, X[H] - cH, angles) * e
            normals = around(aA, N[A], angles) * (1 - s) + around(aH, N[H], angles) * s
            uv = around(aA, vA, angles, per)
            uv[:, al] = uv[:, al] * (1 - s) + uH * s
            q = np.clip(1 - far * (1 - s) / bend, 0, 1)
            q = q * q * (3 - 2 * q)
            packed = np.array([(0xFFFF << 16) | (3 << 8) | fore if a < 0.01
                               else (int(round((1 - a) * 65535)) << 16) | (wrist << 8) | fore
                               for a in around(aH, wH, angles)[:, 0] * q], np.uint64).astype(np.uint32)
            places[-1], normals[-1], packed[-1] = places[0], normals[0], packed[0]
            rows.append((emit(places, normals, uv, packed, colour), angles))
        k = int(np.argmin((aH - start) % TURN))
        turned = H[k:] + H[:k]
        ah = start + (np.array(list(aH[k:]) + list(aH[:k])) - start) % TURN
        last = np.r_[ah, ah[0] + TURN]
        uv = around(aA, vA, last, per)
        uv[:, al] = uH
        rows.append((emit(X[close(turned)], V[close(turned), 3], uv, V[close(turned), 7], colour), last))
        everything = np.vstack([V] + added)
        P, normals = everything[:, :3].copy().view("f4").astype(float), unpack(everything[:, 3])
        band = []
        for (a, aa), (b, bb) in zip(rows, rows[1:]):
            i = j = 0
            while i < len(a) - 1 or j < len(b) - 1:
                if j >= len(b) - 1 or (i < len(a) - 1 and aa[i + 1] <= bb[j + 1]):
                    t = a[i], a[i + 1], b[j]
                    i += 1
                else:
                    t = a[i], b[j + 1], b[j]
                    j += 1
                f = np.cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]])
                if np.linalg.norm(f) > 1e-10:
                    band.append(t if f @ normals[list(t)].sum(0) > 0 else (t[0], t[2], t[1]))
        T[g] = [t for t in T[g] if min(t) >= base or t in kept or (X[list(t), 0] * side).min() <= 0] + band
        changed.add(g)
    groups = [(e, models.strip_of(T[g]) if g in changed else s) for g, (e, s) in enumerate(file.box.groups)]
    return file.packed(np.vstack([V] + added), groups)


def in_hands_tone(name, data):
    """The forearms take the hand's own colour at the wrist and lose it towards the elbow."""
    if name not in PICTURE:
        return data
    file = File(data)
    _, P, U, T = split(file)
    reach = abs(P[:, 0]).max()
    outer = [t[P[t][..., 0].min(1) > 0.62 * reach] if len(t) else t for t in T]
    own = [t for t, k in zip(outer, file.gt) if len(t) and k < 0]
    if not own:
        return data
    skin, hand = hand_picture(name), np.unique(max(own, key=len))
    for g, k in enumerate(file.gt):
        if k < 0:
            continue
        ring = []
        for i in np.unique(T[g]):
            apart = np.linalg.norm(P[hand] - P[i], axis=1)
            if apart.min() < 1e-4 and abs(P[i, 0]) > 0.6 * reach:
                ring.append((i, hand[apart.argmin()]))
        if not ring:
            continue
        w, h, levels = file.pictures[k]
        art, finer = dxt1(levels, w, h)[..., :3].astype(float), 4 if w < 128 else 1
        if finer > 1:
            art = np.array(Image.fromarray(art.astype(np.uint8)).resize((w * finer, h * finer), Image.BICUBIC)).astype(float)
        h, w = art.shape[:2]
        a, b = map(list, zip(*ring))
        gain = np.clip(soft(skin, U[b]) / soft(art, U[a]), 0.65, 1.35)
        end, elbow = abs(P[a][:, 0]).mean(), 0.5 * reach
        total, count, elsewhere = np.zeros((h, w, 3)), np.zeros((h, w)), np.zeros((h, w), bool)
        for q in T[g]:
            uv = U[q] * [w, h] - 0.5
            low, high = np.floor(uv.min(0) - 1).astype(int), np.ceil(uv.max(0) + 1).astype(int)
            x, y = np.meshgrid(np.arange(low[0], high[0] + 1), np.arange(low[1], high[1] + 1))
            m = np.vstack([uv.T, np.ones(3)])
            size = abs(np.linalg.det(m))
            if size < 1e-9:
                continue
            share = np.einsum("ij,jkl->ikl", np.linalg.inv(m), np.stack([x, y, np.ones_like(x)]).astype(float))
            longest = max(np.linalg.norm(uv - np.roll(uv, 1, 0), axis=1))
            inside = share.min(0) > -1.5 / max(size / longest, 1.5)
            if not inside.any():
                continue
            share = np.clip(share[:, inside], 0, 1)
            share /= share.sum(0)
            p = share.T @ P[q]
            out, rows, cols = abs(p[:, 0]), y[inside] % h, x[inside] % w
            if out.max() < elbow:
                elsewhere[rows, cols] = True
                continue
            s = np.clip((out - elbow) / (end - elbow), 0, 1)
            s = s * s * (3 - 2 * s)
            e = 1 / (((p[:, None, 1:] - P[a][None, :, 1:]) ** 2).sum(-1) + 2e-5)
            np.add.at(total, (rows, cols), 1 + ((e @ gain) / e.sum(1)[:, None] - 1) * s[:, None])
            np.add.at(count, (rows, cols), 1)
        hit = count > 0
        factor = np.where(hit[..., None], total / np.maximum(count, 1)[..., None], 1)
        factor[hit & elsewhere] = 1
        art = np.clip(art * factor, 0, 255).round().astype(np.uint8)
        file.pictures[k] = w, h, characters.dxt1(Image.fromarray(art))
    return file.packed(file.box.raw, file.box.groups)


def on_arms(name, data):
    return in_hands_tone(name, new_forearms(name, without_shadow(name, data)))
