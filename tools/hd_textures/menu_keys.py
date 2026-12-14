"""Writes src/gpu/menu_pictures.inc: the keys of the game's 2D pictures, which the game never takes from textures\\hd.

    python tools/hd_textures/menu_keys.py [ASSETS]
"""
import os
import sys

import textures

ALLOWED = {"nightfire_logo"}  # drawn anew, not enlarged


def main():
    assets = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(textures.REPO, "assets"))
    keys = sorted({t.key for t in textures.on_foot(assets, None) if t.flat and t.name not in ALLOWED})
    with open(os.path.join(textures.REPO, "src", "gpu", "menu_pictures.inc"), "w", newline="\n") as f:
        f.write("// The game's 2D pictures, of its menus and HUD, by their keys in a texture pack "
                "(tools/hd_textures/menu_keys.py).\n")
        for i in range(0, len(keys), 5):
            f.write("    " + " ".join(f"0x{k:016x}," for k in keys[i:i + 5]) + "\n")


if __name__ == "__main__":
    main()
