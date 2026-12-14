"""Reads the files of an Xbox disc image (XDVDFS), as it is or with the video part of a whole disc before it."""
import os
import struct

SECTOR = 0x800
STARTS = (0, 0x18300000, 0x0FD90000, 0x02080000)  # where the game's part begins, by how the disc was read
MAGIC = b"MICROSOFT*XBOX*MEDIA"
FOLDER = 0x10
NONE = 0xFFFF


class XboxDisc:
    """The files by their lower case path: where they are in the image, and their size."""

    def __init__(self, path):
        self.file = open(path, "rb")
        for start in STARTS:
            self.file.seek(start + 32 * SECTOR)
            head = self.file.read(28)
            if head[:20] == MAGIC:
                break
        else:
            raise ValueError("not an Xbox disc image")
        self.start, self.files = start, {}
        self._folder("", *struct.unpack_from("<2I", head, 20))

    def _folder(self, path, sector, size):
        self.file.seek(self.start + sector * SECTOR)
        table = self.file.read(size)
        todo, seen = [0] if size else [], set()
        while todo:
            at = todo.pop()
            if at in seen or at + 14 > len(table):
                continue
            seen.add(at)
            left, right, first, length, kind, letters = struct.unpack_from("<2H2I2B", table, at)
            if left == NONE:
                continue
            todo += [n * 4 for n in (left, right) if n]
            name = path + table[at + 14:at + 14 + letters].decode("latin1")
            if kind & FOLDER:
                self._folder(name + "/", first, length)
            else:
                self.files[name.lower()] = (name, self.start + first * SECTOR, length)

    def copy(self, key, folder, tell=lambda n: None):
        name, at, size = self.files[key]
        to = os.path.join(folder, *name.split("/"))
        if os.path.exists(to) and os.path.getsize(to) == size:
            return tell(size)
        os.makedirs(os.path.dirname(to), exist_ok=True)
        self.file.seek(at)
        with open(to + ".part", "wb") as out:
            while size:
                data = self.file.read(min(size, 8 << 20))
                if not data:
                    raise ValueError("the disc image ends too soon: is it complete?")
                out.write(data)
                size -= len(data)
                tell(len(data))
        os.replace(to + ".part", to)
