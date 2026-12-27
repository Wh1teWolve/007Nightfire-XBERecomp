"""Puts a newer release over this one: the game downloads and checks its zip (src/app/update.cpp), this unpacks and installs it.

    python tools/setup/update.py stage ZIP SHA256 SIZE      unpacks the zip into update/new, beside the game
    python update/runner/update.py install --wait PID       once the game has ended: swaps the files, starts the game again
    python update/runner/update.py rollback                 puts back what an install that was cut short had moved

The game runs "stage" behind its progress window, copies this script and the Python it runs on into update/runner, so that
nothing of the release is in use while it is replaced, and starts "install" there as it closes. Every file the new release
has is moved into place, and the one it replaces into update/backup; nightfire.exe goes last. When one move fails, every move
is undone in reverse, so the old release is whole again. update/journal.txt lists the moves as they are made: a start that
finds it without update/result.txt puts them back. What happened goes to update/result.txt, which the game reads on its next
start, and to logs/update.log.

Never touched: saves, settings, achievements, custom maps and music, fonts, piano.txt, what the setup made, the game's own
files and code, logs and the shader cache; a zip that has any of them is refused.

On its output a line of "@at" and how much is done (0 to 1), and one of "@failed" and why when it does not work.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import time
import zipfile

ZIP_NAME = "007Nightfire-XBERecomp.zip"
MOST = 4 << 30  # bytes unpacked
# beside the exe: what the player made, has or the game made on this PC. Folders end in "/"; compared without case
PLAYERS = ("hdd/", "settings.toml", "achievements.toml", "custom_maps/", "retrowars_maps/", "custom_music/", "fonts/", "piano.txt", "resources/",
           "assets/", "logs/", "update/", "shadercache/", "screenshots/", ".local/", "compiler/work/", "nightfire.dll", "driving.dll", "nightfire.dll.built.txt", "driving.dll.built.txt",
           "nightfire.exe.old")
RELEASES = ("resources/readme.md",)  # in a players' folder, and the release's own
MUST = ("nightfire.exe", "nightfireRuntime.dll", "tools/setup/update.py")
LAST = "nightfire.exe"


def say(*words):
    print("\t".join(str(w) for w in words), flush=True)


def fail(why):
    say("@failed", why)
    sys.exit(1)


class Install:
    """The folders of an install in progress, in the game's folder."""

    def __init__(self, game):
        self.game = os.path.abspath(game)
        self.root = os.path.join(self.game, "update")
        self.new, self.backup = os.path.join(self.root, "new"), os.path.join(self.root, "backup")
        self.journal, self.result = os.path.join(self.root, "journal.txt"), os.path.join(self.root, "result.txt")
        self.listed, self.installed = os.path.join(self.root, "new.txt"), os.path.join(self.root, "installed.txt")
        os.makedirs(os.path.join(self.game, "logs"), exist_ok=True)
        self.log = open(os.path.join(self.game, "logs", "update.log"), "a", encoding="utf-8")

    def note(self, text):
        self.log.write(time.strftime("%Y-%m-%d %H:%M:%S ") + text + "\n")
        self.log.flush()

    def write_result(self, **values):
        with open(self.result + ".part", "w", encoding="utf-8", newline="\n") as f:
            f.writelines(f"{k}={str(v).replace(chr(10), ' ')}\n" for k, v in values.items())
        os.replace(self.result + ".part", self.result)


def players(name):
    """Whether a path of the release, with "/" and as it is in the zip, is where the player's own files are."""
    low = name.lower()
    if low in RELEASES:
        return False
    return any(low == p or low.startswith(p) or (p.endswith("/") and low == p[:-1]) for p in PLAYERS)


