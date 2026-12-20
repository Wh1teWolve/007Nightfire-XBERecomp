"""A reader of binary FBX files, enough for one static mesh: its nodes, their properties and arrays."""
import struct
import zlib

import numpy as np

_ARRAY = {"f": "<f4", "d": "<f8", "l": "<i8", "i": "<i4", "b": "u1"}


class Node:
    def __init__(self, name, props, children):
        self.name, self.props, self.children = name, props, children

    def find(self, name):
        return next((c for c in self.children if c.name == name), None)

    def all(self, name):
        return [c for c in self.children if c.name == name]


def _prop(b, p):
    t = chr(b[p])
    p += 1
    if t in "YCILFD":
        fmt = {"Y": "<h", "C": "<?", "I": "<i", "L": "<q", "F": "<f", "D": "<d"}[t]
        return struct.unpack_from(fmt, b, p)[0], p + struct.calcsize(fmt)
    if t in "SR":
        n = struct.unpack_from("<I", b, p)[0]
        raw = b[p + 4:p + 4 + n]
        return (raw.decode("utf-8", "replace") if t == "S" else raw), p + 4 + n
    count, encoding, size = struct.unpack_from("<3I", b, p)
    raw = b[p + 12:p + 12 + size]
    if encoding:
        raw = zlib.decompress(raw)
    return np.frombuffer(raw, _ARRAY[t], count).copy(), p + 12 + size


def read(path):
    b = open(path, "rb").read()
    if not b.startswith(b"Kaydara FBX Binary"):
        raise ValueError("not a binary FBX file")
    version = struct.unpack_from("<I", b, 23)[0]
    wide = version >= 7500
    head = "<3Q" if wide else "<3I"
    blank = struct.calcsize(head) + 1

    def node(p):
        end, count, _ = struct.unpack_from(head, b, p)
        p += struct.calcsize(head)
        if end == 0:
            return None, p
        n = b[p]
        name = b[p + 1:p + 1 + n].decode()
        p += 1 + n
        props = []
        for _ in range(count):
            v, p = _prop(b, p)
            props.append(v)
        children = []
        while p < end - (blank if end - p >= blank else 0) and p < end:
            c, p = node(p)
            if c is None:
                break
            children.append(c)
        return Node(name, props, children), end

    top, p = [], 27
    while p < len(b) - blank:
        n, p = node(p)
        if n is None:
            break
        top.append(n)
    return Node("", [], top)
