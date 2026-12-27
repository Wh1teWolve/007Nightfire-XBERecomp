"""Fails when a file in git looks like it is the game's, a font's or a login: python tools/check_repo.py"""
import os
import re
import subprocess
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
ENDINGS = (".xbe", ".iso", ".007", ".bin", ".nav", ".vis", ".otf", ".ttf", ".ico", ".dds", ".wav", ".snd", ".xmv", ".bik",
           ".xry", ".xrm", ".xrp", ".pcg", ".mdl", ".bsp", ".wpt", ".exe", ".dll")
STARTS = (b"XBEH", b"KXC\x04", b"KXE\x06", b"KXT\x06", b"XRM2", b"XRY1", b"XRP1", b"XRP2", b"PCG3", b"PCS1", b"NFPM", b"NFRV", b"RIFF",
          b"DDS ", b"OTTO", b"\0\1\0\0\0", b"MZ")
LARGEST = 2 << 20
# RetroWars' installer and patches, and what tools/retrowars makes of them; and no address of its sites
RETROWARS = re.compile(r"(^|/)(retrowars_maps/|(dossier_)?rw_[^/]*$|ma(de_as|king)\.txt$|retrowar_?installer|([^/]*-)?patch[-_]\d+[^/]*\.zip$)|\.(light|chf|msi)$", re.I)
RETROWARS_SITE = re.compile(rb"://[^\s)\"'>]*retro-?wars?", re.I)
OWN = {"src/common/placeholder.ico"}  # drawn by tools/exe_icon/make_placeholder.py
OWN_FOLDERS = ("third_party/salamander_piano/", "third_party/m9_knife/", "third_party/hitmarker/", "third_party/knife_sounds/",
               "src/data/", "tools/gadgets/")  # the library piano's notes (Salamander Grand Piano, CC BY 3.0), the knife (M9 Bayonet, CC BY 4.0) the hit and knife sounds (Pixabay), and our own weapons and gadgets, not the game's
LOGIN_FILES = re.compile(r"(^|/)(\.env(\..*)?|\.dev\.vars.*|\.npmrc|\.netrc|credentials[^/]*|[^/]*\.(pem|key|pfx|p12))$", re.I)
LOGINS = re.compile(rb"\bgh[pousr]_[A-Za-z0-9]{30,}|\bgithub_pat_[A-Za-z0-9_]{40,}|-----BEGIN [A-Z ]*PRIVATE KEY|\b(AKIA|ASIA)[A-Z0-9]{16}\b"
                    rb"|\bAIza[0-9A-Za-z_-]{35}|\bsk-[A-Za-z0-9_-]{24,}|\bnpm_[A-Za-z0-9]{36}\b|[a-z]{2,8}://[^\s/:@\"'<>]+:[^\s/@\"'<>]{3,}@[A-Za-z0-9]"
                    rb"|(?i:CLOUDFLARE_\w+|CF_API\w*|account_id|api_?key|password|client_secret|(access|auth)_?token)[\"']?\s*[:=]\s*[\"'][^\"'\s]{6,}[\"']")

bad = []
for name in subprocess.run(["git", "ls-files", "-z"], cwd=REPO, capture_output=True, text=True, check=True).stdout.split("\0"):
    path = os.path.join(REPO, name)
    if not name or not os.path.isfile(path):
        continue
    with open(path, "rb") as f:
        data = f.read()
    start = data[:8]
    own = name in OWN or name.startswith(OWN_FOLDERS)
    if (not own and (name.lower().endswith(ENDINGS) or start.startswith(STARTS) or len(data) > LARGEST)) or RETROWARS.search(name) or \
            RETROWARS_SITE.search(data) or LOGIN_FILES.search(name) or LOGINS.search(data):
        bad.append(name)
for name in bad:
    print("should not be in git:", name)
sys.exit(bool(bad))
