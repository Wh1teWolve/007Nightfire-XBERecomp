"""Makes all that the game can have besides the Xbox version's own files, from the player's copies of the games.

    python tools/setup/setup.py [--parts extras pc maps retrowars hd] [--pc "PC disc.iso"] [--again]

nightfire.exe runs this on its first start, after asking for the parts (src/app/setup.cpp); setup.bat asks again. It goes
into resources/. What is done is kept in resources/setup_done.txt, so a setup that was stopped carries on, and a later one
makes only what is new. One part that fails does not stop the others. What the tools say goes to logs/setup.log.

On its output a line of "@at", how much is done (0 to 1), the minutes left and what it is at, with tabs between; one of "@failed"
and a part for each that did not work, with why where it is known; "@stop" and why when it can't begin.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
TOOLS, LOCAL, RESOURCES = (os.path.join(REPO, n) for n in ("tools", ".local", "resources"))
DONE = os.path.join(RESOURCES, "setup_done.txt")
ESRGAN = os.path.join(TOOLS, "realesrgan")
GAME = os.path.join(LOCAL, "game")  # the files of a disc image, while the tools read them
KEPT = {"pc_files", "retrowars"}  # of .local: what the player's own maps are made with later, and what they put there
PARTS = ("extras", "pc", "maps", "retrowars", "hd")
FREE = {"extras": 1, "pc": 3, "maps": 3, "retrowars": 4, "hd": 3}  # GB, with what is there only meanwhile
DISC = 2.2  # GB of a disc image's files


class Step:
    """A tool to run: its part, its name for the player, how many minutes it takes or so, a number that goes up when what it makes
    changes, its command, and which of its lines tell how far it is (done and all, or one of so many) and why it failed."""

    def __init__(self, key, part, title, minutes, version, command, progress=None, of=0, why=None):
        self.key, self.part, self.title, self.minutes, self.version = key, part, title, minutes, version
        self.command, self.progress, self.of = command, progress and re.compile(progress), of
        self.why = why and re.compile(why)


def tool(*path):
    return os.path.join(TOOLS, *path)


def made_as(path, before):
    """The number a tool keeps for what it makes (MADE_AS = 3 in convert.py), which goes up when it makes it otherwise;
    before it had one, the version its step had."""
    found = re.search(r"^MADE_AS = (\d+)", open(path, encoding="utf-8").read(), re.M) if os.path.exists(path) else None
    return found.group(1) if found else before


def maps_made_as():
    """convert.py's number, and after a dot the highest of those maps that alone were changed since (its LATER)."""
    source = open(tool("pc_maps", "convert.py"), encoding="utf-8").read()
    later = re.search(r"^LATER = \{(.*)\}", source, re.M)
    return ".".join([made_as(tool("pc_maps", "convert.py"), "2")] + ([max(re.findall(r": (\d+)", later[1]), key=int)] if later else []))


def few_maps(done):
    """Whether only those are to be made again."""
    return done.get("maps", "").split(".")[0] == maps_made_as().split(".")[0]


def retrowars_made_as():
    return made_as(tool("retrowars", "import_retrowars.py"), "1")


def retrowars_version():
    """And after a dot the number of the pictures of its fighters and weapons, which are made again without its maps."""
    source = open(tool("retrowars", "import_retrowars.py"), encoding="utf-8").read()
    return retrowars_made_as() + "." + re.search(r"^LOOKS_AS = (\d+)", source, re.M)[1]


def looks_alone(done):
    """Whether RetroWars' pictures are all that is to be made again."""
    return done.get("retrowars", "").split(".")[0] == retrowars_made_as()


