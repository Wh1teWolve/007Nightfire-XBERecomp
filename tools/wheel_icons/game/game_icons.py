"""Draws the weapon wheel's icons from the game's own models, then runs make_icons.py.

    python tools/wheel_icons/game/game_icons.py [--assets DIR] [--pc-guns DIR] [--sheet sheet.png]

It reads your copy of the game (assets/ by default: default.xbe and eurocom/filesys.d00...), unpacks the archives with
the game's own unpacking code (edl.c, built for 32-bit, which a release has beside this and a checkout
builds with Visual Studio's C++ tools), finds each weapon's model,
draws it side on and shaded, and make_icons.py packs them into resources/wheel_icons.bin, which the game reads as it
starts. They are the game's art: they are kept out of git. Icons with no model here keep their game-icons.net drawing.

What it keeps between runs is in .local/game_icons/ (the unpacked files that hold the models, about 150 MB).
"""
import argparse
import json
import os
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ICONS_DIR = os.path.dirname(HERE)
REPO = os.path.normpath(os.path.join(ICONS_DIR, "..", ".."))
CACHE = os.path.join(REPO, ".local", "game_icons")
sys.path.insert(0, ICONS_DIR)  # make_icons and draw_gadgets

# the wheel's icon: the model it is drawn from (its name and vertex count, as one name is used by many), how many
# records from it make up the whole (its parts follow it in the file), parts left out, and a turn in degrees. The _3rd
# models are the ones a weapon's record names (+0x80), a silenced one with the silencer in its place.
MODELS = {
    "Pistol": ("Grip", 641, 7, ("Suppressor",), 0),  # Wolfram PP7, first person
    "PistolSilenced": ("Ppks_3rd_LOD0", 751, 1, (), 0),
    "P99": ("Handgun_3rd_LOD0", 844, 1, (), 0),  # Wolfram P2K
    "P99Silenced": ("P99s_3rd_LOD0", 914, 1, (), 0),
    "Glock": ("Glock_3rd_LOD0", 508, 1, (), 0),  # the Glock 17
    "Magnum": ("Deagle_3rd_LOD0", 569, 1, (), 0),
    "GoldenGun": ("Goldengun_3rd_LOD0", 1355, 1, (), 0),
    "Dart": ("P11", 914, 3, (), 0),  # Korsakov K5
    "Smg": ("Case", 1688, 7, ("Suppressor",), 0),  # Deutsche M9K, first person
    "SmgSilenced": ("Mp5ks_3rd_LOD0", 1101, 1, (), 0),
    "Uzi": ("Case", 1696, 5, (), 0),  # Storm M32, first person
    "Rifle": ("Main_case", 1834, 5, (), 0),  # SG5 Commando with its sight
    "Bullpup": ("Sg5commando_nosight_3rd_LOD0", 870, 1, (), 0),  # and without
    "Aims": ("Case", 2036, 6, (), 0),  # AIMS-20, first person
    "Samurai": ("Beamlaser", 1946, 4, (), 0),
    "Crossbow": ("Case", 1629, 3, (), 0),  # Delta Repeater, first person
    "Sniper": ("SniperRifle", 1780, 1, (), 0),
    "CovertSniper": ("Case", 1658, 4, (), 0),  # first person
    "Shotgun": ("Case", 1656, 5, (), 0),  # Frinesi Auto 12, first person
    "Mgl": ("Grenade_launcher", 1309, 2, (), 0),
    "Launcher": ("Launcher", 1429, 1, (), 0),  # AT-420 and AT-600
    "Torpedo": ("Launcher1", 1343, 3, (), 0),
    "Grenade": ("Frag", 1883, 4, (), 90),
    "Flash": ("Grenade", 349, 4, (), 90),
    "Tripbomb": ("Tripbomb_3rd", 1794, 1, (), 0),
    "Mine": ("Sticky_mine_3rd", 212, 1, (), 0),  # the remote mine; drawn by mine()
    "Hat": ("Hat", 479, 1, (), 0),
    "Lighter": ("Lighter_Case", 1030, 5, (), 0),
    "Phone": ("CellPhoneBase", 526, 3, (), 0),
}
# parts that a file keeps about a point of their own, put where they belong: the stun grenade's lever, whose hole goes on
# the head's, and the pin through both (the frag grenade's are in place)
PLACES = {"Flash": {"Handle": (0, 0.138, 0.037), "Pin": (0, 0.1225, -0.0265), "Ringpull": (0.03, 0.1225, -0.0265)}}
BOLD = {"Crossbow"}  # its bow is too thin to see at the wheel's size
THIN_UP = {"Hat"}  # seen with the thinnest side up, not toward the viewer
OTHER_SIDE = {"Tripbomb"}  # its eye's side
UPRIGHT = {"Flash"}  # the file has it leaning a little: stood straight, or its underside shows
# the PC version's guns, from the build's xray folder where it has them: the file, and the parts of the first-person
# model that are the gun (the rest are its sight's glass, the sleeves and the hands), or None for all of the model in
# others' hands; tools/famas makes the FAMAS's
PC_GUNS = {"P90": ("p90.pcg", (0,)), "Mp9Silenced": ("mp9s.pcg", (0, 1)), "Minigun": ("minigun.pcg", (0,)),
           "Famas": ("famas.pcg", None)}

