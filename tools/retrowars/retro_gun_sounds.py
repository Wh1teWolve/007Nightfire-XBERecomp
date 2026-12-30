"""xray\\rw_guns.snd from RetroWars's WAVs, as src/game/pc_gun_sounds.cpp reads it: "PCS1", then each gun's shots, reload,
reload from empty, draw, holster and two it has none of, each a count and that many of: rate, size, the console's ADPCM.
A reload is one sound: each click at the moment its animation has the magazine, the bolt or the lid there. RetroWars has
three clicks for all of its guns, so most are the game's own, of a gun of the same kind, from its sounds for matches."""
import struct
import wave

import numpy as np

RATE = 22050
CLICK_RATE = 32000  # the game's own
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
         118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
         963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
         5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
         29794, 32767]


def encode(samples):
    """Mono Xbox ADPCM: blocks of 64 samples, the first whole and 4 bits for each of the others and one to spare."""
    x = np.clip(samples * 32767, -32768, 32767).astype(int).tolist()
    x += [0] * (-len(x) % 64 + 1)
    out, index = bytearray(), 0
    for start in range(0, len(x) - 1, 64):
        at = x[start]
        out += struct.pack("<hBB", at, index, 0)
        nibbles = []
        for v in x[start + 1:start + 65]:
            step, away = STEPS[index], abs(v - at)
            nibble, move = 8 if v < at else 0, step >> 3
            for bit, part in ((4, step), (2, step >> 1), (1, step >> 2)):
                if away >= part:
                    nibble, away, move = nibble | bit, away - part, move + part
            at = max(-32768, min(32767, at - move if nibble & 8 else at + move))
            index = max(0, min(88, index + INDEX[nibble & 7]))
            nibbles.append(nibble)
        out += bytes(a | b << 4 for a, b in zip(nibbles[::2], nibbles[1::2]))
    return bytes(out)


def decode(data):
    out = []
    for at in range(0, len(data) - 35, 36):
        x, index = struct.unpack_from("<hB", data, at)
        out.append(x)
        for byte in data[at + 4:at + 36]:
            for nibble in byte & 15, byte >> 4:
                step = STEPS[min(index, 88)]
                move = (step >> 3) + (step if nibble & 4 else 0) + (step >> 1 if nibble & 2 else 0) + (step >> 2 if nibble & 1 else 0)
                x = max(-32768, min(32767, x - move if nibble & 8 else x + move))
                index = max(0, min(88, index + INDEX[nibble & 7]))
                out.append(x)
    return np.array(out) / 32768


def of_the_game(archives, ids, bank=16):
    """The game's own sounds by number, from a bank that matches have, as they are at CLICK_RATE."""
    folder = f"english\\sb_{bank // 8}\\sb_{bank}."
    table, rows, data = (archives.read(folder + kind) for kind in ("sfx", "shf", "sbf"))
    count, = struct.unpack_from("<I", table)
    places = {i & 0xFFFFF: at for i, at in (struct.unpack_from("<II", table, 4 + 8 * k) for k in range(count))}
    out = {}
    for number in ids:
        sample, = struct.unpack_from("<I", table, places[number] + 68)
        start, size, rate = struct.unpack_from("<3I", rows, 4 + 36 * sample + 4)
        x = decode(data[start:start + size])
        out[number] = np.interp(np.arange(0, len(x) - 1, rate / CLICK_RATE), np.arange(len(x)), x)
    return out


def load(path, rate_out=RATE):
    with wave.open(str(path)) as f:
        width, channels, rate = f.getsampwidth(), f.getnchannels(), f.getframerate()
        data = f.readframes(f.getnframes())
    x = np.frombuffer(data, "u1").astype(float) / 128 - 1 if width == 1 else np.frombuffer(data, "<i2") / 32768
    x = x.reshape(-1, channels).mean(1)
    at = np.arange(0, len(x) - 1, rate / rate_out)
    return np.interp(at, np.arange(len(x)), x)


def loudness(x):
    """Of its loudest 50 ms."""
    size = min(1100, len(x))
    return max(float(np.sqrt(np.mean(x[a:a + size] ** 2))) for a in range(0, max(1, len(x) - size + 1), 200))


SHOT, CLICKS = .744, .36  # louder than the console's own, as RetroWars has them


