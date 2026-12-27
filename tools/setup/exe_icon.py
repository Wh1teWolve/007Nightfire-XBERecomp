"""Gives nightfire.exe the game's own icon, out of the player's default.xbe:

    python tools/setup/exe_icon.py DEFAULT.XBE NIGHTFIRE.EXE

The pictures are the ones the window has (src/app/game_icon.cpp): the xbe's $$XTIMAGE, and at small sizes its $$XSIMAGE,
whose words can't be read there. A running exe can be renamed but not written to, so a changed copy takes its place.
"""
import ctypes
import io
import os
import shutil
import struct
import sys
import time
from ctypes import wintypes

import numpy as np
from PIL import Image

TRIES = 20  # half a second apart
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
WORDS_SHOW = 40  # the smallest at which the title's words can be read
SAMPLES = 8  # across a pixel
ICON, GROUP = 3, 14  # kinds of resource
GROUP_NUMBER = 1  # what the windows load, and the first is what Explorer shows


def picture(xbe, section):
    base, (count, headers) = struct.unpack_from("<I", xbe, 0x104)[0], struct.unpack_from("<2I", xbe, 0x11C)
    for i in range(count):
        header = headers - base + i * 0x38
        name = struct.unpack_from("<I", xbe, header + 20)[0] - base
        if xbe[name:name + len(section) + 1] == section + b"\0":
            at = struct.unpack_from("<I", xbe, header + 12)[0]
            break
    else:
        return None
    form = struct.unpack_from("<I", xbe, at + 24)[0]
    if xbe[at:at + 4] != b"XPR0" or form >> 8 & 0xFF != 0x0C or form >> 20 & 15 != form >> 24 & 15:
        return None
    side = 1 << (form >> 20 & 15)
    data = at + struct.unpack_from("<I", xbe, at + 8)[0]
    return Image.frombytes("RGBA", (side, side), bytes(xbe[data:data + side * side // 2]), "bcn", 1).convert("RGB")


def round_one(p, side):
    """The picture's circle at another size, with nothing round it."""
    n = side * SAMPLES
    big = np.asarray(p.resize((n, n), Image.BILINEAR)).astype(np.float32)
    y, x = (np.mgrid[:n, :n] + 0.5) * p.width / n - p.width / 2
    inside = (np.hypot(x, y) <= p.width / 2 - 0.5).astype(np.float32)[..., None]

    def mean(a):
        return a.reshape(side, SAMPLES, side, SAMPLES, -1).mean((1, 3))

    cover = mean(inside)
    rgb = mean(big * inside) / np.maximum(cover, 1e-6)
    return Image.fromarray(np.rint(np.concatenate([rgb, cover * 255], -1)).astype(np.uint8), "RGBA")


def language(kernel, exe):
    """The one the exe's icon is in: in another, there would be two of it."""
    found = []
    kind = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p)
    module = kernel.LoadLibraryExW(exe, None, 2)  # as data
    if module:
        kernel.EnumResourceLanguagesW(module, GROUP, GROUP_NUMBER, kind(lambda m, t, n, lang, p: found.append(lang) or True), None)
        kernel.FreeLibrary(module)
    return found[0] if found else 0x409


def put(exe, images):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.LoadLibraryExW.restype = wintypes.HMODULE
    kernel.LoadLibraryExW.argtypes = wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD
    kernel.FreeLibrary.argtypes = (wintypes.HMODULE,)
    kernel.EnumResourceLanguagesW.argtypes = wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p
    kernel.BeginUpdateResourceW.restype = wintypes.HANDLE
    kernel.BeginUpdateResourceW.argtypes = wintypes.LPCWSTR, wintypes.BOOL
    kernel.UpdateResourceW.argtypes = (wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_char_p, wintypes.DWORD)
    kernel.EndUpdateResourceW.argtypes = wintypes.HANDLE, wintypes.BOOL
    lang = language(kernel, exe)
    update = kernel.BeginUpdateResourceW(exe, False)
    good = bool(update)
    rows = b""
    for number, image in enumerate(images, 1):
        png = io.BytesIO()
        image.save(png, "PNG")
        data = png.getvalue()
        good = good and kernel.UpdateResourceW(update, ICON, number, lang, data, len(data))
        rows += struct.pack("<4B2HIH", image.width % 256, image.height % 256, 0, 0, 1, 32, len(data), number)
    group = struct.pack("<3H", 0, 1, len(images)) + rows
    good = good and kernel.UpdateResourceW(update, GROUP, GROUP_NUMBER, lang, group, len(group))
    if not good or not kernel.EndUpdateResourceW(update, False):
        raise ctypes.WinError(ctypes.get_last_error())


def main():
    xbe_path, exe = sys.argv[1], os.path.abspath(sys.argv[2])
    with open(xbe_path, "rb") as f:
        xbe = f.read()
    title, save = picture(xbe, b"$$XTIMAGE"), picture(xbe, b"$$XSIMAGE")
    if not title and not save:
        sys.exit("default.xbe has no pictures")
    images = [round_one((save if side < WORDS_SHOW else title) or title or save, side) for side in SIZES]
    new, old = exe + ".new", exe + ".old"
    shutil.copy2(exe, new)
    put(new, images)
    if os.path.exists(old):
        os.remove(old)
    os.rename(exe, old)
    for i in range(TRIES):  # a scanner may hold the new file for a moment
        try:
            os.rename(new, exe)
            break
        except OSError:
            if i == TRIES - 1:
                os.rename(old, exe)
                raise
            time.sleep(0.5)
    try:
        os.remove(old)
    except OSError:
        pass  # it is running: the next start takes it away
    ctypes.windll.shell32.SHChangeNotify(0x08000000, 0, None, None)  # so that Explorer looks again
    print("the icon is in", exe)


if __name__ == "__main__":
    main()
