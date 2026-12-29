"""Run inside the CSS Unreal Editor by build.sh: the textures from assets/, two materials (for the game's two kinds of building texture) and, for
each finish in assets/finishes.json, an instance of each, the skin the Customizer lists and the recipe that puts it there."""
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

# The models' UVs only pick a cell of the game's paint atlas. The main look goes on the main paint (cell 0) and the grey panels (4), the second on the
# second paint (3) and the black frame (7): paint alone is a tenth of a machine. They are laid on by position from the three sides, with the
# grain up the walls. The other cells, bare steel (6), lights (8) and trim, keep what they are in the game's TX2D_FactoryBase.
# The slopes are turned into the world by how the picture runs across the screen, as the building can stand any way round.
ATLAS = """
int cell = min(int(frac(UV.x) * 3), 2) + 3 * min(int(frac(UV.y) * 3), 2);
Normal = normalize(Parameters.TangentToWorld[2]);
Metal = 0; Rough = 0; Shade = 1; Glow = 0;
if (cell != 0 && cell != 3 && cell != 4 && cell != 7)
{
    if (cell == 6) { Rough = .325; Metal = 1; return float3(.533, .527, .533); }
    if (cell == 1) { Rough = .298; return float3(.863, .847, .815); }
    if (cell == 5) { Rough = .42; return float3(.76, .753, .753); }
    float2 part = frac(UV * 3);
    if (cell == 8 && part.y > .5) // under the lights: cream, and the darks that are the insides of openings, with a strip of small white lights
    {
        if (part.x < .5) { Rough = .79; return float3(.88, .815, .527); }
        Rough = .6; Glow = part.x > .875 && part.y > .51 && part.y < .83 ? 1.4 : 0;
        return part.x < .875 ? .022 : .002;
    }
    if (cell == 8)
    {
        float3 light = UV.x < .835 ? float3(1, .42, .02) : UV.x < .915 ? float3(1, .14, 0) : float3(0, 1, .4);
        Rough = .5; Glow = light * 5; return light;
    }
    Rough = .455; return float3(.0168, .016, .0168);
}
bool second = cell == 3 || cell == 7;
float amount = 1;
float3 stock = 0;
"""

# Poles, walls and foundations have textures of their own instead, which Cladding.cpp fills in from the building's material. Paint shows in
# their masks (green main, blue second, both for none) or, on the older ones, in the colour's alpha (about .3 main, 0 second, 1 none).
# Whole lays the finish on the unpainted parts too: the second look on the dark ones, which are the frames, and the main on the rest. 1 does so
# everywhere, .5 only on greys darker than bare steel, as on the machines. 2 is a belt far away: the main look on its sides, and the top, which moves,
# as it is.
BAKED = """
float4 plain = Texture2DSample(StockBC, StockBCSampler, UV);
float3 parts = Texture2DSample(StockA, StockASampler, UV).rgb, kind = Texture2DSample(StockM, StockMSampler, UV).rgb;
float2 bump = Texture2DSample(StockN, StockNSampler, UV).rg * 2 - 1;
Normal = normalize(mul(float3(bump, sqrt(saturate(1 - dot(bump, bump)))), Parameters.TangentToWorld));
float3 stock = plain.rgb;
float lit = kind.b * Lit;
Metal = kind.r; Rough = kind.g; Shade = parts.r; Glow = stock * lit * 5;
float main = max(parts.g * (1 - parts.b), plain.a > .12 && plain.a < .6 ? 1 : 0);
float other = max(parts.b * (1 - parts.g), plain.a <= .12 ? 1 : 0);
float grey = dot(stock, .333);
bool plainMetal = grey < .35 && max(stock.r, max(stock.g, stock.b)) - min(stock.r, min(stock.g, stock.b)) < .06;
float bare = Whole > .75 || (Whole > .25 && plainMetal) ? saturate(1 - main - other) : 0;
if (grey < .08) other += bare; else main += bare;
float amount = saturate(main + other) * (1 - saturate(lit));
if (Whole > 1.5) { other = 0; main = amount = abs(normalize(cross(ddx(P), ddy(P)) + 1e-7).z) > .7 ? 0 : 1; }
if (amount < .01) return stock;
bool second = other > main;
"""

