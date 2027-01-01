"""Makes the PC version's maps, guns and characters for the game, from your own copies of both versions.

    python tools/pc_content/make.py "<the PC disc: its .iso, drive or folder>" [--assets assets]
                                    [--out resources] [--only maps characters portraits snow guns] [--esrgan DIR]

All of it is optional: the game leaves out what it does not find. The Xbox version's files are read from assets/, where
the build has them; those and the PC's are unpacked into .local/pc_content, which a second run reads again and which can
be deleted. The results are xray\\ and maps\\ in resources/, where the game looks. They are the games' own material: they stay out of
git, and are not to be passed on. Needs Python 3 with numpy and Pillow, and
outside a release Visual Studio's C++ tools for the unpacker. The maps take
most of an hour, the rest a few minutes.
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import characters
import guns
import pictures
import pistol
import sounds
from sources import CACHE, REPO, PcDisc, Xbox

PARTS = ("characters", "portraits", "snow", "guns", "maps")
LEVELS = ("dm_austria", "dm_casino", "dm_caviar", "dm_island", "ctf_japan", "dm_jungle", "dm_knox", "dm_maint", "ctf_office",
          "dm_power", "ctf_romania", "ctf_tower")  # as the menu's pictures are called
PLAIN = ("japan", "office")  # whose deathmatch level is the one made
DONOR, RAVINE = "01000100", "0100016e"  # whose pickups and start points the maps use; the console's map without bot routes
AT_ONCE = 2  # a map takes up to 4 GB of memory


def run(*arguments):
    out = subprocess.run([sys.executable, *arguments], capture_output=True, text=True)
    if out.returncode:
        sys.exit(f"{' '.join(arguments)}\n{out.stdout}{out.stderr}")


def number_of(path):
    """The MADE_AS of convert.py that a map was made with, empty for one from before it was kept."""
    if not os.path.exists(path):
        return ""
    with open(path, encoding="utf-8") as f:
        return f.read().strip()


def make_maps(disc, xbox, out, missing):
    tools = os.path.join(REPO, "tools", "pc_maps")
    print("unpacking the PC's maps and textures", flush=True)
    files = disc.extract(os.path.join(CACHE, "pc"), r"(materials|models|textures)/|maps/(dm|ctf)_")
    donor = os.path.join(CACHE, "donor.bin")
    with open(donor, "wb") as f:
        f.write(xbox.level(DONOR).map)
    run(os.path.join(tools, "ravine.py"), xbox.level(RAVINE).path, os.path.join(out, "ravine.nav"))

    with open(os.path.join(tools, "convert.py"), encoding="utf-8") as f:
        source = f.read()
    number = re.search(r"^MADE_AS = (\d+)", source, re.M)[1]
    later = dict(re.findall(r'"(\w+)": (\d+)', re.search(r"^LATER = \{(.*)\}", source, re.M)[1]))  # maps changed since, alone

    def make_map(picture):
        name = picture.split("_")[1]
        shown, made_as = (os.path.join(out, name + ending) for ending in (".xrp", ".made"))  # the last to be made
        own = later.get(name, number)
        if missing and os.path.exists(shown) and number_of(made_as) == own:
            return print("map", name, flush=True)
        level = os.path.join(files, "maps", ("dm_" + name) if name in PLAIN else picture)
        made = os.path.join(CACHE, name + ".bin")
        run(os.path.join(tools, "convert.py"), level + ".bsp", level + ".wpt", files, donor, made)
        for ending in (".vis", ".bin"):
            os.replace(made[:-4] + ending, os.path.join(out, name + ending))
        pictures.make_map(disc, picture, shown + ".part")
        os.replace(shown + ".part", shown)
        with open(made_as, "w", encoding="utf-8") as f:
            f.write(own)
        print("map", name, flush=True)

    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        list(pool.map(make_map, LEVELS))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pc", help="the PC version's disc image (.iso), its drive or folder, or its assets.007")
    ap.add_argument("--assets", default=os.path.join(REPO, "assets"), help="the Xbox version's files")
    ap.add_argument("--out", default=os.path.join(REPO, "resources"), help="the resources folder")
    ap.add_argument("--only", nargs="+", choices=PARTS, default=PARTS)
    ap.add_argument("--missing", action="store_true", help="only the maps that are not there yet, or are from an older version")
    ap.add_argument("--esrgan", help="the folder with realesrgan-ncnn-vulkan.exe, for a sharper P99")
    args = ap.parse_args()
    disc, xbox = PcDisc(args.pc), Xbox(args.assets)
    xray, maps = (os.path.join(args.out, f) for f in ("xray", "maps"))
    if {"characters", "portraits", "snow", "guns"} & set(args.only):
        os.makedirs(xray, exist_ok=True)
    if "guns" in args.only:
        guns.make(disc, xbox, xray)
        sounds.make(disc, xray)
        pistol.make(disc, pistol.with_laser(xbox), xray, args.esrgan)
    if "characters" in args.only:
        characters.make_textures(disc, xray)
        characters.make_fighters(disc, xbox, xray)
        characters.make(disc, xbox, xray)
        characters.fit_combat(xray)
        characters.make_bodies(disc, xbox, xray)
    if "portraits" in args.only:
        pictures.make_portraits(disc, xbox, xray)
    if "snow" in args.only:
        characters.make_snow(disc, xbox, xray)
        pictures.make_snow_portrait(disc, xbox, xray)
    if "maps" in args.only:
        os.makedirs(maps, exist_ok=True)
        make_maps(disc, xbox, maps, args.missing)
    print("written to", args.out)


if __name__ == "__main__":
    main()
