"""Convert RetroWars terrain and placed geometry through the Nightfire PC map tools."""

from collections import defaultdict
from functools import lru_cache
import re
import struct

import numpy as np
from PIL import Image

import convert
import fill
import pcbsp
import pcwrite
import render
import fountain
import retro_pictures
from retro_decals import made
from retro_light import PLAIN, LightMap
from retro_mesh import Mesh, string, uint


MAPS = {
    "Artifact": "Artifact", "BERINGIA": "Beringia", "Bloc": "Bloc",
    "BlocHalloween": "Bloc Halloween", "BlueStorm": "Blue Storm", "CADORO": "Cadoro",
    "ColdCave": "Cold Cave", "Harbor_ELIA": "Harbor Elia", "KHALI": "Khali",
    "KHYBER": "Khyber", "Ravello_2nd_st": "Ravello 2nd Street", "RedClover": "Red Clover",
    "MARIEN": "Marien",
}

# A line for the map menu each, at most 90 letters (tools/pc_maps/custom.py), written from what the maps show
ABOUT = {
    "Artifact": "Break into a hillside laboratory, from its cages to the reactor below.",
    "BERINGIA": "Fight across two rusting freighters moored side by side in the ice.",
    "Bloc": "Close quarters in an old town square below the cathedral spires.",
    "BlocHalloween": "The old town again, on a haunted night lit only by pumpkins.",
    "BlueStorm": "White villas and palm-lined stairways in a hillside resort.",
    "CADORO": "Ambush a weapons shipment among the walled houses of a desert town.",
    "ColdCave": "The last train has gone. Hold the platforms of a disused metro station.",
    "Harbor_ELIA": "A harbour at night: stacked containers outside, warehouses within.",
    "KHALI": "An arms convention with a jet on show, and guards at every monitor.",
    "KHYBER": "Arms dealers meet in a grand hotel. See to it that they check out.",
    "Ravello_2nd_st": "Convoys pass on 2nd Street. Wait for them in the alleys behind it.",
    "RedClover": "Broken arches and narrow lanes in an ancient city at dusk.",
    "MARIEN": "Find the secret base hidden beneath a quiet, half-ruined town.",
}

# A Nightfire sky (the PC version's, kept with what maps are made with) for a map that has none of its own: by its
# fog, which follows the time of day, and its ground
def fallback_sky(ini):
    fog = vector(ini.get("Fog.Color", "0.6 0.6 0.6"))
    ground = ini.get("Terrain.TextureSet", "").lower()
    if fog.mean() < 0.25:
        return "sky_dome_night"
    if ground.startswith("snow"):
        return "sky_dome_austria"
    if fog[0] > fog[2] + 0.05:  # warm haze
        return "sky_dome_afghanistan"
    return "sky_dome_island01"

# Metres to a RetroWars unit, by what both games have: an oil drum is 28.3 units high and 1.25 m in Nightfire, a car 96
# units long and 4.4 m, a chair 23 to 29 units and 1.1 to 1.3 m, a step 5 units and 0.2 m. Its own doors, 61 to 68 units,
# come out at 2.6 to 2.9 m. Up and north are different axes in placement records and mesh vertices.
METRES = 0.042
ANYONE = convert.ANYONE
PC_UNIT = METRES / pcbsp.UNIT  # the intermediate BSP uses inches
# On Bloc Halloween's wall this panel lies over another of the same picture. Cadoro's is an unseen wall across the middle
# of the map, which shuts its double doors
LEFT_OUT = {"BlocHalloween": {"hw_contest01"}, "CADORO": {"ghost_wall"}}
# What is flagged to be cut out is walked through (leaves, curtains, awnings, posters, rubble), but not these pictures:
# things of one piece whose picture has next to no holes, as metal stairs, a truck and the top of a bell tower,
WHOLE = {"sm_church_base", "ob_metal_stair", "ob_metal_wire", "ob_ladder", "60-1", "fm105_server", "wh_toolbox02_fm002",
         "fm105_booth03", "city_table_01", "city_book01", "ob_cart", "santo_window", "fm001_door1"}
