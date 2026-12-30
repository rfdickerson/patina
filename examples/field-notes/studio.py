r"""Render matched clay and PBR studies of an unmodified Patina GLB in Blender 5.

blender -b -noaudio --factory-startup --python-exit-code 1 -P studio.py -- \
    model.glb plates/vera --eye -0.55 1 0.4 --width 1280 --samples 8
"""
import argparse
from math import cos, pi, sin
from pathlib import Path
import sys

import bpy
from mathutils import Vector


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", type=Path)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--eye", nargs=3, type=float, default=(.55, 1, .65),
                        help="Direction from subject to camera in Sculta coordinates (Z up)")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--samples", type=int, default=8)
    parser.add_argument("--only", choices=["clay", "pbr"])
    parser.add_argument("--fill", type=float, default=.82, help="Fraction of frame to fill")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if not 0 < args.fill <= .97:
        parser.error("--fill must leave space for shadows (0 < fill <= .97)")
    if not any(args.eye[:2]) or args.eye[2] < 0:
        parser.error("--eye needs a horizontal direction and nonnegative height")
    return args


def surface(name, rgb, roughness):
    mat = bpy.data.materials.new(name)
    shader = mat.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*rgb, 1)
    shader.inputs["Roughness"].default_value = roughness
    return mat


def frame(scene, parts, eye, fill):
    # Use projected mesh vertices so the framing includes thin protruding details
    # without wasting space on the empty corners of part bounding boxes.
    points = [obj.matrix_world @ v.co for obj in parts for v in obj.data.vertices]
    low = Vector(map(min, zip(*points)))
    high = Vector(map(max, zip(*points)))
    center = (low + high) / 2
    span = max(high - low)
    direction = Vector(eye).normalized()
    rotation = (-direction).to_track_quat('-Z', 'Y')
    inverse = rotation.inverted()
    local = [inverse @ (p - center) / span for p in points]
    camera = bpy.data.cameras.new("Plate")
    obj = bpy.data.objects.new(camera.name, camera)
    scene.collection.objects.link(obj)
    scene.camera = obj
    obj.rotation_euler = rotation.to_euler()
    camera.lens = 78
    camera.clip_start = span / 100
    camera.clip_end = span * 100
    # Camera shifts on both axes are measured as a fraction of frame width.
    focal = camera.lens / camera.sensor_width
    aspect = scene.render.resolution_x / scene.render.resolution_y
    distance = 3
    for _ in range(6):
        x, y = zip(*[(p.x * focal / (distance - p.z), p.y * focal / (distance - p.z))
                     for p in local])
        fraction = max(max(x) - min(x), aspect * (max(y) - min(y)))
        if abs(fraction - fill) < .0001:
            break
        distance *= fraction / fill
    camera.shift_x = (max(x) + min(x)) / 2
    camera.shift_y = (max(y) + min(y)) / 2 - .012
    obj.location = center + direction * distance * span
    return center, low.z, span


def studio(scene, eye, center, floor_z, span):
    # Place lights relative to the subject so millimetre and metre models
    # receive the same illumination, with the key always on camera left.
    front = Vector((*eye[:2], 0)).normalized()
    right = Vector((-front.y, front.x, 0))
    up = Vector((0, 0, 1))

    def softbox(name, x, y, z, width, height, watts, tint=(1, 1, 1)):
        lamp = bpy.data.lights.new(name, 'AREA')
        lamp.shape = 'RECTANGLE'
        lamp.size = width * span
        lamp.size_y = height * span
        lamp.energy = watts * span**2
        lamp.color = tint
        obj = bpy.data.objects.new(name, lamp)
        scene.collection.objects.link(obj)
        offset = x * right + y * front + z * up
        obj.location = center + offset * span
        obj.rotation_euler = (-offset).to_track_quat('-Z', 'Y').to_euler()

    scene.world = bpy.data.worlds.new("Fill")
    scene.world.color = (.085, .09, .11)
    softbox("Key", -1.45, .95, 1.5, .98, 1.35, 142, (1, .96, .9))
    softbox("Window", 1.65, -.85, 1.1, .48, 1.85, 67, (.88, .94, 1))
    softbox("Top strip", -.15, -1.4, 1.5, 1.6, .48, 44)
    softbox("Bounce", .85, 1.6, .45, 1.4, 1.2, 11)

    # Curved sweep, with the floor tangent to the lowest point of the asset.
    profile = [(10, 0)] + [(-1 - 2*sin(i*pi/32), 2 - 2*cos(i*pi/32)) for i in range(17)]
    profile.append((-3, 12))
    origin = Vector((center.x, center.y, floor_z))
    vertices = [origin + span * (right*x + front*y + up*z)
                for y, z in profile for x in (-12, 12)]
    faces = [(i, i+1, i+3, i+2) for i in range(0, len(vertices)-2, 2)]
    sweep = bpy.data.meshes.new("Sweep")
    sweep.from_pydata(vertices, [], faces)
    for face in sweep.polygons:
        face.use_smooth = True
    sweep.materials.append(surface("Stone", (.65, .625, .582), .94))
    scene.collection.objects.link(bpy.data.objects.new("Backdrop", sweep))


def render(args):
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
    scene.render.resolution_x = args.width
    scene.render.resolution_y = round(args.width * .8)
    scene.render.image_settings.file_format = 'PNG'

    bpy.ops.import_scene.gltf(filepath=str(args.model.resolve()), import_shading='NORMALS')
    parts = [obj for obj in scene.objects if obj.type == 'MESH']
    center, floor_z, span = frame(scene, parts, args.eye, args.fill)
    studio(scene, args.eye, center, floor_z, span)
    args.prefix.parent.mkdir(parents=True, exist_ok=True)
    for mode in ('clay', 'pbr'):
        if args.only and args.only != mode:
            continue
        # Keep the imported PBR materials on the meshes. A temporary object
        # override removes every texture, including the baked normals.
        clay = mode == 'clay'
        if clay:
            plaster = surface("Plaster", (.182, .182, .182), .67)
        for obj in parts:
            for slot in obj.material_slots:
                slot.link = 'OBJECT' if clay else 'DATA'
                if clay:
                    slot.material = plaster
        scene.render.image_settings.color_mode = 'BW' if clay else 'RGB'
        scene.render.filepath = f"{args.prefix.resolve()}-{mode}.png"
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    render(arguments())
