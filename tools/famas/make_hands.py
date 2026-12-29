"""Makes what the FAMAS needs in a mission from your own copy of the game.

    python tools/famas/make_hands.py [--assets DIR] [--out DIR]

The FAMAS is held with the AIMS-20's arms and animations, which the missions load only in Countdown. This copies them,
and the shot that goes with them, to resources/xray/famas_hands.bin, and nightfire.exe adds them to the levels
of Phoenix Fire that have a FAMAS (src/game/mission_hands.cpp). So with Bond's phone, for the levels without the
grapple it was: its model, arms and animations go to phone_hands.bin. And with the MP5K's silencer going on and off,
which the Ruger MP9 has too: silencer_hands.bin, for the levels without an MP5K (src/game/mp9_silencer.cpp). It is the game's art: it stays out of git, and only your
own build has it. Needs what tools/wheel_icons/game does to unpack the game.
"""
import argparse
import os
import struct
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

PHONE_LEVEL = "07000005.bin"  # Phoenix Rising's first part, which has the grapple
PHONE_MODEL = "01000101"
# held, taken out and put away, and the skeleton; then the grapple's shot and the end of it, for The Exchange's hall
# (src/game/wall_hook.cpp)
PHONE_FIGURE = {"060004a7", "060004a9", "060004a8", "05000044", "060004a6", "060004a5"}
PHONE_BANK, PHONE_SOUNDS = 3, (0x5CA, 0x5CB, 0x1F5, 0x28D)  # opening and closing it; the grapple's shot, and its hook on a wall
# the radio's short tone, which starts each hint of The Nightshift, is heard as a call comes in (src/game/phone_calls.cpp)
CALL_LEVEL_BANK, CALL_HINT, CALL_TONE, CALL_SECONDS = 19, 0x481, 0xFFFFE, 0.3

SILENCER_LEVEL = "07000004.bin"  # one with the MP5K
SILENCER_FIGURE = {"0600056d", "0600056e"}  # its silencer goes on, and off
SILENCED_SHOT = 0x1FB  # its shot with it on, which only the matches' sounds have
SILENCER_CLICKS = (0x28E, 0x28F, 0x290)  # what those animations play as it goes on and off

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
        out = os.path.join(game_icons.CACHE, "hands.tmp")
        game_icons.unpack(archive, [(start, out)])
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


def aims_figure(xbe):
    """The ids of the AIMS-20's animations and its skeleton."""
    at = game_icons.file_at(game_icons.xbe_sections(xbe), RECORDS)

    def field(weapon, offset):
        return f"{struct.unpack_from('<I', xbe, at + weapon * RECORD + offset)[0]:08x}"

    return {field(AIMS, f) for f in FIGURE} | {field(AIMS_GRENADE, 0xA4)}


def wanted(parts, ids, model):
    """A figure's animations, each with the data it plays, its skeleton and its model."""
    animations = sorted(i for i in ids if i.startswith("06") and i in parts)
    data = []
    for i in animations:
        of = parts[i][1]
        data += [f"0400{struct.unpack_from('<H', of, at)[0]:04x}" for at in (14,)]
    skeletons = sorted(i for i in ids if i.startswith("05") and i in parts)
    return sorted(set(data)) + ([model] if model else []) + skeletons + animations


def bank(archives, number):
    folder = f"english\\sb_{number // 8}\\sb_{number}."
    table, rows, data = (archives.read(folder + kind) for kind in ("sfx", "shf", "sbf"))
    count = struct.unpack_from("<I", table)[0]
    places = {i & 0xFFFFF: at for i, at in (struct.unpack_from("<II", table, 4 + 8 * k) for k in range(count))}

    def sound(number, called, higher=1.0, seconds=None):
        sample = struct.unpack_from("<I", table, places[number] + 68)[0]
        start, size, rate = struct.unpack_from("<3I", rows, 4 + 36 * sample + 4)
        if seconds:  # its start alone: 64 samples to a block of 36 bytes
            size = min(size, int(rate * seconds / 64 + 1) * 36)
        return struct.pack("<3I", called, int(rate * higher), size) + data[start:start + size]

    return sound


def sounds(archives):
    return [bank(archives, BANK)(SHOT_FROM, SHOT, SHOT_HIGHER)]


def silencer_sounds(archives):
    sound = bank(archives, BANK)
    return [sound(number, number) for number in (SILENCED_SHOT, *SILENCER_CLICKS)]


def phone_sounds(archives):
    sound = bank(archives, PHONE_BANK)
    tone = bank(archives, CALL_LEVEL_BANK)(CALL_HINT, CALL_TONE, seconds=CALL_SECONDS)
    return [sound(number, number) for number in PHONE_SOUNDS] + [tone]


def write(path, archives, level, figure, model, heard):
    parts = entries(archives.read(level))
    ids = wanted(parts, figure, model)
    missing = [i for i in ids if i not in parts]
    if missing:
        sys.exit(f"the level has no {', '.join(missing)}")
    with open(path, "wb") as f:
        f.write(b"NFH1" + struct.pack("<I", len(ids)) + b"".join(parts[i][0] for i in ids))
        f.write(b"".join(parts[i][1] for i in ids))
        f.write(struct.pack("<I", len(heard)) + b"".join(heard))
        print(f"{len(ids)} parts, {len(heard)} sounds, {f.tell()} bytes written to {path}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the game's extracted files")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "xray"))
    args = ap.parse_args()
    game_icons.CACHE = os.path.join(REPO, ".local", "famas")
    xbe = os.path.join(args.assets, "default.xbe")
    game_icons.make_blob(xbe)
    archives = Archives(args.assets)
    xbe = open(xbe, "rb").read()
    os.makedirs(args.out, exist_ok=True)
    write(os.path.join(args.out, "famas_hands.bin"), archives, LEVEL, aims_figure(xbe), MODEL, sounds(archives))
    write(os.path.join(args.out, "phone_hands.bin"), archives, PHONE_LEVEL, PHONE_FIGURE, PHONE_MODEL, phone_sounds(archives))
    write(os.path.join(args.out, "silencer_hands.bin"), archives, SILENCER_LEVEL, SILENCER_FIGURE, None, silencer_sounds(archives))


if __name__ == "__main__":
    main()
