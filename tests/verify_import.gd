extends SceneTree

func _initialize():
    for asset in ["panel", "ship", "embedded"]:
        var path: String = "embedded.glb" if asset == "embedded" else asset + "/model.glb"
        var scene = load("res://" + path).instantiate()
        var materials := {}
        var emissive := 0
        for node in scene.find_children("*", "MeshInstance3D", true, false):
            for i in node.mesh.get_surface_count():
                var mat := node.get_active_material(i) as StandardMaterial3D
                assert(mat != null)
                if materials.has(mat):
                    continue
                materials[mat] = true
                assert(mat.texture_filter == BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS)
                assert(not mat.texture_repeat and mat.ao_enabled)
                assert(mat.ao_texture == mat.roughness_texture and mat.ao_texture == mat.metallic_texture)
                assert([mat.ao_texture_channel, mat.roughness_texture_channel, mat.metallic_texture_channel] == [0, 1, 2])
                assert(mat.roughness == 1 and mat.metallic == 1)
                assert(mat.normal_enabled == (asset != "ship"))
                if asset == "embedded":
                    assert(not mat.albedo_texture.resource_path.ends_with(".dds"))
                    continue
                var maps := {"baseColor": mat.albedo_texture, "orm": mat.ao_texture}
                if mat.normal_enabled:
                    maps["normal"] = mat.normal_texture
                    assert(mat.normal_scale == 1)
                if mat.emission_enabled:
                    emissive += 1
                    maps["emissive"] = mat.emission_texture
                    assert(mat.emission == Color.WHITE and mat.emission_energy_multiplier == 4)
                    assert(mat.emission_operator == BaseMaterial3D.EMISSION_OP_MULTIPLY)
                for key in maps:
                    var file := "res://%s/%s.dds" % [asset, key]
                    assert(maps[key].resource_path == file)
                    var image: Image = maps[key].get_image()
                    assert(image.get_mipmap_count() == 8)
                    assert(image.get_data() == FileAccess.get_file_as_bytes(file).slice(148))
        assert(not materials.is_empty())
        assert((emissive > 0) == (asset == "ship"))
        scene.free()
    print("Verified all Patina imports")
    quit()
