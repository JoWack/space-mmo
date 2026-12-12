"""
The Rooftop Predator out of Blender for Unreal (task 217), in a background Blender:

    blender.exe --background client/RawContent/Creatures/RooftopPredator/animated.blend --python tools/creatures/predator_export.py -- <out.fbx>

One FBX holding the mesh, its skeleton and all eight clips, one take per Action, keyed every frame as
predator_animate.py baked them (no simplifying, so what Unreal plays is what was reviewed). The armature object is
named "Armature", which Unreal's importer drops, so "root" is the skeleton's root bone and carries Pounce's root
motion. Centimetres out, with Blender working in centimetres, so that nothing on either side converts anything.
Exported in metres, the skeleton came into Unreal in metres under a root bone scaled 100: the mesh, bound under
the same scale, looked right, but the clips carry no such scale and every animated pose collapsed to 1/100 --
Pounce's 10 m leap stored as 10 cm, Die's hips dropping half a centimetre (ue_import_predator.py measures all of
it). So, in memory only, the scene's unit becomes the centimetre, the armature, and the mesh with it, is scaled up 100 and the scale
applied, and every animated location key is multiplied by 100 to match. The .blend on disk is not saved.
Forward stays -Y as authored; ue_import_predator.py measures which way the head ended up rather than assuming it.

It prints each take's frame count against the Action's, because an exporter that silently drops a slotted Action is
the failure this cannot otherwise see.
"""

import sys

import bpy

OUT = sys.argv[sys.argv.index("--") + 1]

arm = bpy.data.objects["Armature"]
body = bpy.data.objects["RooftopPredator"]

for o in bpy.context.scene.objects:
    o.select_set(o in (arm, body))
bpy.context.view_layer.objects.active = arm

actions = [a for a in bpy.data.actions if a.slots]
for a in actions:
    print("ACTION %s frames %d-%d loops=%s seconds=%s" % (
        a.name, a.frame_range[0], a.frame_range[1], a.use_cyclic, a.get("seconds")))

# Blender in centimetres: the rig and the mesh 100 times larger with the scale applied, and every location key the
# same, since a pose bone's location is in its bone's own space, which applying the armature's scale enlarges.
bpy.context.scene.unit_settings.scale_length = 0.01
# The armature only: the mesh is its child, so it grows with it, and scaling both made the mesh 10,000 times larger.
arm.scale = (100.0, 100.0, 100.0)
bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
scaled = 0
for a in actions:
    for layer in a.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                for fc in bag.fcurves:
                    if fc.data_path.endswith(".location"):
                        for k in fc.keyframe_points:
                            k.co[1] *= 100.0
                            k.handle_left[1] *= 100.0
                            k.handle_right[1] *= 100.0
                        scaled += 1
print("SCALED to centimetres: %d location curves; mesh %s, armature scale %s" % (
    scaled, tuple(round(d, 1) for d in body.dimensions), tuple(arm.scale)))

# The exporter samples whatever is assigned; nothing should be when it starts, or that clip leaks into the rest pose.
arm.animation_data.action = None
for pb in arm.pose.bones:
    pb.location = (0, 0, 0)
    pb.rotation_quaternion = (1, 0, 0, 0)

bpy.ops.export_scene.fbx(
    filepath=OUT,
    use_selection=True,
    object_types={"ARMATURE", "MESH"},
    apply_unit_scale=True,
    apply_scale_options="FBX_SCALE_NONE",
    bake_space_transform=False,
    mesh_smooth_type="FACE",
    use_tspace=True,
    add_leaf_bones=False,
    primary_bone_axis="Y",
    secondary_bone_axis="X",
    armature_nodetype="NULL",
    bake_anim=True,
    bake_anim_use_all_bones=True,
    bake_anim_use_nla_strips=False,
    bake_anim_use_all_actions=True,
    bake_anim_force_startend_keying=True,
    bake_anim_step=1.0,
    bake_anim_simplify_factor=0.0,
    path_mode="STRIP",
)
print("EXPORTED", OUT, "with", len(actions), "actions")
