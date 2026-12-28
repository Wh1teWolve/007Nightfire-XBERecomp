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
    "Glass": ["6c72beb54bd6777a"],  # sharp_hud.cpp's marker for a scope's glass
    # guns with the glass of their scope: lens, M202_lens; HKOICW_Lens; L96A1_All; SG5_Metal; RL_New; MGL_Grip
    "Lens": ["ca6ea9a26a797689", "da8c63b1cdc4fdde"],
    "LensAims": ["b3f233bcae75b929"],
    "LensSniper": ["ff4001c5c9e44b71", "17118efc5f14341d", "23a38a2db00d07ae"],
    "LensRifle": ["28bd4fd981ddb362", "6d87a53e51d2277a"],
    "LensRocket": ["2ef8ccfb73611729"],
    "LensGrenade": ["4b8c67407e9b9784", "ffeba7db7112e4b2"],
    "Steel": ["83095bcb52d95985", "d84c4686e9978d10"],  # the PC's MP9's silencer
    "LensMinigun": ["ffa1c88e0e538d89"],  # and its minigun, with the red dot of its sight
    "SteelPc": ["0eedf5ed8079d7b3"],  # its MP9; its P90 is plastic
    # clear glass, of meshes named for it and drawn see-through; the last four are the PC maps'. Not the paper of
    # Double Cross's sliding doors (PAPER_shojisimple f155c16a816a5902, PAPER_japscreen-right-blur1 d89181733db51fd2):
    # see-through too, but paper must not mirror. Nor radiolightmap1 (652e5ec311ed1665), the radio room's light in
    # the first part
    "Pane": ["bc8dd7abea064d95", "da4a1e1ffa63bf3e", "67acda855c89695c", "afb783ca51e8c931", "f8dced66772505c7",
             "840f437db669333a", "c4a68a68512df391", "8c9cb23c443096d5", "4104144087be6f43",
             "d96c5ace29d4f750", "223911228cff4f27", "b0b04a359c5380de", "3808958720bd1b86",
             "85b4c108d9198eed", "745ea1cdab38ded9", "aa4bdafb9cef7cd6", "d3e3422ccf28ace3",
             "dbdcd1c3c9c43625", "dce6a33ffb1d188c"],
    "LakeIce": ["91d72f933398200c", "87732eb9d06462a0"],  # Enemies Vanquished: trvr, trv1
    # the space mission's sky: Starfield, Sun and the Earth's quarters
    "SkyStars": ["ed7523e75285478b"],
    "SkySun": ["7835558b64513d08"],
    "SkyEarth": ["d6f6fffc006de896", "8a3883156ce27215", "895514c103cc431f", "d452f47fd17f517a"],
    "SunsetLeft": ["ed964d22094d45f2"],  # Phoenix Fire's: newsky0004 and newsky0001
    "SunsetRight": ["703adc3bf42d269a"],
    # Island Infiltration's: jsky, jsk1 and jcld of its first part, jbg2 and jbcl of the flight and of the last
    "IslandSkyA": ["dd06085e7feb4b22", "f7a56c9ac0256582", "c4aa6ec2083209d0"],
    "IslandSkyB": ["bdb639c7b67955db", "2a87cb3f32fb1525"],
    "IslandSkyC": ["670bbaa595864fe0", "c1918c9ca61134e7"],
    # its water: ocnt of the first part, ocn1 of the others; and ocn2 of the flight, ocn3 of the last, the sheet far out
    "IslandSea": ["70d0ee511b0004a3"],
    "IslandSeaFar": ["31da2c45fe997a86"],
    "Flake": ["208fcfac771226ee"],
    "Ripple": ["12854673e9ae28b0"],
    "Water": ["824fd8ca75d37652", "fb34094321cecdea", "e94f4b70be101793", "54cb548072182992", "51ae978aa9e5a8fa",
              "b14f3492db6a003a", "dbca7ace43ef281e", "3233c7e5de236830", "0cc3b23a90c70846", "5e56ff57d293be40",
              "470b50a79dbd0536", "97218b2399c35fb2", "49ddd2f745ed1c0c", "2ac618ecc97e5cd9", "ce410f6db68750e4",
              "babda090319029d3", "8d1decda4341f1ce"],  # the last: Caviar's pods, convert.py's pod_picture
}

# the gold PPK, the gold P99 and the Golden Gun, in the hand and on others
GOLD = re.compile(r"^(ppk_all|plastic_p99side|p99_\w+|plastic_dark_diamond|metal_dark_scuffed)_gold$|"
                  r"^gold(smooth|barrel|stipple|enbullet)$|^gg_(grip|barrel|case|trigger)_\d$", re.I)
