"""The office desks' monitor, keyboard and mouse, modelled in Blender: fine ones whose look is baked into a picture for each
colour, and the light ones that the game draws. make_desk.py runs it:

    blender -b --python-use-system-env -P tools/office_desk/model.py -- FOLDER LEGENDS

It writes FOLDER/desk.npz (by piece: places, normals and picture places by triangle) and FOLDER/grey.png and dark.png. LEGENDS
is the keys' letters, laid over the keyboard (keys.py).

Metres; x to the right of who sits there, y away, z up. The monitor and the keyboard are where the level's stand in one frame
round the desk set, z 0 the desk's top as the monitor has it; the mouse is round its tail end, pointing away with it."""
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Vector

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from keys import BLOCKS, DEEP, KEY, LEFT, NEAR, ROWS, STRIP, TOP, WIDE, deck, keys  # noqa: E402

SIZE = 2048
# how light each stuff is, of 1, grey desks' and dark ones'
STUFF = {
    "face": (.33, .060), "case": (.235, .043), "rail": (.060, .022), "button": (.42, .125), "lid": (.33, .066), "palm": (.105, .030),
    "frame": (.30, .055), "strip": (.25, .042), "cap": (.040, .026), "well": (.010, .008), "gap": (.012, .010), "lip": (.012, .012),
    "rubber": (.022, .018), "cord": (.13, .05), "wheel": (.30, .10),
}
LEGEND = (.50, .34)

# ---- the monitor, about the level's own glass

DOWN, OUT, FROM = Vector((0, .2164, .9763)), Vector((0, -.9763, .2164)), Vector((0, -.0741, .1258))
GLASS = (-.2603, .2601, .0287, .4634)
BEZEL, RAIL = .036, .0125


def at(u, v, w):
    return FROM + Vector((u, 0, 0)) + DOWN * v + OUT * w


def sheet(v):
    """How deep the glass lies; some of the level's are a few millimetres askew, and the lip goes that far over them."""
    return -.0278 + (v - GLASS[2]) / (GLASS[3] - GLASS[2]) * .0129


def front(v):
    return sheet(v) + .0065


# ---- the mouse, round its tail

LONG, HALF, ROUND, EDGE, CUT, WHEEL = .124, .0335, .0075, .0030, .46, .225


def back(s):
    return .0235 + .0088 * math.sin(math.pi * min(1, .12 + .72 * s)) ** 1.3


def inset(s, r):
    e = min(s, 1 - s) * LONG
    return 0 if e >= r else r - math.sqrt(max(0, r * r - (r - e) ** 2))


def mouse(s, x, z):
    return Vector((x, -LONG * s, z))


# ---- making

def stuff(name, n):
    """What shines by itself as much as it is lit: darker in hollows and below."""
    value = STUFF[name][n]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    nodes.clear()
    out, glow = nodes.new("ShaderNodeOutputMaterial"), nodes.new("ShaderNodeEmission")
    links.new(glow.outputs[0], out.inputs[0])
    hollow, face, split = nodes.new("ShaderNodeAmbientOcclusion"), nodes.new("ShaderNodeNewGeometry"), nodes.new("ShaderNodeSeparateXYZ")
    hollow.samples, hollow.inputs["Distance"].default_value = 2, .030
    links.new(face.outputs["Normal"], split.inputs[0])

    def sum_of(kind, a, b):
        node = nodes.new("ShaderNodeMath")
        node.operation = kind
        for i, v in enumerate((a, b)):
            if isinstance(v, float):
                node.inputs[i].default_value = v
            else:
                links.new(v, node.inputs[i])
        return node.outputs[0]

    up = sum_of("ADD", sum_of("MULTIPLY", split.outputs[2], .16), .88)
    light = sum_of("MULTIPLY", sum_of("ADD", sum_of("MULTIPLY", hollow.outputs["AO"], .58), .42), up)
    if name == "cap":
        place, across, image = nodes.new("ShaderNodeSeparateXYZ"), nodes.new("ShaderNodeCombineXYZ"), nodes.new("ShaderNodeTexImage")
        links.new(face.outputs["Position"], place.inputs[0])
        links.new(sum_of("DIVIDE", sum_of("SUBTRACT", place.outputs[0], LEFT), WIDE), across.inputs[0])
        links.new(sum_of("DIVIDE", sum_of("SUBTRACT", place.outputs[1], NEAR), DEEP), across.inputs[1])
        image.image = bpy.data.images.load(os.path.abspath(LEGENDS))
        image.image.colorspace_settings.name = "Non-Color"
        links.new(across.outputs[0], image.inputs[0])
        ink = sum_of("MULTIPLY", image.outputs[0], sum_of("GREATER_THAN", split.outputs[2], .8))
        of = sum_of("ADD", sum_of("MULTIPLY", ink, LEGEND[n] - value), value)
    else:
        of = value
    links.new(sum_of("MULTIPLY", light, of), glow.inputs[1])
    glow.inputs[0].default_value = (.985, 1, 1.02, 1)
    return m


