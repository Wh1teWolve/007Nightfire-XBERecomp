"""RetroWars' guns as the game reads them: xray\\rw_<name>.pcg for src/game/pc_guns.cpp, and their sounds.

The first-person models are the ones weapon_repair/repair_weapons.py makes, which has the sides RetroWars leaves out.
They keep RetroWars' own animations. The arms are the player's character's, put on RetroWars' hand bones by the game."""
import base64
import copy
from dataclasses import dataclass, field
import json
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import game_icons
from make_xray import levels
from retro_fighters import ARMS, Donor, arm_moves, bone_names
from retro_gun_sounds import build_sounds
from retro_mesh import Archive
import xboxmap

REPAIR = Path(__file__).resolve().parent / "weapon_repair" / "repair_weapons.py"
# RetroWars' x is to the right, y ahead and z up; the game's x is to the left, y up and z ahead
AXES = np.array([[-1., 0., 0.], [0., 0., 1.], [0., 1., 0.]])
ROLES = "idle", "walk", "walk", "fire", "reload", "reload", "draw", "holster", "start", "end", "idle"
CLIPS = {"idle": "a01", "walk": "b02", "fire": "c01", "reload": "c02", "draw": "d01", "holster": "d01"}
CREASE = np.cos(np.radians(50))
STRAY = {"m249_body": (218, 219, 220, 221)}  # triangles of a mesh that hang in the air once its lid is open


# where the console's guns have the grip, from the point others' hands and the ground hold them by: up and ahead, metres
RIFLE, SMG, PISTOL = (-.06, -.234), (-.06, 0.), (-.03, -.08)
SNIPER, SHOTGUN, LAUNCHER = (-.055, -.33), (-.05, -.41), (-.15, .09)
TWO_HANDED = (-.014, .004, .004), (0, -.004, .002)
MIDDLE = None  # the console's grenades are held by it


@dataclass
class Gun:
    group: str    # RetroWars' name for it
    clips: str    # what its animations' names start with
    length: float  # metres, in others' hands
    grip: tuple = RIFLE  # of the kind of gun src/game/pc_guns.cpp has it lent from
    shells: bool = False  # loaded one by one, then c03
    unit: float = .0050  # metres in RetroWars' first-person unit, as wide as it is held from the eyes
    ahead: float = 0  # metres further from the eyes than RetroWars has it
    reload: float = 2.667  # seconds, as src/game/pc_guns.cpp has it
    other: dict = field(default_factory=dict)  # clips of another name
    hidden: tuple = ()  # parts that others' has not: what a hand holds for a moment
    hands: tuple = (.42, 1.2, 1.2)  # the game's at one size (whole_hands): of their real size, and so much thicker, left and right
    nudge: tuple = ((-.008, .002, 0), (0, 0, 0))  # those hands, left and right: so far left, up and ahead at rest
    thrown: str = ""  # a grenade: the mesh that goes with the K400's pins, or its own body
    fits: "Fits | None" = None  # held and moved as the game's own gun, whose parts its own stand in for
    knife: bool = False  # the knife of the matches, our own model in place of RetroWars's
    curls: tuple = ()  # clips where the left fingers bend as the game's own do (own_curls), only as far as RetroWars's
    left: "tuple | None" = None  # the left hand holds the gun as in another's clips: their name, the middle of what it
    # holds there and of what it holds here, left, up and ahead at rest, and degrees its arm turns about that to the right
    trigger: tuple = ()  # degrees the right forefinger's joints bend besides, from its root
    still: tuple = ()  # parts that stay on the body as they are at rest: RetroWars shakes them as it fires


@dataclass
class Fits:
    """How a gun goes on the game's, whose arms and animations stay. The game's snipers have the bolt on the left, for the
    left hand, so this one is mirrored."""
    middle: float  # of the gun, held as RetroWars has it: to the left, metres
    at: tuple      # a point of it, up and ahead
    to: tuple      # where that is on the game's
    size: float
    case: dict = field(default_factory=dict)  # what of it moves: "Magazine", "Bolt" and the "Cap" behind it, by the names their meshes start with
    bolt: tuple = (0, 0)  # and the bolt so far up and ahead of its own place, for its axis and the hand that takes it


GUNS = {
    "ak47": Gun("DC_AK47", "ak", .96, still=("AK_ac", "AK_reload")),  # the sling's loop, and the bolt: out of the back, with no right side (his ask)
    "m4a1": Gun("DC_M4A1", "m4", .92),
    "g36c": Gun("DD_G36C", "G36", .80, ahead=.05),
    "mp5": Gun("DF_MP5", "HKmp5", .72, grip=SMG),
    "mp7": Gun("DF_MP7A1", "mp7", .50, grip=SMG, ahead=.05),
    "tmp9": Gun("DF_TMP9", "TMP9", .46, grip=SMG, ahead=.05),
    "winchester": Gun("DI_WINCHESTER_1300", "winch", 1.05, grip=SHOTGUN, hidden=("SG_winch_shell",), shells=True, reload=.5),
    "colt": Gun("DB_COLT", "gbrt", .27, grip=PISTOL, nudge=TWO_HANDED),
    "m249": Gun("DH_M249", "m249", 1.12, reload=3.333),
    "aug": Gun("DG_AUG", "aug", .87, curls=("reload",)),
    "l85a1": Gun("DC_L85A1", "L85a1", .86, ahead=.05),
    "tar21": Gun("DC_TAR_21", "famas", .79, other={"reload": "tar21_all_c02"}),
    "dragunov": Gun("DG_DRAGUNOV_SVD", "SVD", 1.30, grip=SNIPER),
    "aw50f": Gun("DG_AW50F", "AW50f", 1.42, grip=SNIPER, ahead=.07),
    "rpg7": Gun("DJ_RPG_7", "rpg", 1.10, grip=LAUNCHER, reload=3.333,
                # RetroWars's left hand is open beside the rear grip: closed round it, as round the AUG's front one
                left=("aug", (-.084, -.12, .336), (-.133, -.128, .239), 55), trigger=(0, 25, 25)),
    "xm8": Gun("DC_XM8", "xm8", .84),
}