# --- the game's unpacking code, from default.xbe ------------------------------------------------------------------

CODE = (0xD3A30, 0xD4C50)  # the unpacker and what it calls
DATA = (0x18C000, 0x2A0000)  # its tables and work space
RELOCS = [0x19D, 0x1B3, 0x226, 0x2D1, 0x2D9, 0x2E1, 0x301, 0x319, 0x322, 0x343, 0x34F, 0x364, 0x36A, 0x379, 0x39C,
          0x3B6, 0x3C3, 0x3D2, 0x3D8, 0x402, 0x423, 0x453, 0x466, 0x4B4, 0x4D3, 0x4DA, 0x4E4, 0x512, 0x575, 0x5B7,
          0x5F4, 0x604, 0x60F, 0x685, 0x6AC, 0x6F8, 0x75B, 0x781, 0x7A8, 0x7D6, 0x837]  # where the code names DATA
UNPACK_START = bytes.fromhex("83ec208b4424288b4c2424")  # the code at 0xD4BC0, to be sure it is the same game


def xbe_sections(x):
    base = struct.unpack_from("<I", x, 0x104)[0]
    count, at = struct.unpack_from("<II", x, 0x11C)
    out = []
    for i in range(count):
        _, va, vsize, raw, rsize = struct.unpack_from("<5I", x, at - base + i * 56)
        out.append((va, vsize, raw, rsize))
    return out


def file_at(sections, va):
    for v, _, raw, rsize in sections:
        if v <= va < v + rsize:
            return raw + va - v
    return None


def make_blob(xbe_path):
    x = open(xbe_path, "rb").read()
    secs = xbe_sections(x)
    at = file_at(secs, 0xD4BC0)
    if at is None or x[at:at + len(UNPACK_START)] != UNPACK_START:
        sys.exit("default.xbe is not the version this was made for: its unpacker is not where it should be")
    os.makedirs(CACHE, exist_ok=True)
    c0 = file_at(secs, CODE[0])
    open(os.path.join(CACHE, "code.bin"), "wb").write(x[c0:c0 + CODE[1] - CODE[0]])
    data = bytearray(DATA[1] - DATA[0])
    for va, vsize, raw, rsize in secs:  # what the file holds; the rest starts as zeros
        lo, hi = max(va, DATA[0]), min(va + rsize, DATA[1])
        if lo < hi:
            data[lo - DATA[0]:hi - DATA[0]] = x[raw + lo - va:raw + hi - va]
    open(os.path.join(CACHE, "data.bin"), "wb").write(bytes(data))
    open(os.path.join(CACHE, "relocs.bin"), "wb").write(struct.pack("<%dI" % len(RELOCS), *RELOCS))


