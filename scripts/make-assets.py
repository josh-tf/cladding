"""Run inside the CSS Unreal Editor by build.sh: the textures from assets/, one material and, for each finish in assets/finishes.json, an
instance of it, the skin the Customizer lists and the recipe that puts it there."""
import json
from pathlib import Path

import unreal

ROOT = "/Cladding"
assets = Path(__file__).resolve().parents[1] / "assets"
finishes = json.loads((assets / "finishes.json").read_text())
tools = unreal.AssetToolsHelpers.get_asset_tools()
L = unreal.MaterialEditingLibrary
Compression, Sampler, Group = unreal.TextureCompressionSettings, unreal.MaterialSamplerType, unreal.TextureGroup


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, False):
        raise RuntimeError("Could not save " + asset.get_name())
    return asset


def texture(name, **settings):
    task = unreal.AssetImportTask()
    task.filename, task.destination_path = str(assets / (name + ".png")), ROOT
    task.automated = task.replace_existing = True
    tools.import_asset_tasks([task])
    found = unreal.EditorAssetLibrary.load_asset("%s/%s" % (ROOT, name))
    if found is None:
        raise RuntimeError("Import failed: " + name)
    for key, value in settings.items():
        found.set_editor_property(key, value)
    return save(found)


# Compressed and grouped as the game's own building textures are.
looks = {}
for look in sorted({each[which][0] for each in finishes.values() for which in ("main", "second")}):
    looks[look] = {
        "BC": texture("T_%s_BC" % look, lod_group=Group.TEXTUREGROUP_WORLD),
        "N": texture("T_%s_N" % look, srgb=False, compression_settings=Compression.TC_NORMALMAP, lod_group=Group.TEXTUREGROUP_WORLD_NORMAL_MAP),
        "M": texture("T_%s_M" % look, srgb=False, compression_settings=Compression.TC_MASKS, lod_group=Group.TEXTUREGROUP_WORLD),
    }

# The models' UVs only pick a cell of the game's paint atlas. Main paint takes the main look and second paint the second, laid on by position
# from the three sides with the grain up the walls. The other cells keep what they are in the game's TX2D_FactoryBase.
# The slopes are turned into the world by how the picture runs across the screen, as the building can stand any way round.
SURFACE = """
int cell = min(int(frac(UV.x) * 3), 2) + 3 * min(int(frac(UV.y) * 3), 2);
Normal = normalize(Parameters.TangentToWorld[2]);
Metal = 0; Shade = 1; Glow = 0;
if (cell != 0 && cell != 3)
{
    if (cell == 6) { Rough = .325; Metal = 1; return float3(.533, .527, .533); }
    if (cell == 4) { Rough = .416; Metal = .85; return float3(.231, .231, .231); }
    if (cell == 7) { Rough = .451; return float3(.026, .026, .026); }
    if (cell == 1) { Rough = .298; return float3(.863, .847, .815); }
    if (cell == 5) { Rough = .42; return float3(.76, .753, .753); }
    if (cell == 8)
    {
        float3 light = UV.x < .835 ? float3(1, .42, .02) : UV.x < .915 ? float3(1, .14, 0) : float3(0, 1, .4);
        Rough = .5; Glow = light * 5; return light;
    }
    Rough = .455; return float3(.0168, .016, .0168);
}
bool second = cell == 3;
float3 at = P / (second ? SecondSize : MainSize);
float3 atX = ddx(at), atY = ddy(at);
float3 w = pow(abs(normalize(cross(ddx(P), ddy(P)) + 1e-7)), 8);
w /= max(w.x + w.y + w.z, 1e-5);
float3 worldX = ddx(Parameters.WorldPosition_CamRelative), worldY = ddy(Parameters.WorldPosition_CamRelative);
float facing = dot(Normal, cross(worldX, worldY)) < 0 ? -1 : 1; // which way round the screen shows it
float3 acrossX = cross(Normal, worldX) * facing, acrossY = cross(worldY, Normal) * facing;
float3 colour = 0, masks = 0, lean = 0;
for (int side = 0; side < 3; ++side)
{
    if (w[side] < .02) continue;
    float2 uv = side == 0 ? float2(at.y, -at.z) : side == 1 ? float2(at.x, -at.z) : at.xy;
    float2 uvX = side == 0 ? float2(atX.y, -atX.z) : side == 1 ? float2(atX.x, -atX.z) : atX.xy;
    float2 uvY = side == 0 ? float2(atY.y, -atY.z) : side == 1 ? float2(atY.x, -atY.z) : atY.xy;
    float2 slope;
    [branch] if (second)
    {
        colour += w[side] * Texture2DSampleGrad(SecondBC, SecondBCSampler, uv, uvX, uvY).rgb;
        masks += w[side] * Texture2DSampleGrad(SecondM, SecondMSampler, uv, uvX, uvY).rgb;
        slope = Texture2DSampleGrad(SecondN, SecondNSampler, uv, uvX, uvY).rg * 2 - 1;
    }
    else
    {
        colour += w[side] * Texture2DSampleGrad(MainBC, MainBCSampler, uv, uvX, uvY).rgb;
        masks += w[side] * Texture2DSampleGrad(MainM, MainMSampler, uv, uvX, uvY).rgb;
        slope = Texture2DSampleGrad(MainN, MainNSampler, uv, uvX, uvY).rg * 2 - 1;
    }
    float3 alongU = acrossY * uvX.x + acrossX * uvY.x, alongV = acrossY * uvX.y + acrossX * uvY.y;
    float longest = max(dot(alongU, alongU), dot(alongV, alongV));
    lean += w[side] * (alongU * slope.x + alongV * slope.y) * rsqrt(max(longest, 1e-12));
}
Normal = normalize(Normal + lean);
Metal = masks.r; Rough = masks.g; Shade = masks.b;
return colour;
"""