def lamp():
    m = bpy.data.materials.new("lamp")
    m.use_nodes = True
    nodes = m.node_tree.nodes
    nodes.clear()
    out, glow = nodes.new("ShaderNodeOutputMaterial"), nodes.new("ShaderNodeEmission")
    glow.inputs[0].default_value = (.42, 1, .50, 1)
    m.node_tree.links.new(glow.outputs[0], out.inputs[0])
    return m


class Kit:
    """Parts of one piece, all fine or all light ones."""

    def __init__(self, fine, stuffs=None):
        self.fine, self.stuffs, self.parts = fine, stuffs, []

    def put(self, bm, name, crease=40):
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        bm.free()
        if self.stuffs:
            mesh.materials.append(self.stuffs[name])
        for p in mesh.polygons:
            p.use_smooth = True
        o = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(o)
        if self.fine:
            o.modifiers.new("e", "EDGE_SPLIT").split_angle = math.radians(crease)
        self.parts.append(o)
        return o

    def box(self, name, x, y, z, r=.002, frame=None, gone=""):
        """gone: sides of a light one that nobody sees, of x X y Y z Z."""
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1)
        ends = (x, y, z)
        for v in bm.verts:
            v.co = Vector([(e[0] + e[1]) / 2 + v.co[i] * (e[1] - e[0]) for i, e in enumerate(ends)])
        hidden = [f for f in bm.faces for side in gone if not self.fine and
                  all(abs(v.co["xyz".index(side.lower())] - ends["xyz".index(side.lower())][side.isupper()]) < 1e-6 for v in f.verts)]
        if frame:
            for v in bm.verts:
                v.co = frame(*v.co)
        if hidden:
            bmesh.ops.delete(bm, geom=hidden, context="FACES")
        edges = [e for e in bm.edges if len(e.link_faces) == 2]
        if r:
            bmesh.ops.bevel(bm, geom=edges, offset=r, segments=3 if self.fine else 1, profile=.5, affect="EDGES", clamp_overlap=True)
        return self.put(bm, name, 60)

    def rings(self, name, rings, cap=False, crease=28):
        bm = bmesh.new()
        rows = [[bm.verts.new(at(u, v, w(v) if callable(w) else w)) for u, v in self.outline(d, r)] for d, r, w in rings]
        for a, b in zip(rows, rows[1:]):
            for i in range(len(a)):
                j = (i + 1) % len(a)
                bm.faces.new((a[i], a[j], b[j], b[i]))
        if cap:
            bm.faces.new(rows[-1])
        return self.put(bm, name, crease)

    def outline(self, d, r):
        """A frame so far outside the glass, its corners round."""
        l, right, foot, top = GLASS[0] - d, GLASS[1] + d, GLASS[2] - d, GLASS[3] + d
        steps, out = 8 if self.fine else 2, []
        for x, y, a in ((right - r, foot + r, -90), (right - r, top - r, 0), (l + r, top - r, 90), (l + r, foot + r, 180)):
            for k in range(steps + 1):
                t = math.radians(a + 90 * k / steps)
                out.append((x + r * math.cos(t), y + r * math.sin(t)))
        return out


