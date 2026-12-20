"""Makes the knife of the multiplayer matches from the M9 Bayonet model.

    python tools/knife/make_knife.py FOLDER [--out FILE]

FOLDER is the unpacked download of "M9 Bayonet knife" by Michael Karel
(https://sketchfab.com/3d-models/m9-bayonet-knife-eb61a59f65e449d2a2eabbaef76a4a43, CC BY 4.0): source/M9.fbx and
textures/M9_*.png. It writes third_party/m9_knife/knife.pcg, which the build copies beside the exe as
models/knife.pcg (src/game/knife.cpp). Changes made to the model: turned and scaled to the game's metres, its middle on
the grip, the ambient occlusion and a little of the roughness baked into the colour, which is made smaller (DXT1).
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [HERE, os.path.join(REPO, "tools", "xray")]
import fbx  # noqa: E402
import make_xray  # noqa: E402

SCALE = 0.01   # the model is in centimetres
GRIP = -3.6    # cm along its length: where the middle of the fist goes, the handle's middle
SIZE = 512     # of the picture
LIGHTER = 1.15  # the blade's grey reads dark in a match's light


def pack_normals(n):
    n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9)

    def part(v, bits):
        return (np.round(v * ((1 << (bits - 1)) - 1)).astype(int) & ((1 << bits) - 1)).astype(np.uint64)

    return (part(n[:, 0], 11) | part(n[:, 1], 11) << np.uint64(11) | part(n[:, 2], 10) << np.uint64(22)).astype("<u4")


def strip_of(tris):
    """One strip of separate triangles, each where the strip's winding is even."""
    out = []
    for t in tris:
        t = [int(v) for v in t]
        if out:
            out += [out[-1], t[0]]
            if len(out) % 2:
                out.append(t[0])
        out += t
    return out


def load(folder):
    """Places, normals and uvs by corner of each triangle, in the knife's own space: blade along +z, its edge down."""
    root = fbx.read(os.path.join(folder, "source", "M9.fbx"))
    g = root.find("Objects").find("Geometry")
    v = g.find("Vertices").props[0].reshape(-1, 3)
    corners = g.find("PolygonVertexIndex").props[0]
    corners = np.where(corners < 0, ~corners, corners)
    if len(corners) % 3:
        sys.exit("the mesh is expected in triangles")
    normals = g.find("LayerElementNormal").find("Normals").props[0].reshape(-1, 3)
    uv_layer = g.find("LayerElementUV")
    uvs = uv_layer.find("UV").props[0].reshape(-1, 2)[uv_layer.find("UVIndex").props[0]]
    places = v[corners]
    return places, normals, uvs


def model(places, normals, uvs, picture):
    """A mesh as the game draws its own, one group, then its picture."""
    places = (places - (0, 0, GRIP)) * SCALE
    uvs = np.c_[uvs[:, 0], 1 - uvs[:, 1]]
    # the same corner once
    key = np.c_[places.round(6), normals.round(4), uvs.round(6)]
    unique, inverse = np.unique(key, axis=0, return_inverse=True)
    inverse = inverse.ravel()
    p, n, t = unique[:, :3], -unique[:, 3:6], unique[:, 6:8]  # the game's normals point into the mesh
    tris = inverse.reshape(-1, 3)
    # an even triangle of a strip faces along its normals
    a, b, c = (p[tris[:, i]] for i in range(3))
    away = (np.cross(b - a, c - a) * n[tris].sum(1)).sum(1) < 0
    tris[away] = tris[away][:, [0, 2, 1]]
    verts = np.zeros((len(p), 7), "<u4")
    verts[:, :3] = p.astype("<f4").view("<u4")
    verts[:, 3], verts[:, 4], verts[:, 5:] = pack_normals(n), 0xFFFFFFFF, t.astype("<f4").view("<u4")
    strip = strip_of(tris)
    mesh = struct.pack("<8I", 0x0645584B, 0, len(p), len(strip), 1, 0, 0, 0).ljust(0x60, b"\0")
    mesh += verts.tobytes() + b"\0" + np.array(strip, "<u2").tobytes() + b"\0" * 3
    mesh += struct.pack("<HHII", 0, 0xFFFF, len(strip) - 2, 0x007B01E0)
    w, h = picture.size
    levels = make_xray.levels(picture)
    return struct.pack("<I", len(mesh)) + mesh + struct.pack("<I", 1) + struct.pack("<III", w, h, len(levels)) + levels