# In place of the game's own, in the order of the looks in src/game/pc_guns.cpp. A grenade is as long as the game's, which
# draws it smaller than its file.
GRENADE = dict(clips="gra", grip=MIDDLE, hidden=("Gra_pin01", "Gra_pin02"))
LOOKS = {
    "deagle": Gun("DB_DESERT_EG", "gder", .28, grip=PISTOL, nudge=TWO_HANDED),
    "famas": Gun("DC_FAMAS", "famas", .78),
    "p90": Gun("DF_P90", "P90", .54, grip=SMG),
    "aiaw": Gun("DG_AI_AW", "AWM", 1.18, grip=SNIPER, ahead=.07,
                # its barrel and its trigger where the tactical sniper rifle has them
                fits=Fits(-.0921, (-.0565, .158), (.0713, -.46), 2.25, {"Magazine": "AWM_mag", "Bolt": "AWM_reload01", "Cap": "AWM_reload02"}, (0, .03))),
    "k400": Gun("DM_K400_GRENADE", length=.23, thrown="Gra_Body", **GRENADE),
    "smoke": Gun("DM_K400_GRENADE", length=.25, thrown="smoke_gra", **GRENADE),
    "flash": Gun("DM_K400_GRENADE", length=.25, thrown="flash_gra", **GRENADE),
    # the M7's hold, idles, draw and three slashes, with the matches' own knife in the hand (src/game/knife.cpp)
    "knife": Gun("DA_M7", "knife", .31, grip=PISTOL, knife=True),
}
# the knife's: its own model, what RetroWars's is on its bone, and the M7's other clips. Its second and third slashes go
# where a gun has its reloads, its idle's flourish where the minigun has its spin up (src/game/pc_guns.cpp)
# in the source tree, and beside the game in a release, which is without third_party
KNIFE_PLACES = [Path(__file__).resolve().parents[2] / place / "knife.pcg" for place in ("third_party/m9_knife", "models")]
KNIFE = next((path for path in KNIFE_PLACES if path.is_file()), KNIFE_PLACES[0])
KNIFE_CLIPS = {"reload": "c02", "start": "a02", "end": "c03"}
CURL_EASE = 6  # frames over which the fingers go from holding the gun to their own bends
KNIFE_DRAW = 1.5  # times as fast as its file has it, as RetroWars plays it
# The console's fists as the matches' fists figure holds them, each finger bone from its hand's, as the game's arms have
# their bones (taken from the game's own pose in a match, src/game/knife.cpp's hold): rows of a 3x4 matrix
FIST = {
    4: (0.7159, -0.0593, -0.6957, 0.0176, 0.0155, 0.9975, -0.0691, 0.0188, 0.6981, 0.0387, 0.7150, 0.1902),
    5: (-0.5076, -0.0593, -0.8595, -0.0287, -0.0635, 0.9975, -0.0313, 0.0126, 0.8592, 0.0386, -0.5101, 0.2318),
    6: (-0.9924, -0.0229, -0.1209, -0.0774, -0.0324, 0.9965, 0.0768, 0.0101, 0.1187, 0.0801, -0.9897, 0.2023),
    7: (0.6583, 0.1513, -0.7374, 0.0106, -0.1260, 0.9879, 0.0901, -0.0256, 0.7422, 0.0336, 0.6694, 0.1859),
    8: (-0.5651, 0.0902, -0.8201, -0.0386, -0.1054, 0.9780, 0.1802, -0.0287, 0.8182, 0.1883, -0.5432, 0.2198),
    9: (-0.9920, -0.0299, -0.1228, -0.0754, -0.0549, 0.9771, 0.2057, -0.0263, 0.1139, 0.2108, -0.9709, 0.1967),
    10: (0.6061, 0.3613, -0.7086, 0.0012, -0.2066, 0.9318, 0.2984, -0.0699, 0.7681, -0.0345, 0.6394, 0.1683),
    11: (-0.4247, 0.3619, -0.8299, -0.0344, -0.0513, 0.9055, 0.4212, -0.0674, 0.9039, 0.2214, -0.3660, 0.2001),
    12: (-0.9457, 0.1583, -0.2839, -0.0685, 0.0602, 0.9436, 0.3255, -0.0613, 0.3194, 0.2908, -0.9019, 0.1865),
    13: (0.7563, -0.2888, -0.5871, 0.0157, 0.2003, 0.9564, -0.2124, 0.0662, 0.6228, 0.0431, 0.7812, 0.1929),
    14: (-0.6236, -0.1786, -0.7611, -0.0210, 0.0207, 0.9694, -0.2445, 0.0649, 0.7815, -0.1682, -0.6008, 0.2312),
    15: (-0.9691, -0.0927, -0.2286, -0.0590, -0.0500, 0.9813, -0.1860, 0.0602, 0.2416, -0.1688, -0.9556, 0.2044),
    16: (0.7748, -0.6233, 0.1058, -0.0000, 0.6253, 0.7802, 0.0163, 0.0658, -0.0927, 0.0535, 0.9943, 0.0694),
    17: (0.5431, -0.8374, 0.0615, -0.0296, 0.8382, 0.5450, 0.0184, 0.1045, -0.0489, 0.0416, 0.9979, 0.1045),
    18: (0.3169, -0.8737, 0.3692, -0.0661, 0.8999, 0.1541, -0.4079, 0.1153, 0.2995, 0.4615, 0.8351, 0.1482),
    22: (0.1166, 0.0104, 0.9931, -0.0176, 0.0624, 0.9979, -0.0178, 0.0189, -0.9912, 0.0640, 0.1158, 0.1902),
    23: (-0.8929, 0.0104, 0.4501, 0.0449, 0.0381, 0.9979, 0.0525, 0.0161, -0.4486, 0.0640, -0.8914, 0.1931),
    24: (-0.3757, 0.0223, -0.9265, 0.0701, -0.0468, 0.9980, 0.0430, 0.0184, 0.9256, 0.0595, -0.3739, 0.1420),
    25: (0.0677, -0.0462, 0.9966, -0.0106, 0.1437, 0.9890, 0.0361, -0.0256, -0.9873, 0.1408, 0.0736, 0.1859),
    26: (-0.9360, 0.1229, 0.3297, 0.0487, 0.1884, 0.9664, 0.1747, -0.0323, -0.2972, 0.2257, -0.9278, 0.1818),
    27: (-0.5814, 0.2515, -0.7738, 0.0636, 0.1006, 0.9660, 0.2383, -0.0306, 0.8074, 0.0607, -0.5869, 0.1410),
    28: (-0.0831, -0.2833, 0.9554, -0.0012, 0.1789, 0.9389, 0.2940, -0.0699, -0.9804, 0.1953, -0.0273, 0.1683),
    29: (-0.7981, -0.1483, 0.5840, 0.0466, 0.0751, 0.9372, 0.3406, -0.0682, -0.5978, 0.3156, -0.7369, 0.1669),
    30: (-0.5606, 0.1977, -0.8042, 0.0704, 0.0494, 0.9773, 0.2058, -0.0657, 0.8266, 0.0756, -0.5576, 0.1384),
    31: (0.1368, 0.2964, 0.9452, -0.0157, -0.0416, 0.9551, -0.2935, 0.0662, -0.9897, 0.0008, 0.1429, 0.1929),
    32: (-0.9040, 0.2009, 0.3773, 0.0371, 0.1141, 0.9641, -0.2398, 0.0613, -0.4119, -0.1737, -0.8945, 0.1956),
    33: (-0.3702, -0.0376, -0.9282, 0.0580, 0.0580, 0.9963, -0.0635, 0.0571, 0.9272, -0.0773, -0.3666, 0.1540),
    34: (0.8943, 0.3785, -0.2386, -0.0000, -0.3686, 0.9256, 0.0865, 0.0658, 0.2536, 0.0106, 0.9673, 0.0694),
    35: (0.3706, 0.5668, -0.7357, 0.0156, -0.9263, 0.2836, -0.2482, 0.1006, 0.0680, 0.7735, 0.6302, 0.1157),
    36: (0.4540, 0.3399, -0.8237, 0.0017, -0.7097, -0.4210, -0.5649, 0.0749, -0.5388, 0.8410, 0.0501, 0.1658),
}
LEVER_END = 12  # percent of the lever's corners, lowest, raised to the next: its point gone
LEVER_HUG = .35  # of how far the smoke's and the flash's lever stands off the can
KNIFE_DOWN = 2.4  # times as far down as RetroWars's hand goes in the downward slash: past the bottom of the view
KNIFE_POKE = 1.8  # times as far as RetroWars's hand goes in the poke
KNIFE_LEFT_AWAY = .05, -.05, -.02  # metres left, up and ahead the free left hand goes at the height of a slash
KNIFE_POKE_TO = .11, -.10  # metres left and up at its furthest: RetroWars's goes to the top right, ours to the middle
KNIFE_GRIP_ALONG = 0  # metres the knife moves along its handle besides
KNIFE_WIPE = 2, 36  # frames of the flourish its left hand is under the blade, wiping it
KNIFE_WRIST = 30  # degrees the left wrist bends at most in the flourish: the game's folds past that (his ask)
KNIFE_WIPE_UP = .03  # metres the left hand goes up then, onto the blade: our fist is lower than RetroWars's flat hand (his ask)
KNIFE_SIZE = 1.1  # times as long as the M7 (his ask: 10% bigger)
KNIFE_UP = .015   # metres further towards its tip than the M7's guard
KNIFE_GUARD = .079  # where ours has its guard, along its blade (third_party/m9_knife), metres
MAGAZINE = -.034, .308  # of the game's sniper rifle, up and ahead of its case
HANDGUNS = {name for name, gun in (GUNS | LOOKS).items() if gun.grip == PISTOL or gun.thrown}  # small in the dossier
HAND = .45  # of its real size, a hand with a grenade: as long as RetroWars' fingers
THICK = 1.25, 1.33  # so much thicker, left and right: the game's are thin beside RetroWars', most from the thumb's side
ARM_BACK, LET_GO = 18, 23  # frames of the throw
LEAVES, RETURNS = (0, 7), (77, 94)  # frames of a reload the left hand lets go, and takes hold again
AWAY = .05, -.30, -.05  # metres left, up and ahead it goes then
BREATH = 2.667  # seconds; some guns have a tenth of it, which RetroWars plays as slowly as the others


def animation(archive, clip):
    """Every bone's matrix by frame, from its place at rest, and the frames a second."""
    duration, world = archive.motion(clip)
    return world.transpose(1, 0, 2, 3).astype(float), (world.shape[1] - 1) / duration


def slide(world, duration, moves, part, names):
    """A reload whose magazine has no bone of its own: it goes with the left hand, which closes round it.

    moves: as reload_slide in repair_weapons.py makes it. Returns the magazine's matrices."""
    count, right = len(world), names["bip01_r_hand"]
    keys = np.array(moves["keys"])
    times = np.linspace(0, duration, count)
    held = world[:, part].copy()
    delta = np.stack([np.interp(times, keys[:, 0], keys[:, i], 0, 0) for i in (1, 2, 3)], 1)
    shift = np.tile(np.eye(4), (count, 1, 1))
    shift[:, :3, 3] = delta
    held = held @ shift
    near = np.clip(np.minimum(times - keys[0, 0], keys[-1, 0] - times) / moves["blend"] + 1, 0, 1)
    near = (near * near * (3 - 2 * near))[:, None, None]
    for bone, grip in moves["grip"].items():
        matrix = np.vstack([np.reshape(grip, (3, 4)), [0, 0, 0, 1]])
        world[:, int(bone)] = world[:, int(bone)] * (1 - near) + world[:, right] @ shift @ matrix * near
    return held


def smooth(points, tris):
    """A normal for each corner of each triangle: soft over the round parts, hard at the edges."""
    places = np.unique(points.round(2), axis=0, return_inverse=True)[1].ravel()
    corners = points[tris]
    away = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    facing = away / np.maximum(np.linalg.norm(away, axis=1, keepdims=True), 1e-9)
    at = [[] for _ in range(places.max() + 1)]
    for t, tri in enumerate(places[tris]):
        for p in tri:
            at[p].append(t)
    out = np.zeros((len(tris), 3, 3))
    for t, tri in enumerate(places[tris]):
        for k, p in enumerate(tri):
            near = np.array(at[p])
            near = near[facing[near] @ facing[t] > CREASE]
            out[t, k] = away[near].sum(0) if len(near) else facing[t]
    return out / np.maximum(np.linalg.norm(out, axis=2, keepdims=True), 1e-9)


