"""Sub Pen's base computers, read from your copy of the game: every quad that shows one of the four screen textures
(GENERIC_sub, GENERIC_subRED, GENERIC_subcharts, GENERIC_subchartsRED), how big it is, which part of its texture it
shows and which way round; and offline pictures of how they look with a set of screen pictures and UVs.

    python screens.py list                       the quads, as a table
    python screens.py now ART OUT.png            each quad as the game shows it, with ART's four pictures
    python screens.py atlas ATLAS OUT.png        each quad with its own region of ATLAS's two atlases (src/game/...)
    python screens.py consoles ART ATLAS OUT.png each console seen from where one stands, now and with the atlas

ART is a folder of sub.raw, subRED.raw, subcharts.raw, subchartsRED.raw (art_dump.exe), or "game" for the game's
own pictures. ATLAS is a folder of atlas_blue.raw, atlas_red.raw and screens.txt (art_dump.exe --atlas).

The level is unpacked once into a cache folder (SUBPEN_CACHE, by default .local/subpen_screens in the repository).
The game's files stay out of the repository; nothing here is written into them.
"""
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "hd_textures"))
import textures as T  # noqa: E402
import game_icons  # noqa: E402  (textures puts its folder on the path)

ASSETS = os.environ.get("NIGHTFIRE_ASSETS", os.path.join(REPO, "assets"))
CACHE = os.environ.get("SUBPEN_CACHE", os.path.join(REPO, ".local", "subpen_screens"))

SCREENS = ["GENERIC_sub", "GENERIC_subRED", "GENERIC_subcharts", "GENERIC_subchartsRED"]
SHORT = {"GENERIC_sub": "sub", "GENERIC_subRED": "subRED", "GENERIC_subcharts": "subcharts",
         "GENERIC_subchartsRED": "subchartsRED"}
MAP_ID = b"010000fd"  # Sub Pen's level in its package


# ---- the level

def level_bytes():
    path = os.path.join(CACHE, "subpen_map.bin")
    if os.path.exists(path):
        return open(path, "rb").read()
    os.makedirs(CACHE, exist_ok=True)
    T.CACHE = CACHE
    game_icons.CACHE = CACHE
    game_icons.make_blob(os.path.join(ASSETS, "default.xbe"))
    exe = game_icons.build_unpacker()
    for b in T.unpacked(os.path.join(ASSETS, "eurocom", "filesys.d02"), exe):
        if b"GENERIC_subcharts" not in b:
            continue
        head, count = struct.unpack_from("<II", b, 0)
        at = 0x20 + head
        for i in range(count):
            size, kind = struct.unpack_from("<IB", b, 0x20 + 14 * i)
            if kind == 1 and b[0x20 + 14 * i + 5:0x20 + 14 * i + 13] == MAP_ID:
                open(path, "wb").write(b[at:at + size])
                return b[at:at + size]
            at += size
    raise SystemExit("Sub Pen's level was not found")


class Mesh:
    pass


class Level:
    """The level's chunks: u32 kind << 24 | size, from byte 4."""

    def __init__(self):
        self.b = b = level_bytes()
        self.chunks = []
        p = 4
        while p + 4 <= len(b):
            v = struct.unpack_from("<I", b, p)[0]
            if v & 0xFFFFFF < 4:
                break
            self.chunks.append((v >> 24, p, v & 0xFFFFFF))
            p += v & 0xFFFFFF
        # textures, in the order mesh groups number them
        self.textures = []
        for kind, p, size in self.chunks:
            if kind == 0x18:
                k = p + 4
                self.textures.append(b[k + 0x34:k + 0x58].split(b"\0")[0].decode("latin1"))
        self.meshes = [self.mesh(p) for kind, p, size in self.chunks if kind == 0x0D]
        self._pictures = None

    def mesh(self, p):
        b, k = self.b, p + 4
        me = Mesh()
        me.nv, me.ni, me.ng, me.nt = struct.unpack_from("<4I", b, k + 8)
        me.name = b[k + 0x2C:k + 0x4C].split(b"\0")[0].decode("latin1")
        vb = k + 0x60  # 28 bytes each: position, packed normal, colour (BGRA), u, v
        me.verts = [struct.unpack_from("<3fII2f", b, vb + 28 * i) for i in range(me.nv)]
        ib = vb + 28 * me.nv
        # the strips' indices start a byte after the vertices, with one before the first strip
        me.idx = list(struct.unpack_from("<%dH" % (me.ni + 1), b, ib + 1))
        g = ib + 2 * me.ni
        for gg in range(g, g + 16):
            if sum(struct.unpack_from("<I", b, gg + 12 * i + 4)[0] for i in range(me.ng)) == me.nt:
                g = gg
                break
        me.groups = [struct.unpack_from("<3I", b, g + 12 * i) for i in range(me.ng)]
        # each group: one strip of its triangles + 2 indices
        me.tris = []
        at = 1
        for w, n, _ in me.groups:
            s = me.idx[at:at + n + 2]
            tris = []
            for i in range(n):
                a, c, d = s[i], s[i + 1], s[i + 2]
                if i & 1:
                    a, c = c, a
                if len({a, c, d}) == 3:
                    tris.append((a, c, d))
            me.tris.append((w & 0xFFFF, tris))
            at += n + 2
        return me

    def pictures(self):
        """Each texture's RGBA picture, by name."""
        if self._pictures is None:
            self._pictures = {}
            for parts in T.in_file(self.b):
                try:
                    self._pictures.setdefault(parts[5], T.picture(T.Texture(*parts)))
                except Exception:
                    pass
        return self._pictures


