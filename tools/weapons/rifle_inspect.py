"""Measures and pictures a rifle model (task 224), in a background Blender:

    blender.exe --background --python tools/weapons/rifle_inspect.py -- <model.glb|.blend> <out dir>

Prints what is actually in the file -- objects, triangles, materials, texture sizes, its size along each axis -- and
renders it from six sides with its own textures, so a generator's guess at the hidden side is seen, not assumed.
"""
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

src, out = Path(sys.argv[sys.argv.index("--") + 1]), Path(sys.argv[sys.argv.index("--") + 2])
out.mkdir(parents=True, exist_ok=True)

if src.suffix.lower() == ".blend":
    bpy.ops.wm.open_mainfile(filepath=str(src))
else:
    bpy.ops.wm.read_homefile(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(src))

meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
dg = bpy.context.evaluated_depsgraph_get()
tris = 0
lo, hi = Vector((1e9, 1e9, 1e9)), Vector((-1e9, -1e9, -1e9))
for o in meshes:
    m = o.evaluated_get(dg).to_mesh()
    m.calc_loop_triangles()
    tris += len(m.loop_triangles)
    for v in m.vertices:
        w = o.matrix_world @ v.co
        lo = Vector(map(min, lo, w))
        hi = Vector(map(max, hi, w))
    o.evaluated_get(dg).to_mesh_clear()

report = {
    "objects": [o.name for o in meshes],
    "triangles": tris,
    "size_xyz": [round(v, 4) for v in hi - lo],
    "min": [round(v, 4) for v in lo],
    "max": [round(v, 4) for v in hi],
    "materials": sorted({s.material.name for o in meshes for s in o.material_slots if s.material}),
    "images": sorted({f"{i.name} {i.size[0]}x{i.size[1]}" for i in bpy.data.images if i.size[0]}),
    "uv_layers": sorted({uv.name for o in meshes for uv in o.data.uv_layers}),
}
print("RESULT " + json.dumps(report))
(out / "report.json").write_text(json.dumps(report, indent=1))

sc = bpy.context.scene
sc.render.engine = "BLENDER_WORKBENCH"
sc.display.shading.light = "STUDIO"
sc.display.shading.color_type = "TEXTURE"
sc.display.shading.show_cavity = True
sc.render.resolution_x, sc.render.resolution_y = 1280, 720
sc.render.film_transparent = False
if sc.world is None:
    sc.world = bpy.data.worlds.new("w")

centre = (lo + hi) / 2
radius = (hi - lo).length / 2
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
sc.collection.objects.link(cam)
sc.camera = cam
cam.data.type = "ORTHO"
cam.data.ortho_scale = radius * 2.2

# The longest axis is the barrel; views are named against it once found.
axis = max(range(3), key=lambda i: (hi - lo)[i])
views = {
    "side_a": Vector((0, -1, 0)), "side_b": Vector((0, 1, 0)), "top": Vector((0, 0, 1)),
    "end_a": Vector((1, 0, 0)), "end_b": Vector((-1, 0, 0)), "three_quarter": Vector((0.6, -0.7, 0.4)),
}
if axis == 1:  # barrel along Y: swap the side and end views.
    views.update({"side_a": Vector((-1, 0, 0)), "side_b": Vector((1, 0, 0)),
                  "end_a": Vector((0, 1, 0)), "end_b": Vector((0, -1, 0)), "three_quarter": Vector((-0.7, 0.6, 0.4))})
for name, d in views.items():
    d = d.normalized()
    cam.location = centre + d * radius * 4
    up = Vector((0, 1, 0)) if name == "top" else Vector((0, 0, 1))
    cam.rotation_euler = (-d).to_track_quat("-Z", "Y" if name != "top" else "Y").to_euler()
    if name == "top":
        cam.rotation_euler = (0, 0, 0 if axis == 0 else math.pi / 2)
    sc.render.filepath = str(out / f"{name}.png")
    bpy.ops.render.render(write_still=True)
print("RESULT rendered", len(views))
