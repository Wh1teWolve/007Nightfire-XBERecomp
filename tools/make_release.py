"""Packs the release zip from a finished build: python tools/make_release.py

Only what is listed here goes in. It stops when something is not what a fresh clone of the public repository builds:
changes that are not committed, or the player's own icon. It also stops when a file
looks like the game's or holds the path or the user name of the PC it was built on.

The game's code is never in the zip. nightfire.dll and driving.dll are made from the player's own copy on the first start, and
so is the rest of what the setup offers (tools/setup/setup.py). Its tools are in the zip, with what they need to run: a Python of
their own and Real-ESRGAN, which tools/get_bundled.py puts in .local/bundled.
"""
import getpass
import hashlib
import os
import re
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "out/build/release"
ZIP = REPO / "007Nightfire-XBERecomp.zip"  # one name for every release, so releases/latest/download/... stays a working link
# assets of the release beside the zip: what the game's updater reads (src/app/update.cpp), and the checksum for people
MANIFEST, CHECKSUM = REPO / "update.txt", REPO / (ZIP.name + ".sha256")
PROGRAMS = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"))

GAME_ENDINGS = (".xbe", ".iso", ".007", ".bin", ".nav", ".vis", ".otf", ".ttf", ".wav", ".snd", ".xmv", ".bik", ".xry", ".xrm",
                ".xrp", ".pcg", ".mdl", ".bsp", ".wpt", ".dds", ".ico", ".pdb", ".obj", ".cpp")
GAME_STARTS = (b"XBEH", b"KXC\x04", b"KXE\x06", b"KXT\x06", b"XRM2", b"XRY1", b"XRP1", b"XRP2", b"PCG3", b"PCS1", b"NFPM", b"NFRV", b"RIFF",
               b"DDS ", b"OTTO", b"\0\1\0\0\0")
# RetroWars' installer and patches, and what tools/retrowars makes of them: only the scripts go in
RETROWARS = re.compile(r"(^|/)(retrowars_maps/|(dossier_)?rw_[^/]*$|ma(de_as|king)\.txt$|retrowar_?installer|([^/]*-)?patch[-_]\d+[^/]*\.zip$)|\.(light|chf|msi)$", re.I)
RETROWARS_SIZE = 830167678  # of the installer, whatever it is called
GAME_CODE = ("nightfire.dll", "driving.dll")
BUNDLED = REPO / ".local/bundled"
NOT_FOR_PLAYERS = ("tools/make_release.py", "tools/get_bundled.py", "tools/check_repo.py", "tools/build_info.cmake", "tools/patch_code/",
                   "tools/exe_icon/make_placeholder.py", "tools/surfaces/", "tools/shader_seed.py", "tools/effect_shaders/", "tools/gadgets/",
                   "tools/seed_tour.txt")
FOR_ICONS = {"tools/gadgets/weapons/timed_charge.npz"}  # the weapon wheel's satchel charge is drawn from it
OURS = {"tools/dossier/glock.cpp", "tools/subpen_screens/art_dump.cpp", "tools/realesrgan/models/realesrgan-x4plus.bin"}  # end as the game's files do, and are not
PIANO = REPO / "third_party/salamander_piano"  # the library piano's notes (src/game/piano.cpp), CC BY 3.0: WAVs that are not the game's


def stop(why):
    sys.exit(f"no release made: {why}")


def git(*args):
    return subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True, check=True).stdout.strip()


def runtime():
    """The folder of the Visual C++ runtime."""
    where = PROGRAMS / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = subprocess.run([where, "-latest", "-products", "*", "-property", "installationPath"], capture_output=True, text=True).stdout.strip()
    found = sorted(Path(vs).glob("VC/Redist/MSVC/1*/x64/Microsoft.VC*.CRT"), key=lambda p: [int(n) for n in p.parts[-3].split(".")])
    return found[-1] if found else stop("the Visual C++ runtime was not found")