def unpack_normal(p):
    x, y, z = p & 0x7FF, (p >> 11) & 0x7FF, (p >> 22) & 0x3FF
    x -= 2048 if x >= 1024 else 0
    y -= 2048 if y >= 1024 else 0
    z -= 1024 if z >= 512 else 0
    return np.array([x / 1023, y / 1023, z / 511])


class Quad:
    pass


def screen_quads(level):
    """Every quad wearing a screen texture. The world is right-handed with y up; a mesh's normals point into what it
    is drawn on, so a screen faces the other way."""
    out = []
    for me in level.meshes:
        for slot, tris in me.tris:
            texture = level.textures[slot] if slot < len(level.textures) else None
            if texture not in SCREENS:
                continue
            for a, b in zip(tris[::2], tris[1::2]):
                q = Quad()
                q.model, q.texture = me.name, texture
                q.verts = sorted(set(a) | set(b))
                q.first = q.verts[0]
                P = np.array([me.verts[v][:3] for v in q.verts])
                UV = np.array([me.verts[v][5:7] for v in q.verts])
                f = -unpack_normal(me.verts[q.first][3])
                f /= np.linalg.norm(f)
                up = np.array([0.0, 1.0, 0.0]) - f * f[1]
                up /= np.linalg.norm(up)
                right = np.cross(up, f)
                c = P.mean(0)
                s, t = (P - c) @ right, -(P - c) @ up
                q.wide, q.tall = s.max() - s.min(), t.max() - t.min()
                q.corner = np.c_[(s - s.min()) / q.wide, (t - t.min()) / q.tall].round().astype(int)  # 0/1 across, down
                q.centre, q.facing, q.up, q.right = c, f, up, right
                q.uv = UV
                M = np.linalg.lstsq(np.c_[q.corner, np.ones(4)], UV, rcond=None)[0]
                q.d_across, q.d_down = M[0], M[1]
                q.uv_rect = (UV[:, 0].min(), UV[:, 1].min(), UV[:, 0].max(), UV[:, 1].max())
                q.way = way_round(M[0], M[1])
                q.mesh = me
                out.append(q)
    return out


def way_round(across, down):
    """How the texture lies on the quad: its u along the quad's across, v along its down, or otherwise."""
    if abs(across[0]) >= abs(across[1]):
        h = "" if across[0] > 0 else "mirrored"
        v = "" if down[1] > 0 else "upside down"
        return " + ".join(x for x in (h, v) if x) or "upright"
    return "turned a quarter (u down the quad)"


def shared_vertices(quads):
    """Vertices of a screen quad that other triangles use too (a patch of its UVs would move them)."""
    found = []
    for q in quads:
        mine = set(q.verts)
        for slot, tris in q.mesh.tris:
            for t in tris:
                if set(t) & mine and not set(t) <= mine:
                    found.append((q.model, q.first, t))
    return found


# ---- pictures

def load_raw(path):
    d = open(path, "rb").read()
    w, h = struct.unpack("<II", d[:8])
    return np.array(Image.frombytes("RGBA", (w, h), d[8:], "raw", "BGRA").convert("RGB"))


def art_pictures(level, art):
    if art == "game":
        p = level.pictures()
        return {n: p[n][..., :3] for n in SCREENS}
    return {n: load_raw(os.path.join(art, SHORT[n] + ".raw")) for n in SCREENS}