def steps(args, assets):
    """In the order they need each other: the PC's guns before the pictures of them, the maps before their textures."""
    pc, maps, xray = args.pc or "", os.path.join(RESOURCES, "maps"), os.path.join(RESOURCES, "xray")
    done = read_done()
    has = {p: p in args.parts or "part_" + p in done for p in PARTS}
    guns = "+pc" if has["pc"] else ""
    content = [tool("pc_content", "make.py"), pc, "--assets", assets, "--out", RESOURCES]
    hd = os.path.join(RESOURCES, "textures", "hd")
    exe = os.path.join(REPO, "nightfire.exe")
    out = []
    if os.path.exists(exe):
        out.append(Step("icon", "extras", "The game's icon", 0.1, "1 %d" % build_of(exe),
                        [tool("setup", "exe_icon.py"), os.path.join(assets, "default.xbe"), exe]))
    out += [
        Step("flashes", "extras", "Muzzle flashes", 1.5, "1", [tool("hd_textures", "flashes.py"), "--assets", assets]),
        Step("famas", "extras", "The FAMAS", 1, "1", [tool("famas", "make_famas.py"), "--assets", assets]),
        Step("famas_hands", "extras", "The FAMAS and the phone in the missions", 0.4, "5", [tool("famas", "make_hands.py"), "--assets", assets]),
        Step("pc", "pc", "The PC version's characters, guns and sounds", 5, "5",
             content + ["--only", "characters", "guns"] + (["--esrgan", ESRGAN] if os.path.isdir(ESRGAN) else [])),
        # apart from the characters, so that new ones don't make those again
        Step("pc_portraits", "pc", "Q's and Zoe's portraits", 0.3, "2", content + ["--only", "portraits"]),
        # and a character of 1.9.3, for the same reason
        Step("pc_snow", "pc", "Zoe in her snowsuit", 0.4, "1", content + ["--only", "snow"]),
        # spoken lines that only the PC version has (src/game/pc_lines.cpp)
        Step("pc_lines", "pc", "The PC version's spoken lines", 0.2, "1", [tool("pc_lines", "make_pc_lines.py"), pc, "--out", RESOURCES]),
        # the menu pictures of the mission characters that are fighters in a match (src/game/pc_fighters.cpp)
        Step("mission_skins", "extras", "Pictures of the mission characters", 0.5, made_as(tool("mission_skins", "mission_pictures.py"), "1"),
             [tool("mission_skins", "mission_pictures.py"), "--assets", assets, "--out", xray]),
        Step("alura", "extras", "Alura's rounder model", 0.2, made_as(tool("alura", "make_alura.py"), "1"),
             [tool("alura", "make_alura.py"), "--assets", assets, "--out", xray]),
        Step("dossier", "extras", "Pictures for the dossier", 1.5, "4" + guns, [tool("dossier", "make_pictures.py"), "--assets", assets]),
        Step("wheel", "extras", "Icons for the weapon wheel", 2, "5" + guns, [tool("wheel_icons", "game", "game_icons.py"), "--assets", assets]),
        Step("custom", "pc", "What your own maps are made with", 1, "2", [tool("pc_maps", "custom.py"), "--setup", pc, "--assets", assets]),
        # convert.py's MADE_AS (2 was 1.6's first: props block, Caviar's water, armour and windows). make.py keeps the number
        # beside each map: those of an older one are made again, and a run cut short carries on where it was. The HD textures
        # stay: what changes in a map is not its pictures, and one it has new goes without
        Step("maps", "maps", "The PC version's maps", 6 if few_maps(done) else 20, maps_made_as(),
             content + ["--only", "maps"] + ([] if args.again else ["--missing"]), r"^map \w+", 12),
        # its maps are in retrowars_maps beside the game, the rest in resources/xray; the import knows what of an older number stays
        Step("retrowars", "retrowars", "RetroWars maps, fighters and weapons", 4 if looks_alone(done) else 18, retrowars_version(),
             [tool("retrowars", "import_retrowars.py"), "--assets", assets] + (["--out", REPO] if os.path.exists(exe) else []) + ["--work", os.path.join(LOCAL, "retrowars_work")] +
             (["--installer", args.retrowars] if args.retrowars else []) + ([] if args.again else ["--missing"]),
             r"^(\d+) of (\d+) parts done", why=r"^RetroWars import failed: (.+)"),
        # with RetroWars' AK-47 where it is there, so after it, else the FAMAS
        Step("sharpshooter", "extras", "Sharpshooter's picture", 0.3, "1" + ("+retrowars" if has["retrowars"] else ""),
             [tool("mode_icon", "make_sharpshooter.py"), "--xray", xray, "--assets", assets]),
        Step("hd", "hd", "HD textures", 25, "7" + ("+maps2" if has["maps"] else ""),
             [tool("hd_textures", "make_pack.py"), "--assets", assets, "--esrgan", ESRGAN] + (["--maps", maps] if has["maps"] else []),
             r"^(\d+) of (\d+) done"),
        Step("famas_hd", "hd", "HD textures for the FAMAS", 0.5, "1",
             [tool("famas", "make_famas.py"), "--assets", assets, "--hd", hd]),
        # its pictures are the HD textures' where they are there, so after them
        Step("combat_suit", "extras", "Bond's combat suit", 0.8, made_as(tool("combat_suit", "make_suit.py"), "1") + ("+hd" if has["hd"] else ""),
             [tool("combat_suit", "make_suit.py"), "--assets", assets, "--out", xray, "--hd", hd]),
    ]
    return out


