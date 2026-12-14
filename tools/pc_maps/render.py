"""Draws a level of the PC version from where one stands in it, for the map menu: its walls, with their pictures and light."""
import struct
import numpy as np
from PIL import Image
import convert as cv
import xboxmap as xb

SIZE = 128  # the menu's picture
NEAR = 8.0  # PC units
OPENING = 0.85  # half the picture's width at a distance of 1
SKY = np.array([[92, 124, 168], [196, 206, 214]], float)  # above, and at the horizon


class Scene:
    def __init__(self, lv, pics):
        self.lv, self.pics, self.loaded = lv, pics, {}
        faces = []
        for i in lv.model_faces(0):
            faces.append((i, np.zeros(3)))
        for e in lv.entities:
            if e.get("model", "").startswith("*") and e["classname"].startswith("func_") and not e["classname"].startswith(("func_water", "func_ladder")):
                place = np.array([float(x) for x in e.get("origin", "0 0 0").split()])
                faces += [(i, place) for i in lv.model_faces(int(e["model"][1:]))]
        self.faces = [(lv.faces[i], place, lv.verts[lv.faces[i][1]:lv.faces[i][1] + lv.faces[i][2]] + place) for i, place in faces
                      if lv.visible(lv.faces[i]) and lv.faces[i][2] > 2 and lv.materials[lv.faces[i][7]] not in ("wld_glass", "wld_multiglass")]
        self.n = np.array([lv.planes[f[0]]["n"] for f, _, _ in self.faces], float)
        self.middle = np.array([p.mean(0) for _, _, p in self.faces])
        self.wide = np.array([np.linalg.norm(p - p.mean(0), axis=1).max() for _, _, p in self.faces])
        self.kinds = {t: k for k, t in enumerate(sorted({int(f[6]) for f, _, _ in self.faces}))}

    def picture(self, number):
        if number not in self.loaded:
            path = self.pics.get(self.lv.textures[number])
            self.loaded[number] = np.asarray(Image.open(path).convert("RGBA")) if path else np.full((64, 64, 4), [96, 96, 96, 255], np.uint8)
        return self.loaded[number]

    def draw(self, eye, yaw, pitch, size, full=True):
        """The picture, or only how far each point is and which surface it has."""
        ahead = np.array([np.cos(yaw) * np.cos(pitch), np.sin(yaw) * np.cos(pitch), np.sin(pitch)])
        right = np.array([np.sin(yaw), -np.cos(yaw), 0])
        up = np.cross(right, ahead)
        at = (np.arange(size) + 0.5) / size * 2 - 1
        rays = ahead + (right * at[None, :, None] - up * at[:, None, None]) * OPENING
        far = np.full((size, size), 1e9)
        kind = np.full((size, size), -1)
        out = None
        if full:
            t = np.clip(rays[..., 2] / np.linalg.norm(rays, axis=2) * 1.6, 0, 1)[..., None]
            out = SKY[1] * (1 - t) + SKY[0] * t
        away = self.middle - eye
        depth = away @ ahead
        seen = ((away * self.n).sum(1) < self.wide) & (depth > -self.wide)
        for side in (right, up):
            seen &= abs(away @ side) < (np.maximum(depth, 0) + self.wide) * OPENING + self.wide * 1.5
        for k in np.nonzero(seen)[0][np.argsort(depth[seen])]:
            f, place, corners = self.faces[k]
            n = self.n[k]
            height = (corners[0] - eye) @ n
            if height >= -0.01:
                continue
            c = corners - eye
            c = np.c_[c @ right, -(c @ up), c @ ahead]
            if c[:, 2].min() < NEAR:
                cut = []
                for a, b in zip(c, np.roll(c, -1, 0)):
                    if a[2] >= NEAR:
                        cut.append(a)
                    if (a[2] >= NEAR) != (b[2] >= NEAR):
                        cut.append(a + (b - a) * (NEAR - a[2]) / (b[2] - a[2]))
                if len(cut) < 3:
                    continue
                c = np.array(cut)
            p = (c[:, :2] / c[:, 2:] / OPENING + 1) / 2 * size - 0.5
            lo, hi = np.maximum(np.ceil(p.min(0)), 0).astype(int), np.minimum(np.floor(p.max(0)), size - 1).astype(int) + 1
            if (lo >= hi).any():
                continue
            x, y = np.meshgrid(np.arange(lo[0], hi[0]), np.arange(lo[1], hi[1]))
            q = np.roll(p, -1, 0)
            turn = (p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]).sum()
            inside = np.ones(x.shape, bool)
            for a, b in zip(p, q):
                inside &= ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) * turn >= -1e-6
            window = np.s_[lo[1]:hi[1], lo[0]:hi[0]]
            ray = rays[window]
            with np.errstate(divide="ignore", invalid="ignore"):
                t = height / (ray @ n)
            inside &= (t > 0) & (t < far[window])
            if not inside.any():
                continue
            if full:
                w = ray[inside] * t[inside][:, None] + eye - place
                pic = self.picture(int(f[6]))
                st = w @ self.lv.axes[f[8]][:, :3].T + self.lv.axes[f[8]][:, 3]
                colour = pic[np.floor(st[:, 1]).astype(int) % pic.shape[0], np.floor(st[:, 0]).astype(int) % pic.shape[1]]
                light = self.lv.lightmap(f)
                if light is None:
                    shade = np.full((len(w), 3), 128.0)
                else:
                    grid, a, first = light
                    s = w @ a[:, :3].T + a[:, 3] - first
                    s = np.clip(s, 0, [grid.shape[1] - 1.001, grid.shape[0] - 1.001])
                    i = np.maximum(s.astype(int), 0)
                    r = np.clip(s - i, 0, 1)
                    j = np.minimum(i + 1, [grid.shape[1] - 1, grid.shape[0] - 1])
                    shade = ((grid[i[:, 1], i[:, 0]] * (1 - r[:, :1]) + grid[i[:, 1], j[:, 0]] * r[:, :1]) * (1 - r[:, 1:]) +
                             (grid[j[:, 1], i[:, 0]] * (1 - r[:, :1]) + grid[j[:, 1], j[:, 0]] * r[:, :1]) * r[:, 1:])
                solid = np.ones(len(w), bool) if self.lv.materials[f[7]] != "wld_masked" else colour[:, 3] >= 128
                inside[inside] = solid
                out[window][inside] = (colour[:, :3] * shade / 128)[solid]
            far[window][inside] = t[inside]
            kind[window][inside] = self.kinds[int(f[6])]
        return (np.clip(out, 0, 255), far) if full else (kind, far)


