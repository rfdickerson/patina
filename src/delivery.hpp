#pragma once
#include "finish.hpp"
#include "skybox.hpp"
#include <optional>

namespace patina {
class Outputs;
enum class Product {
    Scene,
    RecipeFile,
    Base,
    Orm,
    Normal,
    Displacement,
    Render,
    Mesh,
    RawMask,
    DdsBase,
    DdsOrm,
    DdsNormal,
    DdsEmissive
};
struct Delivery {
    std::vector<std::pair<Path, Product>> files;
    Path package;
    GodotSettings godot;
    std::shared_ptr<const DecalSet> decals;
    std::optional<Skybox> skybox;
    MeshSet mesh;
    bool rawMask = false;
    bool render = false;
    bool requiresMaps = false;

    void add(const Path &path, bool previewOnly = false);
    void configureGodot(const Model &model, const UvSettings &uv, const Json &args, Json &report);
    void stage(Outputs &outputs, const Source &source, const Json &recipe, const ArtworkFiles &art,
               const Maps &maps, const Json &args, const Json &selector, Result &result,
               const Maps *before) const;
};
} // namespace patina
