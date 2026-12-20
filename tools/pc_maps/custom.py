"""Makes your own maps ready for the game: every level (.bsp) in the custom_maps folder next to it, of the PC version's kind
or of Valve's engines: Counter-Strike: Source, CS:GO and their like, Counter-Strike 1.6, Condition Zero and Half-Life.

    python custom.py --setup "Nightfire PC disc.iso" [--assets DIR]     once: unpacks what maps are made with
    python custom.py CUSTOM_MAPS                                        all maps that are new or have changed

--setup takes the PC disc image or its NIGHTFIRE\\BOND\\ASSETS.007, and your copy of the Xbox game (assets/ by default).
The game runs the second by itself when it finds a map that is not ready.

In custom_maps:
    NAME.bsp        the level. What a match needs and it lacks is added: starts, weapons, armour, bot routes
    NAME.png        its picture for the menu; without one it is drawn from the level
    NAME.txt        its name in the menu on the first line, what is said of it on the second
    NAME.wpt        its bot routes from the PC version; without them they are worked out
    textures\\       pictures that are not the PC version's own, in folders as the level names them; .wad files for a map of
                    Counter-Strike 1.6, and materials\\ and models\\ for one of the Source engine. A map has most of these in
                    itself, and what is in an installed game is found there
    converted\\      what the game loads; NAME.failed says why a level could not be made ready

Maps and all that is made from them stay on your computer: git leaves the folder out."""
import argparse
import msvcrt
import os
import re
import struct
import sys
import tempfile
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sources

FILES = os.path.join(sources.REPO, ".local", "pc_files")
NAME, ABOUT = 28, 90  # letters the menu has room for


def read_in(path, work, textures):
    """The level as one of the PC version's kind, and the folder with its own pictures, None if it has none: a level of
    Counter-Strike and the other games of Valve's two engines is made into one first."""
    head = open(path, "rb").read(8)
    version = struct.unpack("<I", head[:4])[0] if len(head) == 8 else 0
    if version == 42:
        return path, None
    if head[:4] == b"VBSP":
        import source_bsp as engine
    elif version == 30:
        import goldsrc as engine
    else:
        raise SystemExit(f"this is no level of Nightfire's PC version, Counter-Strike or another game of Valve's engines (its version is {version})")
    out, pictures = os.path.join(work, "read.bsp"), os.path.join(work, "pictures")
    engine.convert(path, out, pictures, textures)
    return out, pictures


def texts(path, lv):
    said = []
    if os.path.exists(path):
        said = [x.strip() for x in open(path, encoding="utf-8-sig", errors="replace").read().splitlines()]
    plain = lambda s: s.encode("ascii", "ignore").decode()
    stem = re.sub(r"^(dm|ctf|de|cs|as|es|aim|fy|awp)_", "", os.path.splitext(os.path.basename(path))[0])
    name = plain(said[0]) if said else plain(lv.entities[0].get("message", ""))
    about = plain(said[1]) if len(said) > 1 else ""
    return (name or stem.replace("_", " ").title())[:NAME], (about or "A map of your own.")[:ABOUT]


def make(folder, stem, files):
    import convert
    import fill
    import numpy as np
    import pcbsp
    import render
    from PIL import Image
    path = lambda ending: os.path.join(folder, stem + ending)
    if not sources.there(files):
        raise SystemExit("what maps are made with is not there yet: run custom.py --setup with your PC disc image")
    more = os.path.join(folder, "textures")
    out = os.path.join(folder, "converted", stem)
    with tempfile.TemporaryDirectory() as work:
        level, routes = os.path.join(work, "level.bsp"), os.path.join(work, "level.wpt")
        bsp, pictures = read_in(path(".bsp"), work, more)
        pictures = [x for x in (pictures, more) if x]
        pics = convert.find_textures(os.path.join(files, "textures"))
        for x in pictures:
            pics.update(convert.find_textures(x))
        lv, places = fill.fill(bsp, level, routes)
        if os.path.exists(path(".wpt")):
            routes = path(".wpt")
        if os.path.exists(path(".png")):
            im = Image.open(path(".png")).convert("RGB")
            side = min(im.size)
            x, y = (im.width - side) // 2, (im.height - side) // 2
            im = im.crop((x, y, x + side, y + side))
        else:
            im = render.render(lv, places, pics)
        # under other names until all is there
        convert.convert(level, routes, files, os.path.join(files, "phoenix.map"), out + ".new.bin", pictures)
    render.save(im, out + ".xrp")
    for ending in (".vis", ".bin"):
        os.replace(out + ".new" + ending, out + ending)
    name, about = texts(path(".txt"), lv)
    open(out + ".txt", "w", encoding="ascii", newline="\n").write(name + "\n" + about + "\n")


