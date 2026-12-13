"""Writes the words of small signs, screens and keypads again over their enlarged pictures: the upscaler takes letters
a few texels high for scratches. Only words that can be read in the game's own picture are here."""
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FONT = "arialbd.ttf"
LARGER = 2  # than the other textures, so that the letters have pixels enough
FINER = 4  # drawn so much larger first
CAPITALS = 0.716  # of the font's size

CONTRAST = 170  # of 255, the least between a letter and what is behind it
LIGHT, DARK = 97, 3  # which of the picture's own colours the letters have, a percentile


def keys(xs, ys, rows, wide, high, shade):
    """Words in rows and columns, by their middles; what is cleared for each is as wide as the widest."""
    return [(x - wide * min(len(word) / 5, 1) / 2, y - high / 2, x + wide * min(len(word) / 5, 1) / 2, y + high / 2, word, shade,
             wide * (1 - min(len(word) / 5, 1)) / 2 if wide < 14 else 0)
            for y, row in zip(ys, rows) for x, word in zip(xs, row) if word]


DIGITS = [("1", "2", "3"), ("4", "5", "6"), ("7", "8", "9"), ("", "0", "")]
DEVICES = [("AUDIO", "TUNER", "CD"), ("DVD", "LD", "TAPE"), ("SAT", "CABLE", "TV"), ("VCR1", "VCR2", "AUX"), ("M1", "M2", "M3")]

# left, top, right, bottom in the game's texels, the capitals' height from top to bottom
WORDS = {
    "32x32_cd9b0ee46398c832_DXT1": [(1.8, 2.1, 29.8, 7.7, "DANGER", LIGHT), (1.8, 13.7, 30.2, 19.1, "KEEP OUT", LIGHT)],
    "64x32_23a0fbd68efea8bc_DXT1": [(11, 17.2, 52.7, 20.8, "RISK OF ELECTRIC", DARK), (22, 22.3, 38.8, 25.9, "SHOCK", DARK)],
    "64x64_fd4635e6e968af86_DXT1": [(9.2, 47.8, 54.7, 51.4, "EAR PROTECTION", LIGHT), (10, 54, 54.2, 57.6, "MUST BE WORN", LIGHT)],
    "64x64_387a03ecef159445_DXT1": [(8.6, 4.6, 18.4, 8, "MAIN", DARK), (25.9, 7.4, 59, 10.8, "DEVICE SELECT", LIGHT)]
    + keys((12.5, 32, 51.2), (16.6, 26.5, 36.5, 47, 56.7), DEVICES, 13, 3.7, DARK),
    "64x32_249a8f763204d2a3_DXT1": [(7, 6.3, 16.5, 10.3, "MAIN", DARK), (25.9, 10.3, 59, 14.8, "DEVICE SELECT", LIGHT)]
    + keys((12.6, 31.9, 51.2), (23.9,), DEVICES, 13, 5, DARK),
    "64x64_f64e5f0667e486b0_DXT1": keys((17, 27, 36.8), (14, 24.5, 34.4, 44.2), DIGITS, 15, 4.6, LIGHT),
    "64x64_031946c8a99d6f0d_DXT1": keys((17, 27, 36.8), (14, 24, 34, 44.1), DIGITS, 15, 4.6, LIGHT),
    "128x128_678917ca37762f99_DXT1": [(38.5, 39.4, 61.5, 43.8, "DANGER", LIGHT), (41.5, 49.2, 57.6, 53.4, "HIGH", DARK),
                                      (33.2, 55.6, 63.4, 60.6, "VOLTAGE", DARK)],
    "64x32_097edb9bacb129df_DXT1": [(7.4, 13.9, 57.6, 17.9, "ELECTRICAL CABLE", DARK)],
}


def redraw(stem, small, big):
    """big, with the words of this picture, if it has any here; small is the game's own."""
    words = WORDS.get(stem)
    if not words:
        return big
    try:
        font = ImageFont.truetype(FONT, 200)
    except OSError:
        return big
    h, w = big.shape[0] * LARGER, big.shape[1] * LARGER
    out = np.stack([np.array(Image.fromarray(big[..., c].astype(np.float32), "F").resize((w, h), Image.BICUBIC))
                    for c in range(big.shape[2])], -1)
    scale = w / small.shape[1]
    for left, top, right, bottom, word, shade, *clear in words:
        own = small[int(top):int(bottom) + 1, int(left):int(right) + 1, :3].reshape(-1, 3).astype(np.float32)
        colour = own[np.argsort(own.sum(1))][int((len(own) - 1) * shade / 100)]
        back = own[np.argsort(own.sum(1))][int((len(own) - 1) * (100 - shade) / 100)]
        around = small[max(int(top) - 1, 0):int(bottom) + 2, max(int(left) - 1, 0):int(right) + 2, :3].astype(np.float32)
        around = np.median(np.concatenate([around[0], around[-1], around[:, 0], around[:, -1]]), 0)
        if np.abs(around - colour).max() > np.abs(back - colour).max():
            back = around
        # letters this small are half what is behind them
        contrast = np.abs(colour - back).max()
        colour = np.clip(back + (colour - back) * np.clip(CONTRAST / max(contrast, 1), 1, 2), 0, 255)
        # the old word goes under what is behind it
        pad = 0.7
        side = pad + (clear[0] if clear else 0)
        ys, xs = np.mgrid[0:h, 0:w] / scale
        inside = np.minimum.reduce([xs - left + side, right + side - xs, ys - top + pad, bottom + pad - ys])
        mask = np.clip(inside / 0.35, 0, 1)[..., None]
        out[..., :3] += (back - out[..., :3]) * mask
        # the new one, drawn large and fitted
        box = font.getbbox(word, anchor="ls")
        letters = Image.new("L", (box[2] - box[0], round(200 * CAPITALS)))
        ImageDraw.Draw(letters).text((-box[0], letters.height), word, 255, font, anchor="ls")
        size = [round((right - left) * scale * FINER), round((bottom - top) * scale * FINER)]
        sheet = Image.new("L", (w * FINER, h * FINER))
        sheet.paste(letters.resize(size, Image.LANCZOS), (round(left * scale * FINER), round(top * scale * FINER)))
        cover = np.array(sheet.resize((w, h), Image.BOX), np.float32)[..., None] / 255
        out[..., :3] += (colour - out[..., :3]) * cover
    return out