material = tools.create_asset("M_Cladding", ROOT, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("tangent_space_normal", False)
material.set_editor_property("used_with_instanced_static_meshes", True)  # how the game draws buildings
surface = L.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
wires = [("P", L.create_material_expression(material, unreal.MaterialExpressionLocalPosition, -900, -300)),
         ("UV", L.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -900, -200))]
for which in ("Main", "Second"):
    size = L.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, 100 * len(wires))
    size.set_editor_property("parameter_name", which + "Size")
    size.set_editor_property("default_value", 200.0)
    wires.append((which + "Size", size))
    for kind, sampler in (("BC", Sampler.SAMPLERTYPE_COLOR), ("N", Sampler.SAMPLERTYPE_NORMAL), ("M", Sampler.SAMPLERTYPE_MASKS)):
        picture = L.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -900, 100 * len(wires))
        picture.set_editor_property("parameter_name", which + kind)
        picture.set_editor_property("texture", looks["Oak" if which == "Main" else "SmokedOak"][kind])
        picture.set_editor_property("sampler_type", sampler)
        wires.append((which + kind, picture))
inputs, outputs = [], []
for name, _ in wires:
    entry = unreal.CustomInput()
    entry.set_editor_property("input_name", name)
    inputs.append(entry)
FLOAT1, FLOAT3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
RESULTS = (("Normal", FLOAT3, "NORMAL"), ("Metal", FLOAT1, "METALLIC"), ("Rough", FLOAT1, "ROUGHNESS"), ("Shade", FLOAT1, "AMBIENT_OCCLUSION"),
           ("Glow", FLOAT3, "EMISSIVE_COLOR"))
for name, kind, _ in RESULTS:
    entry = unreal.CustomOutput()
    entry.set_editor_property("output_name", name)
    entry.set_editor_property("output_type", kind)
    outputs.append(entry)
for key, value in {"description": "Cladding", "code": SURFACE, "output_type": FLOAT3, "inputs": inputs, "additional_outputs": outputs}.items():
    surface.set_editor_property(key, value)
for name, source in wires:
    if not L.connect_material_expressions(source, "", surface, name):
        raise RuntimeError("Could not connect " + name)
for name, target in [("return", "BASE_COLOR")] + [(name, target) for name, _, target in RESULTS]:
    if not L.connect_material_property(surface, name, getattr(unreal.MaterialProperty, "MP_" + target)):
        raise RuntimeError("Could not connect " + target)
L.recompile_material(material)
save(material)

GAME = "/Game/FactoryGame/Buildable/-Shared/Customization/"


def game_class(name):
    found = unreal.EditorAssetLibrary.load_blueprint_class(name)
    if found is None:
        raise RuntimeError("Missing game class: " + name)
    return found


def blueprint(name, parent, **settings):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent)
    made = tools.create_asset(name, ROOT, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(made)
    about = unreal.get_default_object(made.generated_class())
    for key, value in settings.items():
        about.set_editor_property(key, value)
    save(made)
    return made.generated_class()


# Their names and descriptions are in Cladding.cpp, where scripts/localize.py finds them.
for finish, about in finishes.items():  # saves hold the paths of the skins and recipes: never rename one
    instance = tools.create_asset("MI_" + finish, ROOT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(instance, material)
    for which in ("Main", "Second"):
        look, metres = about[which.lower()]
        L.set_material_instance_scalar_parameter_value(instance, which + "Size", metres * 100)
        for kind, picture in looks[look].items():
            L.set_material_instance_texture_parameter_value(instance, which + kind, picture)
            if L.get_material_instance_texture_parameter_value(instance, which + kind) != picture:
                raise RuntimeError("%s did not take %s%s" % (finish, which, kind))
    L.update_material_instance(instance)
    save(instance)
    icons = [texture("T_Icon%s_%d" % (finish, size), lod_group=Group.TEXTUREGROUP_UI, compression_settings=Compression.TC_EDITOR_ICON,
                     mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE, never_stream=True) for size in (256, 512)]
    skin = blueprint("SkinDesc_" + finish, unreal.FGFactoryCustomizationDescriptor_Skin, mIcon=icons[0],
                     mSmallIcon=icons[0], mPersistentBigIcon=icons[1], mCategory=game_class(GAME + "CC_Skin"), mSubCategories=[game_class(GAME + "CSC_SkinTest")])
    blueprint("Recipe_" + finish, unreal.FGCustomizationRecipe, mCustomizationDesc=skin,
              mProducedIn=[game_class("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun")])
unreal.log("Cladding: %d finishes created" % len(finishes))