def faded(x, seconds=.02):
    size = min(len(x), int(seconds * RATE))
    x[len(x) - size:] *= np.linspace(1, 0, size)
    return x


def shot(path):
    x = load(path)[:int(1.6 * RATE)]
    return faded(np.clip(x * SHOT / max(loudness(x), 1e-3), -1, 1), .3)


def clicks(name, own, root, seconds, cues=None):
    out = np.zeros(int((seconds + .6) * CLICK_RATE))
    for part, sound in cues or RELOADS[name]:
        number, start, hit, end = CLICKS_OF.get(sound, (sound, 0, None, 9))
        x = own[number] if isinstance(number, int) else load(root / f"Sound/Common/Reload/1st/WR_{number}.wav", CLICK_RATE)
        if hit is None:
            hit = int(np.argmax(np.abs(x) > .5 * np.abs(x).max())) / CLICK_RATE
        x = x[int(start * CLICK_RATE):int(end * CLICK_RATE)].copy()
        x *= CLICKS / max(loudness(x), 1e-3)
        x[:32] *= np.linspace(0, 1, 32)
        faded(x, .01)
        at = int((part * seconds - hit + start) * CLICK_RATE)
        x = x[max(-at, 0):]
        at = max(at, 0)
        size = min(len(x), len(out) - at)
        out[at:at + size] += x[:size]
    return faded(np.clip(out, -1, 1), .1)


def pop(root):
    """The AW50F's rounds going off: the first of an explosion, short and wet, most of its bass gone."""
    x = load(root / "Sound/Weapons/Grenade/WR_blowup.wav")
    x = x[max(int(np.argmax(np.abs(x) > .2 * np.abs(x).max())) - 40, 0):][:int(.3 * RATE)]
    at = np.arange(len(x)) / RATE
    x = x / max(loudness(x), 1e-3) * np.exp(-at / .035)
    x -= np.convolve(x, np.ones(48) / 48, "same") * .7
    spray = np.random.default_rng(5).normal(size=len(x))
    spray = np.convolve(np.diff(spray, prepend=0), np.ones(3) / 3, "same") * np.exp(-at / .06) * np.minimum(at / .008, 1)
    x = x + spray / max(loudness(spray), 1e-3) * .45
    return faded(np.tanh(x * POP / max(loudness(x), 1e-3)), .05)