class Part:
    """Corners of triangles, three each, of one picture, on one bone."""

    def __init__(self, name, points, tris, uvs, picture, bone, normals=None):
        self.name = name
        self.points = points[tris].astype(float)
        self.normals = smooth(points.astype(float), tris) if normals is None else normals[tris].astype(float)
        self.uvs, self.picture, self.bone = uvs.astype(float), picture, bone

    def inside(self):
        """The same seen from behind."""
        other = copy.copy(self)
        other.points, other.normals, other.uvs = self.points[:, ::-1], -self.normals[:, ::-1], self.uvs[:, ::-1]
        return other


def halve(part):
    """Each triangle as four, corners, normals and uvs halfway along its sides."""
    def split(a):
        m = [(a[:, i] + a[:, (i + 1) % 3]) / 2 for i in range(3)]
        return np.concatenate([np.stack(t, 1) for t in ((a[:, 0], m[0], m[2]), (m[0], a[:, 1], m[1]), (m[2], m[1], a[:, 2]), (m[0], m[1], m[2]))])
    part.points, part.normals, part.uvs = split(part.points), split(part.normals), split(part.uvs)


def round_block(parts, bolt, around, times=3, longer=.17, thinner=.8):
    """What is behind a bolt, a block on the AI AW, made a pipe that goes on from the bolt as a real one does: cut finer,
    then its outline across pushed onto a circle about the bolt's line, thinner than the bolt. Around: parts with
    plates across the block, such as the receiver's back, shaped with it. Returns those pieces."""
    points = np.concatenate([p.points.reshape(-1, 3) for p in parts])
    low, high = points.min(0), points.max(0)
    middle, half = (low[:2] + high[:2]) / 2, (high[:2] - low[:2]) / 2
    body = np.concatenate([p.points.reshape(-1, 3) for p in bolt])
    body = body[(np.abs(body[:, 0]) < half[0]) & (body[:, 1] > low[1] - .01)]  # its round body, not its handle
    line, radius = (body[:, :2].min(0) + body[:, :2].max(0)) / 2, (body[:, :2].max(0) - body[:, :2].min(0)).mean() / 2 + .002
    pipe = radius * thinner

    # its outline across, bevelled corners and all, which goes onto the circle
    flat = points[:, :2] - middle
    hull = []
    for q in sorted(map(tuple, flat.round(6))) + sorted(map(tuple, flat.round(6)), reverse=True):
        while len(hull) >= 2 and np.cross(np.subtract(hull[-1], hull[-2]), np.subtract(q, hull[-2])) <= 0:
            hull.pop()
        hull.append(q)
    hull = np.array(hull[:-1])
    edges = np.stack([hull, np.roll(hull, -1, 0)], 1)

    def outline(way):
        """How far the outline is from the middle, each way."""
        a, b = edges[:, 0], edges[:, 1]
        d = b - a
        den = way[..., None, 0] * d[:, 1] - way[..., None, 1] * d[:, 0]
        t = (a[:, 0] * d[:, 1] - a[:, 1] * d[:, 0]) / np.where(np.abs(den) > 1e-12, den, np.nan)
        u = (a[:, 0] * way[..., None, 1] - a[:, 1] * way[..., None, 0]) / np.where(np.abs(den) > 1e-12, den, np.nan)
        t = np.where((t > 0) & (u >= -1e-6) & (u <= 1 + 1e-6), t, np.inf)
        return t.min(-1, keepdims=True)

    def shape(p, radius):
        for _ in range(times):
            halve(p)
        flat = p.points[..., :2] - middle
        length = np.linalg.norm(flat, axis=-1, keepdims=True)
        out = flat / np.maximum(length, 1e-9)
        p.points[..., :2] = line + out * length / outline(out) * radius
        side = np.abs(p.normals[..., 2]) < .7  # the ends keep theirs
        out = np.concatenate([out, np.zeros_like(out[..., :1])], -1)
        p.normals[side] = (out * np.sign((p.normals * out).sum(-1, keepdims=True) + 1e-9))[side]

    for p in bolt:  # the bolt's own round body as thin as the pipe, or its underside showed below it
        flat = p.points[..., :2] - line
        body = np.linalg.norm(flat, axis=-1, keepdims=True) < radius * 1.15
        p.points[..., :2] = np.where(body, line + flat * thinner, p.points[..., :2])
    for p in parts:
        shape(p, pipe)
        # as long again as the bolt slides, ahead into the case, or pulled back it left the case empty behind it
        front = p.points[..., 2] > (low[2] + high[2]) / 2
        p.points[..., 2] += np.where(front, longer, 0)
    pieces = []
    for p in around:
        # small loose bits of the case by the block, a stop and a catch, which stood off the pipe in bits
        corners = p.points.round(4).reshape(-1, 3)
        _, at = np.unique(corners, axis=0, return_inverse=True)
        at = at.reshape(-1, 3)
        whose = np.arange(at.max() + 1)

        def root(k):
            while whose[k] != k:
                whose[k] = whose[whose[k]]
                k = whose[k]
            return k
        for a, b, c in at:
            whose[root(b)] = root(a)
            whose[root(c)] = root(a)
        group = np.array([root(a) for a in at[:, 0]])
        loose = np.zeros(len(at), bool)
        for g in np.unique(group):
            q = p.points[group == g].reshape(-1, 3)
            size, place = q.max(0) - q.min(0), (q.max(0) + q.min(0)) / 2
            if (size.max() < .03 and low[2] - .02 < place[2] < high[2] + .02
                    and (np.abs((place[:2] - middle) / half) < 2).all()):
                loose |= group == g
        p.points, p.normals, p.uvs = p.points[~loose], p.normals[~loose], p.uvs[~loose]
        q = (p.points - (*middle, 0)) / (*half, 1)
        about = ((np.abs(q[..., 0]) < 1.25) & (np.abs(q[..., 1]) < 1.25)
                 & (p.points[..., 2] > low[2]) & (p.points[..., 2] < high[2])).all(1)
        about &= (np.abs(p.normals[..., 2]) > .9).all(1)  # only the plates across it, which stay flat
        if about.any():
            piece = copy.copy(p)
            piece.points, piece.normals, piece.uvs = p.points[about], p.normals[about], p.uvs[about]
            p.points, p.normals, p.uvs = p.points[~about], p.normals[~about], p.uvs[~about]
            shape(piece, pipe)
            pieces.append(piece)
    return pieces

def record(parts, root):
    """A mesh as the game draws its own, one group for each picture, with the vertices' bones."""
    pictures = list(dict.fromkeys(p.picture for p in parts))
    vertices, bones, strips, first = [], [], [], 0
    for picture in pictures:
        own = [p for p in parts if p.picture == picture]
        table = np.concatenate([np.concatenate([p.points, p.normals, p.uvs, np.full((*p.uvs.shape[:2], 1), p.bone)], 2).reshape(-1, 9)
                                for p in own])
        table, at = np.unique(table.round(5), axis=0, return_inverse=True)
        tris = at.reshape(-1, 3)
        tris = tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]
        # the game has normals point into the mesh, and an even triangle of a strip face along them
        strips.append(np.asarray(xboxmap.strip([(int(a), int(c), int(b)) for a, b, c in tris])) + first)
        vertices.append(table[:, :8])
        bones.append(table[:, 8].astype(int))
        first += len(table)
    table, bones = np.concatenate(vertices), np.concatenate(bones)
    if len(table) > 0xFFFF:
        raise ValueError("a RetroWars gun has too many vertices")
    raw = np.zeros((len(table), 7), "<u4")
    raw[:, :3] = table[:, :3].astype("<f4").view("<u4")
    raw[:, 3], raw[:, 4] = xboxmap.pack_normals(-table[:, 3:6]), 0xFFFFFFFF
    raw[:, 5:] = table[:, 6:8].astype("<f4").view("<u4")
    indices = np.concatenate(strips).astype("<u2")
    mesh = struct.pack("<8I", 0x0645584B, 0, len(raw), len(indices), len(strips), 0, 0, 0).ljust(0x60, b"\0")
    mesh += raw.tobytes() + b"\0" + indices.tobytes() + b"\0" * 3
    for i, s in enumerate(strips):
        mesh += struct.pack("<HHII", 0, 0xFFFF, len(s) - 2, 0x1E0 if i else 0x007B01E0)
    out = struct.pack("<I", len(mesh)) + mesh + struct.pack("<I", len(pictures))
    for picture in pictures:
        image = picture_of(root / picture)
        data = levels(image)
        out += struct.pack("<3I", *image.size, len(data)) + data
    return out, table, bones, len(pictures)


