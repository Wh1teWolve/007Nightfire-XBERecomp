"""The PC guns' sounds as xray\\pc_guns.snd: "PCS1", then for each gun its shots, reload, reload from empty, draw, holster,
and barrels up and down, each a count and that many of: rate, size, the console's ADPCM."""
import io
import os
import struct
import wave

RATE = 22050

# each sound: the PC's file, how long its reload is here against there, its loudness
P90 = [[(f"p90_fire{i}", 1, 0.8) for i in (1, 2, 3)], [("p90_reload", 2.22 / 2.07, 1)], [("p90_reload_empty", 2.22 / 2.53, 1)],
       [("p90_draw", 1, 1)], [("p90_holster", 1, 1)], [], []]
MP9 = [[(f"mp9_fire_sil{i}", 1, 1.4) for i in (1, 2)], [("mp9_reload", 2.22 / 1.82, 1)], [("mp9_reload_empty", 2.22 / 2.36, 1)],
       [("mp9_draw", 1, 2.5)], [], [], []]
MINIGUN = [[("mini_fire", 1, 1)], [("mini_reload", 2.48 / 4.73, 1)], [("mini_reload", 2.48 / 4.73, 1)], [("mini_draw", 1, 1)],
           [("mini_holster", 1, 1)], [("mini_spin_up", 1, 1)], [("mini_spin_down", 1, 1)]]

INDEX = [-1, -1, -1, -1, 2, 4, 6, 8] * 2
STEPS = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28,
    31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
    544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
]


def adpcm(samples):
    """Blocks of 64 samples: the first as it is with its step, the rest 4 bits each."""
    x = [max(-32768, min(32767, int(v))) for v in samples]
    x += [0] * (-len(x) % 64 + 1)
    out, step = bytearray(), 0
    for k in range(0, len(x) - 1, 64):
        now = x[k]
        out += (now & 0xFFFF).to_bytes(2, "little") + bytes([step, 0])
        codes = []
        for v in x[k + 1:k + 65]:
            s, difference = STEPS[step], abs(v - now)
            code, change = 8 if v < now else 0, s >> 3
            for bit, part in ((4, s), (2, s >> 1), (1, s >> 2)):
                if difference >= part:
                    code |= bit
                    difference -= part
                    change += part
            now = max(-32768, min(32767, now - change if code & 8 else now + change))
            step = max(0, min(88, step + INDEX[code]))
            codes.append(code)
        out += bytes(a | b << 4 for a, b in zip(codes[::2], codes[1::2]))
    return bytes(out)


def retimed(x, by):
    """Each click at its moment in a shorter or longer animation, at its own pitch."""
    window = 220
    loud = [max(abs(v) for v in x[a:a + window]) for a in range(0, len(x), window)]
    cuts = [0]
    for i in range(2, len(loud)):
        if loud[i] > 0.06 and loud[i] > 3 * max(min(loud[i - 1], loud[i - 2]), 0.01) and (i - cuts[-1]) * window > RATE * 0.08:
            cuts.append(i)
    out = [0.0] * int(len(x) * by + RATE)
    for start, end in zip(cuts, cuts[1:] + [None]):
        a = start * window
        b = len(x) if end is None else end * window
        for i in range(max(0, a - (60 if a else 0)), min(b + 60, len(x))):
            at = int(a * by) + i - a
            if 0 <= at < len(out):
                out[at] += x[i] * (1 - (a - i) / 60 if i < a else 1 - (i - b) / 60 if i >= b else 1.0)
    return out[:max((i for i, v in enumerate(out) if abs(v) > 0.01), default=1) + 200]


def sound(disc, name, by, gain):
    with wave.open(io.BytesIO(disc.read(f"sound/weapons/{name}.wav"))) as w:
        x = [(b - 128) / 128 for b in w.readframes(w.getnframes())]
    if abs(by - 1) > 0.02:
        x = retimed(x, by)
    data = adpcm([max(-1, min(1, v * gain)) * 32767 for v in x])
    return struct.pack("<II", RATE, len(data)) + data


def make(disc, out):
    print("the guns' sounds", flush=True)
    data = b"PCS1"
    for gun in (P90, MP9, MINIGUN):
        for found in gun:
            data += struct.pack("<I", len(found)) + b"".join(sound(disc, *s) for s in found)
    with open(os.path.join(out, "pc_guns.snd"), "wb") as f:
        f.write(data)