def sample(img, u, v):
    """Bilinear, wrapping as the game's textures do."""
    h, w = img.shape[:2]
    x = np.mod(u * w - 0.5, w)
    y = np.mod(v * h - 0.5, h)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    i = img.astype(np.float32)
    return (i[y0, x0] * (1 - fx) * (1 - fy) + i[y0, x1] * fx * (1 - fy) + i[y1, x0] * (1 - fx) * fy + i[y1, x1] * fx * fy)


def flat_view(q, img, uv, px_per_m=600, most=420):
    """The quad as one sees it, straight on: its corners' UVs (in q.corner's order) spread over it."""
    w = q.wide * px_per_m
    h = q.tall * px_per_m
    k = min(1.0, most / max(w, h))
    w, h = max(8, int(w * k)), max(8, int(h * k))
    a, d = np.meshgrid((np.arange(w) + 0.5) / w, (np.arange(h) + 0.5) / h)
    corner = {tuple(c): uv[i] for i, c in enumerate(q.corner)}
    c00, c10, c01, c11 = (np.array(corner[(0, 0)]), np.array(corner[(1, 0)]), np.array(corner[(0, 1)]),
                          np.array(corner[(1, 1)]))
    U = (c00[0] * (1 - a) * (1 - d) + c10[0] * a * (1 - d) + c01[0] * (1 - a) * d + c11[0] * a * d)
    V = (c00[1] * (1 - a) * (1 - d) + c10[1] * a * (1 - d) + c01[1] * (1 - a) * d + c11[1] * a * d)
    return Image.fromarray(np.clip(sample(img, U, V), 0, 255).astype(np.uint8))


def font(size, bold=False):
    try:
        return ImageFont.truetype("arialbd.ttf" if bold else "arial.ttf", size)
    except OSError:
        return ImageFont.load_default()


# ---- the atlas: regions and which quad shows which

def read_atlas(folder):
    """screens.txt: 'region NAME x y w h' lines, then 'screen MODEL FIRST_VERTEX NAME' lines; and the atlas size."""
    regions, screens, size = {}, {}, None
    for line in open(os.path.join(folder, "screens.txt")):
        p = line.split()
        if not p:
            continue
        if p[0] == "atlas":
            size = (int(p[1]), int(p[2]))
        elif p[0] == "region":
            regions[p[1]] = tuple(int(x) for x in p[2:6])
        elif p[0] == "screen":
            screens[(p[1], int(p[2]))] = p[3]
    pictures = {"blue": load_raw(os.path.join(folder, "atlas_blue.raw")),
                "red": load_raw(os.path.join(folder, "atlas_red.raw"))}
    return size, regions, screens, pictures


def side_of(q):
    return "red" if q.texture.endswith("RED") else "blue"


def new_uvs(q, size, region):
    """The quad's corners pointed at its region, upright and the right way round, half a texel in."""
    x, y, w, h = region
    W, H = size
    u0, v0, u1, v1 = (x + 0.5) / W, (y + 0.5) / H, (x + w - 0.5) / W, (y + h - 0.5) / H
    return np.array([[u0 if a == 0 else u1, v0 if d == 0 else v1] for a, d in q.corner])


# ---- commands

def cmd_list(level, quads):
    print("%-18s %-21s %5s %5s %11s %5s  %-29s %s" % ("model", "texture", "vert", "", "size (m)", "aspect",
                                                     "UV rect (u0,v0)-(u1,v1)", "way round"))
    for q in quads:
        r = q.uv_rect
        print("%-18s %-21s %5d %5s %5.2fx%-5.2f %5.2f  (%5.2f,%5.2f)-(%5.2f,%5.2f)    %s, facing (%.2f %.2f %.2f)"
              % (q.model, q.texture, q.first, "", q.wide, q.tall, q.wide / q.tall, *r, q.way, *q.facing))
    shared = shared_vertices(quads)
    print("vertices shared with other triangles:", shared if shared else "none")


def label_tile(img, lines, width):
    f = font(14)
    tile = Image.new("RGB", (max(width, img.width), img.height + 18 * len(lines) + 6), (34, 34, 38))
    tile.paste(img, (0, 0))
    d = ImageDraw.Draw(tile)
    for i, line in enumerate(lines):
        d.text((2, img.height + 3 + 18 * i), line, fill=(225, 225, 225), font=f)
    return tile