def monitor(kit):
    over = lambda k: lambda v: front(v) + k
    foot, top, rear = GLASS[2] - BEZEL, GLASS[3] + BEZEL, -.0462
    side = lambda u, v, q: at(u, v, rear + (front(v) - .0030 - rear) * q)
    rails = (GLASS[0] - BEZEL - RAIL, GLASS[0] - BEZEL + .0006), (GLASS[1] + BEZEL - .0006, GLASS[1] + BEZEL + RAIL)
    if kit.fine:
        kit.rings("lip", [(-.0030, .001, lambda v: sheet(v) - .006), (-.0028, .001, lambda v: sheet(v) + .0048), (-.0018, .0015, lambda v: sheet(v) + .0056), (.0062, .003, lambda v: sheet(v) + .0056)], crease=25)
        kit.rings("face", [(.0060, .003, over(-.003)), (.0060, .003, over(-.0008)), (.0068, .0035, over(0)), (.0346, .0035, over(0)), (.0356, .0045, over(-.0004)), (.0360, .005, over(-.0014)), (.0360, .005, over(-.0095))])
        kit.rings("gap", [(.0355, .0045, over(-.009)), (.0345, .004, over(-.0095)), (.0345, .004, over(-.0115)), (.0355, .0045, over(-.0115))])
        kit.rings("case", [(.0345, .004, over(-.0110)), (.0360, .005, over(-.0110)), (.0360, .005, -.0462), (.0352, .0045, -.0482), (.0332, .0035, -.0490)], cap=True)
    else:
        kit.rings("case", [(-.0030, .001, lambda v: sheet(v) - .006), (-.0024, .0015, lambda v: sheet(v) + .0056), (.0060, .003, lambda v: sheet(v) + .0056), (.0066, .0033, over(0)), (.0350, .004, over(0)), (.0360, .005, over(-.0012)), (.0360, .005, -.0468), (.0338, .004, -.0490)], cap=True)
    for n, (a, c) in enumerate(rails):
        kit.box("rail", (a, c), (foot, top), (0, 1), .0016, side, gone="Xx"[n])
        if kit.fine:
            x = (a, c)[n]
            for q in (.40, .52, .64):
                kit.box("gap", (x - .0003, x + .0003), (foot + .012, top - .012), (q - .014, q + .014), 0, side)
    kit.box("case", (-.185, .185), (.075, .405), (-.0625, -.047), .0025, at, gone="Z")
    if kit.fine:
        for g in (-1, 1):
            for k in range(16):
                x = g * .095 - .060 + k * .008
                kit.box("gap", (x - .0017, x + .0017), (.315, .375), (-.0629, -.0618), 0, at)
        kit.box("gap", (-.12, .12), (.0742, .0760), (-.0595, -.0510), 0, at)
        kit.box("rail", (-.030, .030), (.337, .353), (-.0630, -.0620), .0003, at)
        y, on = GLASS[2] - .0205, lambda u, v, w: at(u, v, front(v) + w)
        for k in range(3):
            kit.box("button", (.150 + k * .021, .166 + k * .021), (y - .0028, y + .0028), (-.001, .0010), .0005, on)
        kit.box("button", (.217, .240), (y - .0038, y + .0038), (-.001, .0013), .0006, on)
        kit.box("lamp", (.2465, .2510), (y - .0011, y + .0011), (-.001, .0006), 0, on)
        kit.box("gap", (-.1104, .1104), (-.0504, .0684), (.0062, .0076), 0)
        kit.box("rail", (-.013, .013), (-.0885, .190), (-.0692, -.0686), 0, at)
        kit.box("rail", (-.013, .013), (-.0785, .166), (-.0854, -.0848), 0, at)
    kit.box("case", (-.110, .110), (-.050, .068), (.0010, .0150), .0018, gone="z")
    kit.box("face", (-.040, .040), (-.100, .200), (-.0850, -.0690), .0016, at, gone="yY")
    kit.box("case", (-.054, .054), (.166, .246), (-.0875, -.0615), .0020, at, gone="Z")


