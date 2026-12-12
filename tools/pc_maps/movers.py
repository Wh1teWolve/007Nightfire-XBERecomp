"""What moves in a PC level when a button is pressed: trapdoors, roll doors, crushers, bookcases, lifts, and the buttons.

All become doors of the Xbox version, which slide along a track and open together with those of their group. Where the
PC version starts one later than another, the late one's track begins with standing still."""
import numpy as np

import pcbsp

# in a door's tenth property, beside convert.py's: pc_maps.cpp moves it, and it is pressed, is stepped into, kills whom
# it closes on, stops at every place of its track, never stops, slides away under whom it carries
MOVES, BUTTON, TRIGGER, CRUSHES, LIFT, SPINS, DROPS = 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000
PART = 0.25  # seconds between two places on a track that is not one straight move


def flags(e):
    return int(e.get("spawnflags", e.get("Spawnflags", 0)))


def heading(e):
    """The way a PC door or button slides; -1 and -2 are up and down."""
    a = float(e.get("angles", "0 0 0").split()[1])
    return np.array([0, 0, 1.0]) if a == -1 else np.array([0, 0, -1.0]) if a == -2 else np.array([np.cos(np.radians(a)), np.sin(np.radians(a)), 0])


def slide(e, size, lip):
    way = heading(e)
    return way * max(0, abs(way) @ size - float(e.get("lip", lip)))


def swing(e, bits):
    """(axis, degrees) of a thing that turns."""
    x, y, back = bits
    axis = [1.0, 0, 0] if flags(e) & x else [0, 1.0, 0] if flags(e) & y else [0, 0, 1.0]
    return np.array(axis), float(e.get("distance", 90)) * (-1 if flags(e) & back else 1)


class Mover:
    def __init__(self, e, m):
        self.e, self.m = e, m
        self.stops = [(0.0, np.zeros(3), 0.0)]  # seconds, moved by, turned by (degrees)
        self.axis = np.array([0, 0, 1.0])
        self.start = np.zeros(3)  # from where it is drawn to where it starts
        self.button = "button" in e["classname"] or e["classname"].startswith("trigger")
        self.bits, self.group, self.late = MOVES | (BUTTON if "button" in e["classname"] else TRIGGER if self.button else 0), 0, 0.0
        self.hold = float(e.get("wait", 4))

    def to(self, seconds, by, degrees=0.0):
        self.stops.append((self.stops[-1][0] + max(seconds, 0.05), np.asarray(by, float), degrees))

    @property
    def code(self):
        """Its group, and how long it stays: in half seconds, 255 until pressed again."""
        return self.group | (255 if self.hold < 0 else min(254, max(1, round(self.hold * 2)))) << 8

    @property
    def seconds(self):
        return self.late + self.stops[-1][0]

    def keys(self):
        """Its places at even times: moved by, turned by."""
        if self.bits & SPINS:
            return [(np.zeros(3), self.stops[1][2] * i / 12) for i in range(13)]
        if self.bits & LIFT or len(self.stops) == 2 and not self.late:
            return [(p, a) for _, p, a in self.stops]
        at = [0.0, *[self.late + s[0] for s in self.stops]]
        by, turned = [np.zeros(3), *[s[1] for s in self.stops]], [0.0, *[s[2] for s in self.stops]]
        times = np.linspace(0, self.seconds, int(np.ceil(self.seconds / PART)) + 1)
        return [(np.array([np.interp(t, at, [p[i] for p in by]) for i in range(3)]), float(np.interp(t, at, turned))) for t in times]


def train(e, entities, middle):
    corners = {c["targetname"]: c for c in entities if c["classname"] == "path_corner"}
    place = lambda c: np.array([float(x) for x in c["origin"].split()])
    out = Mover(e, int(e["model"][1:]))
    c = corners.get(e.get("target"))
    if c is None:
        return None
    first, speed, seen = place(c), float(e.get("speed", 100)), []
    out.start = first - middle
    waits = []
    while c is not None and c["targetname"] not in seen:
        seen.append(c["targetname"])
        nxt = corners.get(c.get("target"))
        if nxt is None or any(np.allclose(place(nxt) - first, p) for _, p, _ in out.stops):
            break  # from here it goes back
        wait = float(c.get("wait", 0))
        if wait > 5:
            break
        waits.append(flags(c) & 1)
        last = out.stops[-1][1]
        if wait > 0:
            out.to(wait, last)
        out.to(np.linalg.norm(place(nxt) - first - last) / speed, place(nxt) - first)
        c = nxt
    out.hold = float(c.get("wait", 4))
    if len(waits) > 2 and all(waits):
        out.bits |= LIFT
    return out if len(out.stops) > 1 else None


