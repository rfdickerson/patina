# Run after the scene import with godot --headless --path PROJECT --script verify.gd
extends SceneTree

const SHOTS := ["1-forecourt", "2-open-bay", "3-workshop", "4-glazing", "5-tools", "6-apron", "7-oil"]
var checked_maps := {}
var expected_alpha := {}
var actual_alpha := {}
var expected_surfaces := 0
var atlas_size := Vector2i.ZERO
var failures := 0

func _initialize() -> void:
    call_deferred("run")

func expect(ok: bool, message: String) -> void:
    if not ok:
        failures += 1
        push_error(message)

func read_glb() -> void:
    var file := FileAccess.open("res://Station/model.glb", FileAccess.READ)
    if not file:
        expect(false, "Missing station GLB")
        return
    file.seek(12)
    var count := file.get_32()
    if file.get_32() != 0x4e4f534a:
        expect(false, "Missing glTF JSON chunk")
        return
    var gltf = JSON.parse_string(file.get_buffer(count).get_string_from_utf8())
    file.close()
    # Count placements, including instances of a shared Sculta mesh.
    for node in gltf.nodes:
        if node.has("mesh"):
            expected_surfaces += gltf.meshes[int(node.mesh)].primitives.size()
    for material in gltf.materials:
        if material.name in ["Glass", "Transom"]:
            var opacity: float = material.pbrMetallicRoughness.baseColorFactor[3]
            expect(material.get("alphaMode", "OPAQUE") == "BLEND", material.name + " missing BLEND")
            expect(opacity > 0.0 and opacity < 1.0, material.name + " needs partial alpha")
            expected_alpha[material.name] = opacity
    expect(expected_alpha.size() == 2, "Missing Glass and/or Transom materials in GLB")

func check_dds(key: String, texture: Texture2D) -> void:
    var path := "res://Station/%s.dds" % key
    if not texture or texture.resource_path != path:
        expect(false, "Expected active DDS texture " + path)
        return
    if checked_maps.get(key) == texture:
        return
    var image := texture.get_image()
    if not image:
        expect(false, "Cannot read " + path)
        return
    var bytes := FileAccess.get_file_as_bytes(path)
    var size := image.get_size()
    if atlas_size == Vector2i.ZERO:
        atlas_size = size
    expect(size == atlas_size and size.x == size.y, key + " inconsistent atlas size")
    var levels := 1
    var edge := size.x
    while edge > 1:
        edge = edge >> 1
        levels += 1
    expect(image.get_mipmap_count() + 1 == levels and bytes.decode_u32(28) == levels, key + " incomplete mip chain")
    expect(bytes.slice(148) == image.get_data(), key + " image differs from Patina's DDS payload")
    print(key, " ", size, " ", levels, " levels, ", image.get_data_size(), " bytes")
    checked_maps[key] = texture

func inspect_station(station: Node) -> void:
    var surfaces := 0
    var materials := {}
    var pieces := station.find_children("*", "MeshInstance3D", true, false)
    if station is MeshInstance3D:
        pieces.append(station)
    for obj in pieces:
        for i in obj.mesh.get_surface_count():
            surfaces += 1
            var title := "%s surface %d" % [obj.name, i]
            var fmt: int = obj.mesh.surface_get_format(i)
            for bit in [Mesh.ARRAY_FORMAT_TEX_UV, Mesh.ARRAY_FORMAT_TEX_UV2, Mesh.ARRAY_FORMAT_TANGENT]:
                expect(bool(fmt & bit), title + " missing UV, UV2 or tangents")
            if fmt & Mesh.ARRAY_FORMAT_TEX_UV2:
                var uv: PackedVector2Array = obj.mesh.surface_get_arrays(i)[Mesh.ARRAY_TEX_UV2]
                expect(uv.size() == obj.mesh.surface_get_array_len(i) and uv.size() > 0, title + " incomplete UV2")
                for point in uv:
                    if not point.is_finite() or point.x < -0.001 or point.y < -0.001 or point.x > 1.001 or point.y > 1.001:
                        expect(false, title + " invalid UV2 " + str(point))
                        break
            var mat := obj.get_active_material(i) as StandardMaterial3D
            if not mat:
                expect(false, title + " missing StandardMaterial3D")
                continue
            materials[mat] = true
            var label := mat.resource_name
            if not expected_alpha.has(label) and expected_alpha.has(str(obj.name)):
                label = str(obj.name)
            if expected_alpha.has(label):
                var opacity := mat.albedo_color.a
                expect(absf(opacity - expected_alpha[label]) < 0.0021, label + " alpha changed to " + str(opacity))
                expect(mat.transparency in [BaseMaterial3D.TRANSPARENCY_ALPHA, BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS], label + " missing transparent shader")
                actual_alpha[label] = opacity
            expect(mat.ao_enabled and mat.normal_enabled and mat.normal_scale == 1.0, title + " AO or normal map disabled")
            expect(not mat.texture_repeat and mat.texture_filter == BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, title + " sampler")
            expect(mat.ao_texture == mat.roughness_texture and mat.ao_texture == mat.metallic_texture, title + " ORM map")
            expect([mat.ao_texture_channel, mat.roughness_texture_channel, mat.metallic_texture_channel] == [0, 1, 2], title + " ORM channels")
            check_dds("baseColor", mat.albedo_texture)
            check_dds("normal", mat.normal_texture)
            check_dds("orm", mat.ao_texture)
            if mat.emission_enabled:
                check_dds("emissive", mat.emission_texture)
    expect(surfaces > 0 and surfaces == expected_surfaces, "Surface count differs from the exported scene")
    expect(actual_alpha.size() == 2, "Missing both active transparent materials")
    for key in ["baseColor", "normal", "orm", "emissive"]:
        expect(checked_maps.has(key), "Missing weathered map " + key)
    print("Checked ", surfaces, " surfaces with UV2, ", materials.size(), " materials, alpha ", actual_alpha)

