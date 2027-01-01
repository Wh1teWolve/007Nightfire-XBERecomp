"""Optional RetroWars import for a local Nightfire build."""

import argparse
from concurrent.futures import ProcessPoolExecutor, as_completed
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile


HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
INSTALLER = "RetroWar_Installer_Beta.exe"
INSTALLER_SIZE = 830167678
INSTALLER_SHA256 = "ca79abd9a5a612a80c8d014375f65c5df0ff1ffdebf8fedc4d19ef3324386dd1"
# What the files are made as, for matches between PCs, which need the same (src/game/pc_content.h). Raise it, up to 4095,
# with any change to what a match goes by: the maps' shape, their things and bot routes, the fighters or the weapons.
# Pictures and sounds alone do not count. The setup (tools/setup/setup.py) makes again what CHANGED has for it when it goes up.
MADE_AS = 11
# Raised when only pictures of the fighters or the weapons change: the setup makes those two again, and matches go on between
# copies with either. Kept in looks_as.txt, a line for each of the two
LOOKS_AS = 4
CHANGED = {5: {"Ravello_2nd_st"}, 6: {"BlueStorm"}, 7: {"BERINGIA"}, 8: {"CADORO"}, 9: {"weapons"}, 10: {"CADORO"}, 11: {"Bloc", "BlocHalloween"}}  # the parts a number makes otherwise than the one before; all of them for one left out
FIGHTERS, WEAPONS = "fighters", "weapons"  # the parts that are no maps
FOLDER = "retrowars_maps"  # of the maps, beside the game
PATCHES = REPO / ".local" / "retrowars" / "patches"  # the player's own patch zips, if any, for maps the installer is without
JOB_MEMORY = 2.3  # GB a map takes while it is made
sys.path.insert(0, str(HERE.parent / "pc_maps"))


def extract(installer, work):
    from retro_installer import unpack_installer
    staging = work / "extracted"
    staging.mkdir()
    unpack_installer(installer, staging)
    archives = list(staging.rglob("3rd_motion.chf"))
    if len(archives) != 1:
        raise ValueError(f"{installer.name} did not contain the expected game data")
    return archives[0].parent.parent


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as source:
        for data in iter(lambda: source.read(1024 * 1024), b""):
            sha.update(data)
    return sha.hexdigest()


def check_installer(path):
    """Says what is wrong with it, before any of it is read."""
    if not path.is_file():
        raise ValueError(f"{path} is not there")
    size = path.stat().st_size
    if size != INSTALLER_SIZE:
        raise ValueError(f"{path.name} is {size:,} bytes, not {INSTALLER_SIZE:,}: another version, or a copy cut short")
    if digest(path) != INSTALLER_SHA256:
        raise ValueError(f"{path.name} has the right size but is not the expected file, so it was not opened")


def add_patches(root, maps):
    """Adds maps, with what they are made of, from the patch zips kept in PATCHES."""
    for archive in sorted(PATCHES.glob("*.zip")):
        with zipfile.ZipFile(archive) as patch:
            for entry in patch.infolist():
                path = Path(entry.filename.replace("\\", "/"))
                if path.is_absolute() or path.drive or ".." in path.parts or ":" in entry.filename:
                    raise ValueError(f"unsafe patch path {entry.filename}")
                if entry.is_dir():
                    continue
                if path.parts[0] not in ("StaticMesh", "Texture") and not (path.parts[0] == "Maps" and path.parts[1] in maps):
                    continue
                destination = root / path
                destination.parent.mkdir(parents=True, exist_ok=True)
                with patch.open(entry) as source, destination.open("wb") as out:
                    shutil.copyfileobj(source, out)


def patched_maps():
    """The maps in the patch zips."""
    found = set()
    for archive in PATCHES.glob("*.zip"):
        with zipfile.ZipFile(archive) as patch:
            for name in patch.namelist():
                parts = name.replace("\\", "/").split("/")
                if len(parts) == 3 and parts[0] == "Maps" and parts[2] == "Init.dat":
                    found.add(parts[1])
    return found


