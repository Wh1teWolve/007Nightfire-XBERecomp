"""What maps are made with, from your own copies of both games: the PC version's pictures and models, and the Xbox level
a map borrows the rest from. Unpacked once into .local/pc_files, which git leaves out."""
import os
import struct
import subprocess
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path += [os.path.join(REPO, "tools", "xray"), os.path.join(REPO, "tools", "wheel_icons", "game")]
MAP = 0x01000100  # the map of Phoenix Base, level 07000026, as in src/game/pc_maps.cpp
NEEDED = "textures", "models", "phoenix.map"


def there(folder):
    return all(os.path.exists(os.path.join(folder, n)) for n in NEEDED)


def pc_files(source, folder):
    import make_xray as disc
    with open(source, "rb") as f:
        start = disc.iso_file(f, disc.ARCHIVE)[0] if source.lower().endswith(".iso") else 0
        count = 0
        for name, entry in disc.archive_files(f, start).items():
            if not name.startswith(("textures/", "models/")) or ".." in name or ":" in name:
                continue
            path = os.path.join(folder, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as o:
                o.write(disc.read_file(f, entry))
            count += 1
    print(count, "of the PC version's files unpacked")


def borrowed_map(assets, folder):
    """The map of the Xbox level, out of its package."""
    import game_icons as game
    game.CACHE = os.path.join(folder, "unpack")
    os.makedirs(game.CACHE, exist_ok=True)
    game.make_blob(os.path.join(assets, "default.xbe"))
    exe = game.build_unpacker()
    for part in range(100):
        archive = os.path.join(assets, "eurocom", "filesys.d%02d" % part)
        if not os.path.exists(archive):
            break
        lines = []
        with open(archive, "rb") as f:
            for at in range(0, os.path.getsize(archive), 0x800):
                f.seek(at)
                head = f.read(12)
                if head[:4] == b"KXC\x04" and head[8:11] == b"EDL":
                    lines.append(f"{archive} {at} {os.path.join(game.CACHE, 'f%02d_%08x.bin' % (part, at))}\n")
        listing = os.path.join(game.CACHE, "list.txt")
        open(listing, "w").writelines(lines)
        out = subprocess.run([exe, game.CACHE, listing], capture_output=True, text=True, check=True).stdout
        found = None
        for line in out.splitlines():
            path = line.split()[0]
            found = found or map_in(open(path, "rb").read())
            os.remove(path)
        if found:
            open(os.path.join(folder, "phoenix.map"), "wb").write(found)
            return print("the borrowed level:", len(found), "bytes")
    raise SystemExit("the level to borrow from is not in " + assets)


def map_in(b):
    """The map of an unpacked package, its last entry, if it is the borrowed level's."""
    if len(b) < 0x40:
        return None
    start, count = struct.unpack_from("<2I", b)
    if not 0 < count < 5000 or 0x20 + 14 * count > len(b):
        return None
    entries = [struct.unpack_from("<IB", b, 0x20 + 14 * i) for i in range(count)]
    at, (size, kind) = 0x20 + start + sum(n for n, _ in entries[:-1]), entries[-1]
    found = b[at:at + size]
    return found if kind == 1 and len(found) == size > 16 and struct.unpack_from("<I", found, 8)[0] == MAP else None
