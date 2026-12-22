"""A RetroWars map's light pictures, one for each placed object, put together into one for the whole map."""
import struct

import numpy as np
from PIL import Image

import xboxmap as xb

PLAIN = 130  # the light on what has no picture of it, of 255
SHADES = 32
DARKEST = 44  # a night map's shadows, so that players are still seen in them
LARGEST = 4096
MAGIC = b"NFWL"


class LightMap:
    """Objects ask for their place in the picture first; pack finds them one, and only then their corners are known."""

    def __init__(self, folder):
        self.files = {}
        if folder.is_dir():
            for path in sorted(folder.iterdir()):  # of two of a name the .tga, which comes last, has no compression
                if path.suffix.lower() in (".dds", ".tga"):
                    self.files[path.stem.lower()] = path
        self.of = {}  # by file name: a number of its picture
        self.pictures = [np.broadcast_to(np.linspace(0, 255, SHADES).astype(np.uint8)[None, :, None], (4, SHADES, 3)).copy()]  # greys
        self.at = self.side = None

    def picture(self, name, position):
        """The number of the picture for an object at a place, 0 when it has none."""
        stem = f"{name}_{int(position[0])}_{int(position[2])}"
        if stem not in self.files:
            return 0
        if stem not in self.of:
            with Image.open(self.files[stem]) as image:
                colour = np.array(image.convert("RGB"))
            self.of[stem] = len(self.pictures)
            self.pictures.append(colour)
        return self.of[stem]

    def pack(self):
        """Squares whose sides are powers of two, the largest first, along a curve that fills the picture without gaps."""
        side = lambda p: 1 << int(np.ceil(np.log2(max(4, *p.shape[:2]))))
        if len(self.pictures) > 1:
            shadow = np.percentile(np.concatenate([p[::4, ::4].max(2).ravel() for p in self.pictures[1:]]), 25)
            if 0 < shadow < DARKEST:
                brighter = 255 * (np.arange(256) / 255) ** (np.log(DARKEST / 255) / np.log(shadow / 255))
                self.pictures[1:] = [np.rint(brighter[p]).astype(np.uint8) for p in self.pictures[1:]]
        area = sum(side(p) ** 2 for p in self.pictures)
        while area > LARGEST ** 2:  # the largest ones at half their size
            most = max(max(p.shape[:2]) for p in self.pictures)
            for i, p in enumerate(self.pictures):
                if max(p.shape[:2]) == most:
                    small = Image.fromarray(p).resize((max(p.shape[1] // 2, 4), max(p.shape[0] // 2, 4)), Image.Resampling.BOX)
                    self.pictures[i] = np.asarray(small)
            area = sum(side(p) ** 2 for p in self.pictures)
        self.at, used = {}, 0
        for i in sorted(range(len(self.pictures)), key=lambda i: -side(self.pictures[i])):
            cell, x, y = used // 16, 0, 0
            for bit in range(16):
                x |= (cell >> 2 * bit & 1) << bit
                y |= (cell >> 2 * bit + 1 & 1) << bit
            self.at[i] = np.array([x, y]) * 4
            used += side(self.pictures[i]) ** 2
        self.side = 64
        while self.side ** 2 < used:
            self.side *= 2

    def place(self, number, uv):
        """uv: places in the object's own picture, 0 to 1; in the map's, 0 to 1, no nearer to a side than half a pixel."""
        h, w = self.pictures[number].shape[:2]
        size = np.array([w, h])
        return (self.at[number] + np.clip(np.asarray(uv, float) * size, .5, size - .5)) / self.side

    def by_side(self, normals):
        """Places for corners without a picture of their light: more of it from above, and a little from one side."""
        shade = PLAIN / 255 * np.clip(.85 + normals @ [.07, .2, .04], .5, 1.2)
        return self.place(0, np.stack([.5 / SHADES + shade * (1 - 1 / SHADES), np.full(shade.shape, .5)], -1))

    def save(self, path):
        sheet = np.full((self.side, self.side, 3), PLAIN, np.uint8)
        for i, p in enumerate(self.pictures):
            x, y = self.at[i]
            sheet[y:y + p.shape[0], x:x + p.shape[1]] = p
        rows = [xb.dxt1(sheet[y:y + 256].astype(float)) for y in range(0, self.side, 256)]
        path.write_bytes(MAGIC + struct.pack("<I", self.side) + b"".join(rows))