def donor(assets, work):
    from make_hands import Archives
    import sources

    # Read the same Phoenix Base package used by the PC maps by its archive ID.
    # This also makes the Xbox unpacker needed by the character import available.
    import game_icons
    game_icons.CACHE = str(work)
    game_icons.make_blob(str(assets / "default.xbe"))
    archives = Archives(str(assets))
    data = sources.map_in(archives.read("07000026.bin"))
    if data is None:
        raise ValueError("the Nightfire assets do not contain the Phoenix Base donor map")
    (work / "phoenix.map").write_bytes(data)
    (work / "models").mkdir(exist_ok=True)
    return archives


def xray_folder(runtime):
    """Where the game reads its characters, as it looks for them (src/common/resources.cpp): resources/xray in its folder or
    one above it, but an older build's xray beside it when only that is there."""
    old = runtime / "xray"
    for folder in (runtime, *runtime.parents)[:6]:
        if (folder / "resources").is_dir():
            own = folder / "resources" / "xray"
            return own if own.exists() or not old.exists() else old
    return old


def weapon_pictures(assets, xray, cache):
    """The weapons' pictures for the dossier, on the game's own dial."""
    from retro_guns import HANDGUNS
    print("== Dossier pictures", flush=True)
    subprocess.run([sys.executable, "-B", str(HERE.parent / "dossier" / "make_pictures.py"), "--assets", str(assets),
                    "--xray", str(xray), "--cache", str(cache), "--retro", ",".join(sorted(HANDGUNS))], check=True)


def publish(stage, runtime):
    """Move ready files into the runtime tree, with map list entries last."""
    for path in sorted(stage.rglob("*"), key=lambda p: p.suffix == ".txt"):
        if path.is_file():
            name = path.relative_to(stage)
            target = xray_folder(runtime) / name.relative_to("xray") if name.parts[0] == "xray" else runtime / name
            target.parent.mkdir(parents=True, exist_ok=True)
            path.replace(target)


class Parts:
    """Which parts are there as MADE_AS: the maps by name, the fighters and the weapons. made_as.txt, which matches between
    PCs go by, is there only while all of them are; until then making.txt lists those that are."""

    def __init__(self, runtime):
        self.runtime, folder = runtime, runtime / FOLDER
        self.whole, self.making = folder / "made_as.txt", folder / "making.txt"
        lines = self.making.read_text().split("\n") if self.making.is_file() else [""]
        made = self.whole.read_text().strip() if self.whole.is_file() else ""
        self.was_whole, self.old = self.current(made)
        listed, old = self.current(lines[0])
        self.listed = set(lines[1:]) - old if listed else set()
        self.looks_file = folder / "looks_as.txt"
        self.looks = dict(line.split() for line in self.looks_file.read_text().split("\n") if line.count(" ") == 1) if self.looks_file.is_file() else {}

    @staticmethod
    def current(number):
        """Whether files made as this number can stay but for some, and which."""
        if not number.isdigit() or not all(n in CHANGED for n in range(int(number) + 1, MADE_AS + 1)):
            return False, set()
        return int(number) <= MADE_AS, set().union(*(CHANGED[n] for n in range(int(number) + 1, MADE_AS + 1)))

    def has(self, part):
        """Whether it is there, made as now."""
        xray, stem = xray_folder(self.runtime), self.runtime / FOLDER / f"rw_{part.lower()}"
        files = {FIGHTERS: [xray / "rw_engineer.fighter.xrm"], WEAPONS: [xray / "rw_guns.snd"]}.get(
            part, [stem.with_suffix(end) for end in (".bin", ".light", ".txt")])
        return (self.was_whole and part not in self.old or part in self.listed) and all(f.is_file() for f in files)

    def looks_new(self, part):
        """Whether its pictures are as they are made now; a map has none."""
        return part not in (FIGHTERS, WEAPONS) or self.looks.get(part) == str(LOOKS_AS)

    def begin(self, todo, needed):
        """todo: what is made now; needed: what made_as.txt stands for."""
        self.needed, self.count, self.all = set(needed), 0, len(todo) + 1
        self.there = {part for part in {*needed, *self.listed} - {""} if self.has(part)} - set(todo)
        self.whole.parent.mkdir(parents=True, exist_ok=True)
        self.whole.unlink(missing_ok=True)
        self.write()
        self.step()

    def write(self):
        self.making.write_text("\n".join([str(MADE_AS), *sorted(self.there)]) + "\n")

    def step(self, part=None):
        if part:
            self.there.add(part)
            self.write()
            if part in (FIGHTERS, WEAPONS):
                self.looks[part] = str(LOOKS_AS)
                self.looks_file.write_text("".join(f"{k} {v}\n" for k, v in sorted(self.looks.items())))
        self.count += 1
        print(f"{self.count} of {self.all} parts done", flush=True)  # for the setup's bar

    def end(self):
        if self.needed <= self.there:
            self.whole.write_text(f"{MADE_AS}\n")
            self.making.unlink()