def keyboard(kit):
    # the body: its side's outline from the front's foot round over the back
    side = [(-.3484, .0016), (-.3484, .0221), (-.2770, .0221), (-.2404, .0276), (-.1896, .0469), (-.1760, .0469), (-.1745, .0300), (-.2343, .0050)]
    bm = bmesh.new()
    ends = [[bm.verts.new((x, y, z)) for y, z in side] for x in (-.2830, .2927)]
    bm.faces.new(ends[0]), bm.faces.new(ends[1][::-1])
    n = len(side)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((ends[0][i], ends[1][i], ends[1][j], ends[0][j]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    hard = [e for e in bm.edges if e.calc_face_angle(0) > math.radians(32)]
    bmesh.ops.bevel(bm, geom=hard, offset=.0022, segments=3 if kit.fine else 1, profile=.5, affect="EDGES")
    if not kit.fine:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.normal.z < -.9], context="FACES")
    kit.put(bm, "frame", 30)
    if kit.fine:
        def over(name, x0, x1, y0, y1, h):
            """A thin sheet over the body's top."""
            ys = sorted({y0, y1, *(p[0] for p in TOP if y0 < p[0] < y1)})
            bm = bmesh.new()
            low = [[bm.verts.new((x, y, deck(y) + z)) for y in ys] for x, z in ((x0, -.001), (x0, h), (x1, h), (x1, -.001))]
            for a, b in zip(low, low[1:]):
                for i in range(len(ys) - 1):
                    bm.faces.new((a[i], b[i], b[i + 1], a[i + 1]))
            for i in (0, -1):
                bm.faces.new([row[i] for row in low])
            kit.put(bm, name, 30)
        for x, count in BLOCKS:
            over("well", x - .0012, x + count * KEY + .0012, ROWS[0] - .0140, ROWS[-1] + .0138, .0004)
        over("strip", STRIP[0], STRIP[1], ROWS[0] - .0140, ROWS[-1] + .0138, .0010)
        for k in range(3):
            x, y = sum(STRIP) / 2, -.2000 - k * .0100
            kit.box("lamp" if k == 0 else "well", (x - .0022, x + .0022), (y - .0014, y + .0014), (deck(y) - .001, deck(y) + .0022), 0)
        caps = [(x, half - .0008, row) for x, half, row in keys()]
    else:  # a bar for each row of a block
        caps = [(x + count * KEY / 2, count * KEY / 2 - .0008, row) for row in range(len(ROWS)) for x, count in BLOCKS]
    bm = bmesh.new()
    for x, half, row in caps:
        y = ROWS[row]
        deep, high, narrow = KEY / 2 - .0008, .0082, .0026
        place = []
        for grow, up in ((0, -.0002), (narrow, high)):
            for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                yy = y + sy * (deep - grow)
                lean = (deck(y + deep) - deck(y - deep)) / (2 * deep)
                place.append(bm.verts.new((x + sx * (half - grow), yy, deck(y) + (yy - y) * lean + up)))
        a, b = place[:4], place[4:]
        faces = [bm.faces.new(b)] + [bm.faces.new((a[i], a[(i + 1) % 4], b[(i + 1) % 4], b[i])) for i in range(4)]
        if kit.fine:
            edges = {e for f in faces for e in f.edges if len(e.link_faces) == 2}
            bmesh.ops.bevel(bm, geom=list(edges), offset=.0009, segments=2, profile=.5, affect="EDGES")
    kit.put(bm, "cap", 50)


