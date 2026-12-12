"""
The Rooftop Predator into Unreal (task 217), from the FBX predator_export.py writes:

    UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=pythonscript" "-script=H:/Programming/SpaceMMO/tools/creatures/ue_import_predator.py"

Close the editor first: it holds the files of what it has loaded and its saves fail (177). Every save here is
checked on disk.

Makes, under /Game/Creatures:
  * Shared/M_Creature, one material every creature shares: colour, a normal map, an ORM map (R ambient occlusion,
    G roughness, B metal, as predator_bake.py packs it) and an emissive mask E, lit as GlowColour x Glow. Glow is
    a parameter so that Pounce can brighten the lights and Go dark can put them out (capital.md) without a second
    material;
  * RooftopPredator/MI_RooftopPredator and its four textures. Blender bakes normals the OpenGL way, green up, and
    Unreal reads DirectX's, so the normal map's green is flipped (180's lesson, from the characters);
  * RooftopPredator/SK_RooftopPredator on its own new skeleton -- it is not a mannequin, so nothing is shared --
    and one AnimSequence per clip, renamed anim_RooftopPredator_<Clip>. Pounce has root motion turned on: its
    10 m leap is carried by the root bone.

Then it measures what it made and prints a PRED line per check, and a Result:
  * the mesh's size in centimetres, against Blender's read-back of the FBX (270 long, 108.5 tall, 94 wide);
  * which way the head points from the root, which is the yaw the game's actor has to turn the mesh by;
  * each clip's length against the seconds predator_animate.py made it for;
  * how far Pounce's root bone travels, against 10 m.
"""

import os
import time

import unreal

PROJECT = "H:/Programming/SpaceMMO/client/"
RAW = PROJECT + "RawContent/Creatures/RooftopPredator/"
FOLDER = "/Game/Creatures/RooftopPredator"
SHARED = "/Game/Creatures/Shared"
NAME = "RooftopPredator"

# From predator_animate.py's CLIPS, kept here as numbers so a lost or stretched take is caught.
CLIPS = {"Idle": 2.0, "Walk": 1.0, "Run": 0.6, "Rake": 1.0, "Pounce": 1.9, "Bite": 0.9, "Hurt": 0.5, "Die": 1.6}
SIZE_CM = (270.0, 108.5, 94.1)  # length, height, width, from the FBX read back in Blender

tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
problems = []
STARTED = time.time()


def say(msg):
    unreal.log("PRED: " + msg)


def fail(msg):
    problems.append(msg)
    unreal.log_error("PRED: " + msg)


def save(asset):
    package = asset.get_path_name().split(".")[0]
    filename = PROJECT + "Content/" + package[len("/Game/"):] + ".uasset"
    saved = unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False)
    if not saved or not os.path.exists(filename) or os.path.getmtime(filename) < STARTED:
        fail("%s did not reach the disk: is the editor open?" % package)


def import_file(filename, folder, name, options=None):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", folder)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    if options is not None:
        task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    return [unreal.load_asset(p) for p in task.get_editor_property("imported_object_paths")]


def import_textures():
    roles = {  # suffix: (sRGB, compression, flip green)
        "C": (True, unreal.TextureCompressionSettings.TC_DEFAULT, False),
        "N": (False, unreal.TextureCompressionSettings.TC_NORMALMAP, True),
        "ORM": (False, unreal.TextureCompressionSettings.TC_MASKS, False),
        "E": (False, unreal.TextureCompressionSettings.TC_MASKS, False),
    }
    out = {}
    for role, (srgb, compression, flip) in roles.items():
        asset = "T_%s_%s" % (NAME, role)
        tex = next((o for o in import_file(RAW + asset + ".png", FOLDER + "/Textures", asset)
                    if isinstance(o, unreal.Texture2D)), None)
        if tex is None:
            fail("%s did not import" % asset)
            continue
        tex.set_editor_property("srgb", srgb)
        tex.set_editor_property("compression_settings", compression)
        tex.set_editor_property("flip_green_channel", flip)
        save(tex)
        out[role] = tex
    return out


