"""Deletes from a texture pack the pictures that stay the game's own: src/gpu/menu_pictures.inc and soft_pictures.inc.

    python tools/hd_textures/prune.py "<the game's folder>/textures/hd"

Run it after copying a pack into a game. The game leaves these pictures out anyway.
"""
import os
import re
import sys

GPU = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "gpu")


def kept_original():
    keys = set()
    for name in ("menu_pictures.inc", "soft_pictures.inc"):
        with open(os.path.join(GPU, name)) as f:
            keys.update(re.findall(r"0x([0-9a-f]{16})", f.read()))
    return keys


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder, keys = sys.argv[1], kept_original()
    gone = [f for f in os.listdir(folder) if (m := re.match(r"\d+x\d+_([0-9a-f]{16})_", f)) and m[1] in keys]
    for f in gone:
        os.remove(os.path.join(folder, f))
    print(f"{len(gone)} pictures taken out, they stay the game's own")


if __name__ == "__main__":
    main()