def safe_name(name):
    """The zip's path of a file, or None when it would leave the folder or is otherwise odd."""
    if not name or name.startswith(("/", "\\")) or "\\" in name or ":" in name or "\0" in name:
        return None
    parts = name.split("/")
    if any(p in ("", ".", "..") or p != p.rstrip(". ") for p in parts):
        return None
    return name


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def stage(args):
    """Checks the zip again, then unpacks every file the release has into update/new."""
    inst = Install(os.getcwd())
    inst.note(f"stage {args.zip}")
    if os.path.basename(args.zip) != ZIP_NAME:
        fail("The download is not the release's zip.")
    if os.path.getsize(args.zip) != args.size or digest(args.zip) != args.sha256.lower():
        fail("The download is not the one the release lists.")
    shutil.rmtree(inst.new, ignore_errors=True)
    try:
        z = zipfile.ZipFile(args.zip)
    except zipfile.BadZipFile:
        fail("The download is not a zip.")
    files, seen = [], set()
    for info in z.infolist():
        if info.is_dir():
            continue
        name = safe_name(info.filename)
        if name is None:
            fail(f"The zip has a file outside the game's folder: {info.filename}")
        if name.lower() in seen:
            fail(f"The zip has {name} twice.")
        seen.add(name.lower())
        if players(name):
            fail(f"The zip would replace one of your own files: {name}")
        files.append((info, name))
    names = {n.lower() for _, n in files}
    if any(m.lower() not in names for m in MUST):
        fail("The zip is not a release of the game.")
    whole = sum(i.file_size for i, _ in files)
    if whole > MOST:
        fail("The zip unpacks to more than a release can be.")
    free = shutil.disk_usage(inst.game).free
    if free < whole + (256 << 20):
        fail(f"The update needs {whole / 2 ** 30 + 0.25:.1f} GB free on the game's drive, and {free / 2 ** 30:.1f} GB are.")
    done = 0
    for info, name in files:
        to = os.path.join(inst.new, *name.split("/"))
        os.makedirs(os.path.dirname(to), exist_ok=True)
        with z.open(info) as src, open(to, "wb") as dst:  # zipfile checks each file's CRC as it reads its end
            shutil.copyfileobj(src, dst, 1 << 20)
        stamp = time.mktime(info.date_time + (0, 0, -1))
        os.utime(to, (stamp, stamp))
        done += info.file_size
        say("@at", f"{done / max(whole, 1):.4f}")
    with open(inst.listed, "w", encoding="utf-8", newline="\n") as f:
        f.writelines(name + "\n" for _, name in files)
    inst.note(f"staged {len(files)} files, {whole} bytes")
    return 0


def wait_for(pid, seconds):
    """Whether the process ended within that time (or was gone already)."""
    import ctypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.restype = ctypes.c_void_p
    handle = kernel.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
    if not handle:
        return True
    try:
        return kernel.WaitForSingleObject(ctypes.c_void_p(handle), int(seconds * 1000)) == 0
    finally:
        kernel.CloseHandle(ctypes.c_void_p(handle))


def move(src, dst, tries=20):
    """os.replace, again for a while when a scanner or the closing game holds the file."""
    for i in range(tries):
        try:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            os.replace(src, dst)
            return
        except PermissionError:
            if i == tries - 1:
                raise
            time.sleep(0.25)


def read_lines(path):
    if not os.path.exists(path):
        return []
    with open(path, encoding="utf-8") as f:
        return [line.rstrip("\n") for line in f if line.strip()]


def aside(inst, name):
    """Clears a file's place. One that the game or this Python runs on cannot be replaced or deleted, but can be moved."""
    here = os.path.join(inst.game, *name.split("/"))
    if os.path.lexists(here):
        move(here, os.path.join(inst.root, "aside", str(time.time_ns()), os.path.basename(here)), 4)


def undo(inst):
    """Puts back each move of the journal, newest first; the paths that could not be."""
    stuck = []
    for line in reversed(read_lines(inst.journal)):
        kind, name = line.split("\t", 1)
        here, old = os.path.join(inst.game, *name.split("/")), os.path.join(inst.backup, *name.split("/"))
        try:
            if kind == "new":  # a file the old release did not have
                aside(inst, name)
            elif kind == "old" and os.path.exists(old):
                aside(inst, name)
                move(old, here)
        except OSError as e:
            inst.note(f"could not put back {name}: {e}")
            stuck.append(name)
    shutil.rmtree(os.path.join(inst.root, "aside"), ignore_errors=True)  # those still in use go at the next start
    if not stuck:
        os.remove(inst.journal)
    return stuck