# With Swatch, the paint in a look, which its colour's alpha marks, takes the building's own swatch colours: Paint1 and Paint2, as the game's paint does.
LAID = """
float size = second ? SecondSize : MainSize;
float3 at = P / size, atX = ddx(P) / size, atY = ddy(P) / size; // the slope of P, as the size differs across the edge of a part
float3 w = pow(abs(normalize(cross(ddx(P), ddy(P)) + 1e-7)), 8);
w /= max(w.x + w.y + w.z, 1e-5);
float3 worldX = ddx(Parameters.WorldPosition_CamRelative), worldY = ddy(Parameters.WorldPosition_CamRelative);
float facing = dot(Normal, cross(worldX, worldY)) < 0 ? -1 : 1; // which way round the screen shows it
float3 acrossX = cross(Normal, worldX) * facing, acrossY = cross(worldY, Normal) * facing;
float3 colour = 0, masks = 0, lean = 0, paint = second ? Paint2 : Paint1;
for (int side = 0; side < 3; ++side)
{
    if (w[side] < .02) continue;
    float2 uv = side == 0 ? float2(at.y, -at.z) : side == 1 ? float2(at.x, -at.z) : at.xy;
    float2 uvX = side == 0 ? float2(atX.y, -atX.z) : side == 1 ? float2(atX.x, -atX.z) : atX.xy;
    float2 uvY = side == 0 ? float2(atY.y, -atY.z) : side == 1 ? float2(atY.x, -atY.z) : atY.xy;
    float2 slope;
    float4 seen;
    [branch] if (second)
    {
        seen = Texture2DSampleGrad(SecondBC, SecondBCSampler, uv, uvX, uvY);
        masks += w[side] * Texture2DSampleGrad(SecondM, SecondMSampler, uv, uvX, uvY).rgb;
        slope = Texture2DSampleGrad(SecondN, SecondNSampler, uv, uvX, uvY).rg * 2 - 1;
    }
    else
    {
        seen = Texture2DSampleGrad(MainBC, MainBCSampler, uv, uvX, uvY);
        masks += w[side] * Texture2DSampleGrad(MainM, MainMSampler, uv, uvX, uvY).rgb;
        slope = Texture2DSampleGrad(MainN, MainNSampler, uv, uvX, uvY).rg * 2 - 1;
    }
    colour += w[side] * seen.rgb * lerp(1, paint, seen.a * Swatch);
    float3 alongU = acrossY * uvX.x + acrossX * uvY.x, alongV = acrossY * uvX.y + acrossX * uvY.y;
    float longest = max(dot(alongU, alongU), dot(alongV, alongV));
    lean += w[side] * (alongU * slope.x + alongV * slope.y) * rsqrt(max(longest, 1e-12));
}
Normal = normalize(Normal + lean * amount);
Metal = lerp(Metal, masks.r, amount); Rough = lerp(Rough, masks.g, amount); Shade *= lerp(1, masks.b, amount);
return lerp(stock, colour, amount);
"""

white, flat, matt = (texture("T_Stock_" + name, srgb=False, compression_settings=kind, lod_group=Group.TEXTUREGROUP_WORLD)
                     for name, kind in (("White", Compression.TC_MASKS), ("Flat", Compression.TC_NORMALMAP), ("Matt", Compression.TC_MASKS)))
FLOAT1, FLOAT3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
RESULTS = (("Normal", FLOAT3, "NORMAL"), ("Metal", FLOAT1, "METALLIC"), ("Rough", FLOAT1, "ROUGHNESS"), ("Shade", FLOAT1, "AMBIENT_OCCLUSION"),
           ("Glow", FLOAT3, "EMISSIVE_COLOR"))


