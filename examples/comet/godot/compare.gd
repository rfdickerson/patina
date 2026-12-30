# Run from an imported Comet project with --script compare.gd -- SOURCE.glb DIRECTORY
extends SceneTree

const SIZE := Vector2i(1200, 900)

func _initialize() -> void:
    call_deferred("capture")

func capture() -> void:
    var args := OS.get_cmdline_user_args()
    if args.size() != 2 or DisplayServer.get_name() == "headless":
        push_error("Use a rendering display and pass -- SOURCE.glb DIRECTORY")
        quit(1)
        return
    var document := GLTFDocument.new()
    var state := GLTFState.new()
    if document.append_from_file(args[0], state) != OK or DirAccess.make_dir_recursive_absolute(args[1]) != OK:
        quit(1)
        return
    var raw := document.generate_scene(state) as Node3D
    var scene := (load("res://Forecourt.tscn") as PackedScene).instantiate()
    var painted := scene.get_node("Station") as Node3D
    var viewport := SubViewport.new()
    viewport.size = SIZE * 2
    viewport.msaa_3d = Viewport.MSAA_2X
    viewport.positional_shadow_atlas_size = 2048
    viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED
    root.add_child(viewport)
    viewport.add_child(scene)
    scene.add_child(raw)
    # Frame the 21 by 17 metre lot at a fixed angle in both images.
    var camera := scene.get_node("Camera") as Camera3D
    var focus := Vector3(-0.4, 2.32, -0.71)
    camera.rotation_degrees = Vector3(-20, 29, 0)
    camera.position = focus + camera.basis.z * 48.0
    camera.size = 21.45
    camera.near = 10.0
    camera.far = 100.0
    var studio := scene.get_node("World").environment as Environment
    studio.tonemap_exposure = 0.65
    studio.ambient_light_energy = 0.38
    studio.ssao_intensity = 3.1
    studio.ssao_light_affect = 0.64
    studio.ssao_ao_channel_affect = 0.38
    studio.glow_intensity = 0.24
    studio.ssao_radius = 1.45
    var sun := scene.get_node("Sun") as DirectionalLight3D
    sun.directional_shadow_max_distance = 66.0
    sun.shadow_blur = 1.75
    sun.light_color = Color(1.0, 0.888, 0.754)
    sun.light_angular_distance = 1.65
    scene.get_node("Fill").light_energy = 0.255
    scene.get_node("Rim").light_energy = 0.62
    var slate := ShaderMaterial.new()
    slate.shader = Shader.new()
    slate.shader.code = """
shader_type spatial;
render_mode world_vertex_coords, diffuse_lambert, specular_disabled;
varying vec2 ground;
void vertex() { ground = VERTEX.xz; }
void fragment() {
    float t = smoothstep(5.0, 38.0, length(ground));
    ALBEDO = mix(vec3(.027, .062, .100), vec3(.0018, .003, .006), t);
}"""
    scene.get_node("StudioFloor").material_override = slate
    var slider := scene.get_node("Comparison/Finish") as HSlider
    if not slider.visible:
        push_error("Copy the clean Patina maps into Station/ to render the comparison")
        quit(1)
        return
    slider.hide()
    for label in ["clean", "finish", "source"]:
        slider.value = 1.0 if label == "clean" else 0.0
        raw.visible = label == "source"
        painted.visible = not raw.visible
        for frame in 2:
            viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
            await RenderingServer.frame_post_draw
        var image := viewport.get_texture().get_image()
        image.resize(SIZE.x, SIZE.y, Image.INTERPOLATE_LANCZOS)
        var path := args[1].path_join("comet-" + label + ".png")
        if image.save_png(path) != OK:
            quit(1)
            return
        print("Captured ", path)
    quit(0)
