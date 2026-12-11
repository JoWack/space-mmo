"""
Pictures of the Rooftop Predator's clips for review (task 217), in a background Blender:

    blender.exe --background <dir>/animated.blend --python tools/creatures/predator_preview.py -- <dir> [clip ...] [--stills] [--angles]

A video of each clip over a floor of lines a quarter-metre apart, moving at the speed the clip was made for: a paw on
the ground should stay on its line, and one that slides is wrong. --stills writes six frames a clip instead.
--angles writes the clip's last frame from behind, from either side and from above: the review camera stands at the
front-left, and the dead pose's hind feet were wrong in a way it never showed.
Also the wireframe, from the side and from above.
"""

import math
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

args = sys.argv[sys.argv.index("--") + 1:]
DIR = args[0]
STILLS = "--stills" in args
ANGLES = "--angles" in args
ONLY = [a for a in args[1:] if not a.startswith("--")]

sc = bpy.context.scene
arm = bpy.data.objects["Armature"]
body = bpy.data.objects["RooftopPredator"]
sc.render.engine = "BLENDER_WORKBENCH"
sh = sc.display.shading
sh.light, sh.color_type, sh.show_cavity, sh.show_shadows = "STUDIO", "TEXTURE", True, True
sc.display.shading.shadow_intensity = 0.4
sc.render.resolution_x, sc.render.resolution_y = 960, 540
sc.render.fps = 30
sc.view_settings.view_transform = "Standard"

# The baked colour is the texture the viewport shows.
nodes = body.active_material.node_tree.nodes
nodes.active = next(n for n in nodes if n.type == "TEX_IMAGE" and n.image and n.image.name.endswith("_C"))

floor_mesh = bpy.data.meshes.new("floor")
bm = bmesh.new()
for i in range(-60, 61):
    bmesh.ops.create_cube(bm, size=1, matrix=Matrix.LocRotScale((0, i * 0.25, -0.002), None, (4, 0.012 if i % 4 else 0.03, 0.002)))
bmesh.ops.create_cube(bm, size=1, matrix=Matrix.LocRotScale((0, -5, -0.006), None, (4, 40, 0.002)))
bm.to_mesh(floor_mesh)
floor = bpy.data.objects.new("floor", floor_mesh)
sc.collection.objects.link(floor)
dark = bpy.data.materials.new("lines")
dark.diffuse_color = (0.2, 0.2, 0.22, 1)
floor_mesh.materials.append(dark)
sh.color_type = "TEXTURE"

cam_data = bpy.data.cameras.new("cam")
cam_data.lens = 40
cam = bpy.data.objects.new("cam", cam_data)
sc.collection.objects.link(cam)
sc.camera = cam


def aim(location, target):
    cam.location = Vector(location)
    cam.rotation_euler = (Vector(target) - cam.location).to_track_quat("-Z", "Y").to_euler()


def play(name):
    act = bpy.data.actions[name]
    arm.animation_data.action = act
    arm.animation_data.action_slot = act.slots[0]
    sc.frame_start, sc.frame_end = int(act.frame_start), int(act.frame_end) - (1 if act.use_cyclic else 0)
    speed = act.get("speed", 0.0)
    # The floor moves under an in-place clip at the clip's own speed, and stands still under one that moves itself.
    floor.animation_data_clear()
    frames = sc.frame_end - sc.frame_start + 1
    if speed:
        for f, y in ((sc.frame_start, 0.0), (sc.frame_end + 1, speed * frames / sc.render.fps)):
            floor.location.y = y
            floor.keyframe_insert("location", index=1, frame=f)
        for fc in floor.animation_data.action.layers[0].strips[0].channelbags[0].fcurves:
            for k in fc.keyframe_points:
                k.interpolation = "LINEAR"
    else:
        floor.location.y = 0
    if name == "Pounce":
        cam_data.lens = 24
        aim((11.0, -5.0, 2.4), (0, -5.0, 0.6))
    else:
        cam_data.lens = 40
        aim((3.4, -3.0, 1.5), (0, 0.15, 0.5))
    return frames