SWATCHES = [(key, unreal.EditorAssetLibrary.load_asset("/Game/FactoryGame/MasterMaterials/Resources/MF_Get%sColor" % which))
            for key, which in (("Paint1", "Primary"), ("Paint2", "Secondary"))]


def surface_material(name, code, pictures, numbers):
    """A material whose whole surface is this code, with these textures and numbers for its instances to set."""
    material = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("tangent_space_normal", False)
    # How the game draws buildings. Not Nanite: a building with one of these is drawn the ordinary way, as the game's own machines are.
    for key in ("used_with_instanced_static_meshes", "used_with_skeletal_mesh"):
        material.set_editor_property(key, True)
    surface = L.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    wires = [("P", L.create_material_expression(material, unreal.MaterialExpressionLocalPosition, -900, -300)),
             ("UV", L.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -900, -200))]
    for key, function in SWATCHES:
        swatch = L.create_material_expression(material, unreal.MaterialExpressionMaterialFunctionCall, -900, 100 * len(wires))
        swatch.set_editor_property("material_function", function)
        wires.append((key, swatch))
    for key, value in numbers.items():
        number = L.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, 100 * len(wires))
        number.set_editor_property("parameter_name", key)
        number.set_editor_property("default_value", value)
        wires.append((key, number))
    for key, (default, sampler) in pictures.items():
        picture = L.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -900, 100 * len(wires))
        picture.set_editor_property("parameter_name", key)
        picture.set_editor_property("texture", default)
        picture.set_editor_property("sampler_type", sampler)
        wires.append((key, picture))
    inputs, outputs = [], []
    for key, _ in wires:
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", key)
        inputs.append(entry)
    for key, kind, _ in RESULTS:
        entry = unreal.CustomOutput()
        entry.set_editor_property("output_name", key)
        entry.set_editor_property("output_type", kind)
        outputs.append(entry)
    for key, value in {"description": name, "code": code, "output_type": FLOAT3, "inputs": inputs, "additional_outputs": outputs}.items():
        surface.set_editor_property(key, value)
    for key, source in wires:
        if not L.connect_material_expressions(source, "", surface, key):
            raise RuntimeError("Could not connect " + key)
    for key, target in [("return", "BASE_COLOR")] + [(key, target) for key, _, target in RESULTS]:
        if not L.connect_material_property(surface, key, getattr(unreal.MaterialProperty, "MP_" + target)):
            raise RuntimeError("Could not connect " + target)
    L.recompile_material(material)
    return save(material)


sizes = {"MainSize": 200.0, "SecondSize": 200.0, "Swatch": 0.0}
laid = {which + kind: (looks[look][kind], sampler) for which, look in (("Main", "Oak"), ("Second", "SmokedOak"))
        for kind, sampler in (("BC", Sampler.SAMPLERTYPE_COLOR), ("N", Sampler.SAMPLERTYPE_NORMAL), ("M", Sampler.SAMPLERTYPE_MASKS))}
own = {"StockBC": (looks["Concrete"]["BC"], Sampler.SAMPLERTYPE_COLOR), "StockN": (flat, Sampler.SAMPLERTYPE_NORMAL),
       "StockM": (matt, Sampler.SAMPLERTYPE_MASKS), "StockA": (white, Sampler.SAMPLERTYPE_MASKS)}
materials = {"MI_": surface_material("M_Cladding", ATLAS + LAID, laid, sizes),
             "MI_Baked_": surface_material("M_CladdingBaked", BAKED + LAID, {**laid, **own}, {**sizes, "Whole": 0.0, "Lit": 0.0})}

# Belts and pipes are bent along their spline by their material, so these are copies of the game's two, with the finish laid on what they come to.
# Position is taken before the bend, where each piece is as long as the picture is wide (SIZE), so that the pieces join up whatever the bend.
SIZE = 200.0
BENT = """
float3 P = Place * float3(Stretch, 1, 1);
float3 stock = Base;
Metal = StockMetal; Rough = StockRough; Shade = StockShade; Glow = StockGlow;
Normal = normalize(mul(StockNormal, Parameters.TangentToWorld));
float amount = 1 - saturate(Held);
bool second = %s;
"""