def free_jobs():
    """As many maps at once as the processor and the memory free now have room for, four at most."""
    jobs = min(4, os.cpu_count() or 1)
    if os.name == "nt":
        import ctypes
        status = (ctypes.c_uint64 * 8)(64)  # MEMORYSTATUSEX: its size, all the memory, what is free of it and so on
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(status):
            jobs = min(jobs, int(status[2] / 2 ** 30 / JOB_MEMORY))
    return max(jobs, 1)


def generate_map(root, name, xbox, work, runtime):
    """Makes one map and puts it in its place, so an import that is stopped keeps the ones it has made."""
    from retro_maps import MAPS, MapAssets, build
    from retro_mesh import texture_index

    print(f"== {MAPS[name]}", flush=True)
    with tempfile.TemporaryDirectory(prefix="map-", dir=work) as map_work:
        stage = Path(map_work) / "ready"
        try:
            build(MapAssets(root, texture_index(root)), name, xbox, Path(map_work), stage / FOLDER)
        except SystemExit as error:
            raise ValueError(f"{MAPS[name]}: {error}") from error
        publish(stage, runtime)


def build_maps(root, names, xbox, work, runtime, jobs, parts):
    if jobs == 1 or len(names) <= 1:
        for name in names:
            generate_map(root, name, xbox, work, runtime)
            parts.step(name)
        return
    with ProcessPoolExecutor(max_workers=min(jobs, len(names))) as pool:
        pending = {pool.submit(generate_map, root, name, xbox, work, runtime): name for name in names}
        for result in as_completed(pending):
            try:
                result.result()
            except Exception:
                for task in pending:
                    task.cancel()
                raise
            parts.step(pending[result])


def find_installer(out):
    """Where the Nightfire game (its files or .iso) is put: an assets folder beside the game or in a folder above it,
    as the game looks (src/app/game_files.cpp), the build's (build.bat), or iso\\assets beside the checkout."""
    out = out.resolve()
    for folder in dict.fromkeys((out, *out.parents, REPO, *REPO.parents)):
        for place in (folder / "assets", folder / "iso" / "assets"):
            if (place / INSTALLER).is_file():
                return place / INSTALLER
    return None


def lower_priority():
    """Conversions run below normal priority, so a game or build beside them keeps the processor; the workers inherit it."""
    if os.name == "nt":
        import ctypes
        BELOW_NORMAL_PRIORITY_CLASS = 0x4000
        kernel32 = ctypes.windll.kernel32
        kernel32.GetCurrentProcess.restype = ctypes.c_void_p
        kernel32.SetPriorityClass.argtypes = (ctypes.c_void_p, ctypes.c_uint32)
        kernel32.SetPriorityClass(kernel32.GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS)
    else:
        os.nice(5)