# Probe the openings after Godot's axis conversion. A BLEND material on a
# window stuck onto a solid wall would pass the alpha checks alone.
func check_openings(station: Node) -> void:
    var rays := [
        ["Open bay", Vector3(5.61, 2.02, 0), Vector3(5.61, 2.02, -6.75), ""],
        ["Closed bay", Vector3(1.53, 1.54, 0), Vector3(1.53, 1.54, -2.0), "Glass"],
        ["Cashier", Vector3(-3.48, 1.76, 0.5), Vector3(-3.48, 1.76, -1.4), "Glass"],
        ["Staff exit", Vector3(1.61, 2.1, -8), Vector3(1.61, 2.1, -7.0), "Glass"],
        ["Clerestory", Vector3(9, 3.71, -2.5), Vector3(7.55, 3.71, -2.5), "Transom"]
    ]
    var hits := {}
    for obj in station.find_children("*", "MeshInstance3D", true, false):
        var mesh := (obj as MeshInstance3D).mesh
        var inv := (obj as Node3D).global_transform.affine_inverse()
        var triangles := mesh.get_faces()
        for ray in rays:
            var start: Vector3 = inv * ray[1]
            var end: Vector3 = inv * ray[2]
            if mesh.get_aabb().grow(0.002).intersects_segment(start, end) == null:
                continue
            for i in range(0, triangles.size(), 3):
                if Geometry3D.segment_intersects_triangle(start, end, triangles[i], triangles[i + 1], triangles[i + 2]) != null:
                    # Each Sculta part carries one finish. The office and garage
                    # have their own frames and panes with shared glass materials.
                    var surface := (obj as MeshInstance3D).get_active_material(0)
                    expect(mesh.get_surface_count() == 1 and surface != null and surface.resource_name == ray[3],
                           ray[0] + " obstructed by " + str(obj.name))
                    hits[ray[0]] = true
                    break
    for ray in rays:
        if ray[3] != "":
            expect(hits.has(ray[0]), ray[0] + " has no glazing")

func keypress(cam, code: Key) -> void:
    var key := InputEventKey.new()
    key.keycode = code
    key.pressed = true
    cam._unhandled_input(key)

func check_controls(cam) -> void:
    var original: Transform3D = cam.transform
    var seen := []
    for key in [KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7]:
        keypress(cam, key)
        expect(cam.projection == (Camera3D.PROJECTION_ORTHOGONAL if key == KEY_1 else Camera3D.PROJECTION_PERSPECTIVE), "Unexpected projection")
        expect(not seen.has(cam.position), "Preset not changing camera")
        seen.append(cam.position)
        var before: Transform3D = cam.transform
        var motion := InputEventMouseMotion.new()
        motion.button_mask = MOUSE_BUTTON_MASK_LEFT
        motion.relative = Vector2(40, 20)
        cam._unhandled_input(motion)
        expect(not before.is_equal_approx(cam.transform), "Orbit failed")
        var after: Transform3D = cam.transform
        motion.button_mask = MOUSE_BUTTON_MASK_RIGHT
        cam._unhandled_input(motion)
        expect(not after.origin.is_equal_approx(cam.position), "Pan failed")
        var zoom := InputEventMouseButton.new()
        zoom.pressed = true
        zoom.button_index = MOUSE_BUTTON_WHEEL_UP
        cam._unhandled_input(zoom)
        expect(cam.zoom < 1.0, "Wheel zoom failed")
    keypress(cam, KEY_R)
    expect(original.is_equal_approx(cam.transform) and cam.zoom == 1.0, "Reset failed")

func drag_divider(slider: HSlider, destination: float) -> void:
    var start := slider.size * Vector2(slider.value, 0.5)
    var finish := slider.size * Vector2(destination, 0.5)
    var click := InputEventMouseButton.new()
    click.position = start
    click.button_index = MOUSE_BUTTON_LEFT
    click.button_mask = MOUSE_BUTTON_MASK_LEFT
    click.pressed = true
    root.push_input(click, true)
    var motion := InputEventMouseMotion.new()
    motion.position = finish
    motion.relative = finish - start
    motion.button_mask = MOUSE_BUTTON_MASK_LEFT
    root.push_input(motion, true)
    click.position = finish
    click.button_mask = 0
    click.pressed = false
    root.push_input(click, true)
    expect(absf(slider.value - destination) < 0.003, "Divider missed " + str(destination))