# The AI AW's stock in its pictures (of 1 by 1): what is painted, then what of that is metal
STOCKS = {
    "awm_2.dds": ([[(0, 0), (1, 0), (1, .47), (.84, .47), (.75, .612), (.655, .612), (.635, .457), (.535, .457), (.52, .392),
                    (.4, .392), (.31, .346), (0, .346)], [(.408, .72), (.65, .72), (.65, .776), (.408, .776)],
                   [(.494, .78), (.692, .78), (.692, .876), (.494, .876)]],
                  [[(.422, 0), (.525, 0), (.525, .163), (.422, .163)], [(.545, .345), (.61, .345), (.61, .437), (.545, .437)],
                   [(.691, .339), (.757, .339), (.757, .469), (.691, .469)]]),  # the last the bolt's knob
    "awm_3_padded.png": ([[(.098, 0), (.446, 0), (.446, .037), (.098, .037)]], []),
}
STOCK_GREEN = 42, 56, 36  # the stock of the game's tactical sniper rifle, which this gun can stand in for
STOCK_LIGHT = 31.4        # the grey the picture's stock mostly has
STOCK_SHARE = .3          # of the green over RetroWars' own olive grey (his pick)
STOCK_BRIGHT = 1.3        # and that lighter, as bright as he wants it without more colour
STOCK_CALM = .7           # how much of the old compression's speckle on the stock is smoothed away


def with_green_stock(image, stock):
    """The stock a little toward the green of the game's own rifle, with the picture's light, wear and edges; its metal as it is."""
    scale = 4
    mask = Image.new("L", (image.width * scale, image.height * scale))
    draw = ImageDraw.Draw(mask)
    for places, fill in zip(stock, (255, 0)):
        for place in places:
            draw.polygon([(x * mask.width, y * mask.height) for x, y in place], fill=fill)
    mask = np.asarray(mask.resize(image.size, Image.Resampling.BOX)).astype(float)[..., None] / 255
    x = np.asarray(image).astype(float)
    light = (x @ [.3, .59, .11])[..., None] / STOCK_LIGHT
    green = np.array(STOCK_GREEN) * light ** .8
    worn = np.clip(light / 2 - 1.1, 0, 1) * .45  # the scratched edges stay pale
    green += (green.mean(2, keepdims=True) * 1.15 - green) * worn
    stock = Image.fromarray(((x + (green - x) * STOCK_SHARE) * STOCK_BRIGHT).clip(0, 255).astype("u1")).convert("YCbCr")
    light, blue, red = stock.split()  # its colour smoothed, its light a little: brightened, the speckle would show
    light = Image.blend(light, light.filter(ImageFilter.MedianFilter(3)), STOCK_CALM)
    stock = Image.merge("YCbCr", (light, blue.filter(ImageFilter.GaussianBlur(2)), red.filter(ImageFilter.GaussianBlur(2))))
    stock = np.asarray(stock.convert("RGB")).astype(float)
    return Image.fromarray((x + (stock - x) * mask).clip(0, 255).astype("u1"))


def picture_of(path):
    with Image.open(path) as source:
        image = source.convert("RGB")
    if stock := STOCKS.get(path.name.lower()):
        image = with_green_stock(image, stock)
    image.thumbnail((1024, 1024), Image.Resampling.LANCZOS)
    size = tuple(max(4, 1 << (n - 1).bit_length()) for n in image.size)
    return image if size == image.size else image.resize(size, Image.Resampling.LANCZOS)


