"""The shape the Glock 17 has in src/game/glock.cpp, for its picture in the dossier: read from there."""
import os
import re

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, "glock.cpp")  # a release has it here
if not os.path.exists(SOURCE):
    SOURCE = os.path.join(HERE, "..", "..", "src", "game", "glock.cpp")


def numbers(text):
    """Each braced row of a table: its numbers, and whether it says false."""
    for row in re.findall(r"\{(k.*?)\}", text.replace("kMiddle", "kMiddle+0")):
        first, *rest = row.split(",")
        aside = re.sub(r"\s|f\b", "", first.replace("kMiddle+0", "0"))
        yield eval(aside, {}), *[float(v.strip().rstrip("f")) for v in rest if "false" not in v], "false" not in row


def shape():
    """Its blocks' triangles in the space of the model in others' hands, which of them are cut, and how
    its magazine moves."""
    source = open(SOURCE, encoding="utf-8").read()
    table = lambda name: source.split(f"Piece {name}[] = {{")[1].split("\n};")[0]
    value = lambda name: float(re.search(rf"\b{name} = (-?[\d.]+)f", source)[1])
    k, top, small_top, back, small_back = map(value, ("kSmaller", "kTop", "kSmallTop", "kBack", "kSmallBack"))
    out = []
    plain, cut = (list(numbers(table(name))) for name in ("kCompensator", "kCuts"))
    for x, h, low, high, z0, z1, b, above in plain + cut:
        ring = ([(-h, low), (h, low), (h, high - b), (h - b, high), (b - h, high), (-h, high - b)] if above else
                [(-h, low + b), (b - h, low), (h - b, low), (h, low + b), (h, high), (-h, high)])
        at = lambda i, z: ((ring[i % 6][0] + x) * k, small_top + (ring[i % 6][1] - top) * k, small_back + (z - back) * k)
        for i in range(6):
            out += [(at(i, z0), at(i + 1, z0), at(i + 1, z1)), (at(i, z0), at(i + 1, z1), at(i, z1))]
        out += [(at(0, z), at(i, z), at(i + 1, z)) for z in (z0, z1) for i in range(1, 5)]
    each = len(out) // len(plain + cut)
    looks = [0] * each * len(plain) + [1] * each * len(cut)
    # the magazine's body, a leaning block without its cut edges
    row = source.split("kSmallMagazine = {")[1].split("}")[0].split(", ")
    _, half, bottom, high, z0, z1, _, _, lean = [0 if v == "true" else float(v.rstrip("f")) for v in row]
    at = lambda x, y, z: (x * half, y, z - (high - y) * lean)
    for x in (-1, 1):
        a, b, c, d = at(x, bottom, z0), at(x, bottom, z1), at(x, high, z1), at(x, high, z0)
        out += [(a, b, c), (a, c, d)]
    for z in (z0, z1):
        a, b, c, d = at(-1, bottom, z), at(1, bottom, z), at(1, high, z), at(-1, high, z)
        out += [(a, b, c), (a, c, d)]
    row = source.split('"Glock_3rd_LOD0"')[1]
    low, down, behind = [float(v.rstrip("f")) for v in re.search(r"\{(-[^}]*)\}", row)[1].split(", ")]
    return np.array(out), looks + [0] * (len(out) - len(looks)), low, np.array([0, -down, -behind])


def given(places, tris):
    """The game's model with all of it: places and triangles."""
    blocks, _, low, by = shape()
    places = places.copy()
    places[places[:, 1] < low] += by
    more = np.arange(blocks.size // 3).reshape(-1, 3) + len(places)
    return np.concatenate([places, blocks.reshape(-1, 3)]), np.concatenate([tris, more])