def build_of(exe):
    """Which release it is: a new one has the plain icon again. The runtime's time, as the icon's change is the exe's own."""
    runtime = os.path.join(os.path.dirname(exe), "nightfireRuntime.dll")
    return int(os.path.getmtime(runtime)) if os.path.exists(runtime) else 0


def read_done():
    if not os.path.exists(DONE):
        return {}
    with open(DONE, encoding="utf-8") as f:
        return dict(line.rstrip("\n").split("=", 1) for line in f if "=" in line)


def write_done(done):
    with open(DONE + ".part", "w", encoding="utf-8", newline="\n") as f:
        f.writelines(f"{k}={v}\n" for k, v in done.items())
    os.replace(DONE + ".part", DONE)


class Teller:
    """Tells the window how far all of it is, from the minutes each step takes."""

    def __init__(self, minutes):
        self.all, self.before = max(sum(minutes), 0.01), 0
        self.lock = threading.Lock()

    def begin(self, title, minutes):
        self.title, self.minutes, self.part, self.begun = title, minutes, 0.0, time.time()
        self.tell()

    def tell(self, part=None):
        """part: how much of the step is done, when it says so."""
        with self.lock:
            if part is not None:
                self.part, self.told = part, time.time()
            spent = (time.time() - self.begun) / 60
            if self.part:
                pace = (self.told - self.begun) / 60 / self.part
                at, left = self.part, max(pace - spent, 0)
            else:  # nothing said: it slows down as it nears its time
                at, left = spent / (spent + self.minutes), max(self.minutes - spent, self.minutes * 0.1)
            whole = min((self.before + self.minutes * at) / self.all, 1)
            print(f"@at\t{whole:.4f}\t{left + self.all - self.before - self.minutes:.1f}\t{self.title}", flush=True)

    def end(self):
        self.before += self.minutes


def run(step, teller, log, env):
    log.write(f"\n== {step.title}\n")
    log.flush()
    child = subprocess.Popen([sys.executable, "-u", *step.command], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             encoding="utf-8", errors="replace", env=env, cwd=REPO)
    stop = threading.Event()

    def ticks():
        while not stop.wait(1):
            teller.tell()

    threading.Thread(target=ticks, daemon=True).start()
    count, why = 0, ""
    for line in child.stdout:
        log.write(line)
        log.flush()
        if step.why and step.why.match(line):
            why = step.why.match(line)[1].strip()
        found = step.progress and step.progress.match(line)
        if found:
            count += 1
            done, whole = map(int, found.groups()) if found.groups() else (count, step.of)
            teller.tell(min(done / max(whole, 1), 1))
    stop.set()
    return child.wait() == 0, why


def retrowars_file(path):
    """The player's RetroWars installer, and what is wrong with it, "" when it can be used (its sum is checked by the import)."""
    sys.path.insert(0, tool("retrowars"))
    from pathlib import Path
    import import_retrowars as rw
    path = Path(path) if path else rw.find_installer(Path(REPO))
    if not path or not path.is_file():
        return "", f"{rw.INSTALLER} is not in the assets folder"
    size = path.stat().st_size
    return str(path), "" if size == rw.INSTALLER_SIZE else f"{path.name} is {size:,} bytes, not {rw.INSTALLER_SIZE:,}"


def game_files(parts, teller):
    """The folder with the game's files: assets, or what is copied out of the disc image there."""
    from xbox_disc import XboxDisc
    assets = os.path.join(REPO, "assets")
    if os.path.exists(os.path.join(assets, "default.xbe")):
        return assets
    for path in sorted(glob.glob(os.path.join(glob.escape(assets), "*.iso"))):
        try:
            disc = XboxDisc(path)
        except (ValueError, OSError):
            continue
        if "default.xbe" not in disc.files or "eurocom/filesys.d00" not in disc.files:  # another game's
            continue
        want = [k for k in disc.files if k == "default.xbe" or k.startswith("eurocom/") or ("hd" in parts and k.startswith("driving/"))]
        size, copied = sum(disc.files[k][2] for k in want), 0

        def tell(n):
            nonlocal copied
            copied += n
            teller.tell(copied / size)

        for k in want:
            disc.copy(k, GAME, tell)
        return GAME
    raise ValueError("the Xbox game was not found in the assets folder")


