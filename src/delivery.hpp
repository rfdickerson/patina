#pragma once
#include "finish.hpp"
#include "skybox.hpp"
#include <optional>

namespace patina {
enum class Product {
    Scene,
    RecipeFile,
    Base,
    Orm,
    Normal,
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
    std::optional<Skybox> skybox;
    MeshSet mesh;
    bool rawMask = false;
    bool render = false;
    bool requiresMaps = false;

    void add(const Path &path, bool previewOnly = false);
    void publish(const Source &source, const Json &recipe, const ArtworkFiles &art, const Maps &maps,
                 const Json &args, const Json &selector, Result &result, const Maps *before) const;
};
} // namespace patina
