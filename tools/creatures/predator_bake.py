"""
The Rooftop Predator's game mesh and maps (task 217), in a background Blender:

    blender.exe --background --python tools/creatures/predator_bake.py -- <source.fbx> <dir>

From the supplied 1.5-million-triangle model (D:/Documents/SpaceMMOAssets/FBX/Capital/Creatures/RooftopPredator_Full.fbx)
to <dir>/low.blend: 20,000 triangles, 2.4 times the size it was modelled at (2.8 m nose to tail, 1.08 m at the
shoulder, a big cat's), facing -Y, feet on Z=0, and its 4096 maps baked onto a new unwrap at 2048 by Cycles on the GPU:
colour, normal, roughness and metal. Then the two maps Unreal wants that the source does not have:
  T_RooftopPredator_ORM  occlusion (none: white), roughness and metal in R, G and B, the order Unreal reads
  T_RooftopPredator_E    where its lights are, from the cyan in its colour: Go dark and Pounce turn this up and down
"""

import math
import os
import sys
import time

import bpy
import numpy as np
from mathutils import Matrix

SRC, DIR = sys.argv[sys.argv.index("--") + 1:][:2]
TRIANGLES, SIZE, SCALE = 20000, 2048, 2.4

for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)
bpy.ops.import_scene.fbx(filepath=SRC)
hi = next(o for o in bpy.data.objects if o.type == "MESH")
for o in [o for o in bpy.data.objects if o is not hi]:
    bpy.data.objects.remove(o)
hi.name = "High"
hi.data.transform(hi.matrix_world)
hi.matrix_world = Matrix.Identity(4)
hi.parent = None
hi.data.transform(Matrix.Rotation(math.radians(90), 4, "Z") @ Matrix.Scale(SCALE, 4))
hi.data.transform(Matrix.Translation((0, 0, -min(v.co.z for v in hi.data.vertices))))
for p in hi.data.polygons:
    p.use_smooth = True

lo = hi.copy()
lo.data = hi.data.copy()
lo.name = "RooftopPredator"
bpy.context.scene.collection.objects.link(lo)
bpy.ops.object.select_all(action="DESELECT")
lo.select_set(True)
bpy.context.view_layer.objects.active = lo
m = lo.modifiers.new("d", "DECIMATE")
m.ratio = TRIANGLES / len(lo.data.polygons)
bpy.ops.object.modifier_apply(modifier="d")
while lo.data.uv_layers:
    lo.data.uv_layers.remove(lo.data.uv_layers[0])
lo.data.uv_layers.new(name="UVMap")
bpy.ops.object.mode_set(mode="EDIT")
bpy.ops.mesh.select_all(action="SELECT")
bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.004, rotate_method="AXIS_ALIGNED")
bpy.ops.object.mode_set(mode="OBJECT")

lo.data.materials.clear()
mat = bpy.data.materials.new("M_RooftopPredator")
mat.use_nodes = True
lo.data.materials.append(mat)
sc = bpy.context.scene
sc.render.engine = "CYCLES"
prefs = bpy.context.preferences.addons["cycles"].preferences
for kind in ("OPTIX", "CUDA"):
    try:
        prefs.compute_device_type = kind
        prefs.get_devices()
        for d in prefs.devices:
            d.use = True
        sc.cycles.device = "GPU"
        break
    except Exception:
        pass
sc.cycles.samples = 8
bake = sc.render.bake
bake.use_selected_to_active, bake.cage_extrusion, bake.max_ray_distance, bake.margin = True, 0.03, 0.06, 12

nt = mat.node_tree
target = nt.nodes.new("ShaderNodeTexImage")
nt.nodes.active = target
src = hi.material_slots[0].material.node_tree
out = next(n for n in src.nodes if n.type == "OUTPUT_MATERIAL")
bsdf = next(n for n in src.nodes if n.type == "BSDF_PRINCIPLED")
emit = src.nodes.new("ShaderNodeEmission")