def main():
    from retro_maps import MAPS
    from retro_mesh import texture_index

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--installer", type=Path, help="found beside the Nightfire game when left out")
    parser.add_argument("--assets", type=Path, default=REPO / "assets", help="Nightfire Xbox build assets")
    parser.add_argument("--out", type=Path, default=REPO / "out" / "build" / "release")
    parser.add_argument("--map", action="append", metavar="MAP", help="import only this map, by its folder's name, such as Harbor_ELIA")
    parser.add_argument("--characters-only", action="store_true", help="import Sniper, Medic and Engineer")
    parser.add_argument("--weapons-only", action="store_true", help="import the weapons")
    parser.add_argument("--jobs", type=int, help="parallel map conversions; as many as the free memory allows when left out")
    parser.add_argument("--work", type=Path, help="where it unpacks meanwhile, on the drive of --out")
    parser.add_argument("--missing", action="store_true", help="only what is not there yet, made as this makes it")
    args = parser.parse_args()
    if bool(args.map) + args.characters_only + args.weapons_only > 1:
        parser.error("--map, --characters-only and --weapons-only select different imports")
    if unknown := set(args.map or ()) - set(MAPS):
        parser.error(f"there is no map {', '.join(sorted(unknown))}")
    if args.jobs is not None and args.jobs < 1:
        parser.error("--jobs must be positive")
    lower_priority()
    args.installer = args.installer or find_installer(args.out)
    if not args.installer or not args.installer.is_file():
        parser.error(f"place {INSTALLER} in the assets folder with the Nightfire game, or supply --installer")
    check_installer(args.installer)
    sys.path.insert(0, str(HERE.parent / "famas"))
    import sources  # sets the import paths of the Nightfire archive tools

    runtime = args.out.resolve()
    runtime.mkdir(parents=True, exist_ok=True)
    place = (args.work or runtime).resolve()
    place.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="import-", dir=place) as temp:
        work = Path(temp)
        stage = work / "ready"
        root = extract(args.installer.resolve(), work)
        # a map the installer is without is made only when a patch of the player's own has it
        absent = {name for name in MAPS if not (root / "Maps" / name / "Init.dat").is_file()}
        there = [name for name in MAPS if name not in absent - patched_maps()]
        if not set(args.map or ()) <= set(there):
            raise ValueError(f"the installer is without {', '.join(name for name in args.map if name not in there)}")
        parts = Parts(runtime)
        if args.characters_only or args.weapons_only:
            todo = [FIGHTERS if args.characters_only else WEAPONS]
        else:
            todo = list(dict.fromkeys(args.map)) if args.map else [WEAPONS, FIGHTERS, *there]
        if args.missing:
            todo = [part for part in todo if not (parts.has(part) and parts.looks_new(part))]
        # matches between PCs do without the maps of the player's own patches
        parts.begin(todo, [WEAPONS, FIGHTERS, *(name for name in MAPS if name not in absent)])
        xbox = work / "xbox"
        xbox.mkdir()
        archives = donor(args.assets.resolve(), xbox)
        if WEAPONS in todo:
            from retro_guns import build_guns
            print("== Weapons", flush=True)
            build_guns(root, texture_index(root), archives.read("07000026.bin"), work / "weapons", stage / "xray", archives)
            weapon_pictures(args.assets.resolve(), stage / "xray", xbox)
            publish(stage, runtime)
            parts.step(WEAPONS)
        if FIGHTERS in todo:
            from retro_fighters import build_fighters
            build_fighters(root, texture_index(root), archives, stage / "xray")
            publish(stage, runtime)
            parts.step(FIGHTERS)
        if names := [part for part in todo if part in MAPS]:
            from retro_decals import make_decals
            try:
                make_decals(root)
            except (OSError, ValueError, subprocess.SubprocessError) as error:  # only how some signs look
                print(f"the maps keep their own signs: {error}", flush=True)
            jobs = args.jobs or free_jobs()
            build_maps(root, [n for n in names if n not in absent], xbox, work, runtime, jobs, parts)
            if patched := [n for n in names if n in absent]:  # last, as a patch's textures are not the other maps'
                add_patches(root, patched)
                build_maps(root, patched, xbox, work, runtime, jobs, parts)
        parts.end()
    print(f"RetroWars import finished in {runtime}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"RetroWars import failed: {error}")
