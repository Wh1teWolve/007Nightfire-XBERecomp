"""The women's x-ray bodies, made to fit: each stands exactly under her own outfit, in one piece with the head, hands and
feet the outfit shows, and moves with its bones. From the bodies characters.py puts together, step by step."""
import concurrent.futures
import os
import traceback

import numpy as np

from . import combat, feet, figure, halter, hands, lace, limbs, mesh, repair, ribs, tone, top

ZOE, KIKO = ("zoe_party", "dominique_party"), ("kiko_party", "kiko_party_b", "kiko_tokyo")
DOMINIQUE = ("dominique", "dominique_b", "dominique_jacket")
FIGURE = ("partygirl01", "partygirl02", "partygirl03", "partygirl04", "reporter", "business_a", "business_b", "servant")

use, on_arms = mesh.use, hands.on_arms


def long_edge(P):
    return max(np.linalg.norm(P - np.roll(P, 1, 0), axis=1))


def under_the_red_dress(b):
    """Zoe: her shape after the dress's, its bone shares, the outfit's own long gloves, her own skin tone."""
    repair.fit(b)
    # more points where the bust is round
    repair.finer(b, lambda P, N: 0.22 < P[:, 1].mean() < 0.41 and 0.03 < np.abs(P[:, 0]).mean() < 0.125 and P[:, 2].mean() > 0.05)
    repair.finer(b, lambda P, N: 0.27 < P[:, 1].mean() < 0.385 and 0.035 < np.abs(P[:, 0]).mean() < 0.115 and P[:, 2].mean() > 0.08)
    for _ in range(3):
        repair.finer(b, lambda P, N: (0.262 < P[:, 1].mean() < 0.40 and 0.025 < np.abs(P[:, 0]).mean() < 0.12
                                      and P[:, 2].mean() > 0.075 and long_edge(P) > 0.013))
    repair.bust(b)
    repair.under(b)
    repair.weights(b, 0.12, 9)
    repair.gloves(b)
    repair.whole(b, b.n)


def dominique(b):
    """Dominique: her blue dress model's own top, arms, legs and feet on the body, on all three of her outfits."""
    repair.wear(b)
    limbs.setup(b)
    repair.legs(b)
    top.torso(b)
    limbs.wrists(b)
    limbs.lower(b)
    repair.bones_as_worn(b)
    X, own = b.P, [q[0] for q in b.src.values()]
    live = np.unique(np.concatenate([t.ravel() for g, t in enumerate(b.T) if len(t) and (b.gt[g] >= 0 or g in own)]))
    low = (X[live, 1] < limbs.CUT + 0.09) | ((X[live, 1] > 0.04) & (X[live, 1] < top.CUTW + 0.0045))
    limbs.take_weights(b, np.r_[live, b.strip] if b.jk else live[low])
    limbs.finish(b)
    ribs.ease(b)
    ribs.jewellery(b)


def neck_and_wrists(b):
    """The head and the hands joined to the body, point for point and in one tone."""
    n = b.n
    repair.neck(b, n != "servant", n == "servant")
    repair.necktone(b, n)
    if b.zoe:
        repair.cuff(b, n)
        return
    tones = [repair.wristtone(b, n, *repair.sleeve(b, side, 0.60, 0.62)) for side in (1, -1)]
    repair.paint(b, tones[0][0], np.vstack([t[1] for t in tones]), np.vstack([t[2] for t in tones]), 0.22)


def tokyo_arms(b):
    """Kiko's arms in Tokyo are already one edge with the hands: only their shade."""
    X, tones = b.P, []
    own = [g for g in range(len(b.T)) if b.gt[g] < 0 and b.slot[g] != 65535 and len(b.T[g])]
    hand = np.unique(np.concatenate([b.T[g].ravel() for g in own]))
    hand = hand[np.abs(X[hand, 0]) > 0.6]
    for g in [g for g in range(len(b.T)) if b.gt[g] >= 0 and len(b.T[g])]:
        for side in (1, -1):
            pairs = []
            for v in np.unique(b.T[g]):
                if X[v, 0] * side > 0.6:
                    h = hand[np.linalg.norm(X[hand] - X[v], axis=1).argmin()]
                    if np.linalg.norm(X[h] - X[v]) < 1e-4:
                        pairs.append((v, h))
            if len(pairs) > 3:
                tones.append(repair.wristtone(b, b.n, g, *(np.array(p) for p in zip(*pairs))))
    if tones:
        repair.paint(b, tones[0][0], np.vstack([t[1] for t in tones]), np.vstack([t[2] for t in tones]), 0.22)