# steel and aluminium on the other guns; what is painted, rubber or plastic is left out
STEEL = re.compile(r"^Metal_(Barrel(holes|_Sil)?|Case_Rear|Dark\w*|Light_sheen|Panel|RidgedTile|Silver|Stripes|"
                   r"Suppressor_Holel|Thread2|Tile3?|TileGroove|Tile_(light|Sil[12]?|Slide|Stud|Dark(_16)?))$|"
                   r"^METAL_(Tubes|Barrel128|Hexagon_Z|Dark_panel)$|^(Short_All|SG5_Metal|RL_New|PPK_Clip|Barrelend|"
                   r"Frame_Solid|Frame_Screws|MetalPlate|Square_frame2?|Mag_Solid2|MGL_(Barrel2?|Sight)|Pivot|Disc|"
                   r"Xbow_Side2?|Sightmountpivot|Sightclip|Clip|Bolt|Silverhole|L96A1_LOD1_Metal_Tile|"
                   r"Briefcasegun_LOD1_(Barrel|Mag_Solid))$", re.I)
# whole guns in one texture, whose plastic parts gold.cpp knows the places of
GUNS = {"PPK_All": "SteelPpk", "Plastic_P99Side": "SteelP99", "GLOCK_ALL": "SteelGlock", "RugerMP9_All": "SteelMac",
        "MP5K_All": "SteelMp5", "FAMAS_All": "SteelFamas", "SPAS12_All": "SteelSpas", "Deagle_SILV": "SteelEagle",
        "Deagle_DARK": "SteelEagle", "MGL_Grip": "SteelMgl", "L96A1_All": "SteelSniper",
        "Metal_RidgedTile": "SteelBomb"}  # the laser tripbomb
# people, guns, pictures, lamps and what lies over other things; ammo crates, painted steel that mirrored like chrome
NONE = re.compile(r"_bmp|shadow|light|lite|lamp|sign|glass|text|logo|arrow|lines?\b|marking|overlay|smudge|stain|streak|"
                  r"screen|monitor|painting|pictureff|poster|label|button|guage|gauge|troop|head|hat\d|trouser|face|arms|"
                  r"legs|truck|lod\d|barrel|bullet|mag_|grip|sight|lens|alpha|carpet|fabric|curtain|sky|missing|"
                  r"crate|box|^\{|paper|license|danger|hazard|plant|tree|foliage|statue|bust|maiden|fountain|panel_nasa", re.I)
SNOW = re.compile(r"^(?!.*(wall|column|arch|vent|gutter|_hit|flake|troop|head|hat|trouser)).*snow", re.I)
# tyre tracks pressed into The Exchange's roads: packed snow, with no glitter on it
TRACKS = re.compile(r"snow.*track|track.*snow", re.I)
RULES = [(kind, re.compile(names, re.I)) for kind, names in (
    ("Polished", r"marb|polish|granite|ceramicth|floortile|tile_?floor|tileflr|woodfloor|wood_floor|black_?tiles|"
                 r"kitchentiles"),
    ("Metal", r"metalth|^metal_(?!.*(grip|tile))|^metal|steel|treadplate"),
    ("Ground", r"grass|gravel|dirt|mud|^earth|ground(?!_crete|_tile)|^grnd|pebbles|^path|^road|asphalt|tarmac"),
    # Countdown's grey corridor tiles (STONE_subtletiles_grey) are stone: as marble they mirrored the window to the
    # sea as a patch of water, and stopped short where the concrete starts
    ("Stone", r"stone|concrete|conc\d|conc_|concfloor|brick|cobble|rock|plaster|^wall_|ground_|cliff|pavement"),
)]
# the painted shadows the levels lay over a floor or wall as sheets of their own; and the other such sheets that lie on
# a mirroring floor: painted rails and letters, the lines in The Exchange's marble, light of a lamp
SHADE = re.compile(r"shadow|^(alpha_(longrail|railend|blockblue|type)|stone_(type|logoupdate)|marbledetail[13]_stone_?|"
                   r"phoenixalphablack|lightmap_(round2|circular))$", re.I)
# painted shadows too, though their names do not tell: nothing but black, soft at its edges, and laid on a floor, wall or
# desk wherever it stands. Behind and before the monitors of Night Shift's offices, a plant's shadow, a ladder's, a fence's
BLACK_SHEET = re.compile(r"^(07410|alpha-square|generic-sharpcurve1|generic_(capsule1|plantabove)|ladders|brokenf3ence)$",
                         re.I)
SOLID = 250
MOST_CLEAR = 1 / 50
SMALLEST = 32


def steel(name):
    name = re.sub(r"_bmp$", "", name)
    if name in GUNS:
        return GUNS[name]
    return "Steel" if STEEL.search(name) else None


def kind_of(t):
    if SHADE.search(t.name):
        return "Shade"
    if BLACK_SHEET.search(t.name) and not textures.picture(t)[..., :3].any():
        return "Shade"
    if t.flat or min(t.width, t.height) < SMALLEST:
        return None
    if GOLD.search(t.name) and "lens" not in t.name.lower():
        return "Gold"
    if steel(t.name):
        return steel(t.name)
    if TRACKS.search(t.name):
        return "Ground"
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
