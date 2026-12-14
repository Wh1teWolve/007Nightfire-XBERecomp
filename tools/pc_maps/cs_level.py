"""What the levels of Valve's two engines have in common for us: their pictures, their sky, and the places a match needs."""
import os
import re
import numpy as np
from PIL import Image

SKIES = (("night|moon|dark|stars|black|space", "sky_dome_night"), ("dust|desert|des|sand|egypt|cx|italy", "sky_dome_island01"),
         ("snow|winter|ice|office|alpine", "sky_dome_romania"), ("rise|set|dawn|dusk|even|morning", "sky_dome_tokyo_sunrise_01"),
         ("rain|storm|gr[ea]y|cloud|overcast", "sky_dome_knox"))
HINTS = (("sand|dirt|mud", "grnd"), ("grass", "grass"), ("gravel", "gravel"), ("snow", "snow"), ("wood|crate|plank", "wood"), ("glass", "glass"),
         ("metal|vent|chain|computer|grate", "metal"), ("tile|porcelain", "tileflr"), ("plaster", "plaster"), ("concrete|rock|brick|boulder", "conc"), ("foliage", "foliage"))
DEFENDS, ATTACKS = "0", "1"  # the game's first side defends
SITES = ("func_bomb_target", "info_bomb_target", "func_hostage_rescue", "info_hostage_rescue", "hostage_entity", "info_hostage_spawn", "func_escapezone", "func_vip_safetyzone", "info_bomb_target_hint_A", "info_bomb_target_hint_B")


def entities_of(text):
    return [dict((k.lower(), v) for k, v in re.findall(r'"([^"\n]*)"\s+"([^"\n]*)"', m)) for m in re.findall(r"\{(.*?)\}", text, re.S)]


def vector(words, default=(0, 0, 0)):
    try:
        out = [float(x) for x in words.split()]
        return np.array(out if len(out) == 3 else default, float)
    except ValueError:
        return np.array(default, float)


def sky_for(name):
    return next((dome for words, dome in SKIES if re.search(words, name.lower())), "sky_dome_island01")


class Pictures:
    """The pictures a level's faces go by, put as files for convert.py, with how large each is."""

    def __init__(self, folder, most=256):
        self.folder, self.sizes, self.names = folder, {}, {}
        self.most, self.bytes = most, 0  # the longest side, and how much room all take in the game
        os.makedirs(os.path.join(folder, "cs"), exist_ok=True)

    def put(self, key, im, hint=""):
        """key: what tells it from all others. Returns its name."""
        if key not in self.names:
            clean = re.sub("[^a-z0-9]+", "_", key.lower()).strip("_")[-20:]
            name = f"cs/{len(self.names):03}_{hint + '_' if hint else ''}{clean}"
            even = lambda v: 2 ** int(np.clip(round(np.log2(max(v, 1))), 3, 8))
            less = min(1, self.most / max(im.size))
            im = im.resize((even(im.width * less), even(im.height * less)), Image.LANCZOS)
            self.bytes += im.width * im.height * 2 // 3
            im.save(os.path.join(self.folder, name + ".png"))
            self.names[key], self.sizes[name] = name, np.array(im.size, float)
        return self.names[key]

    def mixed(self, one, other, share):
        """A picture between two that are there, with that share of the other."""
        key = f"{one} {other} {share:.3f}"
        if key not in self.names:
            size = tuple(int(x) for x in np.maximum(self.sizes[one], self.sizes[other]))
            a, b = (Image.open(os.path.join(self.folder, n + ".png")).convert("RGB").resize(size, Image.LANCZOS) for n in (one, other))
            hint = os.path.basename(one).split("_")[1]
            self.put(key, Image.blend(a, b, share), hint if hint in {h for _, h in HINTS} else "")
        return self.names[key]

    def flat(self, key, colour, hint=""):
        return self.put(key, Image.new("RGB", (32, 32), tuple(int(np.clip(c, 8, 235)) for c in colour)), hint)


