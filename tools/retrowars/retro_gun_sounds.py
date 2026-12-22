"""xray\\rw_guns.snd from RetroWars's WAVs, as src/game/pc_gun_sounds.cpp reads it: "PCS1", then each gun's shots, reload,
reload from empty, draw, holster and two it has none of, each a count and that many of: rate, size, the console's ADPCM.
A reload is one sound: its clicks at the moments RetroWars has them, over the time the reload takes in the game."""
import struct
import wave

import numpy as np

RATE = 22050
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


def load(path):
    with wave.open(str(path)) as f:
        width, channels, rate = f.getsampwidth(), f.getnchannels(), f.getframerate()
        data = f.readframes(f.getnframes())
    x = np.frombuffer(data, "u1").astype(float) / 128 - 1 if width == 1 else np.frombuffer(data, "<i2") / 32768
    x = x.reshape(-1, channels).mean(1)
    at = np.arange(0, len(x) - 1, rate / RATE)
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


def clicks(cues, root, seconds):
    out = np.zeros(int((seconds + .6) * RATE))
    for part, path in cues:
        x, at = load(root / path), int(part * seconds * RATE)
        x = x * CLICKS / max(loudness(x), 1e-3)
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


# what the importer's list has no reload for
RELOADS = {"DJ_RPG_7": [[.44, "Sound/Common/Reload/1st/WR_boxin.wav"]]}
LOOK_SOUNDS = "DF_P90", "DC_FAMAS"  # the other looks keep the game's
LOOK_RELOADS = {"DF_P90": 2.22, "DC_FAMAS": 2.41}  # seconds, as the game's take
POP, BOUNCE = .48, .48


def build_sounds(guns, looks, bindings, root, path):
    """guns: each's name in the bindings and how long its reload takes, in the game's order; looks: theirs."""
    out = b"PCS1"
    voices = []
    for group, seconds in guns:
        bound = bindings[group]
        cues = bound.get("reload") or RELOADS.get(group)
        cues = [clicks(cues, root, seconds)] if cues else []
        voices.append(([shot(root / bound["fire"])], cues, cues, [], [], [pop(root)] if group == "DG_AW50F" else [], []))
    for group in looks:
        bound, cues, fire = bindings[group], [], []
        if group in LOOK_SOUNDS:
            fire, cues = [shot(root / bound["fire"])], [clicks(bound["reload"], root, LOOK_RELOADS[group])]
        elif group == "DM_K400_GRENADE":  # as it hits the ground
            x = load(root / "Sound/Common/Grenade/WR_grenade_con_bound.wav")
            fire = [faded(np.clip(x * BOUNCE / max(loudness(x), 1e-3), -1, 1), .05)]
        voices.append((fire, cues, cues, [], [], [], []))
    for kinds in voices:
        for sounds in kinds:
            out += struct.pack("<I", len(sounds))
            for x in sounds:
                data = encode(x)
                out += struct.pack("<II", RATE, len(data)) + data
    path.write_bytes(out)