def made_as(folder=None):
    """The number convert.py's maps are made as; with a folder, that its maps were made as, None before any were."""
    path = os.path.join(folder, "converted", "made_as.txt") if folder else os.path.join(HERE, "convert.py")
    if not os.path.exists(path):
        return None
    found = re.search(r"^(?:MADE_AS = )?(\d+)\s*$", open(path, encoding="utf-8").read(), re.M)
    return found and found.group(1)


def stale(folder, stem):
    """Whether a map is still to be made: the game asks the same (src/game/pc_maps.cpp). All of them are when convert.py
    makes them otherwise, which made_as.txt says."""
    out = os.path.join(folder, "converted", stem)
    made = [os.path.getmtime(out + x) for x in (".txt", ".failed") if os.path.exists(out + x)]
    put = [os.path.getmtime(os.path.join(folder, stem + x)) for x in (".bsp", ".png", ".txt", ".wpt") if os.path.exists(os.path.join(folder, stem + x))]
    return not made or max(made) < max(put)


def all_maps(folder, files, again=False):
    done = os.path.join(folder, "converted")
    os.makedirs(done, exist_ok=True)
    lock = open(os.path.join(done, "busy.lock"), "w")
    try:
        msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError:
        print("another start of this tool is still at it")
        return True
    stems = sorted(os.path.splitext(f)[0] for f in os.listdir(folder) if f.lower().endswith(".bsp"))
    ok, now = True, made_as()
    again = again or made_as(folder) != now
    for stem in stems:
        if not again and not stale(folder, stem):
            continue
        failed = os.path.join(done, stem + ".failed")
        start = time.time()
        print("==", stem, flush=True)
        why = None
        try:
            if not re.fullmatch(r"[A-Za-z0-9_-]{1,40}", stem):
                raise SystemExit("its file name may only have letters, digits, - and _, 40 at most")
            make(folder, stem, files)
        except SystemExit as e:
            why = str(e)
        except Exception:
            why = "something went wrong:\n" + traceback.format_exc()
        if why:
            ok = False
            print(why)
            open(failed, "w", encoding="utf-8").write(why + "\n")
        else:
            if os.path.exists(failed):
                os.remove(failed)
            print(f"{stem} is ready, {time.time() - start:.0f} seconds", flush=True)
    open(os.path.join(done, "made_as.txt"), "w", encoding="ascii", newline="\n").write(now + "\n")
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder", nargs="?", help="the custom_maps folder")
    ap.add_argument("--setup", metavar="PC_DISC")
    ap.add_argument("--assets", default=os.path.join(sources.REPO, "assets"))
    ap.add_argument("--files", default=FILES, help="where what maps are made with is kept")
    ap.add_argument("--again", action="store_true", help="also the maps that are ready")
    args = ap.parse_args()
    if args.setup:
        os.makedirs(args.files, exist_ok=True)
        sources.borrowed_map(args.assets, args.files)
        sources.pc_files(args.setup, args.files)
    elif not args.folder:
        ap.error("the custom_maps folder, or --setup")
    if args.folder and not all_maps(args.folder, args.files, args.again):
        sys.exit(1)


if __name__ == "__main__":
    main()