def build_unpacker():
    """edl.exe: the one that comes with a release, or one built here."""
    exe = os.path.join(HERE, "edl.exe")
    if os.path.exists(exe):
        return exe
    exe = os.path.join(CACHE, "edl.exe")
    if os.path.exists(exe) and os.path.getmtime(exe) >= os.path.getmtime(os.path.join(HERE, "edl.c")):
        return exe
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                           "Microsoft Visual Studio", "Installer", "vswhere.exe")
    vs = subprocess.run([vswhere, "-latest", "-products", "*", "-requires",
                         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                        capture_output=True, text=True).stdout.strip()
    if not vs:
        sys.exit("Visual Studio with the C++ tools was not found")
    dev = os.path.join(vs, "Common7", "Tools", "VsDevCmd.bat")
    bat = os.path.join(CACHE, "build_edl.bat")
    with open(bat, "w") as f:  # cmd reads its quotes best from a file
        f.write(f'@call "{dev}" -arch=x86 -host_arch=amd64 >nul 2>nul\n'
                f'@cl /nologo /O2 "{os.path.join(HERE, "edl.c")}" /Fe:"{exe}" /Fo:"{CACHE}\\\\" >nul\n')
    subprocess.run(["cmd", "/c", bat], check=True)
    return exe


def unpack(archive, files):
    """Unpacks files of an archive with the game's own code, which make_blob put in CACHE: each an offset and the path it
    goes to. Those paths, with whether each unpacked whole."""
    listing = os.path.join(CACHE, "list.txt")
    with open(listing, "w", encoding="utf-8", newline="\n") as f:
        f.writelines(f"{archive}\t{at}\t{path}\n" for at, path in files)
    said = subprocess.run([build_unpacker(), CACHE, listing], capture_output=True, text=True, check=True).stdout
    paths = dict(files)
    return [(paths[int(at)], good == "1") for at, _, good in map(str.split, said.splitlines())]


def packed_files(archive):
    """Where the files that the game's code unpacks start in an archive."""
    with open(archive, "rb") as f:
        at = 0
        while head := f.read(0x800):
            if head[:4] == b"KXC\x04" and head[8:11] == b"EDL":
                yield at
            at += 0x800


# --- the archives ---------------------------------------------------------------------------------------------------

def records(b):
    """Each model in an unpacked file: (offset, name, vertex count)."""
    out = []
    for m in re.finditer(b"KXE\x06", b):
        o = m.start()
        name = b[o + 0x2C:o + 0x4C].split(b"\0")[0]
        try:
            out.append((o, name.decode("ascii"), struct.unpack_from("<I", b, o + 8)[0]))
        except (UnicodeDecodeError, struct.error):
            pass
    return out


def find_models(assets):
    """Unpacks the archives until every model is found; keeps only the files that hold one."""
    manifest = os.path.join(CACHE, "models.json")
    if os.path.exists(manifest):
        found = json.load(open(manifest))
        # each entry kept with the model it was found for: a model changed in MODELS is looked for again
        if all(k in found and found[k][2:] == list(MODELS[k][:2]) and os.path.exists(found[k][0]) for k in MODELS):
            return found
    make_blob(os.path.join(assets, "default.xbe"))
    want = {(a, n): icon for icon, (a, n, *_) in MODELS.items()}
    found = {}
    keep = set()
    part = 0
    while len(found) < len(MODELS):
        archive = os.path.join(assets, "eurocom", "filesys.d%02d" % part)
        if not os.path.exists(archive):
            break
        print("unpacking", os.path.basename(archive))
        for path, _ in unpack(archive, [(at, os.path.join(CACHE, "f%02d_%08x.bin" % (part, at))) for at in packed_files(archive)]):
            b = open(path, "rb").read()
            for o, name, nv in records(b):
                icon = want.get((name, nv))
                if icon and icon not in found:
                    found[icon] = (path, o, name, nv)
                    keep.add(path)
            if path not in keep:
                os.remove(path)
        part += 1
    missing = [k for k in MODELS if k not in found]
    if missing:
        print("not found:", ", ".join(missing))
    json.dump(found, open(manifest, "w"), indent=1)
    return found


# --- the models -----------------------------------------------------------------------------------------------------

def load(b, o):
    """A model's points and triangles. Each vertex: place (3 floats), normal, colour, uv (2 floats), and for skinned
    models 4 bytes more; then u16 indices from one byte past the vertices, the first unused, one strip a material."""
    nv, ni, groups = struct.unpack_from("<3I", b, o + 8)
    skinned = struct.unpack_from("<I", b, o + 0x1C)[0] == 1
    stride = 8 if skinned else 7
    v = np.frombuffer(b, dtype=np.float32, count=nv * stride, offset=o + 0x60).reshape(nv, stride)[:, :3].copy()
    at = o + 0x60 + nv * stride * 4
    idx = np.frombuffer(b, dtype="<u2", count=ni + 1, offset=at + 1).astype(np.int64)
    table = at + 2 + ni * 2 + 4
    tris = []
    p = 1
    for g in range(groups):
        count = struct.unpack_from("<I", b, table + 12 * g + 4)[0]
        strip = idx[p:p + count + 2]
        p += count + 2
        for k in range(len(strip) - 2):
            a, c, d = int(strip[k]), int(strip[k + 1]), int(strip[k + 2])
            if a != c and c != d and a != d and max(a, c, d) < nv:
                tris.append((a, c, d))
    return v, np.array(tris, dtype=np.int64).reshape(-1, 3)


def model(path, offset, count, skip, places={}):
    b = open(path, "rb").read()
    recs = [r for r in records(b) if r[0] >= offset][:count]
    vs, ts, n = [], [], 0
    for o, name, _ in recs:
        if name in skip or "GLOW" in name:
            continue
        v, t = load(b, o)
        v += np.array(places.get(name, (0, 0, 0)), np.float32)
        if len(t):
            vs.append(v)
            ts.append(t + n)
            n += len(v)
    return np.vstack(vs), np.vstack(ts)


def in_others_hands(b):
    """Where the model for others' hands starts in a .pcg: the last, but for the FAMAS's moving part after it."""
    models = [m.start() for m in re.finditer(b"KXE\x06", b)]
    return models[2] if len(models) > 3 else models[-1]


def pc_gun(path, parts):
    """The gun of a .pcg: its first model (the one in others' hands for all of it), as the console's but with 28 bytes a vertex, then the
    indices one byte past."""
    b = open(path, "rb").read()
    o = in_others_hands(b) if parts is None else 8  # past its name and the model's size
    nv, ni, groups = struct.unpack_from("<3I", b, o + 8)
    v = np.frombuffer(b, dtype="<f4", count=nv * 7, offset=o + 0x60).reshape(nv, 7)[:, :3]
    at = o + 0x60 + nv * 28 + 1
    idx = np.frombuffer(b, dtype="<u2", count=ni, offset=at).astype(np.int64)
    tris, p = [], 0
    for g in range(groups):
        count = struct.unpack_from("<I", b, at + ni * 2 + 3 + 12 * g + 4)[0]
        if parts is None or g in parts:
            tris += [idx[p + k:p + k + 3] for k in range(count) if len(set(idx[p + k:p + k + 3])) == 3]
        p += count + 2
    used, t = np.unique(np.array(tris), return_inverse=True)
    return v[used], t.reshape(-1, 3)


def level(v, r):
    """The small turn (within 20 degrees) that lays a gun's long straight edges flat: where the heights bunch most."""
    p = v @ r.T
    best, at = None, 0.0
    for a in np.radians(np.arange(-20, 20.01, 0.25)):
        h, _ = np.histogram(p[:, 0] * np.sin(a) + p[:, 1] * np.cos(a), bins=400)
        score = float((h.astype(float) ** 2).sum())
        if best is None or score > best:
            best, at = score, a
    c, s = np.cos(at), np.sin(at)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ r


def upright(v, t):
    """The turn that stands a can up: the flat of its underside, square to the ground."""
    a, b, c = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    n = np.cross(b - a, c - a)
    area = np.linalg.norm(n, axis=1)
    n[n[:, 1] > 0] *= -1
    low = (a[:, 1] + b[:, 1] + c[:, 1]) / 3 < v[:, 1].min() + 0.01
    flat = low & (area > 0) & (n[:, 1] < -0.98 * area)
    up = -n[flat].sum(0)
    up /= np.linalg.norm(up)
    x = np.cross(up, [0, 0, 1])
    x /= np.linalg.norm(x)
    return np.array([x, up, np.cross(x, up)])


def side_on(v, turn, thin_up=False):
    """Longest extent across, next longest up, the thinnest toward the viewer; a gun laid level, the rest turned."""
    order = np.argsort(-(v.max(0) - v.min(0)))
    r = np.zeros((3, 3))
    r[0, order[0]] = 1
    r[1, order[2 if thin_up else 1]] = 1
    r[2] = np.cross(r[0], r[1])
    if turn == 0:
        return level(v, r)
    a = np.radians(turn)
    return np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]]) @ r