def bake_map(name, socket, data):
    img = bpy.data.images.new(name, SIZE, SIZE, alpha=False)
    img.colorspace_settings.name = "Non-Color" if data else "sRGB"
    target.image = img
    bpy.ops.object.select_all(action="DESELECT")
    hi.select_set(True)
    lo.select_set(True)
    bpy.context.view_layer.objects.active = lo
    if socket:
        # Each channel is baked as light given off, which carries it across unshaded.
        for link in list(emit.inputs["Color"].links):
            src.links.remove(link)
        s = bsdf.inputs[socket]
        if s.links:
            src.links.new(s.links[0].from_socket, emit.inputs["Color"])
        else:
            v = s.default_value
            emit.inputs["Color"].default_value = (v, v, v, 1) if isinstance(v, float) else tuple(v)
        src.links.new(emit.outputs[0], out.inputs["Surface"])
        bpy.ops.object.bake(type="EMIT")
    else:
        src.links.new(bsdf.outputs[0], out.inputs["Surface"])
        bpy.ops.object.bake(type="NORMAL")
    return img


t0 = time.time()
colour = bake_map("T_RooftopPredator_C", "Base Color", False)
rough = bake_map("rough", "Roughness", True)
metal = bake_map("metal", "Metallic", True)
normal = bake_map("T_RooftopPredator_N", None, True)


def pixels(img):
    a = np.empty(SIZE * SIZE * 4, dtype=np.float32)
    img.pixels.foreach_get(a)
    return a.reshape(-1, 4)


orm = bpy.data.images.new("T_RooftopPredator_ORM", SIZE, SIZE, alpha=False)
orm.colorspace_settings.name = "Non-Color"
o = np.ones((SIZE * SIZE, 4), dtype=np.float32)
o[:, 1], o[:, 2] = pixels(rough)[:, 0], pixels(metal)[:, 0]
orm.pixels.foreach_set(o.ravel())

# Its lights are the only saturated cyan on a black and grey body. Pixels hold linear colour.
c = pixels(colour)[:, :3]
lit = np.clip(((c[:, 2] + c[:, 1]) / 2 - c[:, 0] - 0.04) * 8, 0, 1)
glow = bpy.data.images.new("T_RooftopPredator_E", SIZE, SIZE, alpha=False)
glow.colorspace_settings.name = "Non-Color"
e = np.ones((SIZE * SIZE, 4), dtype=np.float32)
e[:, 0] = e[:, 1] = e[:, 2] = lit
glow.pixels.foreach_set(e.ravel())
print("BAKE lit fraction %.3f of the texture" % float((lit > 0.5).mean()))

for img in (colour, normal, orm, glow):
    img.filepath_raw = "%s/%s.png" % (DIR, img.name)
    img.file_format = "PNG"
    img.save()

# The material the review pictures and the export use.
b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
target.image = colour
nt.links.new(target.outputs[0], b.inputs["Base Color"])
t = nt.nodes.new("ShaderNodeTexImage")
t.image = normal
nm = nt.nodes.new("ShaderNodeNormalMap")
nt.links.new(t.outputs[0], nm.inputs["Color"])
nt.links.new(nm.outputs[0], b.inputs["Normal"])
t = nt.nodes.new("ShaderNodeTexImage")
t.image = orm
sep = nt.nodes.new("ShaderNodeSeparateColor")
nt.links.new(t.outputs[0], sep.inputs[0])
nt.links.new(sep.outputs[1], b.inputs["Roughness"])
nt.links.new(sep.outputs[2], b.inputs["Metallic"])
nt.nodes.active = target
for img in (colour, normal, orm, glow):
    img.pack()
for img in (rough, metal):
    bpy.data.images.remove(img)
bpy.data.objects.remove(hi)
bpy.ops.outliner.orphans_purge(do_recursive=True)
bpy.ops.wm.save_as_mainfile(filepath=DIR + "/low.blend")
print("BAKE %d triangles, %.0f s" % (sum(len(p.vertices) - 2 for p in lo.data.polygons), time.time() - t0))