def sheet(rows, title, out, gap=12):
    """rows: list of (heading, [tiles])."""
    width = max(sum(t.width + gap for t in tiles) for _, tiles in rows) + gap
    height = 50 + sum(max(t.height for t in tiles) + 40 for _, tiles in rows)
    S = Image.new("RGB", (width, height), (22, 22, 26))
    d = ImageDraw.Draw(S)
    d.text((gap, 10), title, fill=(255, 255, 255), font=font(22, True))
    y = 50
    for heading, tiles in rows:
        d.text((gap, y), heading, fill=(255, 220, 120), font=font(17, True))
        y += 26
        x = gap
        for t in tiles:
            S.paste(t, (x, y))
            x += t.width + gap
        y += max(t.height for t in tiles) + 14
    S.save(out)
    print("wrote", out)


def by_model(quads):
    models = []
    for q in quads:
        if q.model not in models:
            models.append(q.model)
    return [(m, [q for q in quads if q.model == m]) for m in models]


def cmd_now(level, quads, art, out):
    pics = art_pictures(level, art)
    game = art_pictures(level, "game")
    rows = []
    for model, qs in by_model(quads):
        tiles = []
        for q in qs:
            pair = Image.new("RGB", (0, 0))
            a = flat_view(q, game[q.texture], q.uv, most=230)
            b = flat_view(q, pics[q.texture], q.uv, most=230)
            pair = Image.new("RGB", (a.width + b.width + 4, a.height), (34, 34, 38))
            pair.paste(a, (0, 0))
            pair.paste(b, (a.width + 4, 0))
            r = q.uv_rect
            tiles.append(label_tile(pair, ["v%d  %s  %.2f x %.2f m" % (q.first, SHORT[q.texture], q.wide, q.tall),
                                           "uv (%.2f,%.2f)-(%.2f,%.2f)" % r, q.way], 250))
        rows.append((model + "   (left: the game's picture, right: " + ("ours" if art != "game" else "same") + ")",
                     tiles))
    sheet(rows, "Sub Pen screens as the game's UVs show them", out)


def cmd_atlas(level, quads, atlas, out):
    size, regions, screens, pics = read_atlas(atlas)
    rows = []
    for model, qs in by_model(quads):
        tiles = []
        for q in qs:
            name = screens.get((q.model, q.first))
            if not name:
                tiles.append(label_tile(Image.new("RGB", (120, 90), (60, 0, 0)), ["v%d: no region" % q.first], 120))
                continue
            img = flat_view(q, pics[side_of(q)], new_uvs(q, size, regions[name]), most=300)
            tiles.append(label_tile(img, ["v%d  %s" % (q.first, name), "%.2f x %.2f m" % (q.wide, q.tall)], 150))
        rows.append((model, tiles))
    sheet(rows, "Sub Pen screens with their own regions of one atlas a base", out)


# ---- a console seen from where one stands

def rasterise(model_mesh, level, eye, target, quads_uv, screen_pics, W=760, H=520, fov=55):
    """Draws a model's triangles, textured, lit by their vertex colours; the screen quads with quads_uv's UVs and
    screen_pics' pictures (by texture name)."""
    pics = level.pictures()
    fwd = target - eye
    fwd /= np.linalg.norm(fwd)
    right = np.cross(np.array([0.0, 1.0, 0.0]), -fwd)
    right /= np.linalg.norm(right)
    up = np.cross(-fwd, right)
    focal = (W / 2) / math.tan(math.radians(fov) / 2)
    colour = np.zeros((H, W, 3), np.float32)
    colour[:] = (14, 14, 18)
    depth = np.full((H, W), np.inf, np.float32)
    me = model_mesh

    def project(p):
        d = p - eye
        z = d @ fwd
        return np.array([W / 2 + focal * (d @ right) / z, H / 2 - focal * (d @ up) / z, z])

    for slot, tris in me.tris:
        name = level.textures[slot] if slot < len(level.textures) else None
        for tri in tris:
            override = None
            if name in SCREENS:
                for q, uv in quads_uv:
                    if q.mesh is me and set(tri) <= set(q.verts):
                        override = (screen_pics[name], {v: uv[i] for i, v in enumerate(q.verts)})
                        break
            P = [np.array(me.verts[v][:3]) for v in tri]
            S = [project(p) for p in P]
            if min(s[2] for s in S) < 0.05:
                continue
            x0, x1 = int(max(0, min(s[0] for s in S))), int(min(W - 1, max(s[0] for s in S) + 1))
            y0, y1 = int(max(0, min(s[1] for s in S))), int(min(H - 1, max(s[1] for s in S) + 1))
            if x0 > x1 or y0 > y1:
                continue
            xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = S
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-9:
                continue
            l0 = ((by - cy) * (xs - cx) + (cx - bx) * (ys - cy)) / den
            l1 = ((cy - ay) * (xs - cx) + (ax - cx) * (ys - cy)) / den
            l2 = 1 - l0 - l1
            inside = (l0 >= -1e-4) & (l1 >= -1e-4) & (l2 >= -1e-4)
            if not inside.any():
                continue
            iz = l0 / az + l1 / bz + l2 / cz
            z = 1 / iz
            if override:
                img, uvs = override
                UVt = [uvs[v] for v in tri]
            else:
                img = pics.get(name)
                UVt = [me.verts[v][5:7] for v in tri]
            u = (l0 * UVt[0][0] / az + l1 * UVt[1][0] / bz + l2 * UVt[2][0] / cz) * z
            v = (l0 * UVt[0][1] / az + l1 * UVt[1][1] / bz + l2 * UVt[2][1] / cz) * z
            if img is None:
                tex = np.full(xs.shape + (3,), 128, np.float32)
            else:
                tex = sample(img[..., :3] if img.shape[2] == 4 else img, u, v)
            if override:
                shade = np.ones(xs.shape + (1,), np.float32) * 1.0  # screens glow
            else:
                cols = [np.frombuffer(struct.pack("<I", me.verts[vv][4])[:3][::-1], np.uint8).astype(np.float32) / 255 * 2 for vv in tri]
                shade = (l0[..., None] * cols[0] + l1[..., None] * cols[1] + l2[..., None] * cols[2])
            px = np.clip(tex * shade, 0, 255)
            sub = depth[y0:y1 + 1, x0:x1 + 1]
            ok = inside & (z < sub)
            sub[ok] = z[ok]
            colour[y0:y1 + 1, x0:x1 + 1][ok] = px[ok]
    return Image.fromarray(colour.astype(np.uint8))