def draw(v, t, rot, size=512, pad=0.03):
    """Coverage and shading, size x size: flat faces lit from the upper left, both sides."""
    p = v @ rot.T
    lo, hi = p[:, :2].min(0), p[:, :2].max(0)
    s = (1 - 2 * pad) * size / max(hi - lo)
    mid = (lo + hi) / 2
    x = (p[:, 0] - mid[0]) * s + size / 2
    y = size / 2 - (p[:, 1] - mid[1]) * s
    z = p[:, 2]
    depth = np.full((size, size), -1e9)
    shade = np.zeros((size, size))
    cover = np.zeros((size, size), bool)
    light = np.array([-0.4, 0.6, 0.7])
    light /= np.linalg.norm(light)
    for a, b, c in t:
        n = np.cross(p[b] - p[a], p[c] - p[a])
        ln = np.linalg.norm(n)
        if ln == 0:
            continue
        n = n / ln
        if n[2] < 0:
            n = -n
        lum = 0.35 + 0.65 * max(0.0, float(n @ light))
        tx, ty, tz = x[[a, b, c]], y[[a, b, c]], z[[a, b, c]]
        x0, x1 = int(max(0, np.floor(tx.min()))), int(min(size - 1, np.ceil(tx.max())))
        y0, y1 = int(max(0, np.floor(ty.min()))), int(min(size - 1, np.ceil(ty.max())))
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        den = (ty[1] - ty[2]) * (tx[0] - tx[2]) + (tx[2] - tx[1]) * (ty[0] - ty[2])
        if abs(den) < 1e-12:
            continue
        w0 = ((ty[1] - ty[2]) * (gx - tx[2]) + (tx[2] - tx[1]) * (gy - ty[2])) / den
        w1 = ((ty[2] - ty[0]) * (gx - tx[2]) + (tx[0] - tx[2]) * (gy - ty[2])) / den
        w2 = 1 - w0 - w1
        inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
        zz = w0 * tz[0] + w1 * tz[1] + w2 * tz[2]
        d = depth[y0:y1 + 1, x0:x1 + 1]
        nearer = inside & (zz > d)
        d[nearer] = zz[nearer]
        shade[y0:y1 + 1, x0:x1 + 1][nearer] = lum
        cover[y0:y1 + 1, x0:x1 + 1] |= inside
    return cover, shade