# gratings, shelves, railings, gates, wire and panes, which stop who walks but not shots,
FENCES = {"ob_metal_floor", "cm_m_01", "aoto_floor06", "metal_wire_00_fm106", "metal_wire_01_fm106", "box_rack",
          "sm_metal", "sm_metal_01", "sm_metal_02", "city_wallmetal", "m_rail01_fm102", "m_rail02_fm201", "santo_fence",
          "em_wire", "entang01_wire01", "entang01_wire02", "m_metalgate01_fm201", "fm001_ap01", "fm001_ap09", "fm001_door4",
          "sm_door05", "under_shutter", "under_shutter1", "lab_monkeycage_bars_01", "wood_t", "window_1", "window_01",
          "win01", "win02", "escalator02", "mainship_window_fm106", "aoto_wall11"}
# and what nobody sees: the walls round the places to play in
BOUNDS = {"b_alpha", "ship_alpha_fm106"}
# Unseen walls of ours that stop who walks: lines on the ground in metres, with their lowest and highest. Blue Storm's two
# road blocks can be jumped, and past them (stairs to a terrace, a passage) its players get out of the map.
SHUT = {"BlueStorm": [([(94.4, 185.9), (94.4, 188.7), (93.3, 189.3), (93.3, 201)], 11, 21),
                      ([(188.8, 164.3), (188.8, 169.7)], 4.8, 9.6)]}
# Cadoro: from the woodpile at the defenders' start one gets on the wall round it, and over
SHUT["CADORO"] = [([(75.5, 112.5), (75.5, 95.5), (76.9, 93.5), (90, 93.5)], 10, 32)]
# Leaves of doors that are part of a mesh and stand ajar, too little for Nightfire's players: a place on the outer edge of
# each and on its hinge, on the ground in metres, and by how many degrees it is opened further: to half open, for one to peek past them
AJAR = {"CADORO": ("t01", [((146.04, 126.86), (145.70, 125.33), -32), ((144.88, 127.14), (145.72, 128.50), -13)])}
# Beringia's oil drums with the sign for danger of fire: they explode when shot, as the PC version's red barrels
BARRELS = {"fm106_obj_drum"}
DRAWN, SOLID, FENCE, BOUND, BARREL = range(5)
# Meshes called ladders are climbed from the side their own y points away from. This one is a flight of steps on wheels
STEPS = "ob_ladder"
GROUNDS = {"snow": "snow", "desert": "grnd", "urban": "cobble"}  # what the terrain sets are, as convert.py's MATERIALS


def vector(value):
    return np.array([float(x) for x in re.split(r"[/\s]+", value)])


def records(path, prefix, first):
    things = None
    for line in path.read_text(encoding="latin1").splitlines():
        fields = line.strip().split(None, 1)
        if len(fields) != 2 or not fields[0].startswith(prefix):
            continue
        key, value = fields[0].split(".", 1)[1], fields[1]
        if key == first:
            if things is not None:
                yield things
            things = {}
        if things is not None:
            things[key] = value
    if things is not None:
        yield things


def transform(placement):
    a, b, c = np.radians(-vector(placement["Rotate"]))
    sx, sy, sz = vector(placement["Scale"])
    ca, cb, cc = np.cos([a, b, c])
    sa, sb, sc = np.sin([a, b, c])
    rx = np.array([[1, 0, 0], [0, ca, sa], [0, -sa, ca]])
    ry = np.array([[cb, sb, 0], [-sb, cb, 0], [0, 0, 1]])
    rz = np.array([[cc, 0, -sc], [0, 1, 0], [sc, 0, cc]])
    return np.diag([sx, sz, sy]) @ (rz @ ry @ rx).T


def what_stops(path, masked):
    """Whether a picture's faces are only drawn, stop everything, only who walks, or are not even drawn."""
    name = path.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower()
    if name in BOUNDS:
        return BOUND
    return SOLID if not masked or name in WHOLE else FENCE if name in FENCES else DRAWN