# The clicks: the game's number or RetroWars's name, and of it from where, which moment of it is the click, till where, in
# seconds. The bolts are cut in two, back and forth, as each gun has its own time between.
CLICKS_OF = {
    "rifle out": (0x58, 0, .11, 9), "rifle in": (0x59, 0, .10, 9), "bolt back": (0x53, 0, .09, .25), "bolt forth": (0x53, .25, .34, 9),
    "smg out": (0x208, 0, .04, 9), "smg in": (0x207, 0, .03, 9), "smg back": (0x206, .12, .18, 9), "smg forth": (0x205, 0, .07, 9),
    "pistol out": (0x40F, 0, .06, 9), "pistol in": (0x40E, 0, .04, 9), "slide": (0x411, 0, .01, 9),
    "ak out": (0x44A, 0, .13, 9), "ak in": (0x44C, 0, .11, 9),
    "sniper out": (0x108, 0, .11, 9), "sniper in": (0x109, 0, .17, 9),
    "hand bolt back": (0x107, 0, .16, .25), "hand bolt forth": (0x107, .25, .33, 9),
    "shell": (0x1DD, 0, .09, 9), "pump back": (0x1E0, 0, .15, .25), "pump forth": (0x1E0, .25, .39, 9),
    "rocket": (0x10D, 0, .29, 9),
    "box out": ("boxout", 0, None, 9), "box in": ("boxin", 0, None, 9), "belt": ("chain", 0, None, 9),
    "lid up": ("coverup", 0, None, 9), "lid down": ("coverdown", 0, None, 9),
}
# each reload's, as parts of its length: where its animation has the magazine leave and seat, and the bolt at its ends
# (the Winchester's: of each shell, and of the pump after the last)
SHELL, PUMP = [(.36, "shell")], [(.6, "pump back"), (.8, "pump forth")]
RELOADS = {
    "DC_AK47": [(.215, "ak out"), (.76, "ak in"), (.835, "bolt back"), (.885, "bolt forth")],
    "DC_M4A1": [(.205, "rifle out"), (.435, "rifle in"), (.76, "bolt back"), (.845, "bolt forth")],
    "DD_G36C": [(.17, "rifle out"), (.448, "rifle in"), (.765, "bolt back"), (.845, "bolt forth")],
    "DF_MP5": [(.195, "smg out"), (.50, "smg in"), (.77, "smg back"), (.848, "smg forth")],
    "DF_MP7A1": [(.12, "smg out"), (.473, "smg in"), (.762, "smg back"), (.87, "smg forth")],
    "DF_TMP9": [(.11, "smg out"), (.473, "smg in"), (.825, "smg back"), (.91, "smg forth")],
    "DB_COLT": [(.17, "pistol out"), (.51, "pistol in"), (.772, "slide")],
    "DH_M249": [(.125, "box out"), (.292, "box in"), (.48, "lid up"), (.69, "belt"), (.887, "lid down")],
    "DG_AUG": [(.148, "bolt back"), (.41, "rifle out"), (.65, "rifle in"), (.90, "bolt forth")],
    "DC_L85A1": [(.225, "rifle out"), (.42, "rifle in"), (.722, "bolt back"), (.81, "bolt forth")],
    "DC_TAR_21": [(.195, "rifle out"), (.448, "rifle in"), (.76, "bolt back"), (.86, "bolt forth")],
    "DG_DRAGUNOV_SVD": [(.18, "sniper out"), (.423, "sniper in"), (.80, "bolt back"), (.885, "bolt forth")],
    "DG_AW50F": [(.18, "sniper out"), (.473, "sniper in"), (.79, "hand bolt back"), (.85, "hand bolt forth")],
    "DJ_RPG_7": [(.42, "rocket")],
    "DC_XM8": [(.207, "rifle out"), (.425, "rifle in"), (.737, "bolt back"), (.80, "bolt forth")],
    "DF_P90": [(.155, "smg out"), (.61, "smg in"), (.823, "smg back"), (.875, "smg forth")],
    "DC_FAMAS": [(.195, "rifle out"), (.448, "rifle in"), (.76, "bolt back"), (.86, "bolt forth")],
}
LOOK_SOUNDS = "DF_P90", "DC_FAMAS"  # the other looks keep the game's
LOOK_RELOADS = {"DF_P90": 2.22, "DC_FAMAS": 2.41}  # seconds, as the game's take
POP, BOUNCE = .48, .48


def build_sounds(guns, looks, bindings, root, path, archives):
    """guns: each's name in the bindings and how long its reload takes, in the game's order; looks: theirs; archives: the
    player's own Nightfire."""
    out = b"PCS1"
    own = of_the_game(archives, {c[0] for c in CLICKS_OF.values() if isinstance(c[0], int)})
    voices = []
    for group, seconds in guns:
        bound = bindings[group]
        cues = [clicks(group, own, root, seconds)] if group in RELOADS else []
        pumped = []
        if group == "DI_WINCHESTER_1300":
            cues, pumped = ([clicks(group, own, root, seconds, of)] for of in (SHELL, PUMP))
        voices.append(([shot(root / bound["fire"])], cues, cues, [], [], [pop(root)] if group == "DG_AW50F" else [], pumped))
    for group in looks:
        bound, cues, fire = bindings[group], [], []
        if group in LOOK_SOUNDS:
            fire, cues = [shot(root / bound["fire"])], [clicks(group, own, root, LOOK_RELOADS[group])]
        elif group == "DM_K400_GRENADE":  # as it hits the ground
            x = load(root / "Sound/Common/Grenade/WR_grenade_con_bound.wav")
            fire = [faded(np.clip(x * BOUNCE / max(loudness(x), 1e-3), -1, 1), .05)]
        voices.append((fire, cues, cues, [], [], [], []))
    for kinds in voices:
        for kind, sounds in enumerate(kinds):
            out += struct.pack("<I", len(sounds))
            for x in sounds:
                data = encode(x)
                out += struct.pack("<II", CLICK_RATE if kind in (1, 2, 6) else RATE, len(data)) + data
    path.write_bytes(out)
