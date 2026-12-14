"""
The Laser Rifle's game mesh and maps (task 224), in a background Blender:

    blender.exe --background --python tools/weapons/rifle_bake.py -- <source.glb> <dir>

From Tripo's 2-million-triangle model of Joe's concept A (docs/wip/224-laser-rifle) to <dir>/low.blend: a light mesh,
90 cm from the butt to the muzzle, the muzzle along +X and up along +Z (Unreal's forward and up once exported),
centred on the barrel's line at the muzzle end for now -- rifle_sockets.py places the pivot and sockets afterwards.
Its 4096 maps are baked onto a new unwrap at 2048 by Cycles on the GPU, as the Predator's were (task 217):
  T_LaserRifle_C    colour
  T_LaserRifle_N    normal
  T_LaserRifle_ORM  occlusion (none: white), roughness and metal in R, G and B, the order Unreal reads
  T_LaserRifle_E    where the heat glows: the warm red-orange deep in the barrel shroud's slots, which a shot flares
"""

import math
import sys
import time

import bpy
import numpy as np
from mathutils import Matrix

SRC, DIR = sys.argv[sys.argv.index("--") + 1:][:2]
TRIANGLES, SIZE, LENGTH = 16000, 2048, 0.90

bpy.ops.wm.read_homefile(use_empty=True)
bpy.ops.import_scene.gltf(filepath=SRC)
hi = next(o for o in bpy.data.objects if o.type == "MESH")
hi.data.transform(hi.matrix_world)
hi.parent = None
hi.matrix_world = Matrix.Identity(4)
for o in [o for o in bpy.data.objects if o is not hi]:
    bpy.data.objects.remove(o)
hi.name = "High"

# Tripo lays the barrel along Y with the muzzle at +Y (the stock's thin frame is at -Y): turn it to +X, then size it.
co = np.empty(len(hi.data.vertices) * 3)
hi.data.vertices.foreach_get("co", co)
co = co.reshape(-1, 3)
length_y = co[:, 1].max() - co[:, 1].min()
hi.data.transform(Matrix.Scale(LENGTH / length_y, 4) @ Matrix.Rotation(math.radians(-90), 4, "Z"))
hi.data.vertices.foreach_get("co", co.ravel())
lo_corner, hi_corner = co.min(axis=0), co.max(axis=0)
print("BAKE size %.3f x %.3f x %.3f m" % tuple(hi_corner - lo_corner))
for p in hi.data.polygons:
    p.use_smooth = True

lo = hi.copy()
lo.data = hi.data.copy()
lo.name = "LaserRifle"
bpy.context.scene.collection.objects.link(lo)
bpy.ops.object.select_all(action="DESELECT")
lo.select_set(True)
bpy.context.view_layer.objects.active = lo
m = lo.modifiers.new("d", "DECIMATE")
m.ratio = TRIANGLES / sum(len(p.vertices) - 2 for p in lo.data.polygons)
bpy.ops.object.modifier_apply(modifier="d")
# Hard surface: flat where the faces turn sharply, so the decimated panels do not read as melted.
for p in lo.data.polygons:
    p.use_smooth = True
lo.data.set_sharp_from_angle(angle=math.radians(40))
while lo.data.uv_layers:
    lo.data.uv_layers.remove(lo.data.uv_layers[0])
lo.data.uv_layers.new(name="UVMap")
bpy.ops.object.mode_set(mode="EDIT")
bpy.ops.mesh.select_all(action="SELECT")
bpy.ops.uv.smart_project(angle_limit=math.radians(55), island_margin=0.004, rotate_method="AXIS_ALIGNED")
bpy.ops.object.mode_set(mode="OBJECT")

lo.data.materials.clear()
mat = bpy.data.materials.new("M_LaserRifle")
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
# A rifle is small: the cage and ray reach are a tenth of the Predator's, or a slot's far wall bakes onto its near one.
bake.use_selected_to_active, bake.cage_extrusion, bake.max_ray_distance, bake.margin = True, 0.004, 0.01, 12

nt = mat.node_tree
target = nt.nodes.new("ShaderNodeTexImage")
nt.nodes.active = target
src = hi.material_slots[0].material.node_tree
out = next(n for n in src.nodes if n.type == "OUTPUT_MATERIAL")
bsdf = next(n for n in src.nodes if n.type == "BSDF_PRINCIPLED")
emit = src.nodes.new("ShaderNodeEmission")


def source_of(socket_name):
    """What feeds a Principled input in glTF's import, which puts a Separate Color between the ORM map and it."""
    s = bsdf.inputs[socket_name]
    return s.links[0].from_socket if s.links else None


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
        feed = source_of(socket)
        if feed is not None:
            src.links.new(feed, emit.inputs["Color"])
        else:
            v = bsdf.inputs[socket].default_value
            emit.inputs["Color"].default_value = (v, v, v, 1) if isinstance(v, float) else tuple(v)
        src.links.new(emit.outputs[0], out.inputs["Surface"])
        bpy.ops.object.bake(type="EMIT")
    else:
        src.links.new(bsdf.outputs[0], out.inputs["Surface"])
        bpy.ops.object.bake(type="NORMAL")
    return img


t0 = time.time()
colour = bake_map("T_LaserRifle_C", "Base Color", False)
rough = bake_map("rough", "Roughness", True)
metal = bake_map("metal", "Metallic", True)
normal = bake_map("T_LaserRifle_N", None, True)


def pixels(img):
    a = np.empty(SIZE * SIZE * 4, dtype=np.float32)
    img.pixels.foreach_get(a)
    return a.reshape(-1, 4)


orm = bpy.data.images.new("T_LaserRifle_ORM", SIZE, SIZE, alpha=False)
orm.colorspace_settings.name = "Non-Color"
o = np.ones((SIZE * SIZE, 4), dtype=np.float32)
o[:, 1], o[:, 2] = pixels(rough)[:, 0], pixels(metal)[:, 0]
orm.pixels.foreach_set(o.ravel())

# The heat glow is the warm red-orange deep in the shroud's slots: red well over green and blue. Rust on the edges is
# the same hue but thin and paler; the mask is checked by eye against the colour map, as the Predator's was.
c = pixels(colour)[:, :3]
warm = np.clip((c[:, 0] - np.maximum(c[:, 1], c[:, 2]) * 1.6 - 0.01) * 12, 0, 1)
glow = bpy.data.images.new("T_LaserRifle_E", SIZE, SIZE, alpha=False)
glow.colorspace_settings.name = "Non-Color"
e = np.ones((SIZE * SIZE, 4), dtype=np.float32)
e[:, 0] = e[:, 1] = e[:, 2] = warm
glow.pixels.foreach_set(e.ravel())
print("BAKE warm fraction %.4f of the texture" % float((warm > 0.5).mean()))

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
