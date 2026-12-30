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

#ifdef FLOOR_DETAIL
uniform sampler2D aggregate : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D oil : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D grease : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform int stamp_count;
uniform vec4 stamp_rect[3]; // center in metres and inverse size
uniform vec4 stamp_ink[3];  // rotation, opacity and choice of texture
varying vec2 slab_m;

void vertex() {
    slab_m = VERTEX.xz;
}

// Restore the frequencies lost to the atlas, keeping its broad stain and lighting.
vec2 oil_detail(sampler2D ink, vec2 uv, float lod) {
    vec4 fine = texture(ink, uv);
    vec4 coarse = textureLod(ink, uv, lod);
    float contrast = dot(fine.rgb - coarse.rgb, vec3(0.21, 0.72, 0.07));
    return vec2(contrast * fine.a, fine.a - coarse.a);
}
#endif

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
    float chipped = smoothstep(0.08,0.5,mask);
    float chip = smoothstep(0.72,0.96,weather) * chipped;
    float edge = smoothstep(0.58,0.82,weather) * chipped;
    vec3 oxide = mix(vec3(0.056,0.022,0.011), vec3(0.31,0.108,0.036),
                     smoothstep(0.36,0.82,mix(patches,pores,0.52)));
    vec3 paint = mix(worn, fresh * 0.84, 0.86 * chipped);
    paint = mix(paint, vec3(0.137,0.081,0.041), edge * 0.62);
    // Keep pore detail on the corroded metal, clear of the concrete and oil decals.
    vec3 detailed = mix(paint, oxide, chip) * (1.0 + 0.32 * (pores - 0.5) * chipped);
    float close_up = 1.0 - smoothstep(6.0,16.0,length(VERTEX));
    worn = mix(worn, detailed, close_up);
    orm.gb = mix(orm.gb, texture(clean_orm, UV).gb, chipped * side * close_up * 0.8);
    orm.gb = mix(orm.gb, vec2(0.89,0.035), edge * side * close_up);
    bump.xy += (vec2(pores,flakes) - 0.5) * (0.04 * chipped + 0.15 * chip) * side * close_up;
#endif
#ifdef FLOOR_DETAIL
    float detail = side * (1.0 - smoothstep(12.0, 22.0, length(VERTEX)));
    // Mirror alternate tiles so the non-periodic scan meets at its own edges.
    vec2 tile = slab_m / vec2(2.5, 2.0);
    vec2 uv = 1.0 - abs(mod(tile, 2.0) - 1.0);
    vec3 sand = textureGrad(aggregate, uv, dFdx(tile), dFdy(tile)).rgb;
    vec3 grain_delta = sand - textureLod(aggregate, uv, 4.0).rgb;
    worn *= clamp(1.0 + grain_delta * (2.0 * detail), vec3(0.48), vec3(1.52));
    orm.g = clamp(orm.g - grain_delta.g * detail * 0.65, 0.0, 1.0);
    for (int i = 0; i < stamp_count; i++) {
        vec4 rect = stamp_rect[i];
        vec4 ink = stamp_ink[i];
        vec2 offset = slab_m - rect.xy;
        vec2 st = 0.5 + rect.zw * vec2(dot(offset, ink.xy), dot(offset, vec2(-ink.y, ink.x)));
        float lod = log2(float(textureSize(oil, 0).x) * max(rect.z, rect.w) / 43.0);
        vec2 delta = ink.w > 0.5 ? oil_detail(oil, st, lod) : oil_detail(grease, st, lod);
        float strength = detail * ink.z;
        worn = max(vec3(0.0), worn * (1.0 - delta.y * strength) + delta.x * strength * 0.57);
        orm.g = clamp(orm.g - delta.y * strength * 0.32, 0.0, 1.0);
    }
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

# Use Patina's placement data so the close-up and atlas share one set of marks.
const FLOOR_RECIPE := "res://Station/finish.json"

const MAX_STAMPS := 3
const FLOOR_MAPS := {"aggregate": "aggregate.png", "grease": "old-grease.png", "oil": "oil-drips.png"}

func bind_floor(wipe: ShaderMaterial, obj: MeshInstance3D, decals: Array, maps: Dictionary) -> void:
    for key in maps:
        wipe.set_shader_parameter(key, maps[key])
    var bounds := obj.get_aabb()
    var rects := PackedVector4Array()
    var inks := PackedVector4Array()
    for stamp in decals:
        if stamp.select.get("part") != str(obj.name) or stamp.get("image") not in ["oil-drips.png", "old-grease.png"]:
            continue
        if rects.size() == MAX_STAMPS:
            push_warning("Extra floor stamps use the baked atlas")
            break
        var x: float = bounds.position.x + bounds.size.x * stamp.center[0]
        var z: float = bounds.position.z + bounds.size.z * stamp.center[1]
        var angle := deg_to_rad(float(stamp.get("angle", 0)))
        rects.append(Vector4(x, z, 1.0 / stamp.size_m[0], 1.0 / stamp.size_m[1]))
        inks.append(Vector4(cos(angle), sin(angle), stamp.opacity, float(stamp.image == "oil-drips.png")))
    wipe.set_shader_parameter("stamp_count", rects.size())
    rects.resize(MAX_STAMPS)
    inks.resize(MAX_STAMPS)
    wipe.set_shader_parameter("stamp_rect", rects)
    wipe.set_shader_parameter("stamp_ink", inks)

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
    var floor_shader := Shader.new()
    var decals: Array = []
    var floor_maps := {}
    if FileAccess.file_exists(FLOOR_RECIPE):
        for key in FLOOR_MAPS:
            var source := load("res://Station/" + FLOOR_MAPS[key]) as Texture2D
            if not source:
                break
            # PNG imports default to no mipmaps. The shader needs a low-pass sample.
            var image := source.get_image()
            if not image.has_mipmaps():
                if image.is_compressed():
                    image.decompress()
                image.generate_mipmaps()
                source = ImageTexture.create_from_image(image)
            floor_maps[key] = source
    if floor_maps.size() == FLOOR_MAPS.size():
        decals = JSON.parse_string(FileAccess.get_file_as_string(FLOOR_RECIPE)).decals
        floor_shader.code = "#define FLOOR_DETAIL\n" + WIPE
    var glass := Shader.new()
    glass.code = "#define GLAZING\n" + WIPE
    for obj in $"../../Station".find_children("*", "MeshInstance3D", true, false):
        for i in obj.mesh.get_surface_count():
            var mat := obj.get_active_material(i) as StandardMaterial3D
            if not mat or mat.albedo_texture.get_size() != clean.base.get_size():
                push_error("Rebuild both Comet finishes with the same atlas settings")
                hide()
                return
            var slab := not decals.is_empty() and str(obj.name) in ["Concrete", "WorkshopFloor"]
            var key: Object = obj if slab else mat
            if not materials.has(key):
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
                if slab:
                    wipe.shader = floor_shader
                    bind_floor(wipe, obj, decals, floor_maps)
                var detail := rust != null and wipe.shader == opaque
                if detail:
                    wipe.set_shader_parameter("rust_mask", rust)
                    wipe.set_shader_parameter("grain", grain)
                materials[key] = [wipe if detail or slab else null, wipe, fresh]
            surfaces.append([obj, i, materials[key]])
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