def fitted(name, data, zoe=None):
    """One of the bodies, from its file as put together. zoe: zoe_party's, for the red dress of the library scene."""
    b = repair.Fix(name, data, zoe)
    kiko = name in KIKO
    if name in DOMINIQUE:
        dominique(b)
        return b.packed()
    if b.zoe:
        under_the_red_dress(b)
    if name == "business_a":  # two points of the neck's back lay on the teeth in the face's picture
        i = np.array([v for v in np.unique(b.T[4])
                      if v < b.nv and b.U[v, 1] % 1 > 0.925 and b.U[v, 0] % 1 > 0.7 and b.P[v, 1] < 0.53])
        if len(i):
            u = b.U[i].copy()
            u[:, 1] = np.floor(u[:, 1]) + 0.925
            b.put(i, U=u)
    if all(k >= 0 for k in b.gt):  # the PC's whole figure
        if kiko:  # the nape's strip wore the eyes' picture; its places are the face picture's
            nape = b.P[b.T[6]][..., 1].max(1) < 0.55
            b.T[0], b.T[6] = np.vstack([b.T[0], b.T[6][nape]]), b.T[6][~nape]
        repair.slits(b)
        repair.legs(b)
        if not kiko:
            repair.bones_as_worn(b)
        return b.packed()
    if name in FIGURE:
        figure.shape(b)
    if not kiko:
        neck_and_wrists(b)
    if name == "kiko_tokyo":
        tokyo_arms(b)
    if name in FIGURE:
        feet.own_feet(b)
    if b.zoe:  # her feet, as they stood before the body was fitted
        low = np.nonzero(b.P[:, 1] < -0.8)[0]
        low = low[low >= b.nv]
        for way in (-1, 1):
            P = b.P[low].copy()
            P[:, 2] += repair.BACK * way
            b.put(low, P=P)
            if way < 0:
                repair.soles(b)
        repair.weights(b, -2, -0.86)
    repair.slits(b)
    repair.legs(b)
    if not (b.zoe or kiko):
        repair.bones_as_worn(b)
    if b.zoe:
        repair.seams(b)
        repair.straps(b)
        lace.dress(b)
    if name == "servant":
        tone.even(b)
        halter.straps(b)
    return b.packed()


def attempt(what, otherwise, work, *args):
    """Another edition's models can differ: then that body stays as it was put together."""
    try:
        return work(*args)
    except (AssertionError, ValueError, IndexError, KeyError, TypeError, np.linalg.LinAlgError):
        print(f"{what} stays as put together: {traceback.format_exc(limit=-1).strip().splitlines()[-1]}", flush=True)
        return otherwise


def fit_one(name, kind, data, zoe):
    return attempt(f"{name}'s x-ray body", data, fitted, name, data, zoe)


def fit_all(console, jobs):
    """Each (name, kind)'s file fitted, some at a time: Zoe's take two minutes."""
    first = sorted(jobs, key=lambda j: j[0] not in ZOE + DOMINIQUE)  # the slowest
    at_once = max(1, min(4, (os.cpu_count() or 2) - 1))
    with concurrent.futures.ProcessPoolExecutor(at_once, initializer=mesh.use, initargs=(console,)) as pool:
        work = {j: pool.submit(fit_one, *j, jobs[j], jobs["zoe_party", "xray"] if j[0] == "dominique_party" else None)
                for j in first}
        done = {}
        for job in first:
            done[job] = work[job].result()
            print("fitted", *job, flush=True)
    return done


def for_combat(name, party, pc_figure):
    """Kiko's body in Countdown, from her fitted party body and the PC's figure, if it can be made."""
    data = attempt(f"{name}'s x-ray body", None, combat.build, name, party, pc_figure)
    return {(name, "xray"): data} if data else {}