def check_pc(path):
    sys.path.insert(0, tool("xray"))
    import make_xray
    try:
        files = make_xray.archive_files(*make_xray.open_archive(path))
    except SystemExit as e:
        print(str(e)[0].upper() + str(e)[1:] + ".")
        return 1
    except Exception:
        print("Its files could not be read.")
        return 1
    return 0 if "models/player/mp_q/mp_q.mdl" in files else print("It is not the whole PC version.") or 1


def clean():
    for name in os.listdir(LOCAL) if os.path.isdir(LOCAL) else []:
        if name not in KEPT:
            shutil.rmtree(os.path.join(LOCAL, name), ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--parts", nargs="+", choices=PARTS, default=["extras"])
    ap.add_argument("--pc", help="the PC version's disc image (.iso), its drive or folder, or its assets.007")
    ap.add_argument("--retrowars", metavar="FILE", help="RetroWar_Installer_Beta.exe, when it is not in the assets folder")
    ap.add_argument("--check-pc", metavar="PC", help="only say whether the PC version is there")
    ap.add_argument("--again", action="store_true", help="also what is done")
    ap.add_argument("--keep", action="store_true", help="keep what is unpacked meanwhile in .local")
    args = ap.parse_args()
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    sys.path.insert(0, HERE)
    if args.check_pc:
        return check_pc(args.check_pc)
    if not args.pc:
        args.parts = [p for p in args.parts if p not in ("pc", "maps")]
    no_retrowars = ""
    if "retrowars" in args.parts:
        args.retrowars, no_retrowars = retrowars_file(args.retrowars)
        if no_retrowars:
            args.parts = [p for p in args.parts if p != "retrowars"]
    os.makedirs(RESOURCES, exist_ok=True)
    os.makedirs(os.path.join(REPO, "logs"), exist_ok=True)
    done = {} if args.again else read_done()
    for key in ("finished", "asked"):
        done.pop(key, None)
    write_done(done)
    assets = os.path.join(REPO, "assets")
    copied = not os.path.exists(os.path.join(assets, "default.xbe"))
    if no_retrowars and not looks_alone(done):  # what was made from it before stays
        print(f"@failed\tRetroWars maps, fighters and weapons: {no_retrowars}", flush=True)
    todo = [s for s in steps(args, GAME if copied else assets) if s.part in args.parts and done.get(s.key) != s.version]
    if done.get("pc") and not os.path.exists(args.pc or ""):  # the disc is away: its portraits and lines another time, without a word
        todo = [s for s in todo if s.key not in ("pc_portraits", "pc_snow", "pc_lines")]
        if done.get("maps") and any(s.key == "maps" for s in todo):  # those from before stay
            todo = [s for s in todo if s.key != "maps"]
            print("@failed\tThe PC version's maps, which are out of date: the PC version was not found. Put its disc back, then run setup.bat", flush=True)
    if todo:
        need = max(FREE[s.part] for s in todo) + (DISC if copied else 0)
        free = shutil.disk_usage(REPO).free / 2 ** 30
        if free < need:
            print(f"@stop\tThis needs about {need:.0f} GB free on the drive the game is on, and {free:.1f} GB are.", flush=True)
            return 1
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("PYTHON")}
    env |= {"PYTHONUTF8": "1", "PYTHONNOUSERSITE": "1"}
    teller = Teller([s.minutes for s in todo] + ([1] if copied and todo else []))
    failed = []
    with open(os.path.join(REPO, "logs", "setup.log"), "w", encoding="utf-8") as log:
        if todo:
            try:
                if copied:
                    teller.begin("Reading your Xbox disc image", 1)
                game_files(args.parts, teller)
                if copied:
                    teller.end()
            except (ValueError, OSError) as e:
                print(f"@stop\t{str(e)[0].upper() + str(e)[1:]}.", flush=True)
                return 1
        for step in todo:
            teller.begin(step.title, step.minutes)
            made, why = run(step, teller, log, env)
            if made:
                done[step.key] = step.version
                write_done(done)
            else:
                failed.append(step)
                log.write(f"== {step.title}: failed\n")
                print(f"@failed\t{step.title}" + (f": {why}" if why else ""), flush=True)
            teller.end()
    for part in args.parts:
        if not any(s.part == part for s in failed):
            done["part_" + part] = "1"
    done["finished"] = str(build_of(os.path.join(REPO, "nightfire.exe")))  # a new release looks whether there is more to make
    write_done(done)
    if not args.keep:
        clean()
    return 0


if __name__ == "__main__":
    sys.exit(main())