def master_material(textures):
    path = SHARED + "/M_Creature"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        say("%s exists; kept as it is" % path)
        return unreal.load_asset(path)
    mat = tools.create_asset("M_Creature", SHARED, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("used_with_skeletal_mesh", True)

    def sampler(role, kind, x, y):
        node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
        node.set_editor_property("parameter_name", role)
        node.set_editor_property("sampler_type", kind)
        node.set_editor_property("texture", textures[role])
        return node

    S = unreal.MaterialSamplerType
    P = unreal.MaterialProperty
    colour = sampler("C", S.SAMPLERTYPE_COLOR, -900, -400)
    normal = sampler("N", S.SAMPLERTYPE_NORMAL, -900, -100)
    orm = sampler("ORM", S.SAMPLERTYPE_MASKS, -900, 200)
    glow_mask = sampler("E", S.SAMPLERTYPE_MASKS, -900, 500)
    wires = [(colour, "RGB", P.MP_BASE_COLOR), (normal, "RGB", P.MP_NORMAL), (orm, "R", P.MP_AMBIENT_OCCLUSION),
             (orm, "G", P.MP_ROUGHNESS), (orm, "B", P.MP_METALLIC)]
    for node, pin, prop in wires:
        if not mel.connect_material_property(node, pin, prop):
            fail("%s did not wire to %s" % (pin, prop))

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, 800)
    tint.set_editor_property("parameter_name", "GlowColour")
    tint.set_editor_property("default_value", unreal.LinearColor(0.1, 0.75, 1.0, 1.0))
    strength = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 1000)
    strength.set_editor_property("parameter_name", "Glow")
    strength.set_editor_property("default_value", 6.0)
    lit = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -500, 700)
    mel.connect_material_expressions(glow_mask, "R", lit, "A")
    mel.connect_material_expressions(tint, "", lit, "B")
    glow = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 800)
    mel.connect_material_expressions(lit, "", glow, "A")
    mel.connect_material_expressions(strength, "", glow, "B")
    if not mel.connect_material_property(glow, "", P.MP_EMISSIVE_COLOR):
        fail("glow did not wire to emissive")
    mel.recompile_material(mat)
    save(mat)
    say("made %s" % path)
    return mat


def material_instance(master, textures):
    path = FOLDER + "/MI_" + NAME
    mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else tools.create_asset(
        "MI_" + NAME, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, master)
    for role, tex in textures.items():
        mel.set_material_instance_texture_parameter_value(mi, role, tex)
    mel.update_material_instance(mi)
    save(mi)
    return mi


def clear_previous():
    """Deletes the last import's mesh, skeleton and clips (not the textures or material). Re-importing over them
    reuses the old skeleton, whose reference pose the importer does not update: three exports in a row were each
    measured against the skeleton of the one before, and read as if the export had made no difference."""
    for path in unreal.EditorAssetLibrary.list_assets(FOLDER, recursive=False):
        asset = unreal.load_asset(path)
        if isinstance(asset, (unreal.SkeletalMesh, unreal.Skeleton, unreal.AnimSequence, unreal.PhysicsAsset)):
            unreal.EditorAssetLibrary.delete_asset(path)
            say("cleared %s" % path.split(".")[0])


def import_mesh_and_clips():
    # Interchange is this engine's default for FBX and ignores FbxImportUI (168).
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    ui.set_editor_property("import_animations", True)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("create_physics_asset", False)
    ui.set_editor_property("automated_import_should_detect_type", False)
    mesh_data = ui.get_editor_property("skeletal_mesh_import_data")
    mesh_data.set_editor_property("convert_scene", True)
    mesh_data.set_editor_property("convert_scene_unit", True)
    mesh_data.set_editor_property("import_morph_targets", False)
    anim_data = ui.get_editor_property("anim_sequence_import_data")
    anim_data.set_editor_property("convert_scene", True)
    anim_data.set_editor_property("convert_scene_unit", True)
    anim_data.set_editor_property("import_bone_tracks", True)
    anim_data.set_editor_property("remove_redundant_keys", False)
    anim_data.set_editor_property("animation_length", unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME)
    objects = import_file(RAW + NAME + ".fbx", FOLDER, "SK_" + NAME, ui)
    mesh = next((o for o in objects if isinstance(o, unreal.SkeletalMesh)), None)
    return mesh


def clips_by_name():
    """The importer names a take <mesh>_Anim_<take>, and Blender writes takes as Armature|Armature|<Action>.
    Rename each to anim_RooftopPredator_<Clip>; the clip is the take's last word."""
    found = {}
    for path in unreal.EditorAssetLibrary.list_assets(FOLDER, recursive=False):
        asset = unreal.load_asset(path)
        if not isinstance(asset, unreal.AnimSequence):
            continue
        name = asset.get_name()
        clip = next((c for c in CLIPS if name.endswith(c)), None)
        if clip is None:
            say("an AnimSequence matching no clip: %s" % name)
            continue
        wanted = "anim_%s_%s" % (NAME, clip)
        if name != wanted:
            target = "%s/%s" % (FOLDER, wanted)
            if unreal.EditorAssetLibrary.does_asset_exist(target):
                unreal.EditorAssetLibrary.delete_asset(target)
            unreal.EditorAssetLibrary.rename_asset(asset.get_path_name(), target)
            asset = unreal.load_asset(target)
        found[clip] = asset
    return found


