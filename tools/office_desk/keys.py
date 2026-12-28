"""Where the keys of the office desks' keyboard are, and their letters. Metres, as model.py has them."""
import numpy as np

LEFT, NEAR, WIDE, DEEP = -.30, -.36, .60, .20  # what the letters' picture lies over
KEY = .0256
ROWS = (-.3245, -.2985, -.2728, -.2472, -.2218, -.1966)
BLOCKS = ((-.2652, 15), (.1440, 5))
STRIP = (.1200, .1430)
TOP = ((-.3484, .0221), (-.2770, .0221), (-.2404, .0276), (-.1896, .0469), (-.1740, .0469))
LAYOUT = (  # from the front row to the back: widths in keys
    ((1.5, 1.25, 1.25, 7, 1.25, 1.25, 1.5), (2, 1, 1, 1)),
    ((2.25,) + (1,) * 10 + (2.75,), (1,) * 5),
    ((1.75,) + (1,) * 11 + (2.25,), (1,) * 5),
    ((1.5,) + (1,) * 12 + (1.5,), (1,) * 5),
    ((1,) * 13 + (2,), (1,) * 5),
    ((1,) * 15, (1,) * 5),
)


def deck(y):
    return float(np.interp(y, [p[0] for p in TOP], [p[1] for p in TOP]))


def keys():
    """Every key: its middle, its half width, its row."""
    for row, blocks in enumerate(LAYOUT):
        for (x, _), widths in zip(BLOCKS, blocks):
            for w in widths:
                yield x + w * KEY / 2, w * KEY / 2, row
                x += w * KEY


NAMES = (  # by row from the front, a key each; "a/b" is two lines
    "Ctrl|Win|Alt||Alt|Menu|Ctrl", "0|.|+|Enter",
    "Shift|Z|X|C|V|B|N|M|</,|>/.|?//|Shift", "1|2|3|Up|Enter",
    "Caps/Lock|A|S|D|F|G|H|J|K|L|:/;|@/'|Enter", "4|5|6|+|PgDn",
    "Tab|Q|W|E|R|T|Y|U|I|O|P|{/[|}/]|Del", "7|8|9|-|PgUp",
    "`|!/1|\"/2|#/3|$/4|%/5|^/6|&/7|*/8|(/9|)/0|_/-|+/=|Back", "Num|Div|*|Ins|Home",
    "Esc|F1|F2|F3|F4|F5|F6|F7|F8|F9|F10|F11|F12|Prt|Scr", "Lock|Calc|Mail|Web|Off",
)


def legends(path):
    from PIL import Image, ImageDraw, ImageFont  # Blender has none

    per = 4000
    im = Image.new("L", (round(WIDE * per), round(DEEP * per)))
    d = ImageDraw.Draw(im)
    names = [n for row in NAMES for n in row.split("|")]
    places = list(keys())
    assert len(names) == len(places), (len(names), len(places))
    for (x, half, row), name in zip(places, names):
        left, top = (x - half + .0052 - LEFT) * per, (NEAR + DEEP - ROWS[row] - .0078) * per
        lines = [p or "/" for p in name.split("/")] if len(name) > 1 else [name]
        lines = lines[:2]
        size = 34 if max(map(len, lines)) == 1 and len(lines) == 1 else 27 if max(map(len, lines)) == 1 else 20
        font = ImageFont.truetype("arialbd.ttf", size)
        for i, line in enumerate(lines):
            d.text((left, top + i * size * 1.02), line, font=font, fill=255, anchor="lt")
    im.save(path)