def bent_material(name, source, stretch, second, build):
    material = unreal.EditorAssetLibrary.duplicate_asset(source, ROOT + "/" + name)
    if material is None:
        raise RuntimeError("Could not copy " + source)
    nodes = {}
    outputs = []
    for node in unreal.ObjectIterator(unreal.MaterialExpression):
        if node.get_outermost() != material.get_outermost():
            continue
        if isinstance(node, (unreal.MaterialExpressionTextureSampleParameter2D, unreal.MaterialExpressionScalarParameter)):
            nodes[str(node.get_editor_property("parameter_name"))] = node
        if isinstance(node, unreal.MaterialExpressionNamedRerouteDeclaration):
            nodes["=" + str(node.get_editor_property("name"))] = node
        if isinstance(node, unreal.MaterialExpressionMakeMaterialAttributes):
            outputs.append(node)
    if len(outputs) != 1:
        raise RuntimeError(source + " is not laid out as expected")
    end = outputs[0]
    was = {str(pin): (node, L.get_input_node_output_name_for_material_expression(end, node))
           for pin, node in zip(L.get_material_expression_input_names(end), L.get_inputs_for_material_expression(material, end)) if node}

    def make(kind, **settings):
        node = L.create_material_expression(material, getattr(unreal, "MaterialExpression" + kind), 3000, 0)
        for key, value in settings.items():
            node.set_editor_property(key, value)
        return node

    def wire(node, output, target, pin):
        if not L.connect_material_expressions(node, output, target, pin):
            raise RuntimeError("%s: could not connect %s" % (name, pin))

    held, glow = build(nodes, make, wire)
    place = make("LocalPosition", included_offsets=unreal.PositionIncludedOffsets.EXCLUDE_OFFSETS)
    wires = [("Place", place, ""), ("Stretch", make("Constant", r=stretch), ""), ("Raw", *nodes["raw"]), ("RawMasks", *nodes["masks"]), ("Held", *held),
             ("StockGlow", *(was.get("EmissiveColor") or glow))]
    for key, pin in (("Base", "BaseColor"), ("StockMetal", "Metallic"), ("StockRough", "Roughness"), ("StockShade", "AmbientOcclusion"), ("StockNormal", "Normal")):
        wires.append((key, *was[pin]))
    for key, function in SWATCHES:
        wires.append((key, make("MaterialFunctionCall", material_function=function), ""))
    for key, value in sizes.items():
        wires.append((key, make("ScalarParameter", parameter_name=key, default_value=value), ""))
    for key, (default, sampler) in laid.items():
        wires.append((key, make("TextureObjectParameter", parameter_name=key, texture=default, sampler_type=sampler), ""))
    surface = make("Custom")
    inputs, extra = [], []
    for key, _, _ in wires:
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", key)
        inputs.append(entry)
    for key, kind, _ in RESULTS:
        entry = unreal.CustomOutput()
        entry.set_editor_property("output_name", key)
        entry.set_editor_property("output_type", kind)
        extra.append(entry)
    turn = "Normal = normalize(Normal + lean * amount);"
    if turn not in LAID:
        raise RuntimeError("LAID has changed")
    code = BENT % second + LAID.replace(turn, turn + "\nNormal = normalize(mul(Parameters.TangentToWorld, Normal)); // these materials take it as the game's pictures give it")
    for key, value in {"description": name, "code": code, "output_type": FLOAT3, "inputs": inputs, "additional_outputs": extra}.items():
        surface.set_editor_property(key, value)
    for key, node, output in wires:
        wire(node, output, surface, key)
    for key, pin in (("return", "BaseColor"), ("Normal", "Normal"), ("Metal", "Metallic"), ("Rough", "Roughness"), ("Shade", "AmbientOcclusion"), ("Glow", "EmissiveColor")):
        wire(surface, key, end, pin)
    material.set_editor_property("two_sided", name == "M_CladdingBelt")  # as the game's Mk.6 is, whose frame is open; an instance made in the game cannot set it
    L.recompile_material(material)
    return save(material)