class MapAssets:
    def __init__(self, root, textures):
        self.root = root
        self.textures = textures
        self.basename = defaultdict(list)
        for key, path in textures.items():
            self.basename[key.rsplit("/", 1)[-1]].append(path)
        self.meshes = {p.stem.lower(): p for p in sorted((root / "StaticMesh").rglob("*"))
                       if p.suffix.lower() in (".smf", ".tmf")}

    def texture(self, field):
        field = field.replace("\\", "/").lower().strip()
        tail = field.rsplit("/texture/", 1)[-1].removeprefix("texture/").lstrip("/")
        options = self.basename[field.rsplit("/", 1)[-1]]
        return self.textures.get("texture/" + tail) or (options[0] if len(options) == 1 else "")

    def materials(self, data, offset, end):
        nv, nf = struct.unpack_from("<II", data, offset + 256)
        at = offset + 264 + 28 * (nv + nf)
        if data[at]:
            raise ValueError("skinned mesh in static map geometry")
        at += 1
        for _ in range(2):
            present = data[at]
            at += 1
            if present:
                at += 6 * nf
                at += 4 + 14 * uint(data, at)
        subsets = uint(data, at)
        at += 4 + 4 * subsets
        for _ in range(subsets):
            if data[at:at + 8] != b"\x01\x00\x01\x00\x01\x00\x00\x00":
                raise ValueError("unexpected SMF triangle strip header")
            at += 12 + 2 * uint(data, at + 8)
        children = uint(data, at + 301)
        at += 305 if children else 0
        if at + 305 * (children or 1) > end:
            raise ValueError("SMF material outside its mesh")
        result = []
        for pos in range(at, at + 305 * (children or 1), 305):
            rgba = uint(data, pos + 129)
            path = self.texture(string(data, pos + 133)) if data[pos] else ""
            blend, cutout = struct.unpack_from("<II", data, pos + 265)
            result.append((path, tuple((rgba >> shift) & 255 for shift in (16, 8, 0)),
                           bool(blend or cutout), what_stops(path, blend or cutout)))
        return result

    @lru_cache(maxsize=256)
    def geometry(self, name):
        path = self.meshes[name]
        data = path.read_bytes()
        offsets = {23} if path.suffix.lower() == ".smf" else set()
        for match in re.finditer(b"NULL\0", data):
            at = match.start() - 128
            if at < 23 or at + 264 >= len(data):
                continue
            nv, nf = struct.unpack_from("<II", data, at + 256)
            if 0 < nv < 65536 and nf > 0 and at + 264 + 28 * (nv + nf) < len(data):
                offsets.add(at)
        offsets = sorted(offsets)
        if not offsets:
            raise ValueError(f"{path.name} has no readable geometry")
        meshes = []
        for start, end in zip(offsets, offsets[1:] + [len(data)]):
            mesh = Mesh(data, start, end, self.textures)
            if re.match(r"^LOD[1-9]", mesh.name, re.I) or mesh.name.lower().startswith("objbottom_"):
                continue
            slots = self.materials(data, start, end)
            # an old copy of the building left in its file, bare and beside its place (Ravello 2nd Street's sm_b_c_a_bw)
            if len(offsets) > 1 and mesh.light_uv is None and not any(path for path, *_ in slots):
                continue
            meshes.append((mesh, slots))
        return meshes


def add_ladder(level, meshes, matrix, position):
    """What convert.py makes a ladder to climb of."""
    xyz = np.concatenate([mesh.xyz for mesh, _ in meshes])
    front = np.array([xyz[:, 0].min() + xyz[:, 0].max(), 2 * xyz[:, 1].min(), 0]) / 2
    way = np.array([0, -1.0, 0]) @ matrix
    reach = xyz[:, 2] * np.linalg.norm(matrix[2])
    half = np.ptp(xyz[:, 0]) / 2 * np.linalg.norm(matrix[0])
    numbers = lambda values: " ".join(f"{v:.4f}" for v in values)
    level.entities.append({"classname": "info_imported_ladder",
                           "origin": numbers((front @ matrix + position[[0, 2, 1]]) * PC_UNIT),
                           "way": numbers(way / np.linalg.norm(way)),
                           "reach": numbers(np.array([reach.min(), reach.max(), half]) * METRES)})