def contents():
    """Every file of the zip: its name there and where it comes from."""
    crt = runtime()
    sdk = Path((OUT / "sdk_dir.txt").read_text().strip())
    files = {name: OUT / name for name in ("nightfire.exe", "nightfireRuntime.dll", "drivingRuntime.dll", "dxcompiler.dll", "dxil.dll")}
    files |= {name: crt / name for name in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")}
    files["d3dcompiler_47.dll"] = PROGRAMS / "Windows Kits/10/Redist/D3D/x64/d3dcompiler_47.dll"
    files |= {name: REPO / name for name in ("README.md", "CHANGELOG.md", "LICENSE", "THIRD_PARTY.md", "resources/README.md")}
    files["THIRD_PARTY.txt"] = sdk / "THIRD_PARTY.txt"
    files["licenses/nightfire_remastered.txt"] = REPO / "third_party/nightfire_remastered/LICENSE"
    files["licenses/fidelityfx.txt"] = REPO / "third_party/fidelityfx/license.txt"
    files["licenses/game_icons.txt"] = REPO / "tools/wheel_icons/license.txt"
    files["licenses/salamander_piano.txt"] = PIANO / "README.txt"
    piano = {f"sounds/piano/{p.name}": p for p in sorted(PIANO.glob("*.wav"))}
    if not piano:
        stop(f"{PIANO} has no notes")
    OURS.update(piano)
    files |= piano
    # the multiplayer knife (src/game/knife.cpp): our own model, M9 Bayonet by Michael Karel, CC BY 4.0
    files["models/knife.pcg"] = REPO / "third_party/m9_knife/knife.pcg"
    files["models/knife-licence.txt"] = REPO / "third_party/m9_knife/README.txt"
    OURS.add("models/knife.pcg")
    # our own weapons and gadgets (tools/gadgets makes them): the game says nothing when one is missing
    models = {f"models/{p.name}": p for p in sorted((REPO / "src/data").glob("*.pcg"))}
    if len(models) != 30:
        stop(f"src/data has {len(models)} models, not 30")
    OURS.update(models)
    files |= models
    # the hit sound (src/game/impacts.cpp), Pixabay's, beside the exe as the build has it
    files["hitmarker.wav"] = REPO / "third_party/hitmarker/hitmarker.wav"
    files["licenses/hitmarker.txt"] = REPO / "third_party/hitmarker/README.txt"
    OURS.add("hitmarker.wav")
    knife = {f"sounds/knife/{p.name}": p for p in sorted((REPO / "third_party/knife_sounds").glob("*.wav"))}
    if len(knife) != 4:
        stop("third_party/knife_sounds needs its four sounds")
    OURS.update(knife)
    files |= knife
    announcer = {f"sounds/announcer/{p.name}": p for p in sorted((REPO / "src/data/announcer").glob("*.wav"))}
    if len(announcer) != 7:
        stop("src/data/announcer needs its seven lines")
    OURS.update(announcer)
    files |= announcer
    files["licenses/knife_sounds.txt"] = REPO / "third_party/knife_sounds/README.txt"
    # the starter shaders (src/d3d/shader_store.h): pipeline keys and templates holding only hashes of the game's shader
    # code, made by tools/shader_seed.py from the seed tour, so that a first play compiles nothing at a draw
    seeds = {f"shaderseed/{p.name}": p for p in sorted((REPO / "shaderseed").glob("*.seed"))}
    if len(seeds) != 2:
        stop("shaderseed needs both runtimes' starter shaders: run the seed tour (tools/seed_tour.txt), then tools/shader_seed.py")
    OURS.update(seeds)
    files |= seeds
    # what the first start builds the game's code with; xbe_recomp.exe looks for the runtime beside itself
    files |= {f"compiler/{name}": OUT / "compiler" / name for name in
              ("clang.exe", "lld-link.exe", "xbe_recomp.exe", "LLVM-LICENSE.txt", "nightfireRuntime.lib", "drivingRuntime.lib")}
    files |= {f"compiler/{name}": crt / name for name in ("msvcp140.dll", "vcruntime140.dll")}
    for folder in ("compiler/config", "compiler/include", "compiler/xdk", "FSR"):
        files |= {p.relative_to(OUT).as_posix(): p for p in (OUT / folder).rglob("*") if p.is_file()}
    return files | setup_files()


def setup_files():
    """The first start's setup: the repository's tools, and what runs them."""
    sys.path.insert(0, str(REPO / "tools/wheel_icons/game"))
    import game_icons
    os.makedirs(game_icons.CACHE, exist_ok=True)
    files = {name: REPO / name for name in git("ls-files", "tools").splitlines() if not name.startswith(NOT_FOR_PLAYERS) or name in FOR_ICONS}
    files["setup.bat"] = files.pop("tools/setup/setup.bat")
    files["tools/wheel_icons/game/edl.exe"] = Path(game_icons.build_unpacker())
    files["tools/dossier/glock.cpp"] = REPO / "src/game/glock.cpp"  # the tools read the gun's shape from it
    # the pictures HD Textures leaves out, which tools/hd_textures/make_pack.py and prune.py read where they are in the repository
    for name in ("soft_pictures.inc", "menu_pictures.inc"):
        files[f"src/gpu/{name}"] = REPO / "src/gpu" / name
    for folder in ("python", "realesrgan"):
        if not (BUNDLED / folder).is_dir():
            stop(f"{BUNDLED / folder} is missing: run tools/get_bundled.py")
        files |= {f"tools/{p.relative_to(BUNDLED).as_posix()}": p for p in (BUNDLED / folder).rglob("*")
                  if p.is_file() and p.suffix != ".pyc"}
    return files


def check(files):
    if git("status", "--porcelain", "--untracked-files=no"):
        stop("there are changes that are not committed")
    commit = re.search(r'"(.*)"', (OUT / "build_info.h").read_text())[1]
    if not git("rev-parse", "HEAD").startswith(commit):
        stop(f"the build is of {commit}, not of the commit checked out")
    if (REPO / "resources/icon.ico").exists():
        stop("resources/icon.ico would be in the build; make the release in a fresh clone")
    # paths of the PC it was built on
    private = {str(REPO), REPO.as_posix(), str(Path.home()), Path.home().as_posix()}
    private = [form for text in private for form in (text.lower().encode(), text.lower().encode("utf-16-le"))]
    user = re.compile(rb"[\\/]users[\\/]" + re.escape(getpass.getuser().lower().encode()))
    for name, path in files.items():
        if not path.is_file():
            stop(f"{path} is missing")
        if RETROWARS.search(name) or RETROWARS.search(path.name) or path.stat().st_size == RETROWARS_SIZE:
            stop(f"{name} is of RetroWars")
        data = path.read_bytes()
        if name not in OURS and (name.lower().endswith(GAME_ENDINGS) or data.startswith(GAME_STARTS)) or name.rsplit("/")[-1].lower() in GAME_CODE:
            stop(f"{name} looks like the game's")
        low = data.lower()
        if any(text in low for text in private) or user.search(low):
            stop(f"{name} holds a path of this PC")


def write_assets(version):
    """update.txt and the .sha256, to be uploaded with the zip."""
    h = hashlib.sha256()
    with open(ZIP, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    digest = h.hexdigest()
    lines = [f"version={version}", f"file={ZIP.name}", f"size={ZIP.stat().st_size}", f"sha256={digest}"]
    MANIFEST.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    CHECKSUM.write_text(f"{digest} *{ZIP.name}\n", encoding="utf-8", newline="\n")
    return digest


def main():
    version = re.search(r'kEnhancedVersion\[\] = "(.*)"', (REPO / "src/common/version.h").read_text())[1]
    files = contents()
    check(files)
    ZIP.unlink(missing_ok=True)
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr(zipfile.ZipInfo("assets/"), "")  # where the game goes
        for name in sorted(files, key=lambda n: ("/" in n, n.lower())):
            z.write(files[name], name)
    digest = write_assets(version)
    print(f"for the tag enhanced-{version}, which the game compares with the newest one")
    print(f"{ZIP.name}: {len(files)} files, {ZIP.stat().st_size / 1e6:.0f} MB, from {git('rev-parse', '--short', 'HEAD')}")
    print(f"sha256 {digest}")
    print(f"upload all three to the release: {ZIP.name}, {MANIFEST.name} (the game's updater reads it), {CHECKSUM.name}")


if __name__ == "__main__":
    main()