def icon(v, t, turn, thin_up=False, size=256, other_side=False):
    """White, its alpha the model: half for the darkest face, whole for the lightest."""
    big = size * 2
    rot = side_on(v, turn, thin_up)
    if other_side:
        rot = np.diag([-1.0, 1.0, -1.0]) @ rot
    return shaded(*draw(v, t, rot, big), size)


def shaded(cover, shade, size):
    a = np.zeros(cover.shape)
    if cover.any():
        lo, hi = shade[cover].min(), shade[cover].max()
        a[cover] = 0.5 + 0.5 * (shade[cover] - lo) / max(1e-6, hi - lo)
    alpha = Image.fromarray((a * 255).astype(np.uint8)).resize((size, size), Image.BOX)
    white = Image.new("L", (size, size), 255)
    return Image.merge("RGBA", (white, white, white, alpha))


def let_through(im, boxes=(), rounds=(), solid=(), left=0.22):
    """The icon seen through in places, that they show at the wheel's size: boxes (x0, y0, x1, y1) and rounds (x, y, r) of
    its width, but for the solid ones in them."""
    n = im.width * 4
    keep = Image.new("L", (n, n), 255)
    d = ImageDraw.Draw(keep)
    for fill, shapes in ((int(255 * left), boxes), (255, solid)):
        for x0, y0, x1, y1 in shapes:
            d.rectangle([x0 * n, y0 * n, x1 * n, y1 * n], fill=fill)
    for x, y, r0, r1 in rounds:  # a ring from r0 to r1
        for r, fill in ((r1, int(255 * left)), (r0, 255)):
            d.ellipse([(x - r) * n, (y - r) * n, (x + r) * n, (y + r) * n], fill=fill)
    im.putalpha(ImageChops.multiply(im.getchannel("A"), keep.resize(im.size, Image.LANCZOS)))
    return im


