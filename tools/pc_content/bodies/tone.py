"""The servant's body in the colour of her neck: redder, and in patches, as it comes from the PC's picture. Her throat has
a shadow painted for another neck. What is finer than the patches stays, and it all ends before the hands and the legs."""
import numpy as np

from .repair import paint, skin, smooth, soft

NECK = np.array([183.0, 139, 108])  # the face picture's along the neck, as tools/hd_textures/skins.py finds and leaves it
HUE, LIGHT, BACK = 0.9, 0.7, 0.2  # her back keeps most of its shading
LUMA = np.array([0.299, 0.587, 0.114])


def around(P, N, C, reach):
    """Each point's colour from those round it that face its way."""
    out = np.empty_like(C)
    for i in range(len(P)):
        w = np.exp(-((P - P[i]) ** 2).sum(1) / (2 * reach * reach)) * np.clip(N @ N[i], 0, 1)
        out[i] = w @ C / max(w.sum(), 1e-9)
    return out


def strip(b, k):
    """The strip that joins the neck to the head wears one line of a small picture, which paint has no area to find: its
    colour there becomes the neck's, all over it."""
    b.art[k] += (NECK - b.art[k]) * 0.9 * skin(b.art[k])[..., None]
    b.dirty.add(k)


def even(b):
    skins = sorted({k for g, k in enumerate(b.gt) if k >= 0 and len(b.T[g])})
    for k in [k for k in skins if b.art[k].shape[0] < 32]:
        strip(b, k)
        skins.remove(k)
    for reach, throat in ((0.03, False), (0.007, True)):
        where, colour, normal = [], [], []
        for k in skins:
            t = np.vstack([b.T[g] for g in range(len(b.T)) if b.gt[g] == k and len(b.T[g])])
            for share in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (.5, .5, 0), (0, .5, .5), (.5, 0, .5), (1 / 3, 1 / 3, 1 / 3)):
                s = np.array(share)
                P, N, U = np.einsum("i,jik", s, b.P[t]), np.einsum("i,jik", s, b.N[t]), np.einsum("i,jik", s, b.U[t])
                c = soft(b.art[k], U)
                ok = (P[:, 1] > -0.4) & (skin(c) > 0.5) & (c[:, 1] / np.maximum(c[:, 0], 1) > 0.63)  # no lace
                if throat:
                    ok &= (np.abs(P[:, 0]) < 0.06) & (P[:, 1] > 0.40) & (P[:, 2] > 0)
                where.append(P[ok]), colour.append(c[ok]), normal.append(N[ok])
        P, C, N = np.vstack(where), np.vstack(colour), np.vstack(normal)
        _, i = np.unique(np.rint(P * 400), axis=0, return_index=True)
        P, C, N = P[i], C[i], N[i] / np.maximum(np.linalg.norm(N[i], axis=1), 1e-9)[:, None]
        own = around(P, N, C, reach)
        light, aim = own @ LUMA, NECK @ LUMA
        hue = (NECK / aim) / (own / light[:, None])
        f = smooth((0.57 - np.abs(P[:, 0])) / 0.2) * smooth((P[:, 1] + 0.38) / 0.3)
        if throat:
            f = smooth((0.055 - np.abs(P[:, 0])) / 0.025) * smooth((P[:, 1] - 0.41) / 0.03)
        share = BACK + (LIGHT - BACK) * smooth((P[:, 2] + 0.03) / 0.05)
        # the folds under her arm and down her side are shadow, not patches: they stay as painted
        side = smooth((np.abs(P[:, 0]) - 0.055) / 0.03) * smooth((0.45 - P[:, 1]) / 0.03)
        share = share * (1 - side)
        f = f * (1 - side * smooth((0.97 * aim - light) / (0.13 * aim)))
        gains = np.clip(hue ** HUE * ((aim / light) ** share)[:, None], 0.75, 1.4) ** f[:, None]
        for k in skins:
            paint(b, k, P, gains, 0.03)