func check_comparison(slider, camera: Camera3D) -> void:
    if not ResourceLoader.exists("res://Station/clean.base.dds"):
        expect(not slider.visible, "Comparison without clean textures")
        return
    expect(slider.visible and slider.surfaces.size() == expected_surfaces, "Missing comparison surfaces")
    expect(slider.value == 0.5 and slider.mode == 1, "Expected a split view at startup")
    var initial := camera.transform
    drag_divider(slider, 0.27)
    for entry in slider.surfaces:
        var mat = entry[0].get_active_material(entry[1])
        expect(mat is ShaderMaterial and absf(mat.get_shader_parameter("divider") - slider.value) < 0.001,
               "Surface out of sync with divider")
    drag_divider(slider, 1.0)
    expect(slider.mode == 2, "Clean endpoint failed")
    for key in slider.clean:
        check_dds("clean." + key, slider.clean[key])
    for entry in slider.surfaces:
        var mat = entry[0].get_active_material(entry[1])
        expect(mat is StandardMaterial3D and mat.albedo_texture == slider.clean.base
               and mat.normal_texture == slider.clean.normal and mat.roughness_texture == slider.clean.orm,
               "Clean maps missing")
    drag_divider(slider, 0.0)
    expect(slider.mode == 0 and initial.is_equal_approx(camera.transform), "Dragging moved the camera")
    for pair in [[KEY_C, 1.0], [KEY_SPACE, 0.5], [KEY_W, 0.0]]:
        var event := InputEventKey.new()
        event.keycode = pair[0]
        event.pressed = true
        root.push_input(event, true)
        expect(slider.value == pair[1], "Finish shortcut " + event.as_text())
    slider.release_focus()
    slider.value = 0.0
    slider.hide()
    print("Checked clean and weathered endpoints, dragging, shortcuts and camera isolation")

func run() -> void:
    var packed := load("res://Forecourt.tscn") as PackedScene
    if not packed:
        quit(1)
        return
    var scene := packed.instantiate()
    root.add_child(scene)
    await process_frame
    read_glb()
    var slider := scene.get_node("Comparison/Finish") as HSlider
    var cam = scene.get_node("Camera")
    check_comparison(slider, cam)
    var floor_stamps := {}
    # Verify the DDS materials underneath the optional close-up overrides.
    for entry in slider.surfaces:
        if entry[2][0] != null:
            var detail = entry[0].get_active_material(entry[1])
            expect(detail == entry[2][0], "Missing weathered material")
            if detail.get_shader_parameter("aggregate") != null:
                floor_stamps[str(entry[0].name)] = detail.get_shader_parameter("stamp_count")
                for key in ["aggregate", "oil", "grease"]:
                    var source = detail.get_shader_parameter(key)
                    expect(source is Texture2D and source.get_width() >= 1024, "Missing floor texture " + key)
            else:
                expect(detail.get_shader_parameter("rust_mask") != null, "Missing rust detail")
            entry[0].set_surface_override_material(entry[1], null)
    if FileAccess.file_exists("res://Station/finish.json") and not slider.surfaces.is_empty():
        expect(floor_stamps == {"Concrete": 3, "WorkshopFloor": 2}, "Check close-up oil stamps " + str(floor_stamps))
    inspect_station(scene.get_node("Station"))
    check_openings(scene.get_node("Station"))
    for entry in slider.surfaces:
        if entry[2][0] != null:
            entry[0].set_surface_override_material(entry[1], entry[2][0])
    if not cam.has_method("show_view"):
        push_error("Camera script missing or not compiled")
        quit(1)
        return
    check_controls(cam)
    expect(scene.get_node("WorkshopLights").get_child_count() == 4, "Missing workshop lights")
    if failures:
        quit(1)
        return
    print("PASS materials, DDS payloads, glazing, open sightlines, UV2 and controls")
    if DisplayServer.get_name() != "headless" and not OS.get_cmdline_user_args().is_empty():
        var folder: String = OS.get_cmdline_user_args()[0]
        if checked_maps.has("clean.base"):
            slider.value = 0.5
            slider.show()
            for frame in 2:
                await RenderingServer.frame_post_draw
            var split := root.get_texture().get_image()
            expect(split.save_png(folder.path_join("comet-slider.png")) == OK, "Could not save comparison")
            if "--slider-only" in OS.get_cmdline_user_args():
                quit(1 if failures else 0)
                return
            slider.value = 0.0
            slider.hide()
        for i in SHOTS.size():
            cam.show_view(i + 1)
            for frame in 2:
                await RenderingServer.frame_post_draw
            var snap := root.get_texture().get_image()
            var path: String = folder.path_join(SHOTS[i] + ".png")
            expect(snap.save_png(path) == OK, "Could not save " + path)
            print("Captured ", path, " ", snap.get_size())
    quit(1 if failures else 0)