def best_view(scene, places, tries=24):
    """Where there is most to see: far, but not into nothing, and with many kinds of wall."""
    best = -1e9, None
    for i in np.unique(np.linspace(0, len(places) - 1, tries).astype(int)):
        for k in range(8):
            yaw = k * np.pi / 4 + 0.2
            kind, far = scene.draw(places[i], yaw, -0.05, 24, False)
            empty = (kind < 0).mean()
            walls = np.minimum(far, 4000)
            most = np.unique(kind, return_counts=True)[1].max() / kind.size  # not nothing but sand or one wall
            score = np.log(np.median(walls)) + 0.7 * np.log(np.unique(kind[kind >= 0]).size + 1) - 4 * (walls < 90).mean() - 3 * max(empty - 0.35, 0) - 5 * max(most - 0.35, 0)
            if score > best[0]:
                best = score, (places[i], yaw, -0.05)
    return best[1]


def save(im, out):
    """As the menu reads it: the sizes from 128 down to 4, packed."""
    im, data = im.convert("RGB").resize((SIZE, SIZE), Image.LANCZOS), b""
    while True:
        data += xb.dxt1(np.asarray(im))
        if im.width <= 4:
            break
        im = im.resize((im.width // 2, im.height // 2), Image.BOX)
    open(out, "wb").write(struct.pack("<4s3I", b"XRP1", SIZE, SIZE, len(data)) + data)


def render(lv, places, pics, size=512):
    scene = Scene(lv, pics)
    out, _ = scene.draw(*best_view(scene, places), size)
    bright = np.percentile(out.max(2), 97)
    return Image.fromarray(np.clip(out * np.clip(235 / max(bright, 1), 1, 2.2), 0, 255).astype(np.uint8))
