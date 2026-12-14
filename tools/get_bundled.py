"""Puts what the setup in a release runs with into .local/bundled, for tools/make_release.py:

    python tools/get_bundled.py --esrgan "C:\\path\\to\\realesrgan"

Python comes from python.org, NumPy and Pillow from pypi.org, each checked against the sum of the version the tools were tried
with. Real-ESRGAN is the folder of its ncnn-vulkan download for Windows (https://github.com/xinntao/Real-ESRGAN/releases).
"""
import argparse
import hashlib
import io
import shutil
import urllib.request
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
BUNDLED, DOWNLOADS = REPO / ".local/bundled", REPO / ".local/bundle_downloads"
FILES = [
    ("https://www.python.org/ftp/python/3.10.11/python-3.10.11-embed-amd64.zip",
     "608619f8619075629c9c69f361352a0da6ed7e62f83a0e19c63e0ea32eb7629d"),
    ("https://files.pythonhosted.org/packages/8e/8b/1c131ab5a94c1086c289c6e1da1d843de9dbd95fe5f5ee6e61904c9518e2/"
     "numpy-2.1.3-cp310-cp310-win_amd64.whl", "ecc76a9ba2911d8d37ac01de72834d8849e55473457558e12995f4cd53e778e0"),
    ("https://files.pythonhosted.org/packages/d5/4e/78f7c5202ea2a772a5ab05069c1b82503e6353cd79c7e474d4945f4b82c3/"
     "pillow-11.0.0-cp310-cp310-win_amd64.whl", "a5629742881bcbc1f42e840af185fd4d83a5edeb96475a575f4da50d6ede337c"),
]
# the ._pth keeps a script's own folder off the path, and the tools import what lies beside them
LEFT_OUT = ("python310._pth", "python.cat", "pythonw.exe", "numpy-2.1.3.data/")
LEFT_OUT_ANYWHERE, LEFT_OUT_ENDINGS = ("/tests/", "/include/"), (".pyi", ".lib", ".whl")
ESRGAN = ("realesrgan-ncnn-vulkan.exe", "vcomp140.dll", "models/realesrgan-x4plus.bin", "models/realesrgan-x4plus.param")


def get(url, want):
    path = DOWNLOADS / url.rsplit("/", 1)[-1]
    if not path.exists():
        DOWNLOADS.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(url) as r:
            path.write_bytes(r.read())
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != want:
        raise SystemExit(f"{path} is not the file it should be")
    return zipfile.ZipFile(io.BytesIO(data))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--esrgan", required=True, type=Path)
    args = ap.parse_args()
    python = BUNDLED / "python"
    for url, want in FILES:
        z = get(url, want)
        for name in z.namelist():
            if not name.startswith(LEFT_OUT) and not name.endswith(LEFT_OUT_ENDINGS) and \
                    not any(part in name for part in LEFT_OUT_ANYWHERE):
                z.extract(name, python)
    for name in ESRGAN:
        to = BUNDLED / "realesrgan" / name
        to.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.esrgan / name, to)
    for path in (REPO / "third_party/realesrgan").iterdir():
        shutil.copyfile(path, BUNDLED / "realesrgan" / path.name)


if __name__ == "__main__":
    main()