def stretches(qs):
    """A console's screens in groups along it, where more than 1.5 m lies between them (a long console has several)."""
    upright = [q for q in qs if abs(q.facing[1]) < 0.5]
    facing = upright[0].facing.copy()
    facing[1] = 0
    facing /= np.linalg.norm(facing)
    along = np.cross(np.array([0.0, 1.0, 0.0]), facing)
    order = sorted(qs, key=lambda q: q.centre @ along)
    groups = [[order[0]]]
    for q in order[1:]:
        (groups[-1].append(q) if q.centre @ along - groups[-1][-1].centre @ along < 1.5 else groups.append([q]))
    return facing, groups


def camera_for(facing, qs):
    """In front of a group of screens at eye height, looking at their middle; back far enough to see them all."""
    middle = np.mean([q.centre for q in qs], axis=0)
    upright = [q for q in qs if abs(q.facing[1]) < 0.5]
    wide = max(max(q.wide for q in qs), np.ptp([q.centre[0] + q.centre[2] for q in qs]) + 0.4)
    distance = 1.0 + 1.1 * wide
    eye = middle + facing * distance
    eye[1] = (upright[0].centre[1] + 0.2) if upright else middle[1] + 1.0
    target = middle.copy()
    target[1] -= 0.1
    return eye, target


def cmd_consoles(level, quads, art, atlas, out):
    now = art_pictures(level, art)
    size, regions, screens, pics = read_atlas(atlas)
    new = {n: pics["red" if n.endswith("RED") else "blue"] for n in SCREENS}
    rows = []
    for model, qs in by_model(quads):
        me = qs[0].mesh
        facing, groups = stretches(qs)
        befores, afters = [], []
        for group in groups:
            eye, target = camera_for(facing, group)
            befores.append(rasterise(me, level, eye, target, [(q, q.uv) for q in qs], now, W=520, H=390))
            afters.append(rasterise(me, level, eye, target, [(q, new_uvs(q, size, regions[screens[(q.model, q.first)]]))
                                                             for q in qs], new, W=520, H=390))
        names = ", ".join("v%d %s" % (q.first, screens[(q.model, q.first)]) for q in qs)
        rows.append((model + " (now)", [label_tile(b, [], 0) for b in befores]))
        rows.append((model + " (proposed: " + names + ")", [label_tile(a, [], 0) for a in afters]))
    sheet(rows, "Sub Pen consoles, from where one stands: now and proposed", out)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    level = Level()
    quads = screen_quads(level)
    c = sys.argv[1]
    if c == "list":
        cmd_list(level, quads)
    elif c == "now":
        cmd_now(level, quads, sys.argv[2], sys.argv[3])
    elif c == "atlas":
        cmd_atlas(level, quads, sys.argv[2], sys.argv[3])
    elif c == "consoles":
        cmd_consoles(level, quads, sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
