"""Makes Bomb Defusal's announcer (src/game/bomb_announce.cpp): src/data/announcer/*.wav, a man speaking over a hand radio.

The voice is Kokoro-82M's bm_george (https://huggingface.co/hexgrad/Kokoro-82M, Apache 2.0); the radio is made here.
Needs the kokoro-onnx package and a folder with its kokoro-v1.0.onnx and voices-v1.0.bin:
    python tools/announcer/make_announcer.py FOLDER
"""
import os
import sys
import wave

import numpy as np

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "data", "announcer")
MI6 = " \u02cc\u025bma\u026as\u02c8\u026aks w\u02c8\u026anz!"  # its letters run together: written out, the voice stops between them
LINES = {
    "planted": ("The bomb has been planted!", ""),
    "defused_mi6": ("The bomb has been defused!", MI6),
    "defused_phoenix": ("The bomb has been defused! Phoenix wins!", ""),
    "phoenix_wins": ("Phoenix wins!", ""),
    "mi6_wins": ("", MI6),
    "half_time": ("Half time, switching sides.", ""),
    "match_point": ("Match point!", ""),
}
RATE = 24000

def band(s, low, high, slope=5):
    f = np.fft.rfftfreq(len(s), 1 / RATE) + 1e-6
    g = 1 / np.sqrt(1 + (low / f) ** (2 * slope)) / np.sqrt(1 + (f / high) ** (2 * slope))
    return np.fft.irfft(np.fft.rfft(s) * g, len(s))

def even(s):  # a radio's own level control: quiet syllables come up
    n = int(.03 * RATE); e = np.sqrt(np.convolve(s * s, np.ones(n) / n, 'same')) + .02
    return s / e ** .55

def radio(s, seed=7):
    r = np.random.default_rng(seed)
    loud = np.flatnonzero(np.abs(s) > .015); s = s[loud[0]:loud[-1]]
    s = s / np.abs(s).max()
    opens, tail = int(.11 * RATE), int(.17 * RATE)
    s = np.concatenate([np.zeros(opens), s, np.zeros(tail)])
    s = even(band(s, 380, 3300)); s /= np.abs(s).max()
    n = len(s); t = np.arange(n) / RATE; end = (n - np.arange(n)) / RATE
    hiss = band(r.normal(size=n), 700, 3000); hiss /= np.abs(hiss).max()
    s = np.tanh(s * 3) + hiss * .035
    s += hiss * .55 * ((t > .012) & (t < .06)) * np.exp(-(t - .012) * 25)            # the key goes down
    s += hiss * .75 * (end < .13) * (end > .01) * np.exp(-(.13 - np.minimum(end, .13)) * 14)  # and up: the squelch's tail
    for at, a in ((0, .8), (n - int(.01 * RATE) - 60, .6)):
        k = np.arange(200); c = np.sin(k * .55) * np.exp(-k / 18) * a; c = c[:n - at]; s[at:at + len(c)] += c
    s = band(s, 330, 3600, 4)
    s = np.tanh(s / np.abs(s).max() * 1.6)
    return s / np.abs(s).max() * .85

def save(p, s):
    with wave.open(p, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE); w.writeframes((s * 32767).astype('<i2').tobytes())


if __name__ == "__main__":
    from kokoro_onnx import Kokoro
    k = Kokoro(os.path.join(sys.argv[1], "kokoro-v1.0.onnx"), os.path.join(sys.argv[1], "voices-v1.0.bin"))
    os.makedirs(OUT, exist_ok=True)
    for name, (words, sounds) in LINES.items():
        said = (k.tokenizer.phonemize(words, "en-gb") if words else "") + sounds
        s, rate = k.create(said.strip(), voice="bm_george", speed=1.1, lang="en-gb", is_phonemes=True)
        assert rate == RATE
        s = radio(np.asarray(s, float))
        save(os.path.join(OUT, name + ".wav"), s)
        print(name, round(len(s) / RATE, 2))
