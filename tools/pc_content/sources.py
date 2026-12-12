"""Where everything is read from: the PC version's disc, and the Xbox version's archives in assets/."""
import glob
import io
import os
import re
import struct
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
CACHE = os.path.join(REPO, ".local", "pc_content")  # about 1 GB, which a second run reads again
for tool in ("xray", "hd_textures", "pc_maps"):
    sys.path.insert(0, os.path.join(REPO, "tools", tool))
import make_xray  # noqa: E402  (the disc and its archive)
from textures import game_icons  # noqa: E402  (the unpacker)

SECTOR = 0x800

ENTRIES, ENTRY = 0x20, 14  # a package's list: size, kind, name
MAP = 1  # the kind that is the level itself, a package's last


class PcDisc:
    """The PC version's files by their lower case path, from its disc image, its drive or folder, or its assets.007."""

    def __init__(self, source):
        start = 0
        if os.path.isdir(source):
            source = next((p for p in (os.path.join(source, *parts, "assets.007") for parts in (
                ("Nightfire", "bond"), ("bond",), ())) if os.path.exists(p)), None) or sys.exit(
                    "no Nightfire\\bond\\assets.007 in that folder")
            self.file = open(source, "rb")
        else:
            self.file = open(source, "rb")
            if source.lower().endswith(".iso"):
                start, _ = make_xray.iso_file(self.file, make_xray.ARCHIVE)
        self.files = make_xray.archive_files(self.file, start)
        self.textures = {}
        for path in self.files:
            if path.startswith("models/textures/"):
                self.textures.setdefault(os.path.splitext(os.path.basename(path))[0], path)

    def read(self, path):
        entry = self.files.get(path.lower())
        if not entry:
            sys.exit(f"{path} is not on this PC disc")
        return make_xray.read_file(self.file, entry)

    def model(self, name):
        return self.read(f"models/{name}.mdl")

    def picture(self, path):
        return Image.open(io.BytesIO(self.read(path)))

    def texture(self, name):
        """A model's texture, whatever kind of picture it is."""
        return self.picture(self.textures[name.lower()])

    def extract(self, folder, which):
        """The files whose path the pattern fits, into a folder, for tools that read them from there."""
        for path in self.files:
            to = os.path.join(folder, *path.split("/"))
            if re.match(which, path) and not os.path.exists(to):
                os.makedirs(os.path.dirname(to), exist_ok=True)
                data = self.read(path)
                with open(to + ".part", "wb") as f:
                    f.write(data)
                os.replace(to + ".part", to)
        return folder


class Package:
    """One of the Xbox version's unpacked files: a level with all it uses."""

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        self.level, self.map = None, None
        head, count = struct.unpack_from("<II", self.data)
        if count and head == (count * ENTRY + 31) // 32 * 32 and len(self.data) > ENTRIES + head:
            row = ENTRIES + ENTRY * (count - 1)
            size, kind = struct.unpack_from("<IB", self.data, row)
            if kind == MAP:
                at = ENTRIES + head + sum(struct.unpack_from("<I", self.data, ENTRIES + ENTRY * i)[0] for i in range(count - 1))
                self.level = self.data[row + 5:row + 13].decode("latin1")
                self.map = self.data[at:at + size]

    def meshes(self):
        """The places of its skinned meshes."""
        for m in re.finditer(b"KXE\x06", self.data):
            if struct.unpack_from("<I", self.data, m.start() + 0x1C)[0] == 1:
                yield m.start()

    def mesh(self, vertices, indices):
        """The first mesh with that many."""
        return next((o for o in self.meshes() if struct.unpack_from("<2I", self.data, o + 8) == (vertices, indices)), None)

    def mesh_numbered(self, number):
        return next((o for o in self.meshes() if struct.unpack_from("<I", self.data, o + 4)[0] == number), None)

    def textures(self):
        """(offset, width, height) of each, in the file's order."""
        return [(m.start(), *struct.unpack_from("<2I", self.data, m.start() + 12)) for m in re.finditer(b"KXT\x06", self.data)]


FRONTEND = "0100009a"
MATCHES = ("010000f9", "010000fa", "010000fd", "01000100", "010000ff", "01000102", "0100013c", "0100016e")


class Xbox:
    """The Xbox version's levels, unpacked once by the game's own code."""

    def __init__(self, assets):
        self.assets, self.packages = assets, {}
        folder = os.path.join(CACHE, "xbox")
        if not os.path.exists(os.path.join(folder, "done")):
            unpack(assets, folder)
        for path in sorted(glob.glob(os.path.join(folder, "*.bin"))):
            p = Package(path)
            if p.level:
                self.packages[p.level] = p

    def level(self, name):
        return self.packages.get(name) or sys.exit(f"level {name} is not in the Xbox game files")

    def missions(self):
        """The missions' levels, in the archives' order."""
        return [p for name, p in self.packages.items() if name != FRONTEND and name not in MATCHES]


def unpack(assets, folder):
    """Each level in eurocom/filesys.d00 and on, as NN_offset.bin."""
    os.makedirs(folder, exist_ok=True)
    game_icons.CACHE = folder
    game_icons.make_blob(os.path.join(assets, "default.xbe"))
    exe = game_icons.build_unpacker()
    listing = os.path.join(folder, "list.txt")
    for number, archive in enumerate(sorted(glob.glob(os.path.join(assets, "eurocom", "filesys.d[0-9][0-9]")))):
        print("unpacking", os.path.basename(archive), flush=True)
        lines, at = [], 0
        with open(archive, "rb") as f:
            while head := f.read(SECTOR):
                if head[:4] == b"KXC\x04" and head[8:11] == b"EDL":
                    lines.append(f"{archive} {at} {os.path.join(folder, f'{number:02}_{at:08x}.bin')}\n")
                at += SECTOR
        with open(listing, "w") as f:
            f.writelines(lines)
        out = subprocess.run([exe, folder, listing], capture_output=True, text=True, check=True).stdout
        for line in out.splitlines():
            path, _, good = line.rsplit(" ", 2)
            if good != "1":
                sys.exit(f"{os.path.basename(path)} did not unpack: is the game's copy complete?")
            if not Package(path).level:
                os.remove(path)
    open(os.path.join(folder, "done"), "w").close()