def knife_model(path):
    """Our knife (tools/knife/make_knife.py): corners, triangles, uvs, normals out of it, and its picture. Its own space:
    the blade along +z, its edge down (-y), metres."""
    import io
    data = path.read_bytes()
    if data[:4] != b"KNF1":
        raise ValueError(f"{path} is not the knife")
    size = struct.unpack_from("<I", data, 4)[0]
    mesh = data[8:8 + size]
    count, indices = struct.unpack_from("<2I", mesh, 8)
    raw = np.frombuffer(mesh, "<u4", count * 7, 0x60).reshape(count, 7)
    points, uvs = raw[:, :3].view("<f4").astype(float), raw[:, 5:7].view("<f4").astype(float)

    def signed(x, bits):
        x = x.astype(np.int64)
        return np.where(x >= 1 << (bits - 1), x - (1 << bits), x) / ((1 << (bits - 1)) - 1)

    n = raw[:, 3]
    normals = -np.c_[signed(n & 2047, 11), signed(n >> 11 & 2047, 11), signed(n >> 22 & 1023, 10)]  # the game's point in
    strip = np.frombuffer(mesh, "<u2", indices, 0x60 + count * 28 + 1).astype(int)
    tris = [strip[i:i + 3] if i % 2 == 0 else strip[[i, i + 2, i + 1]] for i in range(len(strip) - 2) if len(set(strip[i:i + 3])) == 3]
    at = 8 + size + 4
    width, height = struct.unpack_from("<2I", data, at)
    dds = struct.pack("<4s7I44x2I4s20x5I", b"DDS ", 124, 0x81007, height, width, width * height // 2, 0, 1, 32, 4, b"DXT1",
                      0x1000, 0, 0, 0, 0)
    picture = Image.open(io.BytesIO(dds + data[at + 12:at + 12 + width * height // 2])).convert("RGB")
    return points, np.array(tris), uvs, normals, picture


def knife_parts(first, folder):
    """Our knife where RetroWars's M7 is, on its bone: as long, the tip, the edge and the guard's ring the same ways."""
    own = first.meshes["knife_1st"]
    bone = next(i for i, n in enumerate(first.names) if n.lower() == own.parent.lower())
    theirs = own.xyz.astype(float)
    middle = theirs.mean(0)
    axes = np.linalg.svd(theirs - middle)[2]  # length, width, thickness
    if np.linalg.det(axes) < 0:
        axes[2] = -axes[2]
    q = (theirs - middle) @ axes.T
    if np.ptp(q[q[:, 0] > np.median(q[:, 0]), 2]) < np.ptp(q[q[:, 0] < np.median(q[:, 0]), 2]):
        axes[:2] = -axes[:2]  # the thin half, the blade, towards -length
        q = (theirs - middle) @ axes.T
    points, tris, uvs, normals, picture = knife_model(KNIFE)

    def ends(length, width):  # the tip's quarter: which side of the middle line the blade's body is (the edge's side)
        tip = length < np.percentile(length, 25)
        return np.median(width[tip]), width[tip].max() - np.median(width[tip]) > np.median(width[tip]) - width[tip].min()

    line, up = ends(q[:, 0], q[:, 1])
    own_line, own_up = ends(-points[:, 2], points[:, 1])
    flip = 1 if up == own_up else -1
    # ours: x across, y the width, z the blade: to length -z, width flip y, thickness as the turn needs
    turn = np.array([[0, 0, -1], [0, flip, 0], [0, 0, 0]], float)
    turn[2] = np.cross(turn[0], turn[1])
    scale = np.ptp(q[:, 0]) / np.ptp(points[:, 2]) * KNIFE_SIZE
    placed = points @ turn.T * scale
    up = KNIFE_UP / LOOKS["knife"].unit
    # the guards on each other, on the fist as RetroWars has it: the widest slice across of the M7's
    slices = np.linspace(q[:, 0].min(), q[:, 0].max(), 40)
    wide = [np.ptp(q[(q[:, 0] >= a) & (q[:, 0] < b), 1]) if ((q[:, 0] >= a) & (q[:, 0] < b)).sum() > 2 else 0
            for a, b in zip(slices, slices[1:])]
    guard = (slices[np.argmax(wide)] + slices[np.argmax(wide) + 1]) / 2
    placed += np.array([guard + KNIFE_GUARD * scale - up, line - (own_line * flip * scale), np.median(q[:, 2])])
    placed = placed @ axes + middle
    normals = normals @ turn.T @ axes
    path = folder / "knife.png"
    picture.save(path)
    knife = Part("knife", placed, tris, uvs[tris], path, bone, normals)
    # its handle's line, in the same space: the middle of the handle, and a point up the blade
    line_at = np.array([[0, 0, .02], [0, 0, .2]]) @ turn.T * scale
    line_at += np.array([guard + KNIFE_GUARD * scale - up, line - (own_line * flip * scale), np.median(q[:, 2])])
    knife.handle = line_at @ axes + middle
    return [knife]


def hug_lever(points, tris):
    """A smoke or a flash can, whose lever is in one piece with it, with the lever's side pressed close to the can: it
    stands off the can where the console's fingers close round it, and they went through it. Its top, over the can's,
    stays as it is."""
    lever = ~without_lever(points, tris)
    if not lever.any():
        return points
    out = points.astype(float).copy()
    can = np.unique(tris[~lever])
    middle = np.median(out[can][:, [0, 2]], 0)
    radius = np.percentile(np.linalg.norm(out[can][:, [0, 2]] - middle, axis=1), 90)
    top = np.percentile(out[can][:, 1], 98)
    # its low end narrows to a point past the little finger: it ends higher, blunt
    ends = np.unique(tris[lever])
    low = np.percentile(out[ends, 1], LEVER_END)
    out[ends, 1] = np.maximum(out[ends, 1], low)
    for i in ends:
        away = out[i, [0, 2]] - middle
        r = np.linalg.norm(away)
        if r > radius and out[i, 1] < top:
            out[i, [0, 2]] = middle + away / r * (radius + (r - radius) * LEVER_HUG)
    return out


def without_lever(points, tris):
    """Which triangles of a smoke or a flash can are its lever, which is in one piece with it: the pieces that share no
    corner with each other; the lever is the one, after the can itself, that goes furthest up and down."""
    at = {}
    whose = list(range(len(tris)))

    def root(i):
        while whose[i] != i:
            whose[i] = whose[whose[i]]
            i = whose[i]
        return i

    for t, tri in enumerate(tris):
        for corner in tri:
            k = tuple(np.round(points[corner], 3))
            if k in at:
                whose[root(t)] = root(at[k])
            else:
                at[k] = t
    roots = np.array([root(t) for t in range(len(tris))])
    pieces = sorted(set(roots), key=lambda r: -(roots == r).sum())
    if len(pieces) < 2:
        return np.ones(len(tris), bool)
    tall = lambda r: np.ptp(points[tris[roots == r]].reshape(-1, 3)[:, 1])
    lever = max(pieces[1:], key=tall)
    return roots != lever


def held_parts(folder, gun, first):
    """The repaired gun: its parts in RetroWars' space, the bones they hang on, and how a magazine without one moves."""
    if gun.knife:
        return knife_parts(first, folder), None
    parts, moves = [], None
    for p in json.loads((folder / gun.group / "mesh.json").read_text(encoding="utf8"))["parts"]:

        def array(name, kind):
            return np.frombuffer(base64.b64decode(p[name]), kind)

        points, tris = array("xyz", "<f4").reshape(-1, 3), array("idx", "<u2").reshape(-1, 3).astype(int)
        uvs, slots = array("uv", "<f4").reshape(-1, 3, 2), array("material", "<u2")
        source = first.meshes.get(p["name"].lower())
        normals = source.normals if source is not None and len(source.xyz) == len(points) else None
        bone = p["bone"]
        if p.get("reloadSlide"):
            moves, bone = (p["reloadSlide"], p["bone"]), "magazine"
        for slot in np.unique(slots):
            mask = slots == slot
            mask[list(STRAY.get(p["name"].lower(), ()))] = False
            picture = p["textures"][int(slot) % len(p["textures"])]
            parts.append(Part(p["name"], points, tris[mask], uvs[mask], picture, bone, normals))
    if gun.thrown and gun.thrown != "Gra_Body":
        body = next(p.bone for p in parts if p.name == "Gra_Body")
        mesh = first.meshes[gun.thrown]
        parts = [p for p in parts if p.name in gun.hidden]
        tris = mesh.indices.astype(int)
        parts.append(Part(gun.thrown, hug_lever(mesh.xyz, tris), tris, mesh.uv.reshape(-1, 3, 2), mesh.textures[0], body, mesh.normals))
    return parts, moves


def joints_of(donor, rig):
    """Where the bones of the game's first-person arms are at rest: 28 bytes each, a turn and the place the other way
    round. The table has the arms' wrists where the hands' vertices have theirs."""
    table = np.frombuffer(donor, "<f4", len(donor) // 4)
    main, _, _ = rig.bones()

    def wrist(bone):
        p = rig.positions[main == bone]
        return -p[p[:, 2] <= np.quantile(p[:, 2], .25)].mean(0)

    left, right = wrist(ARMS["l"][1]), wrist(ARMS["r"][1])
    row, apart = 7, 18
    fits = np.ones(len(table) - row * 40, bool)
    with np.errstate(invalid="ignore"):
        for axis in range(3):
            fits &= np.abs(table[axis:][:len(fits)] - left[axis]) < .08
            fits &= np.abs(table[apart * row + axis:][:len(fits)] - right[axis]) < .08
    found = np.flatnonzero(fits)
    if not len(found):
        raise ValueError("the first-person arms' bones were not found in the Nightfire assets")
    start = found[0] - 2 * row
    return -np.array([table[start + i * row:start + i * row + 3] for i in range(36)])


def arm_bones(first, donor, rig, to_game):
    """For each of the game's 37 arm bones RetroWars' bone, and what takes a point from the joint to its place at rest."""
    joints, names = joints_of(donor, rig), {n.lower(): i for i, n in enumerate(first.names)}
    moves, _ = arm_moves([first.meshes[m] for m in ("hand_l", "hand_r", "hand_01", "finger")], first, rig)
    order = (2, 3, 4, 1, 0)  # the fingers, the thumb last
    out = [None] * 37
    for side, s in enumerate("lr"):
        bones = ["_foretwist1", "_foretwist1", "_hand"] + [f"_finger{f}{n}" for f in order for n in ("", "1", "2")]
        for i, bone in enumerate(bones):
            matrix, pivot, to = moves[s + bone]
            back = np.linalg.inv(matrix)  # for rows
            at = 1 + side * 18 + i
            fit = np.zeros((3, 4))
            fit[:, :3] = to_game[:3, :3] @ back.T
            fit[:, 3] = to_game[:3, :3] @ ((joints[at - 1] - to) @ back + pivot)
            out[at] = names["bip01_" + s + bone], fit
    out[0] = out[1]
    return out


def whole_hands(sequences, arms, number, joints, size=HAND, thick=THICK, tips=None, nudge=((0, 0, 0),) * 2):
    """The game's hands at one size, the fingers bent as RetroWars' are: theirs have a longer palm and thumb, which draws
    the game's out wherever a hand is seen as close as a grenade's. With thumb_tips' the middle finger's root stays where
    RetroWars has it, on the gun, and the hand and its arm move to it, by nudge at rest too, and the thumb lies the way
    theirs does; otherwise the wrist stays."""
    out = list(arms)
    moved = {role: (poses.copy(), rate) for role, (poses, rate) in sequences.items()}
    for side in 0, 18:
        for i in range(side + 3, side + 19):
            bone, fit = arms[i]
            fit = fit.copy()
            fit[:, :3] *= size / np.cbrt(abs(np.linalg.det(fit[:, :3])))
            fit[:, 0] *= thick[side > 0]  # from its back to its palm
            out[i] = bone, fit
            if i == side + 3:
                continue
            before = side + 3 if (i - side - 4) % 3 == 0 else i - 1
            long = np.linalg.norm(joints[i - 1] - joints[before - 1]) * size
            for role, (poses, _) in sequences.items():
                def at(p, j):
                    m = p[:, number[arms[j][0]]]
                    return m[:, :3, :3] @ arms[j][1][:, 3] + m[:, :3, 3]
                way = at(poses, i) - at(poses, before)
                new = moved[role][0]
                own = number[bone]
                new[:, own, :3, 3] += at(new, before) + way * (long / np.linalg.norm(way, axis=1))[:, None] - at(new, i)
        for role, (poses, _) in sequences.items() if tips else ():
            new, root = moved[role][0], side + 4
            own = number[arms[root][0]]
            place = arms[root][1][:, 3]
            by = [m[:, own, :3, :3] @ place + m[:, own, :3, 3] for m in (poses, new)]
            hand = number[arms[side + 3][0]]
            by[0] += poses[:, hand, :3, :3] @ (sequences["idle"][0][0, hand, :3, :3].T @ nudge[side > 0])
            for bone in {number[arms[i][0]] for i in range(side + 1, side + 19)}:
                new[:, bone, :3, 3] += by[0] - by[1]
            # the thumb, from its root to its tip
            thumb = [number[arms[i][0]] for i in range(side + 16, side + 19)]
            theirs, ours = tips[side > 0]
            root = new[:, thumb[0], :3, :3] @ arms[side + 16][1][:, 3] + new[:, thumb[0], :3, 3]
            to = poses[:, thumb[2], :3, :3] @ theirs + poses[:, thumb[2], :3, 3] - root
            now = new[:, thumb[2], :3, :3] @ (out[side + 18][1] @ [*ours, 1]) + new[:, thumb[2], :3, 3] - root
            for k, (a, b) in enumerate(zip(now, to)):
                a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
                x, y, z = np.cross(a, b)
                cross = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
                turn = np.eye(3) + cross + cross @ cross / (1 + a @ b)
                for bone in thumb:
                    new[k, bone, :3, :3] = turn @ new[k, bone, :3, :3]
                    new[k, bone, :3, 3] = root[k] + turn @ (new[k, bone, :3, 3] - root[k])
    return moved, out


def turn_vector(m):
    """A rotation as its axis times its angle."""
    angle = np.arccos(np.clip((np.trace(m) - 1) / 2, -1, 1))
    axis = np.array([m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]])
    return axis * (angle / (2 * np.sin(angle)) if 1e-6 < angle < np.pi - 1e-4 else .5)


def turned(vector):
    angle = np.linalg.norm(vector)
    if angle < 1e-9:
        return np.eye(3)
    x, y, z = vector / angle
    cross = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(angle) * cross + (1 - np.cos(angle)) * cross @ cross


def own_curls(before, sequences, arms_before, arms, number, joints, roles):
    """The left fingers of these clips each bent about the game's own joints, between its open hand and its fist, as far
    as RetroWars has them bent: a hand that lets go and takes something draws the game's fingers out of shape otherwise.
    Before are the clips and the arms as RetroWars has them. The first and the last frames stay, as the hand holds the gun."""
    def rotation(poses, bone, fit):
        u, _, vt = np.linalg.svd(poses[:, number[bone], :3, :3] @ fit[:, :3])
        return u @ vt
    def square(m):
        return np.vstack([m, [0, 0, 0, 1]])
    fist = {i: np.reshape(FIST[i], (3, 4)) for i in range(4, 19)}
    hand = 3
    for role in roles:
        old, new = before[role][0], sequences[role][0]
        theirs = {i: rotation(old, *arms_before[i]) for i in range(hand, 19)}
        frames = np.arange(len(new))
        ease = np.clip(np.minimum(frames, frames[::-1]) / CURL_EASE, 0, 1)
        ease = ease * ease * (3 - 2 * ease)
        held = new[:, number[arms[hand][0]]] @ square(arms[hand][1])
        for root in range(4, 19, 3):
            fulls = [turn_vector((np.eye(3) if i == root else fist[i - 1][:, :3]).T @ fist[i][:, :3]) for i in range(root, root + 3)]
            for f in frames[ease > 0]:
                # one bend for the whole finger: a joint folded alone makes a crease of it
                bends = [turn_vector(theirs[hand if k == 0 else root + k - 1][f].T @ theirs[root + k][f]) @ full for k, full in enumerate(fulls)]
                bent = np.clip(sum(bends) / sum(full @ full for full in fulls), 0, 1)
                turn, at = np.eye(3), joints[root - 1] - joints[hand - 1]
                for i in range(root, root + 3):
                    if i > root:
                        at = at + turn @ (joints[i - 1] - joints[i - 2])
                    turn = turn @ turned(fulls[i - root] * bent)
                    bone, fit = arms[i]
                    own = held[f] @ square(np.c_[turn, at]) @ np.linalg.inv(square(fit) @ np.diag([*(1 / np.linalg.norm(fit[:, :3], axis=0) * np.linalg.norm(arms[hand][1][:, :3], axis=0)), 1]))
                    was = new[f, number[bone]]
                    e = ease[f]
                    # part of the way at the ends: the turn between the two, about the joint
                    a, b = was[:3, :3], own[:3, :3]
                    u, _, vt = np.linalg.svd(a)
                    a = u @ vt
                    u, _, vt = np.linalg.svd(b)
                    mix = a @ turned(turn_vector(a.T @ (u @ vt)) * e)
                    joint = fit[:, 3]
                    place = (1 - e) * (was[:3, :3] @ joint + was[:3, 3]) + e * (own[:3, :3] @ joint + own[:3, 3])
                    new[f, number[bone]] = square(np.c_[mix, place - mix @ joint])


def hold_left(sequences, arms, number, body, hold):
    """The left hand where hold has it on the gun at rest, and with it as it moves, its elbow staying where it is; in a
    reload it drops out of the view and comes up again, RetroWars's own in between."""
    rest = sequences["idle"][0][0, body].copy()
    fore = number[arms[1][0]]

    def at(m, i):
        return m[number[arms[i][0]]][:3, :3] @ arms[i][1][:, 3] + m[number[arms[i][0]]][:3, 3]
    elbow, wrist = at(hold, 1), at(hold, 3)
    for role, (poses, _) in sequences.items():
        gun = poses[:, body] @ np.linalg.inv(rest)
        frames = np.arange(len(poses))
        away = np.zeros(len(poses))
        if role == "reload":
            away = np.interp(frames, (*LEAVES, *RETURNS), (0, 1, 1, 0))
            away = away * away * (3 - 2 * away)
        for f in frames[away < 1]:
            for b in hold:
                poses[f, b] = gun[f] @ hold[b]
                poses[f, b, :3, 3] += away[f] * np.array(AWAY)
            # the arm from the wrist to its elbow, turned as little as that takes
            to = at(poses[f], 3)
            a, b = elbow - wrist, elbow + away[f] * np.array(AWAY) - to
            a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
            axis = np.cross(a, b)
            turn = turned(axis / max(np.linalg.norm(axis), 1e-9) * np.arccos(np.clip(a @ b, -1, 1)))
            poses[f, fore, :3, :3] = turn @ hold[fore][:3, :3]
            poses[f, fore, :3, 3] = turn @ (hold[fore][:3, 3] - wrist) + to


def bend_trigger(sequences, arms, number, degrees):
    """The right forefinger bent further, each joint the way the middle finger bends."""
    def at(m, i):
        bone, fit = arms[i]
        return m[number[bone], :3, :3] @ fit[:, 3] + m[number[bone], :3, 3]
    for poses in {id(p): p for p, _ in sequences.values()}.values():
        for m in poses:
            axis = np.cross(at(m, 23) - at(m, 22), at(m, 24) - at(m, 23))
            axis /= np.linalg.norm(axis)
            for k, angle in enumerate(degrees):
                joint, turn = at(m, 31 + k), turned(axis * np.radians(angle))
                for bone in {number[arms[i][0]] for i in range(31 + k, 34)}:
                    m[bone, :3, :3] = turn @ m[bone, :3, :3]
                    m[bone, :3, 3] = turn @ (m[bone, :3, 3] - joint) + joint


def thumb_tips(first, donor, rig, to_game):
    """The tips of both thumbs, RetroWars' and the game's from its joint, left and right."""
    joints, names = joints_of(donor, rig), bone_names(first)
    main, _, _ = rig.bones()
    out = []
    for side, s in enumerate("lr"):
        bone = names.index(s + "_finger02")
        theirs = np.concatenate([m.xyz[ids[w > .5]] for m in (first.meshes[n] for n in ("hand_l", "hand_r", "hand_01", "finger"))
                                 for b, (ids, w) in (m.weights or {}).items() if b == bone])
        joint = first.bind[bone][:3, 3]
        far = np.linalg.norm(theirs - joint, axis=1)
        ours = rig.positions[main == ARMS[s][2][0][2]] - joints[side * 18 + 17]
        near = np.linalg.norm(ours, axis=1)
        out.append((to_game[:3, :3] @ theirs[far > far.max() * .8].mean(0), ours[near > near.max() * .8].mean(0)))
    return out


def world_parts(parts, poses, gun, grip):
    """The gun for others' hands and the ground: the first-person one, its grip where the console's has it."""
    out = []
    for p in parts:
        if p.name in gun.hidden:
            continue
        pose = poses[p.bone]
        own = copy.copy(p)
        own.points = p.points @ pose[:3, :3].T + pose[:3, 3]
        own.normals = p.normals @ pose[:3, :3].T
        own.normals /= np.maximum(np.linalg.norm(own.normals, axis=2, keepdims=True), 1e-9)
        own.bone = 0
        out.append(own)
    every = np.concatenate([p.points.reshape(-1, 3) for p in out])
    low, high = every.min(0), every.max(0)
    size = gun.length / ((high - low).max() if gun.thrown else (high - low)[2])
    at = (low + high) / 2 if gun.thrown else np.array([np.median(every[:, 0]), grip[1], grip[2]])
    for p in out:
        p.points = (p.points - at) * size + (0, *(gun.grip or (0, 0)))
    return out, (high - low) * size


def stood_up(points):
    """A can as it stands, its lever to the right: the hand holds it leaning. Its axis is the way its round side never
    faces."""
    corners = points.reshape(-1, 3, 3)
    normals = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    area = np.linalg.norm(normals, axis=1)
    ways = normals / np.maximum(area, 1e-12)[:, None]
    up = np.array([0., 1., 0.])
    for _ in range(12):
        side = area * (np.abs(ways @ up) < .4)
        up = np.linalg.eigh((ways * side[:, None]).T @ ways)[1][:, 0]
        up *= np.sign(up[1])
    # the lever is what goes furthest from the axis
    high = points @ up
    body = points[high < high.min() + .02 * np.ptp(high)].mean(0)  # the middle of its underside
    away = points - body
    away -= np.outer(away @ up, up)
    lever = away[np.linalg.norm(away, axis=1).argmax()]
    lever /= np.linalg.norm(lever)
    return points @ np.array([np.cross(up, lever), up, lever]).T  # icon_of has z to the right


def icon_of(parts, can=False):
    """The gun for the weapon wheel and the lists, side on, its muzzle to the right: 128 x 64, 4 bits of cover a pixel."""
    points = np.concatenate([p.points.reshape(-1, 3) for p in parts])
    if can:
        points = stood_up(points)
    cover, shade = game_icons.draw(points, np.arange(len(points)).reshape(-1, 3), np.array([[0., 0., 1.], [0., 1., 0.], [-1., 0., 0.]]), 1024)
    low, high = shade[cover].min(), shade[cover].max()
    image = np.where(cover, .5 + .5 * (shade - low) / max(high - low, 1e-6), 0)
    rows, columns = np.flatnonzero(cover.any(1)), np.flatnonzero(cover.any(0))
    image = image[rows[0]:rows[-1] + 1, columns[0]:columns[-1] + 1]
    size = min(124 / image.shape[1], 60 / image.shape[0], np.sqrt(1700 / (image > 0).sum()))  # by area, as the others
    small = Image.fromarray((image * 255).astype("u1")).resize([max(1, round(n * size)) for n in image.shape[::-1]], Image.Resampling.BOX)
    whole = Image.new("L", (128, 64))
    whole.paste(small, ((128 - small.width) // 2, (64 - small.height) // 2))
    pixels = np.asarray(whole).ravel().astype(int) * 15 // 255
    return (pixels[::2] << 4 | pixels[1::2]).astype("u1").tobytes()


def between(a, b, count, pivots, hands):
    """The bones' way from one pose to another, each about its pivot, which goes straight; an arm's as its hand has it."""
    whole = mixed(a, b, count, pivots)
    own = mixed(np.linalg.inv(a[hands]) @ a, np.linalg.inv(b[hands]) @ b, count, pivots)
    return np.where((np.arange(len(a)) == hands)[None, :, None, None], whole, whole[:, hands] @ own)


def mixed(a, b, count, pivots):
    share = np.linspace(0, 1, count)
    share = share * share * (3 - 2 * share)
    way = np.repeat(a[None], count, 0)
    for i, pivot in enumerate(pivots):
        turn = b[i, :3, :3] @ np.linalg.inv(a[i, :3, :3])
        angle = np.arccos(np.clip((np.trace(turn) - 1) / 2, -1, 1))
        values, vectors = np.linalg.eig(turn)
        axis = vectors[:, np.argmin(abs(values - 1))].real
        axis /= np.linalg.norm(axis)
        cross = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
        if np.sum(cross * (turn - turn.T)) < 0:
            cross = -cross
        ends = [m[i, :3, :3] @ pivot + m[i, :3, 3] for m in (a, b)]
        for k, w in enumerate(share):
            way[k, i, :3, :3] = (np.eye(3) + np.sin(angle * w) * cross + (1 - np.cos(angle * w)) * cross @ cross) @ a[i, :3, :3]
            way[k, i, :3, 3] = ends[0] * (1 - w) + ends[1] * w - way[k, i, :3, :3] @ pivot
    return way


def make_fitting(name, gun, root, folder, first, clips, output):
    """One that stands in for the parts of the game's own gun: the case, the magazine, the whole for others, the bolt and
    what is behind it, which slides with the bolt and does not turn."""
    parts, _ = held_parts(folder, gun, first)
    to_game = np.eye(4)
    to_game[:3, :3] = AXES * gun.unit
    rest = to_game @ animation(clips, f"{gun.clips}_all_{CLIPS['idle']}")[0][0] @ np.linalg.inv(to_game)
    names, fits = {n.lower(): i for i, n in enumerate(first.names)}, gun.fits
    grip = (rest[names["bip01_r_hand"]] @ to_game @ np.r_[first.bind[names["bip01_r_finger2"]][:3, 3], 1])[:3]
    for p in parts:
        # mirrored, so a triangle's corners go round the other way
        turn, place = rest[p.bone][:3, :3], rest[p.bone][:3, 3]
        p.points = ((p.points @ to_game[:3, :3].T @ turn.T + place - (fits.middle, 0, 0)) * (-1, 1, 1))[:, ::-1]
        p.normals = (p.normals @ AXES.T @ turn.T * (-1, 1, 1))[:, ::-1]
        p.uvs, p.bone = p.uvs[:, ::-1], 0
    others, size = world_parts(parts, [np.eye(4)], gun, grip)
    held = {"Case": [], "Magazine": [], "Bolt": [], "Cap": []}
    for p in parts:
        part = next((k for k, start in fits.case.items() if p.name.startswith(start)), "Case")
        p.points = (p.points - (0, *fits.at)) * fits.size + (0, *fits.to)
        if part in ("Bolt", "Cap"):
            p.points += (0, *fits.bolt)
        if part == "Magazine":
            p.points -= (0, *MAGAZINE)
        held[part] += [p]
    if held["Cap"]:
        held["Case"] += round_block(held["Cap"], held["Bolt"], held["Case"])
    held = {k: [q for p in v for q in (p, p.inside())] for k, v in held.items()}
    out = b"PCG3" + b"".join(record(own, root)[0] for own in (held["Case"], held["Magazine"], others, held["Bolt"], held["Cap"]))
    (output / f"rw_{name}.pcg").write_bytes(out + b"ICON" + icon_of(others))
    print(f"   {name}: on the game's own, others' {size.round(2)} m", flush=True)


def make_gun(name, gun, root, folder, first, clips, donor, rig, output):
    if gun.fits:
        return make_fitting(name, gun, root, folder, first, clips, output)
    parts, moves = held_parts(folder, gun, first)
    names = {n.lower(): i for i, n in enumerate(first.names)}
    to_game = np.eye(4)
    to_game[:3, :3] = AXES * gun.unit
    back = np.linalg.inv(to_game)
    arms = arm_bones(first, donor, rig, to_game)
    used = sorted({p.bone for p in parts if p.bone != "magazine"} | {b for b, _ in arms})
    number = {b: i for i, b in enumerate(used)}
    if moves:
        number["magazine"] = len(used)
    sequences = {}
    clips_of = CLIPS | ({"end": "c03"} if gun.shells else {"reload": "c01"} if gun.thrown else KNIFE_CLIPS if gun.knife else {})
    for role, ending in clips_of.items():
        world, rate = animation(clips, gun.other.get(role, f"{gun.clips}_all_{ending}"))
        magazine = world[:, moves[1]].copy() if moves else None
        if moves and role == "reload":
            magazine = slide(world, (len(world) - 1) / rate, *moves, names)
        poses = [world[:, b] for b in used] + ([magazine] if moves else [])
        poses = np.stack([to_game @ p @ back for p in poses], 1)
        poses[..., 2, 3] += gun.ahead
        if role == "idle":
            rate = min(rate, (len(poses) - 1) / BREATH)
        if gun.knife and role in ("draw", "holster"):
            rate *= KNIFE_DRAW
        sequences[role] = (poses[::-1] if role == "holster" else poses), rate
    if gun.left:
        clip, there, here, degrees = gun.left
        hold = {number[b]: to_game @ animation(clips, f"{clip}_all_{CLIPS['idle']}")[0][0, b] @ back for b, _ in arms[1:19]}
        turn = turned(np.array([0, -np.radians(degrees), 0]))
        for m in hold.values():
            m[:3, :3], m[:3, 3] = turn @ m[:3, :3], turn @ (m[:3, 3] - there) + here
        hold_left(sequences, arms, number, number[max(parts, key=lambda p: len(p.points)).bone], hold)
    if gun.knife:  # the free left arm stays as at rest through the slashes, where RetroWars's goes off the view
        # and the right goes further in two: the downward slash past the bottom of the view, the poke further ahead
        hand = number[arms[21][0]]
        right = {number[b] for b, _ in arms[19:37]} | {number[p.bone] for p in parts}
        # the view's own space: x to the left, y up, z ahead
        poses = sequences["reload"][0]  # the downward slash: from its top, down further
        at = poses[:, hand, :3, 3]
        top = int(np.argmax(at[:, 1]))
        extra = np.zeros_like(at)
        extra[top:, 1] = np.minimum(at[top:, 1] - at[top, 1], 0) * (KNIFE_DOWN - 1)
        for own in right:
            poses[:, own, :3, 3] += extra
        poses = sequences["end"][0]  # the poke: further the way it goes, and to the middle of the view as it goes
        joint = arms[21][1][:, 3]
        at = np.einsum("fij,j->fi", poses[:, hand, :3, :3], joint) + poses[:, hand, :3, 3]  # where the hand is
        bump = np.sin(np.pi * np.arange(len(poses)) / (len(poses) - 1))  # smooth, none at its ends
        forth = np.clip((at[:, 2] - at[0, 2] + .02) / .08, 0, 1)[:, None]  # its draw back left as it is, near the eyes
        extra = (at - at[0]) * (KNIFE_POKE - 1) * forth + np.c_[bump * KNIFE_POKE_TO[0], bump * KNIFE_POKE_TO[1], 0 * bump]
        for own in right:
            poses[:, own, :3, 3] += extra
        rest = sequences["idle"][0][0]
        for role in "fire", "reload", "end":  # the free left hand as at rest, drawn a little out of the slash's way
            poses = sequences[role][0]
            bump = np.sin(np.pi * np.arange(len(poses)) / (len(poses) - 1))
            for bone, _ in arms[1:19]:
                poses[:, number[bone]] = rest[number[bone]]
                poses[:, number[bone], :3, 3] += bump[:, None] * np.array(KNIFE_LEFT_AWAY)
    if gun.thrown:
        fingers = {b for i, (b, _) in enumerate(arms) if i > 3 and (i - 1) % 18 > 2}
        assert not fingers & {p.bone for p in parts}
        sequences, arms = whole_hands(sequences, arms, number, joints_of(donor, rig))
    elif gun.hands:
        # some parts of a gun hang on a bone of the hand's: the hand moves without them
        for bone in sorted({b for b, _ in arms} & {p.bone for p in parts if p.bone != "magazine"}):
            own = number[("hand", bone)] = len(number)
            assert own == len(sequences["idle"][0][0])
            sequences = {role: (np.concatenate([q, q[:, number[bone]][:, None]], 1), rate) for role, (q, rate) in sequences.items()}
            arms = [(("hand", b) if b == bone else b, fit) for b, fit in arms]
        before, arms_before = sequences, arms
        sequences, arms = whole_hands(sequences, arms, number, joints_of(donor, rig), gun.hands[0], gun.hands[1:],
                                      thumb_tips(first, donor, rig, to_game), gun.nudge)
        own_curls(before, sequences, arms_before, arms, number, joints_of(donor, rig), gun.curls)
    if gun.trigger:
        bend_trigger(sequences, arms, number, gun.trigger)
    if gun.knife:  # the console's own fists, which its hands are made for: RetroWars's fingers draw them out of shape
        def square(fit):
            return np.vstack([fit, [0, 0, 0, 1]])
        for side in 0, 18:
            hand, fit = arms[side + 3]
            for i in range(side + 4, side + 19):
                bone, own = arms[i]
                lies = square(fit) @ np.vstack([np.reshape(FIST[i], (3, 4)), [0, 0, 0, 1]]) @ np.linalg.inv(square(own))
                for poses, _ in sequences.values():
                    poses[:, number[bone]] = poses[:, number[hand]] @ lies
        # the handle through the middle of the right fist at rest, as the matches' own knife is (src/game/knife.cpp
        # FistOf): where RetroWars has it the fingers close into it
        rest = sequences["idle"][0][0]
        held = next(p for p in parts if p.name == "knife")
        k = rest[number[held.bone]]
        ends = (held.handle @ to_game[:3, :3].T) @ k[:3, :3].T + k[:3, 3]
        joints = [rest[number[arms[j][0]]][:3, :3] @ arms[j][1][:, 3] + rest[number[arms[j][0]]][:3, 3] for j in range(22, 34)]
        hole = np.mean(joints, 0)
        way = (ends[1] - ends[0]) / np.linalg.norm(ends[1] - ends[0])
        off = hole - ends[0]
        off -= way * (off @ way) + way * KNIFE_GRIP_ALONG
        knife_shift = np.linalg.inv(k[:3, :3]) @ off
        # the flourish's left hand wipes the blade: it goes with the knife, where it is in our fist
        poses = sequences["start"][0]
        moved = poses[:, number[held.bone], :3, :3] @ knife_shift
        for bone, _ in arms[1:19]:
            poses[:, number[bone], :3, 3] += moved
        # and up onto the blade while it is under it: our fist is closed where RetroWars's hand lies flat against it
        on, off = KNIFE_WIPE
        t = np.clip(np.minimum(np.arange(len(poses)) - on, off - np.arange(len(poses))) / 4, 0, 1)  # four frames in, four out
        lift = KNIFE_WIPE_UP * t * t * (3 - 2 * t)
        for bone, _ in arms[1:19]:
            poses[:, number[bone], 1, 3] += lift
        # its forearm turned about the wrist, towards where the hand points, past KNIFE_WRIST: the game's wrist folds
        def at(j):
            m = poses[:, number[arms[j][0]]]
            return m[:, :3, :3] @ arms[j][1][:, 3] + m[:, :3, 3]
        wrist, elbow, knuckle = at(3), at(1), at(4)
        fore = number[arms[1][0]]
        for f in range(len(poses)):
            a = (wrist[f] - elbow[f]) / np.linalg.norm(wrist[f] - elbow[f])
            b = (knuckle[f] - wrist[f]) / np.linalg.norm(knuckle[f] - wrist[f])
            bend = np.degrees(np.arccos(np.clip(a @ b, -1, 1)))
            if bend <= KNIFE_WRIST:
                continue
            axis = np.cross(a, b) / np.linalg.norm(np.cross(a, b))
            turn = np.radians(bend - KNIFE_WRIST)
            x, y, z = axis
            cross = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
            r = np.eye(3) + np.sin(turn) * cross + (1 - np.cos(turn)) * cross @ cross
            m = poses[f, fore]
            m[:3, :3] = r @ m[:3, :3]
            m[:3, 3] = r @ (m[:3, 3] - wrist[f]) + wrist[f]
    if gun.thrown:  # the pin out and the arm back, then in the reload's place the throw, till the grenade is the game's
        poses, rate = sequences["fire"]
        poses = poses.copy()
        body = number[next(p.bone for p in parts if p.name == gun.thrown)]
        for own in {body} | {number[p.bone] for p in parts if p.name == "Gra_clip"}:
            poses[LET_GO:, own, :3, 3] = 0, 0, -5  # behind the eyes
        sequences["fire"], sequences["reload"] = (poses[:ARM_BACK + 1], rate), (poses[ARM_BACK:], rate)
    if gun.shells:  # the hand goes for the first one
        poses, rate = sequences["reload"]
        pivots = np.tile(arms[21][1][:, 3], (len(number), 1))  # the wrists
        hands = np.arange(len(number))
        for side in 0, 18:
            for bone, _ in arms[side + 1:side + 19]:
                hands[number[bone]] = number[arms[side + 3][0]]
                pivots[number[bone]] = arms[side + 3][1][:, 3]
        # a shell in the hand is where the hand gets it, below the view, till then
        for own in {number[p.bone] for p in parts if p.name in gun.hidden}:
            for role in "idle", "walk", "fire", "draw", "holster", "end":
                sequences[role][0][:, own] = poses[0, own]
        sequences["start"] = between(sequences["idle"][0][0], poses[0], 12, pivots, hands), rate
    for role in ("start", "end"):
        sequences.setdefault(role, sequences["idle"])
    if not gun.thrown and not gun.knife:  # the walk sways about the gun held as standing: RetroWars's aim lower (his ask)
        walk, rate = sequences["walk"]
        body = number[max(parts, key=lambda p: len(p.points)).bone]
        mean = walk[:, body].mean(0)
        u, _, vt = np.linalg.svd(mean[:3, :3])
        mean[:3, :3] = u @ vt
        sequences["walk"] = sequences["idle"][0][0][body] @ np.linalg.inv(mean) @ walk, rate
    if gun.still:
        rest = sequences["idle"][0][0]
        body = number[max(parts, key=lambda p: len(p.points)).bone]
        for own in {number[p.bone] for p in parts if p.name in gun.still}:
            for poses, _ in sequences.values():
                poses[:, own] = poses[:, body] @ np.linalg.inv(rest[body]) @ rest[own]
    # RetroWars leaves out what its own view never shows, and a free aim or a reload shows more: both sides are drawn
    fronts = list(parts)
    parts = parts + [p.inside() for p in parts]
    for p in parts:
        p.points = p.points @ to_game[:3, :3].T
        if gun.knife and p.name == "knife":
            p.points += knife_shift
        p.normals = p.normals @ AXES.T
        p.bone = number[p.bone]
    mesh, table, bones, groups = record(parts, root)
    out = b"PCG3" + mesh + struct.pack("<I", len(table))
    weights = np.tile([1., 0., 0., 0.], (len(table), 1))
    out += np.c_[table[:, :3], -table[:, 3:6], weights].astype("<f4").tobytes()
    out += np.repeat(bones[:, None], 4, 1).astype("u1").tobytes()

    # where it is held: the flash comes from the front of it, spent shells from beside its bolt
    rest = sequences["idle"][0][0]
    posed = np.einsum("vij,vj->vi", rest[bones], np.c_[table[:, :3], np.ones(len(table))])[:, :3]
    front = posed[:, 2] > posed[:, 2].max() - 1.5 * gun.unit
    hand = number[names["bip01_r_hand"]]
    grip = (rest[hand] @ to_game @ np.r_[first.bind[names["bip01_r_finger2"]][:3, 3], 1])[:3]
    shells = np.array([posed[:, 0].min(), grip[1] + .08, grip[2] + .1])
    for point in (posed[front].mean(0), shells):
        out += struct.pack("<I3f", hand, *(np.linalg.inv(rest[hand]) @ np.r_[point, 1])[:3])
    out += struct.pack("<II", len(number), len(ROLES))
    for role in ROLES:
        poses, rate = sequences[role]
        out += struct.pack("<If", len(poses), rate) + poses[:, :, :3].astype("<f4").tobytes()
    others, size = world_parts(fronts, rest, gun, grip)
    out += record(others, root)[0]
    out += b"ARMS" + struct.pack("<II", groups, len(arms))
    out += b"".join(struct.pack("<I12f", number[b], *fit.ravel()) for b, fit in arms)
    out += b"ICON" + icon_of(others, name in ("smoke", "flash"))
    (output / f"rw_{name}.pcg").write_bytes(out)
    print(f"   {name}: {len(table)} vertices, muzzle at {posed[front].mean(0).round(3)}, others' {size.round(2)} m", flush=True)


def repair(root, folder):
    subprocess.run([sys.executable, "-X", "utf8", str(REPAIR), "--root", str(root), "--output", str(folder)], check=True,
                   stdout=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


def build_guns(root, textures, donor, folder, output, archives, names=None):
    """root: the extracted game; archives: the player's own Nightfire's; folder: the repaired guns, made there if it is not."""
    import os
    root = root.resolve()
    if not (folder / "repair-report.json").is_file():
        repair(root, folder)
    os.environ["RETROWAR_ASSET_ROOT"] = str(root)
    sys.path.insert(0, str(REPAIR.parent))
    from assets import ARCHIVES  # which reads the animations and what hangs together
    first = Archive(root, "1st_motion01", textures)
    rig = Donor(donor, next(at for at, name, _ in game_icons.records(donor) if name == "Bond_hands_malewhite"))
    output.mkdir(parents=True, exist_ok=True)
    for name in names or GUNS | LOOKS:
        make_gun(name, (GUNS | LOOKS)[name], root, folder, first, ARCHIVES["first"], donor, rig, output)
    build_sounds([(gun.group, gun.reload) for gun in GUNS.values()], [gun.group for gun in LOOKS.values() if not gun.knife],
                 json.loads((folder / "sound-bindings.json").read_text(encoding="utf8")), root, output / "rw_guns.snd", archives)
