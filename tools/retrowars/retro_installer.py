"""Reads RetroWars's installer itself: running it needs a PowerShell and an MSI service, which Wine and Proton have only in
part. It is an Advanced Installer exe with an MSI, which names the files and folders, and one MSZIP cabinet of all of them."""

import struct
import zlib


END = b"ADVINSTSFX"
HEAD = 512  # bytes at the start of a file in it that are inverted, where its entry says so
LETTERS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._"
FREE = 0xFFFFFFFA  # sector numbers from here on are no sectors


class Part:
    """One of the files in the installer, to read as it was."""

    def __init__(self, source, start, size, inverted):
        self.source, self.start, self.size, self.inverted, self.at = source, start, size, inverted, 0

    def read(self, count):
        count = min(count, self.size - self.at)
        self.source.seek(self.start + self.at)
        data = self.source.read(count)
        if len(data) != count:
            raise ValueError("the installer ends too early")
        if self.inverted and self.at < HEAD:
            n = min(HEAD - self.at, count)
            data = bytes(b ^ 0xFF for b in data[:n]) + data[n:]
        self.at += count
        return data


def parts(source):
    """The files in it by name."""
    source.seek(0, 2)
    size = source.tell()
    source.seek(max(size - 128, 0))
    tail = source.read()
    end = tail.rfind(END)
    if end < 60:
        raise ValueError("the installer has no list of its files")
    table, count = struct.unpack_from("<I", tail, end - 44)[0], struct.unpack_from("<I", tail, end - 56)[0]
    source.seek(table)
    listing, at, found = source.read(size - table), 0, {}
    for _ in range(count):
        _, _, flags, length, start, letters = struct.unpack_from("<6I", listing, at)
        name = listing[at + 24:at + 24 + 2 * letters].decode("utf-16-le")
        at += 24 + 2 * letters
        found[name] = Part(source, start, length, flags == 2)
    return found


def streams(data):
    """The streams of a compound file, which an MSI is, by name."""
    if data[:8] != bytes.fromhex("d0cf11e0a1b11ae1"):
        raise ValueError("the installer's MSI cannot be read")
    size, small = 1 << struct.unpack_from("<H", data, 30)[0], 1 << struct.unpack_from("<H", data, 32)[0]
    directory, _, cutoff, small_fat, _, more = struct.unpack_from("<6I", data, 48)

    def sector(n):
        return data[(n + 1) * size:(n + 2) * size]

    def numbers(raw):
        return struct.unpack(f"<{len(raw) // 4}I", raw)

    fats = list(struct.unpack_from("<109I", data, 76))
    while more < FREE:
        *listed, more = numbers(sector(more))
        fats += listed
    fat = numbers(b"".join(sector(n) for n in fats if n < FREE))

    def chain(n, table, get):
        out = []
        while n < FREE:
            out.append(get(n))
            n = table[n]
        return b"".join(out)

    entries = chain(directory, fat, sector)
    smalls = numbers(chain(small_fat, fat, sector))
    found, pool = {}, b""
    for at in range(0, len(entries), 128):
        letters, kind = struct.unpack_from("<HB", entries, at + 64)
        start, length = struct.unpack_from("<IQ", entries, at + 116)
        length &= 0xFFFFFFFF
        if kind == 5:
            pool = chain(start, fat, sector)[:length]
        elif kind == 2:
            name = entries[at:at + letters - 2].decode("utf-16-le")
            found[stream_name(name)] = (start, length)
    return {name: (chain(start, fat, sector) if length >= cutoff else
                   chain(start, smalls, lambda n: pool[n * small:(n + 1) * small]))[:length]
            for name, (start, length) in found.items()}


def stream_name(name):
    """An MSI packs two letters of a stream's name in one; its tables' begin with a mark, here an exclamation mark."""
    out = ""
    for c in name:
        n = ord(c)
        if 0x3800 <= n < 0x4800:
            out += LETTERS[n - 0x3800 & 63] + LETTERS[n - 0x3800 >> 6]
        elif 0x4800 <= n < 0x4840:
            out += LETTERS[n - 0x4800]
        else:
            out += "!" if n == 0x4840 else c
    return out


