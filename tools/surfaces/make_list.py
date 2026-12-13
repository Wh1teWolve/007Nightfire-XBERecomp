"""Writes src/d3d/surface_list.inc: which of the game's textures are water, snow, marble, metal and so on.

    python tools/surfaces/make_list.py [--maps DIR]

It goes by the names the game's artists gave their textures (METALTHIN_..., STONE_marblefloor2), read from your own copy
of the game (assets/ by default) and from the PC maps when --maps names their folder. The list holds only each
texture's hash and its kind.
"""
import argparse
import collections
import os
import re
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "hd_textures"))
import textures

OUT = os.path.join(REPO, "src", "d3d", "surface_list.inc")

# found by what the levels draw with them: their names do not tell, or they are not solid
SEEN = {
    "Flake": ["208fcfac771226ee"],
    "Ripple": ["12854673e9ae28b0"],
    "Water": ["824fd8ca75d37652", "fb34094321cecdea", "e94f4b70be101793", "54cb548072182992", "51ae978aa9e5a8fa",
              "b14f3492db6a003a", "dbca7ace43ef281e", "3233c7e5de236830", "0cc3b23a90c70846", "5e56ff57d293be40",
              "470b50a79dbd0536", "97218b2399c35fb2", "49ddd2f745ed1c0c", "2ac618ecc97e5cd9", "ce410f6db68750e4",
              "babda090319029d3"],
}

# the gold PPK, the gold P99 and the Golden Gun, in the hand and on others
GOLD = re.compile(r"^(ppk_all|plastic_p99side|p99_\w+|plastic_dark_diamond|metal_dark_scuffed)_gold$|"
                  r"^gold(smooth|barrel|stipple|enbullet)$|^gg_(grip|barrel|case|trigger)_\d$", re.I)
# people, guns, pictures, lamps and what lies over other things
NONE = re.compile(r"_bmp|shadow|light|lite|lamp|sign|glass|text|logo|arrow|lines?\b|marking|overlay|smudge|stain|streak|"
                  r"screen|monitor|painting|pictureff|poster|label|button|guage|gauge|troop|head|hat\d|trouser|face|arms|"
                  r"legs|truck|lod\d|barrel|bullet|mag_|grip|sight|lens|alpha|carpet|fabric|curtain|sky|missing|"
                  r"^\{|paper|license|danger|hazard|plant|tree|foliage|statue|bust|maiden|fountain|panel_nasa", re.I)
SNOW = re.compile(r"^(?!.*(wall|column|arch|vent|gutter|_hit|flake|troop|head|hat|trouser)).*snow", re.I)
RULES = [(kind, re.compile(names, re.I)) for kind, names in (
    ("Polished", r"marb|polish|granite|ceramicth|floortile|tile_?floor|tileflr|woodfloor|wood_floor|black_?tiles|"
                 r"kitchentiles|subtletiles|helifloor|floorsilver"),
    ("Metal", r"metalth|^metal_(?!.*(grip|tile))|^metal|steel|treadplate"),
    ("Ground", r"grass|gravel|dirt|mud|^earth|ground(?!_crete|_tile)|^grnd|pebbles|^path|^road|asphalt|tarmac"),
    ("Stone", r"stone|concrete|conc\d|conc_|concfloor|brick|cobble|rock|plaster|^wall_|ground_|cliff|pavement"),
)]
SOLID = 250
MOST_CLEAR = 1 / 50
SMALLEST = 32


def kind_of(t):
    if t.flat or min(t.width, t.height) < SMALLEST:
        return None
    if GOLD.search(t.name) and "lens" not in t.name.lower():
        return "Gold"
    if SNOW.search(t.name):  # it lies over other ground too, with soft edges
        return "Snow"
    if NONE.search(t.name):
        return None
    kind = next((kind for kind, names in RULES if names.search(t.name)), None)
    return kind if kind and (textures.picture(t)[..., 3] < SOLID).mean() <= MOST_CLEAR else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"))
    ap.add_argument("--maps", help="the folder with the PC maps, when you have them")
    ap.add_argument("--names", action="store_true", help="print the names of each kind")
    args = ap.parse_args()
    found = {key: kind for kind, keys in SEEN.items() for key in keys}
    names = collections.defaultdict(set)
    for t in textures.once(textures.on_foot(os.path.abspath(args.assets), args.maps and os.path.abspath(args.maps))):
        kind = kind_of(t)
        if kind and f"{t.key:016x}" not in found:
            found[f"{t.key:016x}"] = kind
            names[kind].add(t.name)
    with open(OUT, "w", newline="\r\n") as f:
        f.write("// texture, kind (tools/surfaces/make_list.py)\n")
        f.writelines(f"    {{0x{key}, Kind::{kind}}},\n" for key, kind in sorted(found.items(), key=lambda i: i[::-1]))
    for kind, which in names.items():
        print(kind, len(which), " ".join(sorted(which)) if args.names else "")


if __name__ == "__main__":
    main()