def picture(folder):
    tex = os.path.join(folder, "textures")
    colour = np.asarray(Image.open(os.path.join(tex, "M9_BaseColor.png")).convert("RGB"), float)
    ao = np.asarray(Image.open(os.path.join(tex, "M9_Ambient_Occulsion.png")).convert("L"), float)[..., None] / 255
    rough = np.asarray(Image.open(os.path.join(tex, "M9_Roughness.png")).convert("L"), float)[..., None] / 255
    out = colour * ao * (0.85 + 0.15 * (1 - rough)) * LIGHTER
    image = Image.fromarray(np.clip(out, 0, 255).astype("u1"))
    return image.resize((SIZE, SIZE), Image.LANCZOS)


def icon(places, normals, out):
    """The weapon wheel's: the knife side on and level, its blade to the right, shaded white on clear, 128x64 at
    four bits a pixel, as src/common/wheel_icons.h has them."""
    from PIL import ImageDraw
    w, h, k, tilt = 128, 64, 4, np.radians(0)
    p = places[:, [2, 1, 0]] * (1, 1, 1)  # length across, height up, side towards the eye
    c, s = np.cos(tilt), np.sin(tilt)
    p = p @ np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
    n = normals[:, [2, 1, 0]] @ np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
    lo, hi = p[:, :2].min(0), p[:, :2].max(0)
    scale = min((w - 6) / (hi[0] - lo[0]), (h - 6) / (hi[1] - lo[1])) * k
    xy = (p[:, :2] - (lo + hi) / 2) * scale * (1, -1) + (w * k / 2, h * k / 2)
    light = np.clip(n @ np.array([-0.35, 0.6, 0.72]) / np.linalg.norm([-0.35, 0.6, 0.72]), 0, 1)
    image = Image.new("L", (w * k, h * k), 0)
    d = ImageDraw.Draw(image)
    tris = np.arange(len(p)).reshape(-1, 3)
    for t in tris[np.argsort(p[tris, 2].mean(1))]:
        shade = int(255 * (0.55 + 0.45 * light[t].mean()))
        d.polygon([tuple(xy[i]) for i in t], fill=shade)
    a = np.asarray(image.resize((w, h), Image.LANCZOS), float)
    nib = np.clip(np.round(a / 17), 0, 15).astype(int).ravel()
    packed = (nib[0::2] << 4 | nib[1::2]).astype(np.uint8)
    rows = [", ".join(f"0x{b:02X}" for b in packed[i:i + 32]) for i in range(0, len(packed), 32)]
    with open(out, "w", newline="\n") as f:
        f.write("// Made by tools/knife/make_knife.py from the M9 Bayonet knife by Michael Karel (CC BY 4.0): do not edit\n")
        f.write("#pragma once\n#include <cstdint>\n\nnamespace knife_icon {\n\n")
        f.write("// as wheel_icons::kMasks: 128x64, 4 bits a pixel, high nibble first, rows top down\n")
        f.write("inline const uint8_t kMask[4096] = {\n" + ",\n".join("    " + r for r in rows) + "};\n\n}  // namespace knife_icon\n")
    Image.fromarray((nib.reshape(h, w) * 17).astype("u1")).save(os.path.splitext(out)[0] + ".png") if os.environ.get("KNIFE_ICON_PNG") else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder", help="the unpacked download: source/M9.fbx and textures/")
    ap.add_argument("--out", default=os.path.join(REPO, "third_party", "m9_knife", "knife.pcg"))
    ap.add_argument("--icon", default=os.path.join(REPO, "src", "common", "knife_icon.h"))
    args = ap.parse_args()
    places, normals, uvs = load(args.folder)
    if len(places) > 0xFFFF:
        sys.exit("too many corners")
    body = model(places, normals, uvs, picture(args.folder))
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(b"KNF1" + body)
    print("written to", args.out, os.path.getsize(args.out), "bytes")
    icon(places * SCALE, normals, args.icon)
    print("written to", args.icon)


if __name__ == "__main__":
    main()
