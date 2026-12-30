"""A face whose skin is another colour than the body it is on. The servant's in The Exchange is paler and greyer over the
forehead, cheeks and nose than her neck, arms and hands, whose colour the lower edge of the same picture has: her face
is brought to that colour, and keeps its shading, brows, eyes and lips. The shadow painted along her jaw and under her chin
is over half as dark again as the neck it meets, so that the face looks like a mask: most of it goes."""
import numpy as np

from cabinets import larger, wide

SERVANT = "256x256_c3b46a33d2f7904b_DXT1"
DRAWN = {SERVANT}
NECK = 245, 253, 52, 185  # rows and columns of the neck's skin, plain and in the colour of her body
WIDE = 7  # texels over which the skin's colour is taken, so that what is finer stays
TEETH = 240, 188  # from this row and column on
HUE, LIGHT = 1.0, 1.0  # how much of the difference goes
FACE = 0.93  # the face's light to the neck's: the rooms' light falls on a face more than on the arms, and made it the paler
CHIN = 215, 243  # rows between which that comes back to the neck's own
JAW = 168, 200  # rows between which the lifting of the shadow begins: below the eyes and the nose
LIFT = 0.72  # how much of the jaw's shadow goes
PALE = 0.03  # so much more blue to its red than the neck's, and all of that goes; what is as warm as the neck stays


def weights(rgb):
    return rgb @ np.array([0.299, 0.587, 0.114], np.float32)


def skin(rgb):
    """0 to 1: not hair, eyes, lips or teeth."""
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    return np.clip((weights(rgb) - 80) / 30, 0, 1) * np.clip((r - b) / 20 - 0.6, 0, 1) * np.clip((g / np.maximum(r, 1) - 0.6) / 0.08, 0, 1)


def gains(small):
    """what each texel is multiplied by"""
    rgb = small[..., :3].astype(np.float32)
    top, bottom, left, right = NECK
    neck = np.median(rgb[top:bottom, left:right].reshape(-1, 3), 0)
    seen = skin(rgb)
    seen[TEETH[0]:, TEETH[1]:] = 0
    own = wide(rgb, seen, WIDE)
    light = np.maximum(weights(own), 1)[..., None]
    hue = (neck / weights(neck)) / (np.maximum(own, 1) / light)
    pale = np.clip((own[..., 2:] / np.maximum(own[..., :1], 1) - neck[2] / neck[0]) / PALE, 0, 1)
    low = np.clip((np.arange(len(rgb)) - CHIN[0]) / (CHIN[1] - CHIN[0]), 0, 1)[:, None, None]
    dim = np.minimum(weights(neck) * (FACE + (1 - FACE) * low) / light, 1)  # what is in shadow stays so
    gain = np.clip(hue, 0.6, 1.4) ** (HUE * pale) * dim ** LIGHT
    near = np.clip(wide(seen[..., None], np.ones_like(seen), 4) * 1.6, 0, 1)  # the eyes, brows and lips with the skin round them
    near[TEETH[0]:, TEETH[1]:] = 0
    return 1 + (gain - 1) * near


def lifted(small):
    """what the jaw's shadow is multiplied by, texel by texel"""
    rgb = small[..., :3].astype(np.float32)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    top, bottom, left, right = NECK
    neck = np.median(rgb[top:bottom, left:right].reshape(-1, 3), 0)
    # dark skin too, but no lips, which are redder, nor hair, which is grey
    seen = np.clip((weights(rgb) - 40) / 20, 0, 1) * np.clip((r - b) / 15 - 1, 0, 1) * np.clip((g / np.maximum(r, 1) - 0.58) / 0.06, 0, 1)
    seen[TEETH[0]:, TEETH[1]:] = 0
    own = np.maximum(wide(rgb, seen, 3), 1)
    gain = np.clip(neck / own, 1, 2.4) ** LIFT
    rows = np.clip((np.arange(len(rgb)) - JAW[0]) / (JAW[1] - JAW[0]), 0, 1)[:, None, None]
    near = np.clip(wide(seen[..., None], np.ones_like(seen), 1.5), 0, 1)
    return 1 + (gain - 1) * near * rows


def redraw(stem, small, big):
    """big, its skin toned if it is one of these; small is the game's own."""
    if stem not in DRAWN:
        return big
    big = big.copy()
    big[..., :3] *= larger(gains(small) * lifted(small), big.shape[1], big.shape[0])
    return big
