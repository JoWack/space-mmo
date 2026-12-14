"""
The Laser Rifle into Unreal (task 224), from the FBX rifle_export.py writes:

    UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=pythonscript" "-script=H:/Programming/SpaceMMO/tools/weapons/ue_import_rifle.py"

Close the editor first: it holds the files of what it has loaded and its saves fail (177). Every save is checked on disk.

Makes, under /Game/Weapons/LaserRifle:
  * its four textures. Blender bakes normals the OpenGL way, green up, and Unreal reads DirectX's: green is flipped;
  * MI_LaserRifle, a child of the Predator's /Game/Creatures/Shared/M_Creature, which is already exactly colour,
    normal, ORM and a glow mask lit as GlowColour x Glow. Here the mask is the heat deep in the shroud's slots, warm
    orange, faint at rest; a shot raises Glow on the rifle's own dynamic copy and lets it fall back;
  * SM_LaserRifle, its origin in the pistol grip, with the sockets Muzzle and LeftHand.

Then it measures what it made and prints a RIFLE line per check, and a Result: the size against Blender's (90 x 11.9
x 29.4 cm), each socket where the export put it, and the muzzle ahead of the grip along +X, which is the direction
SpaceMMORifle.h's hand and back transforms were worked out for.
"""

import os
import time

import unreal

PROJECT = "H:/Programming/SpaceMMO/client/"
RAW = PROJECT + "RawContent/Weapons/LaserRifle/"
FOLDER = "/Game/Weapons/LaserRifle"
MASTER = "/Game/Creatures/Shared/M_Creature"
NAME = "LaserRifle"

SIZE_CM = (90.0, 11.9, 29.4)
SOCKETS_CM = {"Muzzle": (62.3, 0.0, 14.6), "LeftHand": (38.7, 0.0, 5.5)}
GLOW_COLOUR = unreal.LinearColor(1.0, 0.32, 0.06, 1.0)
GLOW_AT_REST = 0.6

tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
problems = []
STARTED = time.time()


def say(msg):
    unreal.log("RIFLE: " + msg)


def fail(msg):
    problems.append(msg)
    unreal.log_error("RIFLE: " + msg)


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


def material_instance(textures):
    master = unreal.load_asset(MASTER)
    if master is None:
        fail("%s is missing: the Predator's import makes it" % MASTER)
        return None
    path = FOLDER + "/MI_" + NAME
    mi = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else tools.create_asset(
        "MI_" + NAME, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, master)
    for role, tex in textures.items():
        mel.set_material_instance_texture_parameter_value(mi, role, tex)
    mel.set_material_instance_vector_parameter_value(mi, "GlowColour", GLOW_COLOUR)
    mel.set_material_instance_scalar_parameter_value(mi, "Glow", GLOW_AT_REST)
    mel.update_material_instance(mi)
    save(mi)
    return mi


def import_mesh(mi):
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", False)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("automated_import_should_detect_type", False)
    data = ui.get_editor_property("static_mesh_import_data")
    data.set_editor_property("convert_scene", True)
    data.set_editor_property("convert_scene_unit", True)
    data.set_editor_property("combine_meshes", True)
    data.set_editor_property("auto_generate_collision", False)
    data.set_editor_property("generate_lightmap_u_vs", False)
    objects = import_file(RAW + NAME + ".fbx", FOLDER, "SM_" + NAME, ui)
    mesh = next((o for o in objects if isinstance(o, unreal.StaticMesh)), None)
    if mesh is None:
        fail("SM_%s did not import" % NAME)
        return None
    mesh.set_material(0, mi)
    unscale_sockets(mesh)
    save(mesh)
    return mesh


def unscale_sockets(mesh):
    """The FBX import converts the sockets' metres to centimetres by scaling them 100 times, and whatever hangs from
    a socket takes its scale: a 6 cm muzzle flash was drawn 7.5 m across (14 December). Only their places matter."""
    for name in SOCKETS_CM:
        socket = mesh.find_socket(name)
        if socket is not None:
            socket.set_editor_property("relative_scale", unreal.Vector(1.0, 1.0, 1.0))


def measure(mesh):
    box = mesh.get_bounding_box()
    size = box.max - box.min
    say("extent X %.1f Y %.1f Z %.1f cm, from %s to %s" % (size.x, size.y, size.z, box.min, box.max))
    for label, got, want in (("length", size.x, SIZE_CM[0]), ("width", size.y, SIZE_CM[1]), ("height", size.z, SIZE_CM[2])):
        if abs(got - want) > 0.05 * want:
            fail("%s %.1f cm, expected %.1f: an axis or a scale went wrong" % (label, got, want))
    say("%d triangles" % mesh.get_num_triangles(0))
    for name, want in SOCKETS_CM.items():
        socket = mesh.find_socket(name)
        if socket is None:
            fail("no socket %s" % name)
            continue
        loc = socket.get_editor_property("relative_location")
        say("socket %s at %.1f %.1f %.1f cm" % (name, loc.x, loc.y, loc.z))
        if (loc - unreal.Vector(*want)).length() > 0.5:
            fail("socket %s at %s, expected %s" % (name, loc, want))
        scale = socket.get_editor_property("relative_scale")
        if (scale - unreal.Vector(1.0, 1.0, 1.0)).length() > 0.001:
            fail("socket %s scaled %s: what hangs from it is scaled with it" % (name, scale))


def main():
    textures = import_textures()
    if len(textures) != 4:
        return
    mi = material_instance(textures)
    if mi is None:
        return
    mesh = import_mesh(mi)
    if mesh is not None:
        measure(mesh)


main()
unreal.log("RIFLE: Result: %s" % ("FAILED: " + "; ".join(problems) if problems else "Succeeded"))
