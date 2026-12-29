"""The buildings on the banner (docs/media/render-*.png): the game's own, dressed in our textures, with the icon camera all our mods share.
    blender -b --factory-startup --python scripts/make-media.py -- [samples]
With names after the samples, the readme's container in those finishes instead (docs/media/finish-*.webp; all: every finish).
vanilla/<Building>.glb are the game's models, exported by ../tools/asset-export: they are the game's, so never commit them. Then, for the banner:
    node ../tools/hyper-series-media.mjs <folder> cladding"""
import json
import subprocess
import sys
from pathlib import Path

import bmesh
import bpy

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / "tools/blender-parts"))
from icons import shoot  # noqa: E402

finishes = json.loads((root / "assets/finishes.json").read_text())
# picture: building, finish, degrees it is turned
PICTURES = {"container": ("StorageContainerMk2_static", "Oak", 90), "tank": ("SM_FluidContainer_01", "Camo", 0),
            "round-tank": ("SM_IndustrialFluidContainer", "Blush", 0), "small-container": ("StorageContainerMk1_static", "Hazard", 90)}
samples, *names = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [192]
if names:
    PICTURES = {f"finish-{name}": (PICTURES["container"][0], name, 90) for name in (finishes if names == ["all"] else names)}
# The cells of the game's paint atlas that keep their look, as in make-assets.py: colour, metal, roughness, glow.
CELLS = {6: ((.533, .527, .533), 1, .325, 0), 1: ((.863, .847, .815), 0, .298, 0),
         5: ((.76, .753, .753), 0, .42, 0), 2: ((.0168, .016, .0168), 0, .455, 0),
         # Cell 8: its three lights, and under them cream, dark and the black insides of openings.
         8: ((1, .42, .02), 0, .5, 2), 9: ((1, .14, 0), 0, .5, 2), 10: ((0, 1, .4), 0, .5, 2),
         11: ((.88, .815, .527), 0, .79, 0), 12: ((.022, .022, .022), 0, .6, 0), 13: ((.002, .002, .002), 0, .9, 0)}


def plain(cell):
    colour, metal, rough, glow = CELLS[cell]
    material = bpy.data.materials.new("cell%d" % cell)
    material.use_nodes = True
    shader = material.node_tree.nodes["Principled BSDF"]
    for key, value in {"Base Color": (*colour, 1), "Metallic": metal, "Roughness": rough, "Emission Color": (*colour, 1), "Emission Strength": glow}.items():
        shader.inputs[key].default_value = value
    return material


def clad(look, metres, swatch=None):
    """A look laid on from the three sides by position, grain up. swatch: the colour its paint takes, which the picture's alpha marks."""
    material = bpy.data.materials.new(look)
    material.use_nodes = True
    nodes, link = material.node_tree.nodes, material.node_tree.links.new
    shader, place, scale = nodes["Principled BSDF"], nodes.new("ShaderNodeTexCoord"), nodes.new("ShaderNodeVectorMath")
    scale.operation = "SCALE"
    scale.inputs["Scale"].default_value = 1 / metres
    link(place.outputs["Object"], scale.inputs[0])
    out = {}
    for kind in ("BC", "M"):
        out[kind] = nodes.new("ShaderNodeTexImage")
        out[kind].image = bpy.data.images.load(str(root / f"assets/T_{look}_{kind}.png"))
        out[kind].projection, out[kind].projection_blend = "BOX", .2
        link(scale.outputs[0], out[kind].inputs[0])
    out["M"].image.colorspace_settings.name = "Non-Color"
    parts, bump = nodes.new("ShaderNodeSeparateColor"), nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value, bump.inputs["Distance"].default_value = .4, .02
    link(out["M"].outputs[0], parts.inputs[0])
    link(out["BC"].outputs[0], bump.inputs["Height"])
    link(out["BC"].outputs[0], shader.inputs["Base Color"])
    if swatch:
        out["BC"].image.alpha_mode = "CHANNEL_PACKED"
        paint = nodes.new("ShaderNodeMix")
        paint.data_type, paint.blend_type = "RGBA", "MULTIPLY"
        paint.inputs[7].default_value = (*((c / 255 / 12.92 if c < 11 else ((c / 255 + .055) / 1.055) ** 2.4) for c in swatch), 1)
        link(out["BC"].outputs[1], paint.inputs[0])
        link(out["BC"].outputs[0], paint.inputs[6])
        link(paint.outputs[2], shader.inputs["Base Color"])
    link(parts.outputs[0], shader.inputs["Metallic"])
    link(parts.outputs[1], shader.inputs["Roughness"])
    link(bump.outputs[0], shader.inputs["Normal"])
    return material


for picture, (building, finish, turn) in PICTURES.items():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(root / f"vanilla/{building}.glb"))
    one = next(o for o in bpy.data.objects if o.type == "MESH")
    mesh = bmesh.new()
    mesh.from_mesh(one.data)
    decals = [i for i, m in enumerate(one.data.materials) if "Decal" in m.name]
    bmesh.ops.delete(mesh, geom=[f for f in mesh.faces if f.material_index in decals], context="FACES")
    uv = mesh.loops.layers.uv[0]
    for face in mesh.faces:
        u, v = (sum(loop[uv].uv[i] for loop in face.loops) / len(face.loops) for i in (0, 1))
        face.material_index = min(int(u % 1 * 3), 2) + 3 * min(int((1 - v) % 1 * 3), 2)
        if face.material_index == 8:
            x, y = u * 3 % 1, (1 - v) * 3 % 1
            face.material_index += (x >= .5) + (x >= .75) if y < .5 else 3 + (x >= .5) + (x >= .875)
    one.data.materials.clear()  # first, as it forgets which face has which
    main, second = finishes[finish].get("swatch", (None, None))
    for cell in range(14):
        one.data.materials.append(clad(*finishes[finish]["main"], main) if cell in (0, 4) else clad(*finishes[finish]["second"], second) if cell in (3, 7) else plain(cell))
    mesh.to_mesh(one.data)
    one.rotation_mode = "XYZ"
    one.rotation_euler[2] += turn * 3.14159265 / 180
    bpy.context.view_layer.update()
    if names:
        large = Path(bpy.app.tempdir) / "large.png"
        shoot([one], {640: large}, samples=int(samples))
        subprocess.run(["magick", large, "-trim", "+repage", "-resize", "360x", "-quality", "86", root / f"docs/media/{picture}.webp"], check=True)
    else:
        shoot([one], {900: root / f"docs/media/render-{picture}.png"}, samples=int(samples))
