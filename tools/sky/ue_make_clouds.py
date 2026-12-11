"""
Builds /Game/Sky/M_Clouds, the clouds over every world: task 212.

    UnrealEditor-Cmd.exe client/SpaceMMO.uproject "-run=pythonscript" "-script=D:/Programming/SpaceMMO/tools/sky/ue_make_clouds.py"

With the editor closed, which otherwise holds the file. Made again from nothing each time, so this is its source.

A cloud is a noise sampled in kilometres from the planet's centre, so it is the same round the whole ball: the engine's
own cloud materials are drawn on flat ground, and stretch into streaks anywhere but the north pole. The game sets
PlanetCentre, because the centre moves in the world's numbers whenever the render origin does.
"""

import os
import time

import unreal

NAME = "M_Clouds"
FOLDER = "/Game/Sky"
FILE = "D:/Programming/SpaceMMO/client/Content/Sky/M_Clouds.uasset"
STARTED = time.time()

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary

SHAPE = """
// Round-topped, flat-bottomed: quick to thicken at the base, slow to thin at the top.
float Profile = saturate(Height * 7.0) * saturate((1.0 - Height) * 1.7);
float Body = saturate((Large * 0.5 + 0.5 - (1.0 - Coverage)) / 0.18);
float Cloud = saturate(Body * Profile - (Small * 0.5 + 0.5) * Ragged * (1.0 - Body * Profile * 0.5));
return Cloud * Density;
"""


def make(cls, x, y, **properties):
    node = mel.create_material_expression(material, cls, x, y)
    for name, value in properties.items():
        node.set_editor_property(name, value)
    return node


def wire(source, target, pin, output=""):
    if not mel.connect_material_expressions(source, output, target, pin):
        raise RuntimeError("cannot wire %s.%s" % (target.get_name(), pin))


def number(name, value, y):
    return make(unreal.MaterialExpressionScalarParameter, -900, y, parameter_name=name, default_value=value)


if eal.does_asset_exist(FOLDER + "/" + NAME):
    eal.delete_asset(FOLDER + "/" + NAME)

material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
    NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("material_domain", unreal.MaterialDomain.MD_VOLUME)
material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
mel.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_VOLUMETRIC_CLOUD)

# Kilometres from the planet's centre, drifting.
here = make(unreal.MaterialExpressionWorldPosition, -1900, 0)
centre = make(unreal.MaterialExpressionVectorParameter, -1900, 150, parameter_name="PlanetCentre",
              default_value=unreal.LinearColor(0, 0, 0, 0))
offset = make(unreal.MaterialExpressionSubtract, -1700, 0)
wire(here, offset, "A")
wire(centre, offset, "B")
near = make(unreal.MaterialExpressionTruncateLWC, -1580, 0)
wire(offset, near, "")
km = make(unreal.MaterialExpressionMultiply, -1450, 0, const_b=0.00001)
wire(near, km, "A")
clock = make(unreal.MaterialExpressionTime, -1900, 350)
wind = make(unreal.MaterialExpressionConstant3Vector, -1900, 430, constant=unreal.LinearColor(0.008, 0.005, 0.0, 0.0))
blown = make(unreal.MaterialExpressionMultiply, -1650, 350)
wire(clock, blown, "A")
wire(wind, blown, "B")
place = make(unreal.MaterialExpressionAdd, -1300, 0)
wire(km, place, "A")
wire(blown, place, "B")

# Both are the engine's cheapest noise, a texture read a level: this runs at every step of every ray.
CHEAP = dict(noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_TEX3D, turbulence=False, quality=1,
             output_min=-1.0, output_max=1.0, level_scale=2.0)
large = make(unreal.MaterialExpressionNoise, -1050, -100, scale=0.55, levels=3, **CHEAP)
wire(place, large, "")  # the first pin; its name changes with the origin type
small = make(unreal.MaterialExpressionNoise, -1050, 150, scale=4.5, levels=2, **CHEAP)
wire(place, small, "")
layer = make(unreal.MaterialExpressionCloudSampleAttribute, -1050, 350)

shape = make(unreal.MaterialExpressionCustom, -500, 0, code=SHAPE, description="Cloud",
             output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1)
pins = ["Large", "Small", "Height", "Coverage", "Ragged", "Density"]
inputs = []
for pin in pins:
    entry = unreal.CustomInput()
    entry.set_editor_property("input_name", pin)
    inputs.append(entry)
shape.set_editor_property("inputs", inputs)
wire(large, shape, "Large")
wire(small, shape, "Small")
wire(layer, shape, "Height", "NormAltitudeInLayer")
wire(number("Coverage", 0.5, 500), shape, "Coverage")
wire(number("Ragged", 0.35, 600), shape, "Ragged")
wire(number("Density", 0.04, 700), shape, "Density")

white = make(unreal.MaterialExpressionConstant, -300, -150, r=0.98)
mel.connect_material_property(white, "", unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(shape, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

# Light let through and bounced about inside, which is most of what makes a cloud white rather than smoke.
lit = make(unreal.MaterialExpressionVolumetricAdvancedMaterialOutput, 0, 250, const_phase_g=0.5, const_phase_g2=-0.2,
           const_phase_blend=0.4, const_multi_scattering_contribution=0.6, const_multi_scattering_occlusion=0.4,
           const_multi_scattering_eccentricity=0.5, multi_scattering_approximation_octave_count=1, ground_contribution=False,
           gray_scale_material=True)

mel.recompile_material(material)
eal.save_loaded_asset(material, only_if_is_dirty=False)

written = os.path.exists(FILE) and os.path.getmtime(FILE) >= STARTED
unreal.log("CLOUDS: Result: %s" % ("made" if written else "NOT WRITTEN, is the editor open?"))