def body(kit):
    """The mouse's: rows across it from its tail on, each from one side over the back to the other."""
    fine, line = kit.fine, .00055
    ends = 10 if fine else 3
    corner = [ROUND / LONG * (1 - math.cos(math.pi / 2 * i / ends)) for i in range(ends + 1)]
    rows = corner + [1 - c for c in corner] + [ROUND / LONG + (1 - 2 * ROUND / LONG) * i / (60 if fine else 6) for i in range(61 if fine else 7)]
    if fine:
        rows += [CUT - line / LONG * 1.6, CUT - line / LONG, CUT + line / LONG, CUT + line / LONG * 1.6]
    rows = sorted(rows)
    rows = [s for i, s in enumerate(rows) if i == 0 or s - rows[i - 1] > 1e-5]
    bm, made = bmesh.new(), []
    for s in rows:
        w, z = HALF - inset(s, ROUND), back(s) - inset(s, EDGE)
        rim, half = w - EDGE, []  # from the middle outward
        crown = lambda x: .0014 * (1 - (x / HALF) ** 2)
        for x in [line, line * 1.6] + [line * 1.6 + (rim - line * 1.6) * k / 11 for k in range(1, 12)] if fine else [rim * .5, rim]:
            half.append((x, z + crown(x)))
        for k in range(1, 6 if fine else 3):
            t = math.pi / 2 * k / (5 if fine else 2)
            half.append((rim + EDGE * math.sin(t), z + crown(rim) - EDGE * (1 - math.cos(t))))
        seam = back(s) - .0072
        half += [(w, seam), (w, seam - .0001), (w, seam - .0010), (w, seam - .0011), (w, .0046)] if fine else [(w, .0006)]
        n = len(half)
        whole = [(-x, z) for x, z in half[::-1]] + ([] if fine else [(0, z + crown(0))]) + half
        cut, row = .0010 if fine and abs(s - CUT) * LONG < line * 1.01 else 0, []
        for i, (x, z) in enumerate(whole):
            if fine:
                j = i - n if i >= n else n - 1 - i
                if j < n - 5:
                    z -= cut
                    x -= math.copysign(cut * .6, x) if j > 12 else 0
                if j == 0 and s < CUT:
                    z -= .0010
                if j in (n - 4, n - 3):
                    x -= math.copysign(.0007, x)
            row.append(bm.verts.new(mouse(s, x, z)))
        made.append(row)
    wide = len(made[0])
    n = wide // 2
    names = ["case", "lid", "palm", "gap"]
    for a, b, s0, s1 in zip(made, made[1:], rows, rows[1:]):
        middle = (s0 + s1) / 2
        for i in range(wide - 1):
            face = bm.faces.new((a[i], a[i + 1], b[i + 1], b[i]))
            j = i - n if i >= n else n - 2 - i
            if fine:
                seam = n - 5 <= j < n - 2 or (j < n - 5 and (abs(middle - CUT) * LONG < line or (j == -1 and middle < CUT)))
                face.material_index = 0 if j >= n - 2 else 3 if seam else 1 if middle < CUT else 2
    for row, tail in ((made[0], True), (made[-1], False)):
        if fine:
            for j in range(n - 1):
                face = bm.faces.new((row[n - 1 - j], row[n + j], row[n + j + 1], row[n - 2 - j]))
                face.material_index = 0 if j >= n - 2 else 3 if j >= n - 5 else 1 if tail else 2
        else:
            bm.faces.new(row)
    o = kit.put(bm, "case", 32)
    if fine:
        o.data.materials.clear()
        for name in names:
            o.data.materials.append(kit.stuffs[name])
        loop = [(s, 1) for s in rows] + [(s, -1) for s in rows[::-1]]
        sole = bmesh.new()
        rings = [[sole.verts.new(mouse(.5 + (s - .5) * .984, q * (HALF - inset(s, ROUND) - .0010), z)) for s, q in loop] for z in (.0005, .0050)]
        for i in range(len(loop)):
            j = (i + 1) % len(loop)
            sole.faces.new((rings[0][i], rings[0][j], rings[1][j], rings[1][i]))
        kit.put(sole, "rubber")


def pointer(kit):
    body(kit)
    z, lean = back(WHEEL) + .0014, (back(WHEEL + .02) - back(WHEEL - .02)) / (.04 * LONG)
    on = lambda x, y, h: mouse(WHEEL + y / LONG, x, z + y * lean + h)
    if kit.fine:
        kit.box("case", (-.0062, .0062), (-.0145, .0145), (-.003, .0007), .0005, on)
        kit.box("well", (-.0045, .0045), (-.0125, .0125), (-.003, .0009), .0002, on)
    bm, r, w, n, rows = bmesh.new(), .0095, .0033, 72 if kit.fine else 16, []
    for x, rr in ((-w, r * .93), (-w * .8, r), (w * .8, r), (w, r * .93)) if kit.fine else ((-w, r * .97), (w, r * .97)):
        rib = lambda k: rr - (.0005 if kit.fine and k % 3 == 0 and abs(x) < w * .9 else 0)
        rows.append([bm.verts.new(on(x, rib(k) * math.cos(2 * math.pi * k / n), -.0060 + rib(k) * math.sin(2 * math.pi * k / n))) for k in range(n)])
    for a, b in zip(rows, rows[1:]):
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
    bm.faces.new(rows[0]), bm.faces.new(rows[-1])
    if not kit.fine:  # what is in the mouse
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < z + (-WHEEL * LONG - v.co.y) * lean - .0015], context="VERTS")
    kit.put(bm, "wheel", 50)
    # what the cord comes out of
    bm, steps, rows = bmesh.new(), 20 if kit.fine else 7, []
    for y, r in ((-.004, .0042), (.003, .0041), (.012, .0029)):
        rows.append([bm.verts.new((r * math.cos(2 * math.pi * k / steps), y, .0094 + r * math.sin(2 * math.pi * k / steps))) for k in range(steps)])
    for a, b in zip(rows, rows[1:]):
        for k in range(steps):
            bm.faces.new((a[k], a[(k + 1) % steps], b[(k + 1) % steps], b[k]))
    bm.faces.new(rows[-1])
    kit.put(bm, "rubber", 50)


PIECES = (("monitor", monitor, 1.0), ("keyboard", keyboard, 2.0), ("mouse", pointer, 3.6))  # and how close by their pictures are seen