class Pictures:
    def __init__(self, root, output):
        self.root, self.output = root, output
        self.pictures = {}
        output.mkdir()

    def get(self, source, rgb=(255, 255, 255), masked=False):
        key = (source, rgb if not source else (), masked)
        if key not in self.pictures:
            name = f"rw/{len(self.pictures):04d}_{source.stem.lower()[:27] if source else 'material'}"
            path = self.output / (name + ".png")
            path.parent.mkdir(exist_ok=True)
            if source:
                with Image.open(made(self.root, source, masked)) as image:
                    image = image.convert("RGBA" if masked else "RGB")
            else:
                image = Image.new("RGB", (4, 4), rgb)
            image.thumbnail((512, 512), Image.Resampling.LANCZOS)
            image.save(path)
            self.pictures[key] = name, image.size
        return self.pictures[key]

    def own(self, name, make):
        """A picture drawn by our own code."""
        if name not in self.pictures:
            image = make()
            path = self.output / "rw" / f"{len(self.pictures):04d}_{name}.png"
            path.parent.mkdir(exist_ok=True)
            image.save(path)
            self.pictures[name] = f"rw/{path.stem}", image.size
        return self.pictures[name]

    def ground(self, base, fine, kind):
        """The ground from above beside two by two of the fine picture that lies on each of its squares, as
        src/d3d/paint.cpp reads them. kind: a word for what it is made of (convert.py's MATERIALS)."""
        key = (base, fine)
        if key not in self.pictures:
            name = f"rw/{kind}_{len(self.pictures):04d}{convert.TILED}"
            path = self.output / (name + ".png")
            path.parent.mkdir(exist_ok=True)
            sheet = Image.new("RGB", (2048, 1024), (118, 112, 98))
            if base:
                with Image.open(base) as image:
                    sheet.paste(image.convert("RGB").resize((1024, 1024), Image.Resampling.BICUBIC), (0, 0))
            tile = Image.new("RGB", (512, 512), (128, 128, 128))
            if fine:
                with Image.open(fine) as image:
                    small = image.convert("RGB")
                around = Image.new("RGB", (small.width * 3, small.height * 3))  # made larger with its other side next to it
                for i in range(9):
                    around.paste(small, (i % 3 * small.width, i // 3 * small.height))
                tile = around.resize((1536, 1536), Image.Resampling.BICUBIC).crop((512, 512, 1024, 1024))
            for i in range(4):
                sheet.paste(tile, (1024 + i % 2 * 512, i // 2 * 512))
            sheet.save(path)
            self.pictures[key] = name, sheet.size
        return self.pictures[key]


def corners(assets, prop):
    """The lowest and highest corner of a placed mesh."""
    xyz = np.concatenate([mesh.xyz for mesh, _ in assets.geometry(prop["Name"].lower())])
    xyz = xyz @ transform(prop) + vector(prop["Position"])[[0, 2, 1]]
    return xyz.min(0), xyz.max(0)


def by_ladders(assets, props):
    """The unseen walls that keep who climbs on a ladder's top: too close together for Nightfire's players."""
    placed = [p for p in props if np.max(np.abs(vector(p["Position"]))) < 1e6]
    ladders = [corners(assets, p) for p in placed if "ladder" in p["Name"].lower() and p["Name"].lower() != STEPS]
    out = []
    for p in placed:
        if any(slot[3] == BOUND for _, slots in assets.geometry(p["Name"].lower()) for slot in slots):
            low, high = corners(assets, p)
            if (high - low)[:2].max() * METRES < 2.5 and any(
                    (low < h + 0.5 / METRES).all() and (high > l - 0.5 / METRES).all() for l, h in ladders):
                out.append(p)
    return out


def add_geometry(level, xyz, indices, uv, texture, size, normals=None, masked=False, light=PLAIN, light_uv=None):
    """light_uv: each corner's place in the map's picture of its light, else light is the one on it all."""
    points = xyz[indices] * PC_UNIT
    if normals is not None:
        flat = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
        reverse = (flat * normals[indices].sum(1)).sum(1) < 0
        points[reverse] = points[reverse][:, [0, 2, 1]]
        uv = uv.copy()
        uv[reverse] = uv[reverse][:, [0, 2, 1]]
        if light_uv is not None:
            light_uv = light_uv.copy()
            light_uv[reverse] = light_uv[reverse][:, [0, 2, 1]]
    for i, (p, t) in enumerate(zip(points, uv)):
        face = level.triangle(p, t, np.full((3, 3), light), texture, size, "wld_masked" if masked else "wld_lightmap")
        if face is not None and light_uv is not None:
            # the flat map from a place in the level to one in the picture that has the corners right
            across = (light_uv[i][1:] - light_uv[i][0]).T @ np.linalg.pinv(p[1:] - p[0]).T
            level.lights[face] = np.c_[across, light_uv[i][0] - across @ p[0]]


def add_fountain(level, meshes, matrix, position, pictures, light):
    """Its water and what floats on it, in place of the mesh's own."""
    up = np.array([0, 0, 1.0])
    # a leaf has the light of the nearest place of the mesh's own leaves
    mesh, slots = next((m, s) for m, s in meshes if any(masked for _, _, masked, _ in s))
    old = np.unique(mesh.indices[[slots[min(int(k), len(slots) - 1)][2] for k in mesh.material]])
    number = light.picture(fountain.MESH, position) if mesh.light_uv is not None else 0
    lit = light.place(number, mesh.light_uv)[np.isin(mesh.indices, old)] if number else None
    for (points, uv), (picture, size), masked, kind in (
            (fountain.water(), pictures.own("fountain" + convert.POND, fountain.water_picture), False, "info_imported_water"),
            (fountain.leaves(), pictures.own("fountain_leaves", fountain.leaves_picture), True, "func_illusionary")):
        first, xyz = len(level.faces), points.reshape(-1, 3) @ matrix + position[[0, 2, 1]]
        corners = np.arange(len(xyz)).reshape(-1, 3)
        normals = np.tile(up, (len(xyz), 1))
        on_light = None
        if masked:
            on_light = light.by_side(normals[corners])
            if number:
                there = mesh.xyz[mesh.indices[np.isin(mesh.indices, old)]]
                near = np.linalg.norm(points.mean(1)[:, None] - there[None], axis=2).argmin(1)
                on_light = np.repeat(lit[near][:, None], 3, 1)
        add_geometry(level, xyz, corners, uv, picture, size, normals, masked, light_uv=on_light)
        level.entities.append({"classname": kind, "model": f"*{level.model(first)}"})


def shut(level, name):
    for line, low, high in SHUT.get(name, ()):
        for a, b in zip(np.array(line[:-1], float), np.array(line[1:], float)):
            along = np.append((b - a) / np.linalg.norm(b - a), 0)
            across, up = np.array([-along[1], along[0], 0]), np.array([0, 0, 1.0])
            sides = [(along, along[:2] @ b), (-along, -along[:2] @ a), (across, across[:2] @ a + .05),
                     (-across, -across[:2] @ a + .05), (up, high), (-up, -low)]
            level.brush(pcwrite.PLAYER_WALL, [(n, d * PC_UNIT / METRES) for n, d in sides])


def opened(level, name, xyz, indices):
    """The corners of a placed mesh with its doors that stand ajar opened."""
    if AJAR.get(level, ("",))[0] != name:
        return xyz
    xyz, same = xyz.copy(), {}
    welded = np.array([same.setdefault(tuple(p), len(same)) for p in np.round(xyz * METRES, 2)])[indices]
    for edge, hinge, degrees in AJAR[level][1]:
        near = np.linalg.norm(xyz[:, :2] * METRES - edge, axis=1) < .15
        leaf, faces = set(welded[near[indices]]), 0
        while faces != len(leaf):
            faces = len(leaf)
            leaf |= set(welded[np.isin(welded, list(leaf)).any(1)].ravel())
        turned = np.unique(indices[np.isin(welded, list(leaf))])
        c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
        at = np.array(hinge) / METRES
        xyz[turned, :2] = (xyz[turned, :2] - at) @ np.array([[c, s], [-s, c]]) + at
        print(f"a door's leaf of {len(turned)} corners opened")
    return xyz


def sea_level(ini):
    if ini.get("Water.Enable", "").lower() != "true":
        return -np.inf
    return (float(ini["Water.HeightRatio"]) - .5) * float(ini["Terrain.HeightScale"])


def terrain(level, folder, ini, pictures, spawn_points):
    nx, nz, cols, rows = (int(ini["Terrain." + k]) for k in ("ColPatch", "RowPatch", "Col", "Row"))
    spacing = float(ini["Terrain.PatchSize"])
    heights = np.fromfile(folder / "TerrainGeometry", "<f4").reshape(nz, nx, rows + 1, cols + 1)
    # Authored starts sometimes all sit on opposite roofs or ledges. Include
    # nearby terrain in the walkable-area search, without assigning it to a team.
    # Nightfire's route builder only accepts seeds with a real floor and headroom.
    low, high = np.min(spawn_points, axis=0), np.max(spawn_points, axis=0)
    nav_lo, nav_hi = low[:2] - 1000, high[:2] + 1000
    # The minimap's square is the playing area. Past it the terrain runs on flat under the backs of the buildings, which
    # stand in the air there: starts, pickups and routes stay inside it.
    if "Minimap.OffsetPos" in ini:
        corners = vector(ini["Minimap.OffsetPos"]).reshape(2, 3)[:, [0, 2]]
        if np.all(corners[1] > corners[0]):
            nav_lo = np.minimum(low[:2] - 200, corners[0])
            nav_hi = np.maximum(high[:2] + 200, corners[1])
    level.entities[0]["imported_walk_bounds"] = " ".join(
        f"{v:.2f}" for v in np.concatenate((nav_lo, nav_hi)) * PC_UNIT)
    x0, z0 = np.maximum(0, ((low[:2] - 500) / spacing).astype(int))
    x1, z1 = np.minimum([nx * cols - 1, nz * rows - 1], ((high[:2] + 500) / spacing).astype(int))
    for iz in np.unique(np.linspace(z0, z1, 5, dtype=int)):
        for ix in np.unique(np.linspace(x0, x1, 5, dtype=int)):
            height = heights[iz // rows, ix // cols, iz % rows, ix % cols]
            if height < sea_level(ini):
                continue
            point = np.array([ix * spacing, iz * spacing, height]) * PC_UNIT
            level.entities.append({"classname": "info_player_start",
                                   "origin": " ".join(f"{p:.3f}" for p in point)})
    u, v = np.meshgrid(np.arange(cols + 1), np.arange(rows + 1))
    start = (v[:-1, :-1] * (cols + 1) + u[:-1, :-1]).flatten()
    indices = np.concatenate([start[:, None] + t for t in ((0, 1, cols + 1), (1, cols + 2, cols + 1))])
    uv = np.stack([u / cols, v / rows], -1).reshape(-1, 2)[indices]
    if (cols, rows) != (64, 64):
        raise ValueError(f"{folder.name}: its ground is not 64 squares wide, as its shader has it")
    files = {p.name.lower(): p for p in (folder / "Textures").iterdir()}
    made_of = next((made for word, made in GROUNDS.items() if word in ini.get("Terrain.TextureSet", "").lower()), "grnd")

    def seen_from_above(z, x):
        """The largest of its pictures: Marien's .dds is a stand-in 32 wide for its .bmp."""
        for name in (f"tx{z:02}x{x:02}", "tx00x00"):
            wide = {}
            for p in (files.get(name + ".bmp"), files.get(name + ".dds")):
                if p:
                    with Image.open(p) as image:
                        wide[image.width] = p
            if wide:
                return wide[max(wide)]
        return None
    for z in range(nz):
        for x in range(nx):
            xyz = np.stack([(u + x * cols) * spacing, (v + z * rows) * spacing, heights[z, x]], -1)
            name, size = pictures.ground(seen_from_above(z, x), files.get("detail.dds"), made_of)
            add_geometry(level, xyz.reshape(-1, 3), indices, uv, name, size)


def environment(level, assets, folder, ini, pictures):
    sky = assets.root / "StaticMesh" / "SkyBox" / (folder.name + ".ase")
    if sky.is_file():
        data = sky.read_text("latin1")
        paths = re.findall(r'\*BITMAP "([^"]+)"', data)

        def table(tag, dtype):
            rows = re.findall(r"(?m)\*" + tag + r"[ \t]+\d+[ \t]+([^\r\n]+)", data)
            return np.array([row.split() for row in rows], dtype=dtype)

        faces = np.array(re.findall(r"\*MESH_FACE\s+\d+:\s+A:\s*(\d+)\s+B:\s*(\d+)\s+C:\s*(\d+)"
                                    r"[^\r\n]*\*MESH_MTLID\s+(\d+)", data), dtype=int)
        xyz = table("MESH_VERTEX", float)
        uv = table("MESH_TVERT", float)[:, :2]
        uv[:, 1] = 1 - uv[:, 1]
        xyz -= (xyz.max(0) + xyz.min(0)) / 2
        # SKY_FAR metres out, in the intermediate BSP's inches once add_geometry has scaled it
        xyz *= convert.SKY_FAR / (pcbsp.UNIT * PC_UNIT * np.linalg.norm(xyz[:, :2], axis=1).max())
        uv_faces = uv[table("MESH_TFACE", int)]
        first = len(level.faces)
        for material in np.unique(faces[:, 3]):
            field = paths[material] if material < len(paths) else ""
            source = assets.texture(field)
            tex, size = pictures.get(assets.root / source if source else None, (162, 174, 193))
            keep = faces[:, 3] == material
            indices = faces[keep, :3]
            add_geometry(level, xyz, indices, uv_faces[keep], tex, size, -xyz, light=160)
        if first < len(level.faces):
            level.entities.append({"classname": "info_imported_skydome", "model": f"*{level.model(first)}"})
    if not any(e["classname"] == "info_imported_skydome" for e in level.entities):
        level.entities[0].update(skydome=fallback_sky(ini), skyterrain="none")

    height = sea_level(ini)
    if height > -np.inf:
        width = int(ini["Terrain.ColPatch"]) * int(ini["Terrain.Col"]) * float(ini["Terrain.PatchSize"])
        depth = int(ini["Terrain.RowPatch"]) * int(ini["Terrain.Row"]) * float(ini["Terrain.PatchSize"])
        points = np.array([[0, 0, height], [width, 0, height], [width, depth, height], [0, depth, height]])
        shade = tuple(np.clip(vector(ini.get("Water.DeepColor", "0.12/0.23/0.27")) * 255, 0, 255).astype(int))
        tex, size = pictures.get(None, shade)
        first = len(level.faces)
        corners = np.array([[0, 1, 2], [0, 2, 3]])
        add_geometry(level, points, corners, np.array([[0, 0], [1, 0], [1, 1], [0, 1]])[corners],
                     tex, size)
        level.entities.append({"classname": "info_imported_water", "model": f"*{level.model(first)}"})


def bsp_from_map(assets, folder, bsp, pictures):
    level, light = pcwrite.Level(), LightMap(folder / "ObjectLightMap")
    level.lights = {}  # by face
    ini = dict(re.findall(r"(?m)^(\w[\w.]+)[ \t]+([^\r\n]+)", (folder / "Init.dat").read_text("latin1")))
    level.entities.append({"classname": "worldspawn", "custom_map": "1", "keep_starts": "1"})
    # A team starts at the flag that is its own from the beginning. Those of the flags between them, and where the map has
    # them the ones of its deathmatch, all over it, are for matches without teams.
    side = {p["Name"].lower(): int(p["Team"]) for p in records(folder / "ControlPointTemplate.dat", "ControlPoint.", "Name")}
    spawn_points = []
    for file in ("PlayerSpawnTemplate.dat", "PlayerSpawnTemplate_d.dat"):
        for spawn in records(folder / file, "PlayerSpawn.", "Name") if (folder / file).is_file() else ():
            point = vector(spawn["Position"])[[0, 2, 1]]
            spawn_points.append(point)
            team = side.get(spawn.get("ControlPointName", "").lower(), -1) if file == "PlayerSpawnTemplate.dat" else -1
            level.entities.append({"classname": "info_player_deathmatch", "team_no": str(team if team in (0, 1) else ANYONE),
                                   "origin": " ".join(f"{p:.3f}" for p in point * PC_UNIT)})
    if not spawn_points:
        raise ValueError(f"{folder.name} has no spawn positions")
    terrain(level, folder, ini, pictures, spawn_points)
    props = [p for p in records(folder / "StaticObject.dat", ("StandardMesh.", "TreeMesh."), "Name")
             if p["Name"].lower() not in LEFT_OUT.get(folder.name, ())]
    beside = by_ladders(assets, props)
    props = [p for p in props if not any(p is b for b in beside)]
    for prop in props:
        light.picture(prop["Name"].lower(), vector(prop["Position"]))
    light.pack()
    for part in (SOLID, FENCE, BOUND, DRAWN, BARREL):
        first = len(level.faces)
        for prop in props:
            name = prop["Name"].lower()
            matrix = transform(prop)
            position = vector(prop["Position"])
            # The editor writes disabled placements with coordinates around 2**65.
            if not np.isfinite(position).all() or np.max(np.abs(position)) > 1e6:
                continue
            climbed = "ladder" in name and name != STEPS  # drawn only: its rails would stop who gets off at the top
            if climbed and part == SOLID:
                add_ladder(level, assets.geometry(name), matrix, position)
            for mesh, slots in assets.geometry(name):
                xyz = opened(folder.name, name, mesh.xyz @ matrix + position[[0, 2, 1]], mesh.indices)
                normals = mesh.normals @ np.linalg.pinv(matrix).T
                number = light.picture(name, position) if mesh.light_uv is not None else 0
                if number:
                    on_light = light.place(number, mesh.light_uv)
                else:
                    length = np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-6)
                    on_light = light.by_side((normals / length)[mesh.indices])
                for slot in np.unique(mesh.material):
                    path, rgb, masked, stops = slots[min(int(slot), len(slots) - 1)]
                    if name == fountain.MESH and masked:
                        continue  # add_fountain
                    if part != (BARREL if name in BARRELS else DRAWN if climbed else stops):
                        continue
                    faces = mesh.material == slot
                    texture, size = pictures.get(assets.root / path if path else None, rgb, masked)
                    add_geometry(level, xyz, mesh.indices[faces], mesh.uv[faces], texture, size,
                                 normals, masked, light_uv=on_light[faces])
            if part == BARREL and len(level.faces) != first:  # each is a thing of its own
                level.entities.append({"classname": "func_imported_barrel", "model": f"*{level.model(first)}"})
                first = len(level.faces)
        if part == SOLID:
            level.model(0)
        elif len(level.faces) != first:
            kind = {FENCE: "func_imported_fence", BOUND: "func_imported_bound", DRAWN: "func_illusionary"}[part]
            level.entities.append({"classname": kind, "model": f"*{level.model(first)}"})
    for prop in props:
        if prop["Name"].lower() == fountain.MESH:
            add_fountain(level, assets.geometry(fountain.MESH), transform(prop), vector(prop["Position"]), pictures, light)
    shut(level, folder.name)
    environment(level, assets, folder, ini, pictures)
    level.write(bsp)
    return level.lights, light


def build(assets, name, donor_files, work, output):
    folder = assets.root / "Maps" / name
    stem = "rw_" + name.lower()
    bsp, populated, routes = (work / f"{stem}{suffix}" for suffix in (".bsp", ".filled.bsp", ".wpt"))
    pictures = Pictures(assets.root, work / stem)
    lights, light = bsp_from_map(assets, folder, bsp, pictures)
    level, places = fill.fill(bsp, populated, routes)
    output.mkdir(parents=True, exist_ok=True)
    target = output / stem
    convert.convert(str(populated), str(routes), str(donor_files), str(donor_files / "phoenix.map"),
                    str(target.with_suffix(".bin")), [str(pictures.output)], lights)
    light.save(target.with_suffix(".light"))
    # The sight lists (.vis) come from a BSP of loose meshes that close off no rooms, so they hide whole buildings and
    # leave their chimneys and window frames in the air: the game draws everything when a map has none.
    target.with_suffix(".vis").unlink(missing_ok=True)
    whole = retro_pictures.briefing(assets.root, name)
    if whole:
        thumbnail = retro_pictures.map_dial(whole, name)
    else:
        thumbnail = render.render(level, places, convert.find_textures(str(pictures.output)))
    render.save(thumbnail, str(target.with_suffix(".xrp")))
    target.with_suffix(".txt").write_text(f"{MAPS[name]}\n{ABOUT[name]}\n", encoding="ascii")
