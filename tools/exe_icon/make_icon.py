"""Turn a picture on a white background into a multi-size Windows .ico.

The white around the picture (reached from the image border) becomes
transparent; soft greys there, like a drop shadow, keep partial alpha.
usage: python make_icon.py <in.jpg|png> <out.ico>
"""
import sys
from collections import deque

import numpy as np
from PIL import Image

SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
BG = 200  # a pixel with every channel above this can be background


def main(src, dst):
    rgb = np.asarray(Image.open(src).convert("RGB")).astype(np.float32)
    h, w, _ = rgb.shape
    light = rgb.min(axis=2) > BG
    # flood from the border through light pixels only, so whites inside the art stay
    bg = np.zeros((h, w), bool)
    q = deque()
    for x in range(w):
        q.extend(((0, x), (h - 1, x)))
    for y in range(h):
        q.extend(((y, 0), (y, w - 1)))
    while q:
        y, x = q.popleft()
        if 0 <= y < h and 0 <= x < w and light[y, x] and not bg[y, x]:
            bg[y, x] = True
            q.extend(((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)))
    # grow one pixel so the anti-aliased rim is unmixed from white too
    rim = bg.copy()
    rim[1:] |= bg[:-1]; rim[:-1] |= bg[1:]; rim[:, 1:] |= bg[:, :-1]; rim[:, :-1] |= bg[:, 1:]

    alpha = np.ones((h, w), np.float32)
    a = (255.0 - rgb.min(axis=2)) / 255.0  # least alpha that explains the pixel over white
    alpha[rim] = a[rim]
    out = rgb.copy()
    safe = np.maximum(alpha, 1e-3)[..., None]
    out[rim] = ((rgb - 255.0 * (1.0 - alpha[..., None])) / safe)[rim]
    rgba = np.dstack([np.clip(out, 0, 255), alpha * 255.0]).round().astype(np.uint8)
    img = Image.fromarray(rgba, "RGBA")

    # square crop around what is left, centred
    box = img.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
    side = max(box[2] - box[0], box[3] - box[1])
    sq = Image.new("RGBA", (side, side))
    sq.paste(img, (round(side / 2 - cx), round(side / 2 - cy)))
    sq = sq.resize((256, 256), Image.LANCZOS)
    sq.save(dst, sizes=[(s, s) for s in SIZES])
    sq.save(dst.rsplit(".", 1)[0] + "_preview.png")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