def only(objects, active):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objects:
        o.select_set(True)
    active.select_set(True)
    bpy.context.view_layer.objects.active = active


def light(name, make):
    """The game's: its parts one mesh, their flat sides flat."""
    kit = Kit(False)
    make(kit)
    only(kit.parts, kit.parts[0])
    bpy.ops.object.join()
    o = kit.parts[0]
    o.name = "light_" + name
    o.data.materials.clear()
    m = o.modifiers.new("t", "TRIANGULATE")
    m = o.modifiers.new("n", "WEIGHTED_NORMAL")
    m.weight = 100
    for m in list(o.modifiers):
        bpy.ops.object.modifier_apply(modifier=m.name)
    return o


def unwrap(objects):
    for o, (_, _, close) in zip(objects, PIECES):
        only([], o)
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(50), island_margin=0)
        bpy.ops.object.mode_set(mode="OBJECT")
        # as large as it is, times how close it is seen
        layer, uv, real = o.data.uv_layers[0].data, 0, 0
        for p in o.data.polygons:
            a, b, c = (Vector(layer[i].uv) for i in p.loop_indices)
            uv += abs((b - a).cross(c - a)) / 2
            real += p.area
        k = math.sqrt(real / uv) * close
        for loop in layer:
            loop.uv = loop.uv * k
    # one place more: the cords' look
    only(objects, objects[0])
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.pack_islands(udim_source="CLOSEST_UDIM", rotate=True, rotate_method="AXIS_ALIGNED", scale=True, margin_method="FRACTION", margin=.003, shape_method="CONCAVE")
    bpy.ops.object.mode_set(mode="OBJECT")
    for o in objects:  # a strip at the foot is left for them
        for loop in o.data.uv_layers[0].data:
            loop.uv = (loop.uv[0] * (1 - 24 / SIZE), 24 / SIZE + loop.uv[1] * (1 - 24 / SIZE))


def bake(objects, n, path):
    image = bpy.data.images.new(path, SIZE, SIZE)
    image.generated_color = (.05, .05, .05, 1)
    stuffs = {name: stuff(name, n) for name in STUFF}
    stuffs["lamp"] = lamp()
    for i, (o, (name, make, _)) in enumerate(zip(objects, PIECES)):
        kit = Kit(True, stuffs)
        make(kit)
        bm = bmesh.new()  # what they stand on, for its shade
        bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=2)
        kit.put(bm, "gap")
        ground = kit.parts.pop()
        m = bpy.data.materials.new("to")
        m.use_nodes = True
        t = m.node_tree.nodes.new("ShaderNodeTexImage")
        t.image = image
        m.node_tree.nodes.active = t
        o.data.materials.clear()
        o.data.materials.append(m)
        for other in objects:
            other.hide_render = other is not o
        only(kit.parts, o)
        bpy.ops.object.bake(type="EMIT", use_selected_to_active=True, cage_extrusion=.0035, max_ray_distance=.012, margin=6, use_clear=i == 0)
        for part in kit.parts + [ground]:
            bpy.data.objects.remove(part)
    image.filepath_raw, image.file_format = path, "PNG"
    image.save()


def main():
    global LEGENDS
    folder, LEGENDS = sys.argv[sys.argv.index("--") + 1:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine, s.cycles.device, s.cycles.samples = "CYCLES", "CPU", 40
    s.render.threads_mode, s.render.threads = "FIXED", 5
    s.view_settings.view_transform = "Standard"
    objects = [light(name, make) for name, make, _ in PIECES]
    unwrap(objects)
    out = {}
    for o, (name, _, _) in zip(objects, PIECES):
        layer = o.data.uv_layers[0].data
        place, turn, uv = [], [], []
        for p in o.data.polygons:
            for i in p.loop_indices:
                place.append(o.data.vertices[o.data.loops[i].vertex_index].co[:])
                turn.append(o.data.corner_normals[i].vector[:])
                uv.append((layer[i].uv[0], 1 - layer[i].uv[1]))
        for kind, v in (("p", place), ("n", turn), ("u", uv)):
            out[f"{name}_{kind}"] = np.array(v).reshape(-1, 3, len(v[0]))
        print("PIECE", name, len(o.data.polygons), "triangles", len(o.data.vertices), "corners")
    np.savez(os.path.join(folder, "desk.npz"), **out)
    for n, colour in enumerate(("grey", "dark")):
        bake(objects, n, os.path.join(folder, colour + ".png"))


main()
