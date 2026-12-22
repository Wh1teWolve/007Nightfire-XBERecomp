"""The maps' signs and posters without the original game's names, by map_decals.js, in the unpacked game's folder.

The recipes draw on a browser's canvas, over the extracted pictures: Microsoft Edge does it here, unseen, from a page this
computer serves to itself. Without Edge the original pictures stay."""
import base64
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
from secrets import token_urlsafe
import subprocess
import tempfile
from threading import Event, Thread

from PIL import Image

RECIPES = Path(__file__).resolve().parent / "map_decals.js"
FOLDER = "MapDecals"
PAGE = """<!doctype html><meta charset=utf-8><script>%s
const inputs=%s,output={};
for(const [path,[width,height,encoded]] of Object.entries(inputs)){
 const canvas=document.createElement('canvas');
 canvas.width=width;canvas.height=height;
 const pixels=Uint8ClampedArray.from(atob(encoded),char=>char.charCodeAt(0));
 canvas.getContext('2d').putImageData(new ImageData(pixels,width,height),0,0);
 output[path]=mapPosterTexture(path,canvas).toDataURL('image/png').split(',')[1];
}
const upload=new XMLHttpRequest();
upload.open('POST',location.pathname,false);
upload.send(JSON.stringify(output));
</script>"""


def made(root, source, masked):
    """The picture to use for source: its remade one, if it has one."""
    try:
        name = source.relative_to(root / "Texture").as_posix()
    except ValueError:
        return source
    remade = root / FOLDER / file_name(name.lower(), masked)
    return remade if remade.is_file() else source


def file_name(key, masked):
    return key.replace("/", "__").removesuffix(".dds") + ("" if masked else "__opaque") + ".png"


def edge():
    for name in ("ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"):
        path = Path(os.environ.get(name, "")) / "Microsoft/Edge/Application/msedge.exe"
        if name in os.environ and path.is_file():
            return path
    return None


def draw(page, browser):
    """What the page sends back once it has run."""
    route, done, output = "/" + token_urlsafe(16), Event(), {}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200 if self.path == route else 404)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            if self.path == route:
                self.wfile.write(page)

        def do_POST(self):
            size = int(self.headers.get("Content-Length", 0))
            fits = self.path == route and 0 < size < 64 * 1024 * 1024
            if fits:
                output.update(json.loads(self.rfile.read(size)))
            self.send_response(204 if fits else 404)
            self.end_headers()
            if fits:
                done.set()

        def log_message(self, *_):
            pass

    with tempfile.TemporaryDirectory(prefix="map-decals-", ignore_cleanup_errors=True) as work, \
            ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        worker = Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            subprocess.run([str(browser), "--headless", "--disable-extensions", "--no-first-run",
                            "--disable-background-networking", "--disable-gpu", "--virtual-time-budget=12000",
                            f"--screenshot={Path(work) / 'done.png'}", f"--user-data-dir={Path(work) / 'profile'}",
                            f"http://127.0.0.1:{server.server_port}{route}"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, timeout=60,
                           creationflags=subprocess.CREATE_NO_WINDOW)
            done.wait(20)
        finally:
            server.shutdown()
            worker.join()
    return output


def make_decals(root):
    """Puts the remade pictures into root's own folder for them: how many."""
    recipes = RECIPES.read_text("utf8")
    there = {p.relative_to(root / "Texture").as_posix().lower(): p for p in (root / "Texture").rglob("*") if p.is_file()}
    inputs = {}
    for key in re.findall(r"^ '([^']+\.dds)'\s*:", recipes, re.M | re.I):
        if key in there:
            with Image.open(there[key]) as image:
                for suffix, mode in (("", "RGBA"), ("?opaque", "RGB")):
                    pixels = image.convert(mode).convert("RGBA")
                    inputs[key + suffix] = [*pixels.size, base64.b64encode(pixels.tobytes()).decode()]
    browser = edge()
    if not inputs or not browser:
        print("the maps keep their own signs: " + ("Microsoft Edge draws the others" if inputs else "none is there"), flush=True)
        return 0
    output = draw((PAGE % (recipes, json.dumps(inputs))).encode(), browser)
    if output.keys() != inputs.keys():
        raise ValueError(f"{len(output)} of {len(inputs)} signs of the maps came out")
    (root / FOLDER).mkdir(exist_ok=True)
    for key, data in output.items():
        (root / FOLDER / file_name(key.removesuffix("?opaque"), not key.endswith("?opaque"))).write_bytes(base64.b64decode(data, validate=True))
    return len(output)