def belt(nodes, make, wire):
    """The moving belt (the game's own Mask) and the lights keep their look."""
    nodes["raw"], nodes["masks"] = (nodes["BaseColour"], "RGB"), (nodes["Relf"], "RGB")
    held = make("Add")
    wire(nodes["=Mask"], "", held, "A")
    wire(nodes["Relf"], "B", held, "B")
    return (held, ""), None


def pipe(nodes, make, wire):
    """Hyperpipes' glow, as in its own copy of this material: none unless HyperGlow is set, which only its pipes do."""
    nodes["raw"], nodes["masks"] = (nodes["Albedo"], "RGB"), (nodes["Roghness"], "RGB")  # sic, the game's name
    strength = make("ScalarParameter", parameter_name="HyperGlow", default_value=0.0)
    held, glow = make("Multiply"), make("Multiply")
    wire(nodes["Roghness"], "B", held, "A")
    wire(strength, "", held, "B")
    wire(nodes["Albedo"], "RGB", glow, "A")
    wire(held, "", glow, "B")
    return (held, ""), (glow, "")


materials["MI_Belt_"] = bent_material("M_CladdingBelt", "/Game/FactoryGame/MasterMaterials/MM_ConveyorBelt", 1.0, "dot(Raw, .333) < .09", belt)
materials["MI_Pipe_"] = bent_material("M_CladdingPipe", "/Game/FactoryGame/Buildable/Factory/Pipeline/Material/MMU_Pipeline", 2.0, "RawMasks.r > .5", pipe)
SWITCHES = {"MI_Belt_": ("bUseEmissivePulse",), "MI_Pipe_": ("bUsePerInstanceCustomDataForUpVector", "bUsePrimitiveCustomData")}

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


texture("T_SkinsTab", lod_group=Group.TEXTUREGROUP_UI, compression_settings=Compression.TC_EDITOR_ICON, mip_gen_settings=unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS, never_stream=True)

# Their names and descriptions are in Cladding.cpp, where scripts/localize.py finds them.
for finish, about in finishes.items():  # saves hold the paths of the skins and recipes: never rename one
    for prefix, material in materials.items():
        instance = tools.create_asset(prefix + finish, ROOT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        L.set_material_instance_parent(instance, material)
        L.set_material_instance_scalar_parameter_value(instance, "Swatch", 1 if about.get("swatch") else 0)
        for which in ("Main", "Second"):
            look, metres = about[which.lower()]
            L.set_material_instance_scalar_parameter_value(instance, which + "Size", SIZE if prefix in SWITCHES else metres * 100)
            for kind, picture in looks[look].items():
                L.set_material_instance_texture_parameter_value(instance, which + kind, picture)
                if L.get_material_instance_texture_parameter_value(instance, which + kind) != picture:
                    raise RuntimeError("%s did not take %s%s" % (finish, which, kind))
        for switch in SWITCHES.get(prefix, ()):
            L.set_material_instance_static_switch_parameter_value(instance, switch, True)
            if not L.get_material_instance_static_switch_parameter_value(instance, switch):
                raise RuntimeError("%s%s did not take %s" % (prefix, finish, switch))
        L.update_material_instance(instance)
        save(instance)
    icons = [texture("T_Icon%s_%d" % (finish, size), lod_group=Group.TEXTUREGROUP_UI, compression_settings=Compression.TC_EDITOR_ICON,
                     mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE, never_stream=True) for size in (256, 512)]
    skin = blueprint("SkinDesc_" + finish, unreal.FGFactoryCustomizationDescriptor_Skin, mIcon=icons[0],
                     mSmallIcon=icons[0], mPersistentBigIcon=icons[1], mCategory=game_class(GAME + "CC_Skin"))
    blueprint("Recipe_" + finish, unreal.FGCustomizationRecipe, mCustomizationDesc=skin,
              mProducedIn=[game_class("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun")])
unreal.log("Cladding: %d finishes created" % len(finishes))