def swap(inst):
    """Each file of update/new into place, its old one into update/backup; files only the old release had go to backup too."""
    new = read_lines(inst.listed)
    if not new or any(safe_name(n) is None or players(n) for n in new):
        raise RuntimeError("the list of new files is not right")
    new.sort(key=lambda n: n.lower() == LAST)
    gone = {n.lower(): n for n in read_lines(inst.installed)}
    for n in new:
        gone.pop(n.lower(), None)
    shutil.rmtree(inst.backup, ignore_errors=True)
    with open(inst.journal, "w", encoding="utf-8", newline="\n") as journal:
        def record(kind, name):
            journal.write(f"{kind}\t{name}\n")
            journal.flush()
            os.fsync(journal.fileno())

        for name in sorted(gone.values()):  # what the old release had and this one has not
            here = os.path.join(inst.game, *name.split("/"))
            if safe_name(name) and not players(name) and os.path.isfile(here):
                record("old", name)
                move(here, os.path.join(inst.backup, *name.split("/")))
        for name in new:
            here, staged = os.path.join(inst.game, *name.split("/")), os.path.join(inst.new, *name.split("/"))
            if not os.path.isfile(staged):
                raise RuntimeError(f"{name} was not unpacked")
            if os.path.lexists(here):
                record("old", name)
                move(here, os.path.join(inst.backup, *name.split("/")))
            else:
                record("new", name)
            if os.environ.get("NF_UPDATE_TEST_FAIL") == name:  # tests only: a file that cannot be put in place
                raise PermissionError(f"test failure at {name}")
            move(staged, here)
    with open(inst.installed + ".part", "w", encoding="utf-8", newline="\n") as f:
        f.writelines(n + "\n" for n in sorted(new, key=str.lower))
    os.replace(inst.installed + ".part", inst.installed)
    os.remove(inst.journal)


def restart(inst):
    exe = os.path.join(inst.game, "nightfire.exe")
    rest = ""
    path = os.path.join(inst.root, "restart.txt")
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            rest = f.read().strip()
    try:
        subprocess.Popen(f'"{exe}" {rest}'.strip(), cwd=inst.game, close_fds=True,
                         creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | 0x01000000)  # CREATE_BREAKAWAY_FROM_JOB
    except OSError:
        subprocess.Popen(f'"{exe}" {rest}'.strip(), cwd=inst.game, close_fds=True)


def install(args):
    inst = Install(args.dir)
    version, before = args.version or "?", args.current or "?"
    inst.note(f"install {before} -> {version}, waiting for {args.wait}")
    if args.wait and not wait_for(args.wait, 60):
        inst.note("the game did not close")
        inst.write_result(result="failed", version=version, why="The game did not close, so nothing was changed.")
        return 1
    if os.path.exists(inst.journal):  # one cut short before
        undo(inst)
    try:
        swap(inst)
    except Exception as e:
        inst.note(f"failed: {e!r}; putting back the old files")
        stuck = undo(inst)
        why = str(e.strerror if isinstance(e, OSError) and e.strerror else e)
        name = getattr(e, "filename", None)
        if name:
            why += f": {os.path.relpath(name, inst.game) if os.path.isabs(name) else name}"
        inst.write_result(result="failed", version=version, why=why, stuck=",".join(stuck))
        inst.note("old files back" if not stuck else f"{len(stuck)} files could not be put back, they are in update/backup")
        if not args.no_restart:
            restart(inst)
        return 1
    shutil.rmtree(inst.new, ignore_errors=True)
    inst.write_result(result="ok", version=version, previous=before)
    inst.note(f"installed {version}")
    if not args.no_restart:
        restart(inst)
    return 0


def rollback(args):
    inst = Install(args.dir)
    if not os.path.exists(inst.journal):
        return 0
    inst.note("rollback of an install cut short")
    stuck = undo(inst)
    inst.write_result(result="failed", version=args.version or "?", why="The update was cut short.", stuck=",".join(stuck))
    return 1 if stuck else 0


def main():
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="do", required=True)
    s = sub.add_parser("stage")
    s.add_argument("zip")
    s.add_argument("sha256")
    s.add_argument("size", type=int)
    for name in ("install", "rollback"):
        p = sub.add_parser(name)
        p.add_argument("--dir", default=os.getcwd(), help="the game's folder")
        p.add_argument("--version", help="the new release's")
        p.add_argument("--current", help="the release being replaced")
        if name == "install":
            p.add_argument("--wait", type=int, default=0, help="the game's process id")
            p.add_argument("--no-restart", action="store_true")
    args = ap.parse_args()
    return {"stage": stage, "install": install, "rollback": rollback}[args.do](args)


if __name__ == "__main__":
    sys.exit(main())
