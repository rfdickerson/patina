#pragma once
#include "patina.hpp"

namespace patina {
// DDS emission already includes each material's color and strength. Embed the
// atlas scale so a Godot project doesn't need the bake manifest at runtime.
inline std::string godotImportScript(float emissionScale) {
    return R"gd(@tool
extends EditorScenePostImport

# Assign this script to the GLB's Import Script, then reimport the scene.
const EMISSION_SCALE: float = )gd" +
           Json(emissionScale).dump() + R"gd(

func _post_import(scene: Node) -> Object:
    var meshes := scene.find_children("*", "MeshInstance3D", true, false)
    if scene is MeshInstance3D:
        meshes.append(scene)
    var materials := {}
    var needs_normal := false
    var needs_emission := false
    for node in meshes:
        var part := node as MeshInstance3D
        if not part.mesh:
            continue
        for i in part.mesh.get_surface_count():
            var mat := part.get_active_material(i) as StandardMaterial3D
            if not mat or not mat.is_built_in():
                push_error("Patina needs built-in StandardMaterial3D surfaces on " + str(part.name))
                return scene
            materials[mat] = true
            needs_normal = needs_normal or mat.normal_enabled
            needs_emission = needs_emission or mat.emission_enabled
    if materials.is_empty():
        push_error("Patina found no mesh materials in " + get_source_file())
        return scene

    # Validate the whole set before replacing any of the GLB's textures.
    var names := ["baseColor", "orm"]
    if needs_normal:
        names.append("normal")
    if needs_emission:
        names.append("emissive")
    var maps := {}
    for key in names:
        var path := get_source_file().get_base_dir().path_join(key + ".dds")
        var tex: Texture2D
        if FileAccess.file_exists(path):
            tex = ResourceLoader.load(path, "Texture2D", ResourceLoader.CACHE_MODE_REPLACE) as Texture2D
        if not tex or (maps.has("baseColor") and tex.get_size() != maps.baseColor.get_size()):
            push_error("Patina kept GLB materials. Check DDS file and atlas dimensions at " + path)
            return scene
        maps[key] = tex

    # Keep the imported alpha mode, color factors and vertex tint.
    for mat in materials:
        mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
        mat.texture_repeat = false
        mat.albedo_texture = maps.baseColor
        mat.ao_enabled = true
        mat.ao_texture = maps.orm
        mat.ao_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_RED
        mat.roughness_texture = maps.orm
        mat.roughness_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_GREEN
        mat.metallic_texture = maps.orm
        mat.metallic_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_BLUE
        if mat.normal_enabled:
            mat.normal_texture = maps.normal
        if mat.emission_enabled:
            mat.emission_texture = maps.emissive
            mat.emission_operator = BaseMaterial3D.EMISSION_OP_MULTIPLY
            mat.emission = Color.WHITE
            mat.emission_energy_multiplier = EMISSION_SCALE
    return scene
)gd";
}
} // namespace patina
