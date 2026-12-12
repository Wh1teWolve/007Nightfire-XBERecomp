"""A map's picture for the menu's dial, from a screenshot.

    python picture.py SHOT.png LEFT TOP SIZE maps/NAME.xrp
"""
import struct
import sys

import numpy as np
from PIL import Image

import xboxmap as xb


def main(shot, left, top, size, out):
    left, top, size = int(left), int(top), int(size)
    im = Image.open(shot).convert("RGB").crop((left, top, left + size, top + size)).resize((128, 128), Image.LANCZOS)
    data = b""
    while True:
        data += xb.dxt1(np.asarray(im))
        if im.width <= 4:
            break
        im = im.resize((im.width // 2, im.height // 2), Image.BOX)
    open(out, "wb").write(struct.pack("<4s3I", b"XRP1", 128, 128, len(data)) + data)


if __name__ == "__main__":
    if len(sys.argv) != 6:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
