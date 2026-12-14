"""Makes what the FAMAS needs in a mission from your own copy of the game.

    python tools/famas/make_hands.py [--assets DIR] [--out DIR]

The FAMAS is held with the AIMS-20's arms and animations, which the missions load only in Countdown. This copies them,
and the shot that goes with them, to resources/xray/famas_hands.bin, and nightfire.exe adds them to the levels
of Phoenix Fire that have a FAMAS (src/game/mission_hands.cpp). It is the game's art: it stays out of git, and only your
own build has it. Needs what tools/wheel_icons/game does to unpack the game.
"""
import argparse
import os
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "wheel_icons", "game"))
import game_icons  # noqa: E402

LEVEL = "07000014.bin"  # Countdown's first part, which has the AIMS-20
BANK = 16  # of sounds, a match's
SHOT = 0x422  # the number of the one on a stand, whose long falling echo sounds like a laser's in quick bursts
SHOT_FROM, SHOT_HIGHER = 0x004, 1.07  # so the FAMAS in hand has the SG 552's, a little higher
RECORDS, RECORD = 0x18CFA0, 0x10C
AIMS, AIMS_GRENADE = 0x1A, 0x1B  # its two modes: the second one's reload takes the magazine behind the grip
FIGURE = range(0xA0, 0xE0, 4)  # the animations and the skeleton in a weapon's record
MODEL = "010001a3"  # its parts in the player's hands

ROW = 38  # of the archives' list of files: the name's checksum, then at 0x14 the size, flags, and which archive and where


class Archives:
    def __init__(self, assets):
        self.folder = os.path.join(assets, "eurocom")
        self.list = open(os.path.join(self.folder, "filesys.d00"), "rb").read(1 << 20)
        known = self.list.find(struct.pack("<I", zlib.crc32(LEVEL.encode())))
        if known < 0:
            sys.exit("the game's archives are not the ones this was made for")
        self.rows = {}
        for at in range(known % ROW, len(self.list) - ROW, ROW):
            self.rows.setdefault(struct.unpack_from("<I", self.list, at)[0], at)
        self.unpacker = game_icons.build_unpacker()

    def read(self, name):
        at = self.rows.get(zlib.crc32(name.encode()))
        if at is None:
            sys.exit(f"{name} was not found in the game's archives")
        size, packed = struct.unpack_from("<I", self.list, at + 0x14)[0], self.list[at + 0x1C] & 2
        number, start = struct.unpack_from("<II", self.list, at + 0x1E)
        archive = os.path.join(self.folder, f"filesys.d{number:02d}")
        if not packed:
            with open(archive, "rb") as f:
                f.seek(start)
                return f.read(size)
        out, listing = (os.path.join(game_icons.CACHE, n) for n in ("hands.tmp", "hands.txt"))
        with open(listing, "w") as f:
            f.write(f"{archive} {start} {out}\n")
        subprocess.run([self.unpacker, game_icons.CACHE, listing], capture_output=True, check=True)
        data = open(out, "rb").read()
        os.remove(out)
        return data


def entries(package):
    """A level's parts by their ids: the 14 bytes that list one, and its data."""
    head, count = struct.unpack_from("<II", package)
    out, at = {}, 0x20 + head
    for i in range(count):
        row = package[0x20 + 14 * i:0x20 + 14 * (i + 1)]
        size = struct.unpack_from("<I", row)[0]
        out[row[5:13].decode("latin1").lower()] = (row, package[at:at + size])
        at += size
    return out


def wanted(xbe, parts):
    """The ids of the AIMS-20's animations, each with the data it plays, its skeleton and its model."""
    at = game_icons.file_at(game_icons.xbe_sections(xbe), RECORDS)

    def field(weapon, offset):
        return f"{struct.unpack_from('<I', xbe, at + weapon * RECORD + offset)[0]:08x}"

    ids = {field(AIMS, f) for f in FIGURE} | {field(AIMS_GRENADE, 0xA4)}
    animations = sorted(i for i in ids if i.startswith("06") and i in parts)
    data = []
    for i in animations:
        of = parts[i][1]
        data += [f"0400{struct.unpack_from('<H', of, at)[0]:04x}" for at in (14,)]
    skeletons = sorted(i for i in ids if i.startswith("05") and i in parts)
    return sorted(set(data)) + [MODEL] + skeletons + animations


def sounds(archives):
    folder = f"english\\sb_{BANK // 8}\\sb_{BANK}."
    table, rows, data = (archives.read(folder + kind) for kind in ("sfx", "shf", "sbf"))
    count = struct.unpack_from("<I", table)[0]
    places = {i & 0xFFFFF: at for i, at in (struct.unpack_from("<II", table, 4 + 8 * k) for k in range(count))}
    sample = struct.unpack_from("<I", table, places[SHOT_FROM] + 68)[0]
    start, size, rate = struct.unpack_from("<3I", rows, 4 + 36 * sample + 4)
    return [struct.pack("<3I", SHOT, int(rate * SHOT_HIGHER), size) + data[start:start + size]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "xray"))
    args = ap.parse_args()
    game_icons.CACHE = os.path.join(REPO, "out", "famas")
    xbe = os.path.join(args.assets, "default.xbe")
    game_icons.make_blob(xbe)
    archives = Archives(args.assets)
    parts = entries(archives.read(LEVEL))
    ids = wanted(open(xbe, "rb").read(), parts)
    missing = [i for i in ids if i not in parts]
    if missing:
        sys.exit(f"the level has no {', '.join(missing)}")
    heard = sounds(archives)
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(args.out, "famas_hands.bin")
    with open(path, "wb") as f:
        f.write(b"NFH1" + struct.pack("<I", len(ids)) + b"".join(parts[i][0] for i in ids))
        f.write(b"".join(parts[i][1] for i in ids))
        f.write(struct.pack("<I", len(heard)) + b"".join(heard))
        print(f"{len(ids)} parts, {len(heard)} sounds, {f.tell()} bytes written to {path}")


if __name__ == "__main__":
    main()
