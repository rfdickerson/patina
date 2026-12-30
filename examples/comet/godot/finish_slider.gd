extends HSlider

# Both Patina finishes use the same UV layout. Sample the two sets of maps
# on the same geometry, so the boundary follows the screen as the camera moves.
# Keep opaque surfaces in the opaque pass. Only glass writes ALPHA.
const WIPE := """
shader_type spatial;
uniform float divider;
uniform sampler2D clean_base : source_color, filter_linear_mipmap, repeat_disable;
uniform sampler2D worn_base : source_color, filter_linear_mipmap, repeat_disable;
uniform sampler2D clean_orm : filter_linear_mipmap, repeat_disable;
uniform sampler2D worn_orm : filter_linear_mipmap, repeat_disable;
uniform sampler2D clean_normal : hint_normal, filter_linear_mipmap, repeat_disable;
uniform sampler2D worn_normal : hint_normal, filter_linear_mipmap, repeat_disable;
uniform sampler2D emission_map : source_color, filter_linear_mipmap, repeat_disable;
uniform float energy;
uniform float opacity;

#ifdef DETAIL
// The 4K station atlas locates corrosion. Resolve smaller chips in metres
// so they stay fixed on the paint while the viewer orbits or zooms.
uniform sampler2D rust_mask : filter_linear_mipmap, repeat_disable;
uniform sampler2D grain : filter_linear_mipmap, repeat_enable;
varying vec3 position_m;
varying vec3 normal_world;
void vertex() {
    position_m = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
    normal_world = MODEL_NORMAL_MATRIX * NORMAL;
}
#endif

void fragment() {
    float side = step(divider, SCREEN_UV.x);
    vec3 fresh = texture(clean_base, UV).rgb;
    vec3 worn = texture(worn_base, UV).rgb;
    vec3 orm = mix(texture(clean_orm, UV), texture(worn_orm, UV), side).rgb;
    vec3 bump = mix(texture(clean_normal, UV), texture(worn_normal, UV), side).rgb;
#ifdef DETAIL
    vec3 n = abs(normal_world);
    vec2 p = n.y > max(n.x,n.z) ? position_m.xz : vec2(n.x > n.z ? position_m.z : position_m.x, position_m.y);
    float mask = texture(rust_mask, UV).r;
    float patches = texture(grain, p * 0.36).r;
    float flakes = texture(grain, p * 1.35).r;
    float pores = texture(grain, p * 4.8).r;
    float runs = texture(grain, p * vec2(2.1, 0.19)).r;
    float weather = 0.75 * mask + dot(vec4(patches,flakes,pores,runs) - 0.5, vec4(0.83,1.07,0.82,0.43));
    float chipped = smoothstep(0.03,0.42,mask);
    float chip = smoothstep(0.69,0.91,weather) * chipped;
    float edge = smoothstep(0.55,0.79,weather) * chipped;
    vec3 oxide = mix(vec3(0.045,0.015,0.006), vec3(0.38,0.092,0.021),
                     smoothstep(0.32,0.79,mix(patches,pores,0.52)));
    vec3 paint = mix(worn, fresh * 0.78, 0.94 * smoothstep(0.0,0.38,mask));
    paint = mix(paint, vec3(0.137,0.081,0.041), edge * 0.76);
    vec3 detailed = mix(paint, oxide, chip) * (0.8 + 0.4 * pores);
    float close_up = 1.0 - smoothstep(6.0,16.0,length(VERTEX));
    worn = mix(worn, detailed, close_up);
    orm.gb = mix(orm.gb, texture(clean_orm, UV).gb, chipped * side * close_up * 0.8);
    orm.gb = mix(orm.gb, vec2(0.89,0.035), edge * side * close_up);
    bump.xy += (vec2(pores,flakes) - 0.5) * (0.052 + 0.17 * chip) * side * close_up;
#endif
    ALBEDO = mix(fresh, worn, side);
    AO = orm.r;
    ROUGHNESS = orm.g;
    METALLIC = orm.b;
    NORMAL_MAP = bump;
    EMISSION = texture(emission_map, UV).rgb * energy;
#ifdef GLAZING
    ALPHA = opacity;
#endif
}
"""
const FILES := ["base", "orm", "normal"]
const MASK := "res://Station/rust.mask.png"
var clean := {}
var materials := {}
var surfaces := []
var handle_x: float:
    get: return size.x * value