def measure(mesh, clips):
    box = mesh.get_bounds().box_extent * 2.0
    say("mesh extent X %.1f Y %.1f Z %.1f cm" % (box.x, box.y, box.z))
    length, height = max(box.x, box.y), box.z
    for label, got, want in (("length", length, SIZE_CM[0]), ("height", height, SIZE_CM[1])):
        if abs(got - want) > 0.05 * want:
            fail("%s %.1f cm, expected %.1f: a scale went wrong" % (label, got, want))

    skeleton = mesh.get_editor_property("skeleton")
    pose = unreal.AnimPoseExtensions.get_reference_pose(skeleton)
    # The skeleton's own scale, apart from the mesh's: skinning hides a skeleton at 1/100 in the rest pose, and it
    # shows only when a joint bends, about a pivot in the wrong place.
    hips = unreal.AnimPoseExtensions.get_bone_pose(pose, "pelvis", unreal.AnimPoseSpaces.WORLD).translation
    say("pelvis stands %.1f cm up in the skeleton's reference pose" % hips.z)
    root = unreal.AnimPoseExtensions.get_bone_pose(pose, "root", unreal.AnimPoseSpaces.LOCAL)
    say("root bone's own scale %.3f" % root.scale3d.x)
    if abs(root.scale3d.x - 1.0) > 0.01:
        fail("the root bone is scaled %.2f: the clips, which are not, will draw the body at 1/%.0f" % (
            root.scale3d.x, root.scale3d.x))
    if not 60.0 < hips.z < 110.0:
        fail("pelvis %.1f cm up in the reference pose, expected about 84: the skeleton's scale is wrong" % hips.z)
    head = unreal.AnimPoseExtensions.get_bone_pose(pose, "head", unreal.AnimPoseSpaces.WORLD).translation
    tail = unreal.AnimPoseExtensions.get_bone_pose(pose, "tail_06", unreal.AnimPoseSpaces.WORLD).translation
    facing = head - tail
    say("head at %s, tail tip at %s: the body faces %s" % (head, tail, facing.normal()))
    say("FORWARD_YAW %.1f degrees (atan2 of the facing in the mesh's own XY)" % unreal.MathLibrary.radians_to_degrees(
        unreal.MathLibrary.atan2(facing.y, facing.x)))

    for clip, seconds in CLIPS.items():
        seq = clips.get(clip)
        if seq is None:
            fail("no clip %s" % clip)
            continue
        got = seq.get_editor_property("sequence_length") if hasattr(seq, "sequence_length") else unreal.AnimationLibrary.get_sequence_length(seq)
        if abs(got - seconds) > 0.02:
            fail("%s is %.3f s, made for %.2f" % (clip, got, seconds))
        else:
            say("%s %.3f s" % (clip, got))

    pounce = clips.get("Pounce")
    if pounce is not None:
        pounce.set_editor_property("enable_root_motion", True)
        save(pounce)
        options = unreal.AnimPoseEvaluationOptions()
        start = unreal.AnimPoseExtensions.get_anim_pose_at_time(pounce, 0.0, options)
        end = unreal.AnimPoseExtensions.get_anim_pose_at_time(pounce, CLIPS["Pounce"], options)
        a = unreal.AnimPoseExtensions.get_bone_pose(start, "root", unreal.AnimPoseSpaces.WORLD).translation
        b = unreal.AnimPoseExtensions.get_bone_pose(end, "root", unreal.AnimPoseSpaces.WORLD).translation
        travel = (b - a).length()
        # The track as stored, beside the pose evaluated from it: the two disagreeing says the measurement, not the
        # import, is what changes the number.
        raw = unreal.AnimationLibrary.get_bone_pose_for_time(pounce, "root", CLIPS["Pounce"], False).translation
        say("Pounce's root track at the end, as stored: %.1f %.1f %.1f cm" % (raw.x, raw.y, raw.z))
        say("Pounce's root travels %.1f cm, along %s" % (travel, (b - a).normal()))
        if abs(travel - 1000.0) > 30.0:
            fail("Pounce's root travels %.1f cm, expected 1000" % travel)

    # Root motion is one bone; a unit lost on every animated translation shows on the others too. Die lowers the
    # pelvis by 50 cm (predator_animate.py), and at 1/100 it would stay standing while its legs splayed.
    die = clips.get("Die")
    if die is not None:
        options = unreal.AnimPoseEvaluationOptions()
        rest = unreal.AnimPoseExtensions.get_bone_pose(
            unreal.AnimPoseExtensions.get_anim_pose_at_time(die, 0.0, options), "pelvis", unreal.AnimPoseSpaces.WORLD).translation
        down = unreal.AnimPoseExtensions.get_bone_pose(
            unreal.AnimPoseExtensions.get_anim_pose_at_time(die, CLIPS["Die"], options), "pelvis", unreal.AnimPoseSpaces.WORLD).translation
        drop = rest.z - down.z
        say("Die lowers the pelvis %.1f cm" % drop)
        if drop < 35.0:
            fail("Die lowers the pelvis %.1f cm, expected about 50" % drop)


def main():
    textures = import_textures()
    if len(textures) != 4:
        return
    master = master_material(textures)
    mi = material_instance(master, textures)
    clear_previous()
    mesh = import_mesh_and_clips()
    if mesh is None:
        fail("SK_%s did not import" % NAME)
        return
    slots = mesh.get_editor_property("materials")
    for i in range(len(slots)):
        slot = slots[i]
        slot.set_editor_property("material_interface", mi)
        slots[i] = slot
    mesh.set_editor_property("materials", slots)
    save(mesh)
    save(mesh.get_editor_property("skeleton"))
    clips = clips_by_name()
    for seq in clips.values():
        save(seq)
    measure(mesh, clips)


main()
unreal.log("PRED: Result: %s" % ("FAILED: " + "; ".join(problems) if problems else "Succeeded"))