for name in ONLY or [a.name for a in bpy.data.actions if a.slots]:
    frames = play(name)
    if ANGLES:
        sc.render.image_settings.file_format = "PNG"
        sc.frame_set(sc.frame_end)
        for view, loc in (("behind", (0.3, 4.2, 1.3)), ("left", (3.8, 0.2, 1.0)), ("right", (-3.8, 0.2, 1.0)),
                          ("above", (0.4, 0.25, 4.5))):
            aim(loc, (0, 0.15, 0.25))
            sc.render.filepath = "%s/angle_%s_%s.png" % (DIR, name, view)
            bpy.ops.render.render(write_still=True)
        continue
    if STILLS:
        sc.render.image_settings.file_format = "PNG"
        for k in range(6):
            f = sc.frame_start + round(k * (frames - 1) / 5)
            sc.frame_set(f)
            sc.render.filepath = "%s/still_%s_%02d.png" % (DIR, name, f)
            bpy.ops.render.render(write_still=True)
        continue
    settings = sc.render.image_settings
    if hasattr(settings, "media_type"):
        settings.media_type = "VIDEO"
    settings.file_format = "FFMPEG"
    sc.render.ffmpeg.format, sc.render.ffmpeg.codec = "MPEG4", "H264"
    sc.render.ffmpeg.constant_rate_factor = "HIGH"
    # Loops play three times through, so the seam shows; one-shots are held for half a second at the end.
    repeat = 3 if bpy.data.actions[name].use_cyclic else 1
    act = bpy.data.actions[name]
    if repeat > 1:
        sc.frame_end = sc.frame_start + frames * repeat - 1
        for fc in act.layers[0].strips[0].channelbags[0].fcurves:
            if not any(m.type == "CYCLES" for m in fc.modifiers):
                fc.modifiers.new("CYCLES")
        if floor.animation_data:
            for fc in floor.animation_data.action.layers[0].strips[0].channelbags[0].fcurves:
                fc.modifiers.new("CYCLES")
                fc.extrapolation = "LINEAR"
    else:
        sc.frame_end += 15
    sc.render.filepath = "%s/clip_%s.mp4" % (DIR, name)
    bpy.ops.render.render(animation=True)
    print("VIDEO", name, sc.frame_end - sc.frame_start + 1)

if not ONLY and not STILLS and not ANGLES:
    # The wireframe: the body in grey with every edge drawn over it.
    arm.animation_data.action = None
    for pb in arm.pose.bones:
        pb.location, pb.rotation_quaternion = Vector(), (1, 0, 0, 0)
    floor.hide_render = True
    sh.color_type = "SINGLE"
    sh.single_color = (0.72, 0.72, 0.75)
    wire = body.copy()
    wire.data = body.data.copy()
    sc.collection.objects.link(wire)
    wire.modifiers.new("w", "WIREFRAME").thickness = 0.0012
    sc.render.image_settings.media_type = "IMAGE" if hasattr(sc.render.image_settings, "media_type") else None
    sc.render.image_settings.file_format = "PNG"
    sc.render.resolution_x, sc.render.resolution_y = 1800, 1000
    sh.color_type = "OBJECT"
    body.color, wire.color = (0.72, 0.72, 0.75, 1), (0.08, 0.08, 0.1, 1)
    cam_data.type, cam_data.ortho_scale = "ORTHO", 3.0
    for view, loc, rot in (("side", (6, 0.35, 0.55), (90, 0, 90)), ("top", (0, 0.35, 9), (0, 0, 90)),
                           ("front", (1.6, -2.4, 1.0), None)):
        if rot:
            cam.location = loc
            cam.rotation_euler = [math.radians(a) for a in rot]
            cam_data.type = "ORTHO"
        else:
            cam_data.type, cam_data.lens = "PERSP", 35
            aim(loc, (0, -0.4, 0.6))
        sc.render.filepath = "%s/wire_%s.png" % (DIR, view)
        bpy.ops.render.render(write_still=True)