def mine(v, t, size=256):
    """The remote mine, turned as the hand holds it, with what its texture shows (the ring round its light, the grooves
    of its band) cut through, and the signal to it; laid out as draw_gadgets.py's."""
    import draw_gadgets as g
    v = v - (v.max(0) + v.min(0)) / 2
    for _ in range(3):  # the ball has twelve sides: each triangle in four, their middles as far out as their ends
        a, b, c = (v[t[:, k]] for k in range(3))
        mids = []
        for p, q in ((a, b), (b, c), (c, a)):
            m = p + q
            far = (np.linalg.norm(p, axis=1) + np.linalg.norm(q, axis=1)) / 2
            mids.append(m * (far / np.maximum(1e-9, np.linalg.norm(m, axis=1)))[:, None])
        ab, bc, ca = mids
        v = np.stack([a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca], 1).reshape(-1, 3)
        t = np.arange(len(v)).reshape(-1, 3)
    up = np.array(g.MINE_LIGHT) / np.linalg.norm(g.MINE_LIGHT)  # the model's light is at its top
    x = np.cross(up, [0, 0, 1])
    x /= np.linalg.norm(x)
    big = size * 4
    ball = shaded(*draw(v, t, np.array([x, up, np.cross(x, up)]).T, big, 0), big)
    n = round(2 * g.MINE_R * big / 512)
    out = Image.new("L", (big, big), 0)
    out.paste(ball.getchannel("A").resize((n, n), Image.LANCZOS),
              tuple(round((c - g.MINE_R) * big / 512) for c in g.MINE_AT))
    out = out.point(lambda a: a and min(255, round(a * 0.7 + 78)))  # its far side no darker than the grenades' are
    out = ImageChops.multiply(out, g.mine_marks(big).point(lambda a: 255 - a))
    out = ImageChops.lighter(out, g.mine_light(big))  # lit
    signal, pen = g.canvas()
    g.mine_signal(pen)
    out = ImageChops.lighter(out, signal.resize(out.size, Image.LANCZOS)).resize((size, size), Image.LANCZOS)
    white = Image.new("L", (size, size), 255)
    return Image.merge("RGBA", (white, white, white, out))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"))
    ap.add_argument("--pc-guns", default=os.path.join(REPO, "resources", "xray"),
                    help="where the PC version's guns are (p90.pcg and so on)")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "wheel_icons.bin"))
    ap.add_argument("--sheet", help="also save a contact sheet of the icons here")
    args = ap.parse_args()
    found = find_models(args.assets)
    drawn = os.path.join(CACHE, "png")
    os.makedirs(drawn, exist_ok=True)
    for old in os.listdir(drawn):
        os.remove(os.path.join(drawn, old))
    for name, (anchor, nv, count, skip, turn) in MODELS.items():
        if name not in found:
            continue
        path, offset = found[name][:2]
        v, t = model(path, offset, count, skip, PLACES.get(name, {}))
        if name == "Mine":
            mine(v, t).save(os.path.join(drawn, "Mine.png"))
            print("drew Mine")
            continue
        if name in UPRIGHT:
            v = v @ upright(v, t).T
        im = icon(v, t, turn, name in THIN_UP, other_side=name in OTHER_SIDE)
        if name in BOLD:
            im.putalpha(im.getchannel("A").filter(ImageFilter.MaxFilter(5)))
        if name == "Tripbomb":
            let_through(im, rounds=[(0.4974, 0.5, 0.0977, 0.1328)])  # round its eye
        im.save(os.path.join(drawn, name + ".png"))
        print("drew", name)
    if "Glock" in found:  # drawn again with what src/game/glock.cpp gives it
        sys.path.insert(0, os.path.join(REPO, "tools", "dossier"))
        import glock
        v, t = model(*found["Glock"][:2], 1, ())
        icon(*glock.given(v, t), 0).save(os.path.join(drawn, "Glock.png"))
        print("drew the Glock's own look")
    # the charge is a model of our own: its face to the viewer
    with np.load(os.path.join(REPO, "tools", "gadgets", "weapons", "timed_charge.npz")) as m:
        p = m["P"].reshape(-1, 3) @ np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]]).T
    # its keypad and screen larger and further apart than they are, or at the wheel's size they run together
    charge = shaded(*draw(p, np.arange(len(p)).reshape(-1, 3), np.eye(3)), 256)
    key, gap = 0.083, 0.03
    side = 3 * key + 4 * gap
    x, y, top, foot = (1 - side) / 2, 0.405, 0.235, 0.34  # the keypad's corner; the screen's rows
    face = Image.new("RGBA", charge.size, (255, 255, 255, 0))
    ImageDraw.Draw(face).rectangle([v * charge.width for v in (x, top, x + side, y + side)], fill=(255, 255, 255, 236))
    charge.paste(face, (0, 0), face.getchannel("A").point(lambda a: 255 if a else 0))
    keys = [(x + gap + c * (key + gap), y + gap + r * (key + gap)) for r in range(3) for c in range(3)]
    let_through(charge, boxes=[(x, y, x + side, y + side), (x, top, x + side, foot)],
                solid=[(a, b, a + key, b + key) for a, b in keys]).save(os.path.join(drawn, "Explosive.png"))
    print("drew Explosive")
    for name, (file, parts) in PC_GUNS.items():
        path = os.path.join(args.pc_guns, file)
        if os.path.exists(path):
            icon(*pc_gun(path, parts), 0, other_side=parts is not None).save(os.path.join(drawn, name + ".png"))
            print("drew", name)
    import make_icons
    masks = make_icons.masks(drawn)
    make_icons.write_file(args.out, masks)
    if args.sheet:
        make_icons.write_sheet(args.sheet, masks)


if __name__ == "__main__":
    main()
