"""The Phoenix Ronin's remote, drawn after an M57 firing device: svg/own__ronin-remote.svg, our own drawing, made into
src/common/remote_icon.h. The wheel has it whichever icons the others have (wheel_icons.h or the game's).

    python tools/wheel_icons/make_remote_icon.py
"""
import os

import numpy as np

import make_icons as m

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", "src", "common", "remote_icon.h"))


def main():
    img = m.fitted(m.raster(m.load("own/ronin-remote"), m.SIZE), False)
    q = np.clip(np.round(img * 15), 0, 15).astype(np.uint8).flatten()
    packed = (q[0::2] << 4) | q[1::2]
    lines = ["// Made by tools/wheel_icons/make_remote_icon.py from svg/own__ronin-remote.svg: do not edit",
             "#pragma once", "#include <cstdint>", "", "namespace remote_icon {", "",
             "// as wheel_icons::kMasks: 128x64, 4 bits a pixel, high nibble first, rows top down",
             f"inline const uint8_t kMask[{len(packed)}] = {{"]
    for k in range(0, len(packed), 32):
        lines.append("    " + ", ".join(f"0x{v:02X}" for v in packed[k:k + 32]) + ",")
    lines += ["};", "", "}  // namespace remote_icon", ""]
    with open(OUT, "w", newline="\r\n", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print("wrote", OUT)


if __name__ == "__main__":
    main()
