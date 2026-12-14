"""
The Laser Rifle to an FBX for Unreal (task 224), in a background Blender, from what rifle_bake.py made:

    blender.exe --background <dir>/low.blend --python tools/weapons/rifle_export.py -- <dir>

Writes <dir>/LaserRifle.fbx with its origin in the middle of the pistol grip -- where the right palm holds it, the
point a weapon is attached by, as Unreal's own templates do -- and two sockets Unreal's import picks up from empties
named SOCKET_<name>:
  Muzzle    the centre of the barrel's open end, where a bolt leaves
  LeftHand  under the rear of the fore-grip, where the left palm goes

The points were measured off the mesh on 14 December (rifle_bake.py's coordinates, metres, muzzle along +X):
  the pistol grip's centre (-0.172, 0, -0.100); the muzzle's (0.4506, 0, 0.0458); the fore-grip runs from x 0.151
  to 0.360 with its underside at z -0.056, and the left palm sits under its rear, (0.215, 0, -0.045). Epic's rifle
  clips hold the palms 28 to 34 cm apart, this rifle's 39: the hand reaches the rest by IK (SpaceMMORifle.h).
"""

import sys

import bpy
from mathutils import Matrix, Vector

DIR = sys.argv[sys.argv.index("--") + 1]
GRIP = Vector((-0.172, 0.0, -0.100))
SOCKETS = {"Muzzle": Vector((0.4506, 0.0, 0.0458)), "LeftHand": Vector((0.215, 0.0, -0.045))}

rifle = bpy.data.objects["LaserRifle"]
rifle.data.transform(Matrix.Translation(-GRIP))

bpy.ops.object.select_all(action="DESELECT")
rifle.select_set(True)
for name, where in SOCKETS.items():
    empty = bpy.data.objects.new("SOCKET_" + name, None)
    bpy.context.scene.collection.objects.link(empty)
    empty.parent = rifle
    empty.location = where - GRIP
    empty.select_set(True)
    print("EXPORT socket %s at %s cm" % (name, tuple(round(v * 100, 1) for v in where - GRIP)))

bpy.context.view_layer.objects.active = rifle
out = DIR + "/LaserRifle.fbx"
bpy.ops.export_scene.fbx(
    filepath=out,
    use_selection=True,
    object_types={"MESH", "EMPTY"},
    apply_unit_scale=True,
    apply_scale_options="FBX_SCALE_NONE",
    bake_space_transform=False,
    mesh_smooth_type="FACE",
    use_tspace=True,
    bake_anim=False,
)
print("EXPORT wrote %s, %d triangles" % (out, sum(len(p.vertices) - 2 for p in rifle.data.polygons)))