class Materials:
    """The Source engine's, as (picture's name, the second one it blends into or None, the kind of face)."""

    def __init__(self, files, pictures):
        self.files, self.pictures, self.known, self.missing = files, pictures, {}, set()

    def get(self, name, reflects=(0.3, 0.3, 0.3)):
        name = name.lower().replace("\\", "/")
        return self.known.get(name) or self.found(name, self.files.material(name), reflects)

    def found(self, name, said, reflects=(0.3, 0.3, 0.3)):
        if name in self.known:
            return self.known[name]
        told = said or {}
        base = told.get("$basetexture", "" if said else name)
        on = lambda k: told.get(k, "0") not in ("0", "")
        hint = next((h for words, h in HINTS if re.search(words, told.get("$surfaceprop", ""))), "")
        if re.search("water|slime", told.get("shader", "") + " " + name) and (not base or told.get("shader") == "water"):
            self.known[name] = self.pictures.flat(name, (60, 84, 92)), None, "water"
            return self.known[name]
        im, kind, second = self.files.texture(base) if base else None, "wld_lightmap", None
        if im is None:
            self.missing.add(name)
            if re.search("glass|window", name) and (on("$translucent") or not said):
                kind = "wld_glass"
            first = self.pictures.flat(name, np.clip(np.asarray(reflects, float), 0, 1) ** (1 / 2.2) * 255, hint)
        else:
            a = np.asarray(im)[..., 3]
            if on("$alphatest"):
                kind = "wld_masked"
            elif on("$translucent"):
                kind = "wld_glass" if hint == "glass" or ((a > 20) & (a < 220)).mean() > 0.6 else "wld_masked"
            holes = kind == "wld_masked"
            first = self.pictures.put(base + (" holes" if holes else ""), im if holes else im.convert("RGB"), hint)
            if "$basetexture2" in told and (other := self.files.texture(told["$basetexture2"])) is not None:
                second = self.pictures.put(told["$basetexture2"], other.convert("RGB"), hint)
        self.known[name] = first, second, kind
        return self.known[name]


def carry_over(entities, level, boxes, defends=("info_player_counterterrorist",), attacks=("info_player_terrorist",)):
    """The places of a Counter-Strike level that the game's modes are played at, under names fill.py and convert.py know.
    boxes: the least and the greatest corner of each model."""
    teams = {**dict.fromkeys(defends, DEFENDS), **dict.fromkeys(attacks, ATTACKS)}
    if not any(e.get("classname") in teams for e in entities):  # a map for CS:GO's arms race only
        teams = {"info_armsrace_counterterrorist": DEFENDS, "info_armsrace_terrorist": ATTACKS}
    placed, sites = [e for e in entities if "origin" in e], []
    for e in placed:
        name, turn = e.get("classname", ""), "0 %g 0" % vector(e.get("angles", e.get("angle", "") and f"0 {e['angle']} 0"))[1]
        if name in teams:
            level.entities.append({"classname": "info_player_deathmatch", "origin": e["origin"], "angles": turn, "team_no": teams[name]})
        elif name in ("info_player_deathmatch", "info_player_start", "info_deathmatch_spawn", "info_player_combine", "info_player_rebel"):
            level.entities.append({"classname": "info_player_start", "origin": e["origin"], "angles": turn})
    for e in entities:
        if e.get("classname") not in SITES:
            continue
        at = vector(e.get("origin", ""))
        if (m := re.fullmatch(r"\*(\d+)", e.get("model", ""))) and int(m[1]) < len(boxes):
            lo, hi = (np.asarray(x, float) for x in boxes[int(m[1])])
            at = at + [*(lo + hi)[:2] / 2, lo[2] + 24]
        if not any(np.linalg.norm(at - s) < 300 for s in sites):
            sites.append(at)
            level.entities.append({"classname": "info_custom_site", "origin": "%.1f %.1f %.1f" % tuple(at)})