def find(lv, origin, walked):
    """The level's movers; walked(e, size) tells the doors convert.py hangs by itself."""
    named, buttons, spins = {}, [], []
    for e in lv.entities:
        if not e.get("model", "").startswith("*"):
            continue
        what, m = e["classname"], int(e["model"][1:])
        lo, hi = np.array(lv.models[m][:3]), np.array(lv.models[m][3:6])
        out = None
        if what == "func_door" and not walked(e, hi - lo):
            by = slide(e, hi - lo, 8)
            out = Mover(e, m)
            out.to(np.linalg.norm(by) / float(e.get("speed", 100)), by)
            if flags(e) & 32:
                out.hold = -1
            if float(e.get("dmg", 0)) >= 100 and (hi - lo).min() > 60:
                out.bits |= CRUSHES
            if hi[2] - lo[2] < 24 and not by[2]:
                out.bits |= DROPS
        elif what == "func_door_rotating" and not walked(e, hi - lo) and "targetname" in e and "sculpt" not in e["targetname"]:
            out = Mover(e, m)
            out.axis, turned = swing(e, (64, 128, 2))
            out.to(abs(turned) / float(e.get("speed", 100)), np.zeros(3), turned)
        elif what == "func_train":
            out = train(e, lv.entities, (lo + hi) / 2 + origin(e))
        elif what == "func_button":
            out = Mover(e, m)
            out.to(0.2, np.zeros(3) if flags(e) & 1 else slide(e, hi - lo, 4))
        elif what == "func_rot_button":
            out = Mover(e, m)
            out.axis, turned = swing(e, (64, 128, 2))
            out.to(abs(turned) / float(e.get("speed", 100)), np.zeros(3), turned)
        elif what == "func_rotating" and flags(e) & 1:  # 1 turning from the start
            out = Mover(e, m)
            out.axis, _ = swing(e, (4, 8, 2))
            out.bits |= SPINS
            out.to(360 / float(e.get("speed", 100)), np.zeros(3), -360 if flags(e) & 2 else 360)
            spins.append(out)
            continue
        elif what == "trigger_multiple":
            out = Mover(e, m)
            out.to(0.2, np.zeros(3))
        if out and out.button:
            buttons.append(out)
        elif out and "targetname" in e:
            named.setdefault(e["targetname"], []).append(out)

    def started(name, late, seen):
        """What a signal starts, and after how many seconds."""
        if name in seen:
            return []
        out = [(x, late) for x in named.get(name, [])]
        for e in lv.entities:
            if e.get("targetname") != name or e["classname"] not in ("trigger_relay", "multi_manager", "multisource"):
                continue
            if "target" in e:
                out += started(e["target"], late + float(e.get("delay", 0)), seen + [name])
            if e["classname"] == "multi_manager":
                for k, v in e.items():
                    if k not in ("classname", "targetname", "target", "origin", "angles") and v.replace(".", "").isdigit():
                        out += started(k.split("#")[0], late + float(v), seen + [name])
        return out

    groups = {}
    for b in buttons:
        found = {}
        for x, late in started(b.e.get("target"), 0.0, []):
            found[x.m] = (x, min(late, found.get(x.m, (0, 1e9))[1]))
        if found:
            g = groups.setdefault(tuple(sorted(found)), [])
            g.append(b)
            for x, late in found.values():
                if x not in g:
                    x.late = late
                    g.append(x)
    for number, g in enumerate(groups.values(), 1):
        stays = any(x.hold < 0 for x in g if not x.button)
        lift = any(x.bits & LIFT for x in g)
        until = 2.0 if lift else max(x.seconds + x.hold for x in g if not x.button)
        for x in g:
            x.group = number
            x.hold = -1 if stays else max(until - x.seconds, 1)
    return {x.m: x for x in [*spins, *[x for g in groups.values() for x in g]]}