def tables(data, wanted):
    """Those tables of an MSI, each as its rows by column name."""
    held = streams(data)
    pool, text = held["!_StringPool"], held["!_StringData"]
    code, *_ = struct.unpack_from("<I", pool)
    wide = 3 if code >> 31 else 2  # bytes that say which string
    page = code & 0x7FFFFFFF
    codec = "utf-8" if page == 65001 else f"cp{page}" if page else "cp1252"
    strings, at, put = [""], 4, 0
    while at < len(pool):
        length, uses = struct.unpack_from("<HH", pool, at)
        at += 4
        if not length and uses:  # a long one, whose length follows
            length, = struct.unpack_from("<I", pool, at)
            at += 4
        strings.append(text[put:put + length].decode(codec, "replace"))
        put += length

    def rows(raw, columns):
        """columns: each one's name and how many bytes its number has, 0 for a string. They are stored one after another."""
        count = len(raw) // sum(n or wide for _, n in columns)
        out, at = [], 0
        for _, n in columns:
            step = n or wide
            values = [int.from_bytes(raw[i:i + step], "little") for i in range(at, at + step * count, step)]
            out.append([v - (1 << 8 * n - 1) for v in values] if n else [strings[v] for v in values])
            at += step * count
        return [dict(zip([name for name, _ in columns], row)) for row in zip(*out)]

    columns = {}
    for row in rows(held["!_Columns"], [("table", 0), ("number", 2), ("name", 0), ("type", 2)]):
        kind = row["type"] & 0xFFFF
        columns.setdefault(row["table"], []).append((row["number"], row["name"], 0 if kind & 0x800 else 4 if kind & 0xFF == 4 else 2))
    return {name: rows(held["!" + name], [column[1:] for column in sorted(columns[name])]) for name in wanted}


def places(msi):
    """Where each file goes, below the folder it is installed in, by its name in the cabinet."""
    read = tables(msi, ("File", "Component", "Directory"))
    folders = {row["Directory"]: row for row in read["Directory"]}

    def long(name):  # "SHORT~1|the long name", for the installation and, after a colon, for the source
        return name.split(":")[0].split("|")[-1]

    def path(folder):
        out = []
        while folder in folders and folders[folder]["Directory_Parent"] not in ("", folder):
            name = long(folders[folder]["DefaultDir"])
            if name != "." and folder != "APPDIR":
                out.insert(0, name)
            folder = folders[folder]["Directory_Parent"]
        return out

    homes = {row["Component"]: path(row["Directory_"]) for row in read["Component"]}
    found = {}
    for row in read["File"]:
        names = [*homes[row["Component_"]], long(row["FileName"])]
        if any(name in ("", ".", "..") or set(name) & set('/\\:*?"<>|') for name in names):
            raise ValueError(f"unsafe path in the installer: {'/'.join(names)}")
        found[row["File"]] = names
    return found


def unpack_cabinet(cab, places, out):
    """Writes the files of the one folder of an MSZIP cabinet as they come."""
    head = cab.read(36)
    magic, _, _, _, _, _, _, _, folders, count, flags = struct.unpack_from("<4sIIIIIBBHHH", head)
    if magic != b"MSCF" or folders != 1 or flags:
        raise ValueError("the installer's cabinet is not as expected")
    start, blocks, kind = struct.unpack("<IHH", cab.read(8))
    if kind & 15 != 1:
        raise ValueError("the installer's cabinet is not as expected")
    listing, at, files = cab.read(start - 44), 0, []
    for _ in range(count):
        size, offset = struct.unpack_from("<II", listing, at)
        end = listing.index(b"\0", at + 16)
        files.append((offset, size, listing[at + 16:end].decode("utf-8", "replace")))
        at = end + 1
    files.sort()
    made, block, begin, used = set(), b"", 0, 0  # begin: where the block is in all the files' bytes
    for offset, size, name in files:
        if name not in places:
            raise ValueError(f"the installer does not say where {name} goes")
        target = out.joinpath(*places[name])
        if target.parent not in made:
            target.parent.mkdir(parents=True, exist_ok=True)
            made.add(target.parent)
        with target.open("wb") as file:
            at, end = offset, offset + size
            while at < end:
                while at >= begin + len(block):
                    if used == blocks:
                        raise ValueError("the installer's cabinet ends too early")
                    begin, used = begin + len(block), used + 1
                    _, packed, length = struct.unpack("<IHH", cab.read(8))
                    data = cab.read(packed)
                    if data[:2] != b"CK":
                        raise ValueError("the installer's cabinet is damaged")
                    block = zlib.decompressobj(-15, zdict=block).decompress(data[2:])
                    if len(block) != length:
                        raise ValueError("the installer's cabinet is damaged")
                piece = block[at - begin:end - begin]
                file.write(piece)
                at += len(piece)


def unpack_installer(installer, out):
    with open(installer, "rb") as source:
        found = parts(source)
        msis, cabs = ([part for name, part in found.items() if name.lower().endswith(end) and "\\" not in name] for end in (".msi", ".cab"))
        if len(msis) != 1 or len(cabs) != 1:
            raise ValueError("the installer does not hold one MSI and one cabinet")
        unpack_cabinet(cabs[0], places(msis[0].read(msis[0].size)), out)