func _ready() -> void:
    # The weathered station can still be used on its own.
    if not ResourceLoader.exists("res://Station/clean.base.dds"):
        hide()
        return
    for key in FILES:
        var path := "res://Station/clean.%s.dds" % key
        var map := load(path) as Texture2D
        if not map:
            push_error("Missing comparison map " + path)
            hide()
            return
        clean[key] = map
    var rust := load(MASK) as Texture2D if ResourceLoader.exists(MASK) else null
    var grain: ImageTexture
    if rust:
        if rust.get_size() != clean.base.get_size():
            push_error("Rebuild the rust mask with the same atlas settings")
            hide()
            return
        var noise := FastNoiseLite.new()
        noise.seed = 1957
        noise.frequency = 0.058
        noise.fractal_octaves = 5
        var tile := noise.get_seamless_image(512, 512)
        tile.generate_mipmaps()
        grain = ImageTexture.create_from_image(tile)
    var opaque := Shader.new()
    opaque.code = ("#define DETAIL\n" if rust else "") + WIPE
    var glass := Shader.new()
    glass.code = "#define GLAZING\n" + WIPE
    for obj in $"../../Station".find_children("*", "MeshInstance3D", true, false):
        for i in obj.mesh.get_surface_count():
            var mat := obj.get_active_material(i) as StandardMaterial3D
            if not mat or mat.albedo_texture.get_size() != clean.base.get_size():
                push_error("Rebuild both Comet finishes with the same atlas settings")
                hide()
                return
            if not materials.has(mat):
                var fresh := mat.duplicate() as StandardMaterial3D
                fresh.albedo_texture = clean.base
                fresh.ao_texture = clean.orm
                fresh.roughness_texture = clean.orm
                fresh.metallic_texture = clean.orm
                fresh.normal_texture = clean.normal
                # Lamps and neon use the same emission map in both bakes.
                var wipe := ShaderMaterial.new()
                wipe.shader = glass if mat.transparency != BaseMaterial3D.TRANSPARENCY_DISABLED else opaque
                wipe.set_shader_parameter("opacity", mat.albedo_color.a)
                wipe.set_shader_parameter("clean_base", clean.base)
                wipe.set_shader_parameter("clean_orm", clean.orm)
                wipe.set_shader_parameter("clean_normal", clean.normal)
                wipe.set_shader_parameter("worn_base", mat.albedo_texture)
                wipe.set_shader_parameter("worn_orm", mat.ao_texture)
                wipe.set_shader_parameter("worn_normal", mat.normal_texture)
                if mat.emission_enabled:
                    wipe.set_shader_parameter("energy", mat.emission_energy_multiplier)
                    wipe.set_shader_parameter("emission_map", mat.emission_texture)
                var detail := rust != null and wipe.shader == opaque
                if detail:
                    wipe.set_shader_parameter("rust_mask", rust)
                    wipe.set_shader_parameter("grain", grain)
                materials[mat] = [wipe if detail else null, wipe, fresh]
            surfaces.append([obj, i, materials[mat]])
    # Let HSlider implement dragging, keyboard focus, touch and the endpoints.
    # Only the divider catches the pointer, so the model can still orbit.
    var blank := ImageTexture.create_from_image(Image.create(1, 1, false, Image.FORMAT_RGBA8))
    for icon in ["grabber", "grabber_highlight", "grabber_disabled"]:
        add_theme_icon_override(icon, blank)
    for style in ["slider", "grabber_area", "grabber_area_highlight", "focus"]:
        add_theme_stylebox_override(style, StyleBoxEmpty.new())
    value_changed.connect(apply_finish)
    apply_finish(value)

var mode := -1

func apply_finish(fraction: float) -> void:
    var next := 0 if fraction <= 0 else (2 if fraction >= 1 else 1)
    if next != 2:
        for pair in materials.values():
            pair[1].set_shader_parameter("divider", fraction)
    if next != mode:
        for entry in surfaces:
            entry[0].set_surface_override_material(entry[1], entry[2][next])
        mode = next
    queue_redraw()

func _has_point(point: Vector2) -> bool:
    return absf(point.x - handle_x) <= 25.0

func _unhandled_key_input(event: InputEvent) -> void:
    if visible and event is InputEventKey and event.pressed:
        match event.keycode:
            KEY_C: value = 1.0
            KEY_W: value = 0.0
            KEY_SPACE: value = 0.5
            _: return
        get_viewport().set_input_as_handled()

func badge(pos: Vector2, text: String, ink: Color) -> void:
    var font := ThemeDB.fallback_font
    var width := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 15).x
    var box := StyleBoxFlat.new()
    box.bg_color = Color("0c151de8")
    box.set_corner_radius_all(5)
    draw_style_box(box, Rect2(pos, Vector2(width + 41, 34)))
    draw_circle(pos + Vector2(16, 17), 4.2, ink, true, -1.0, true)
    draw_string(font, pos + Vector2(28, 22), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 15, Color("fffaf0"))

func _draw() -> void:
    var x := handle_x
    var ivory := Color("fff8e9")
    var dark := Color("101d27")
    if x > 125:
        badge(Vector2(20, 20), "CLEAN", Color("50d5bd"))
    if size.x - x > 162:
        badge(Vector2(size.x - 149, 20), "RUST & DIRT", Color("ff9357"))
    if value > 0 and value < 1:
        draw_line(Vector2(x, 0), Vector2(x, size.y), Color("09101560"), 5)
        draw_line(Vector2(x, 0), Vector2(x, size.y), ivory, 2)
    var center := Vector2(clampf(x, 17, size.x - 17), size.y * 0.5)
    draw_circle(center + Vector2(0, 2), 23, Color("08111a60"), true, -1, true)
    draw_circle(center, 21, Color("ffb475") if has_focus() else ivory, true, -1, true)
    for side in [-1, 1]:
        var tip := center + Vector2(side * 12, 0)
        draw_polyline(PackedVector2Array([tip + Vector2(-side * 6, -6), tip, tip + Vector2(-side * 6, 6)]), dark, 2.4, true)
