"""Render paired UV layouts under the original Field Notes studio lights.

blender -b -noaudio --factory-startup --python-exit-code 1 -P scripts/uv_checker.py -- \
    --study vera --smart build/uv-study/vera/vera-matched.glb \
    --meshy build/uv-study/vera/vera-meshy.glb \
    --classes build/uv-study/vera --out docs/demos/uv-study/vera
"""
import argparse
from pathlib import Path
import sys

import bpy
import numpy as np

here = Path(__file__).resolve().parent
sys.path[:0] = [str(here), str(here.parent / "examples/field-notes")]
import studio
from uv_metrics import load


# Eye direction and frame fill used in scripts/render_demos.py.
FRAMING = {
    "vera": ((-.56, 1, .375), .866),
    "linea": ((.48, 1, .78), .874),
    "lido": ((1, 1.075, .371), .873),
}


def checker():
    material = studio.surface("UV checker", (1, 1, 1), .68)
    graph = material.node_tree
    uv = graph.nodes.new("ShaderNodeUVMap")
    grid = graph.nodes.new("ShaderNodeTexChecker")
    grid.inputs["Scale"].default_value = 64
    grid.inputs["Color1"].default_value = (.016, .122, .165, 1)
    grid.inputs["Color2"].default_value = (.86, .805, .66, 1)
    graph.links.new(uv.outputs["UV"], grid.inputs["Vector"])
    graph.links.new(grid.outputs["Color"], graph.nodes["Principled BSDF"].inputs["Base Color"])
    return material


def paint_stretch(obj, model, classes):
    """Match the supplied per-triangle classes to Blender faces before assigning colors."""
    mesh = obj.data
    xyz, _ = load(model, geometry_only=True)
    vertices = np.array([tuple(obj.matrix_world @ v.co) for v in mesh.vertices])
    faces = np.array([tuple(p.vertices) for p in mesh.polygons])
    # glTF Y-up to Blender Z-up.
    if not np.allclose(vertices[faces], xyz[:, :, [0, 2, 1]] * [1, -1, 1], atol=1e-7, rtol=0):
        raise ValueError(f"Blender changed triangle order or positions on {model}")
    palette = ('77daca', '379baf', 'f2bf66', 'ec4466')
    bins = classes.read_bytes()
    if len(bins) != len(faces) or max(bins) >= len(palette):
        raise ValueError(f"Invalid triangle classes in {classes}")
    mesh.materials.clear()
    for color in palette:
        rgb = [((c / 255 + .055) / 1.055) ** 2.4 for c in bytes.fromhex(color)]
        mesh.materials.append(studio.surface(color, rgb, .86))
    for face, value in zip(mesh.polygons, bins):
        face.material_index = value


def render(model, name, args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = args.samples
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 5
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 3
    scene.cycles.sample_clamp_indirect = 4
    scene.view_settings.look = 'AgX - Medium High Contrast'
    scene.render.resolution_percentage = 100
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 1120
    scene.render.image_settings.file_format = 'WEBP'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.image_settings.quality = 96

    bpy.ops.import_scene.gltf(filepath=str(model.resolve()), import_shading='NORMALS')
    parts = [obj for obj in scene.objects if obj.type == 'MESH']
    eye, fill = FRAMING[args.study]
    studio.studio(scene, eye, *studio.frame(scene, parts, eye, fill))
    if args.only != 'stretch':
        grid = checker()
        for obj in parts:
            if not obj.data.uv_layers:
                raise ValueError(f"Missing UVs on {obj.name}")
            # Patina also exports the incoming coordinates as TEXCOORD_1.
            obj.data.uv_layers[0].active_render = True
            obj.data.materials.clear()
            obj.data.materials.append(grid)
        scene.render.filepath = str(args.out.resolve() / f"{name}-checker.webp")
        bpy.ops.render.render(write_still=True)
    if args.classes and args.only != 'checker':
        obj, = parts
        paint_stretch(obj, model, args.classes / f"{name}-stretch.bin")
        scene.view_settings.view_transform = 'Standard'
        scene.view_settings.look = 'None'
        scene.view_settings.exposure = -1
        scene.render.filepath = str(args.out.resolve() / f"{name}-stretch.webp")
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--study", choices=FRAMING, default="linea")
    parser.add_argument("--smart", type=Path)
    parser.add_argument("--meshy", type=Path)
    parser.add_argument("--classes", type=Path, help="Directory with one stretch class byte per triangle")
    parser.add_argument("--only", choices=("checker", "stretch"))
    parser.add_argument("--samples", type=int, default=18)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if not (args.smart or args.meshy):
        parser.error("Provide --smart and/or --meshy")
    if args.only == 'stretch' and not args.classes:
        parser.error("--only stretch requires --classes")
    args.out.mkdir(parents=True, exist_ok=True)
    for name, source in (("smart", args.smart), ("meshy", args.meshy)):
        if source:
            render(source, name, args)
