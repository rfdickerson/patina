#include "single_texture.hpp"
#include "delivery.hpp"
#include "dds.hpp"
#include "decals.hpp"
#include "godot.hpp"
#include "outputs.hpp"

#include <memory>
#include <span>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace patina {
namespace {
using std::invalid_argument;
using enum Product;
std::optional<Texture> ddsTexture(Product kind) {
    switch (kind) {
    case DdsBase:
        return Texture::Base;
    case DdsOrm:
        return Texture::Orm;
    case DdsNormal:
        return Texture::Normal;
    case DdsEmissive:
        return Texture::Emissive;
    default:
        return {};
    }
}
std::string utf8(const Path &path) {
    auto s = path.generic_u8string();
    return {s.begin(), s.end()};
}
Bytes encode(const Image &image) {
    Bytes bytes;
    auto write = [](void *context, void *data, int count) {
        auto first = static_cast<uint8_t *>(data);
        static_cast<Bytes *>(context)->insert(static_cast<Bytes *>(context)->end(), first,
                                              first + count);
    };
    if (!stbi_write_png_to_func(write, &bytes, image.width, image.height, 3, image.rgb.data(),
                                image.width * 3))
        throw std::runtime_error("PNG encoding failed");
    return bytes;
}

// stb's PNG writer accepts 8-bit channels only. Reuse its compressor and CRC
// for a single unsigned 16-bit grayscale channel, with no color transform.
Bytes encodeDisplacement(const Maps &maps) {
    if (maps.displacement.empty())
        throw invalid_argument("A .displacement.png export requires high_source");
    const auto &image = maps.normal;
    Bytes rows;
    rows.reserve(2 * maps.displacement.size() + image.height);
    for (int y = 0; y < image.height; ++y) {
        rows.push_back(0); // Unfiltered scanline, big-endian samples.
        for (int x = 0; x < image.width; ++x) {
            auto code = maps.displacement[y * image.width + x];
            rows.push_back(uint8_t(code >> 8));
            rows.push_back(uint8_t(code));
        }
    }
    int length = 0;
    auto release = [](uint8_t *p) { STBIW_FREE(p); };
    std::unique_ptr<uint8_t, decltype(release)> compressed(
        stbi_zlib_compress(rows.data(), int(rows.size()), &length, stbi_write_png_compression_level));
    if (!compressed)
        throw std::runtime_error("Displacement PNG compression failed");

    Bytes png{137, 80, 78, 71, 13, 10, 26, 10};
    auto put32 = [](Bytes &bytes, uint32_t n) {
        for (int shift : {24, 16, 8, 0})
            bytes.push_back(uint8_t(n >> shift));
    };
    auto chunk = [&](std::string_view name, std::span<const uint8_t> data) {
        put32(png, uint32_t(data.size()));
        auto start = png.size();
        png.insert(png.end(), name.begin(), name.end());
        png.insert(png.end(), data.begin(), data.end());
        put32(png, stbiw__crc32(png.data() + start, int(png.size() - start)));
    };
    Bytes header;
    put32(header, image.width);
    put32(header, image.height);
    header.insert(header.end(), {16, 0, 0, 0, 0});
    chunk("IHDR", header);
    chunk("IDAT", {compressed.get(), size_t(length)});
    chunk("IEND", {});
    return png;
}

void portable(Outputs &outputs, const Path &target, const Json &recipe, const ArtworkFiles &art,
              Json &report, bool package) {
    const auto prefix = package ? std::string{} : utf8(target.stem()) + ".";
    std::map<std::string, std::string> paths;
    for (const auto &[key, image] : art) {
        auto name = prefix + "art-" + std::to_string(paths.size() + 1) + ".png";
        paths[key] = name;
        const auto file = target.parent_path() / std::u8string(name.begin(), name.end());
        outputs.add(file, image->original);
        if (package)
            report["files"].push_back(name);
        else
            report["sidecars"].push_back(name);
    }
    auto doc = recipe;
    if (doc.contains("decals"))
        for (auto &d : doc.at("decals"))
            if (d.contains("image"))
                d["image"] = paths.at(d.at("image").get<std::string>());
    outputs.addJson(target, doc);
}
} // namespace

static size_t meshSuffix(const Path &path) {
    auto file = asciiLower(path.filename().u8string());
    for (size_t i = 0; i < MeshCount; ++i) {
        std::string suffix = "." + std::string(meshNames[i]) + ".png";
        if (file.ends_with(std::u8string(suffix.begin(), suffix.end())))
            return i;
    }
    return MeshCount;
}

void Delivery::add(const Path &path, bool previewOnly) {
    auto filename = asciiLower(path.filename().u8string());
    Product kind;
    if (filename.ends_with(u8".png")) {
        if (previewOnly)
            kind = Render;
        else if (filename.ends_with(u8".mask.png")) {
            kind = RawMask;
            rawMask = true;
        } else if (auto i = meshSuffix(path); i < MeshCount) {
            kind = Mesh;
            mesh.set(i);
        } else if (filename.ends_with(u8".base.png"))
            kind = Base;
        else if (filename.ends_with(u8".orm.png"))
            kind = Orm;
        else if (filename.ends_with(u8".normal.png"))
            kind = Normal;
        else if (filename.ends_with(u8".displacement.png"))
            kind = Displacement;
        else
            kind = Render;
    } else if (previewOnly)
        throw invalid_argument("Preview expects a .png path");
    else if (filename.ends_with(u8".glb"))
        kind = Scene;
    else if (filename.ends_with(u8".json"))
        kind = RecipeFile;
    else if (filename.ends_with(u8".dds")) {
        filename = u8"." + filename;
        if (filename.ends_with(u8".base.dds") || filename.ends_with(u8".basecolor.dds"))
            kind = DdsBase;
        else if (filename.ends_with(u8".orm.dds"))
            kind = DdsOrm;
        else if (filename.ends_with(u8".normal.dds"))
            kind = DdsNormal;
        else if (filename.ends_with(u8".emissive.dds"))
            kind = DdsEmissive;
        else
            throw invalid_argument("Use .base.dds, .orm.dds, .normal.dds or .emissive.dds");
    } else
        throw invalid_argument("Expected .glb, .json, .dds or .png output");
    if (std::filesystem::exists(path))
        throw invalid_argument("Output exists. Choose a new path");
    files.emplace_back(path, kind);
    render |= kind == Render;
    requiresMaps |= kind != RecipeFile;
}

void Delivery::configureGodot(const Model &model, const UvSettings &uv, const Json &args, Json &report) {
    godot.enabled = args.value("godot", false);
    if (!godot.enabled) {
        if (args.contains("lightmap_uv"))
            throw invalid_argument("lightmap_uv requires godot=true");
        return;
    }
    godot.lightmapUv = args.value("lightmap_uv", 1);
    const bool preserve = uv.mode == "preserve";
    if (preserve && godot.lightmapUv != 1)
        throw invalid_argument(
            "Godot preserve mode keeps UV numbering. Use lightmap_uv=1 or smart UVs.");
    const auto lightmap = "TEXCOORD_" + std::to_string(godot.lightmapUv);
    // Mixed meshes may expose different UV sets. Aggregate identical mappings for large scenes.
    std::map<Json, size_t> layouts;
    size_t missing = 0;
    for (const auto &part : model.parts) {
        const auto &attrs =
            model.doc.at("meshes").at(part.mesh).at("primitives").at(part.primitive).at("attributes");
        if (!attrs.contains(lightmap)) {
            if (args.contains("lightmap_uv"))
                throw invalid_argument("Godot lightmap_uv requires " + lightmap + " on " + part.path);
            ++missing;
        }
        Json mapping = Json::object();
        for (const auto &[key, id] : attrs.items()) {
            if (!key.starts_with("TEXCOORD_"))
                continue;
            mapping[key] = preserve ? key : godot.outputUv(key, attrs);
        }
        ++layouts[mapping];
    }
    auto &profile = report["godot"];
    profile = {{"minFilter", godot.minFilter()},
               {"wrap", "CLAMP_TO_EDGE"},
               {"lightmapSource", lightmap},
               {"missingLightmapParts", missing},
               {"atlas", "TEXCOORD_0"}};
    for (const auto &[mapping, parts] : layouts)
        profile["uvLayouts"].push_back({{"parts", parts}, {"sourceToOutput", mapping}});
    if (missing)
        profile["lightmapHint"] = "Check UV2 or generate lightmap UVs during Godot import.";
}

void Delivery::stage(Outputs &outputs, const Source &source, const Json &recipe, const ArtworkFiles &art,
                     const Maps &maps, const Json &args, const Json &selector, Result &result,
                     const Maps *before) const {
    const auto &model = source.model;
    auto &report = result.report;
    const bool bundled = !package.empty();
    const bool normals = report.at("normalMap").get<bool>();
    const bool compareDds = args.value("compare", "") == "dds";
    const int mip = args.value("mip", compareDds ? 0 : -1);
    std::set<Texture> requested;
    if (bundled && args.value("dds", false)) {
        requested.insert({Texture::Base, Texture::Orm});
        if (normals)
            requested.insert(Texture::Normal);
        if (hasEmission(model))
            requested.insert(Texture::Emissive);
    }
    for (const auto &[path, kind] : files)
        if (auto texture = ddsTexture(kind))
            requested.insert(*texture);
    DdsResult dds;
    if (!requested.empty() || mip >= 0) {
        dds = makeDds(model, maps, std::move(requested), mip, compareDds);
        report["dds"] = std::move(dds.report);
        if (compareDds)
            before = &dds.reference;
    }
    if (render) {
        auto size = args.value("size", 1024);
        std::string view = args.value("view", bundled ? "quad" : "iso");
        std::string channel = args.contains("mask_view") ? "mask" : args.value("channel", "shaded");
        Model subset;
        if (!selector.empty()) {
            subset = isolate(model, selector);
            report["visibleParts"] = subset.parts.size();
        }
        auto zoom = args.value("zoom", 1.f);
        auto center = args.value("focus", std::array<float, 2>{.5f, .5f});
        auto renderView = [&](const Maps &textures) {
            if (before && !compareDds &&
                ((channel == "normal" && textures.normal.rgb.empty()) ||
                 (channel == "displacement" && textures.displacement.empty()))) {
                // Compare a flat baseline against newly added relief.
                Maps flat;
                flat.normal = Image(1, 1);
                flat.normal.rgb = {128, 128, 255};
                flat.displacement = {displacementZero};
                return preview(selector.empty() ? model : subset, flat, size, view, channel, zoom,
                               {center[0], center[1]});
            }
            return preview(selector.empty() ? model : subset, textures, size, view, channel, zoom,
                           {center[0], center[1]}, skybox ? &*skybox : nullptr);
        };
        auto image = renderView(mip >= 0 ? dds.decoded : maps);
        if (before) {
            auto left = renderView(*before);
            Image pair(2 * size, size);
            for (int row = 0; row < size; ++row) {
                std::copy_n(left.at(0, row), 3 * size, pair.at(0, row));
                std::copy_n(image.at(0, row), 3 * size, pair.at(size, row));
            }
            image = std::move(pair);
            report["compare"] = args.at("compare");
        }
        result.png = encode(image);
        report["zoom"] = zoom;
        report["focus"] = center;
        report.update({{"size", size}, {"channel", channel}, {"view", view}});
    }
    // Share one encode per requested map across all destinations in this call.
    Bytes base, orm, normal, displacement, scene;
    auto stage = [&](const Path &path, Product kind) {
        if (auto texture = ddsTexture(kind))
            return outputs.add(path, dds.files.at(*texture));
        if (kind == RawMask)
            return outputs.add(path, encode(maps.mask));
        if (kind == Mesh)
            return outputs.add(path, encode(maps.mesh.at(meshSuffix(path))));
        if (kind == RecipeFile)
            return portable(outputs, path, recipe, art, report, bundled);
        if (kind == Render)
            return outputs.add(path, result.png);
        if (kind == Displacement) {
            if (displacement.empty())
                displacement = encodeDisplacement(maps);
            return outputs.add(path, displacement);
        }
        if (kind == Normal && !normals)
            throw invalid_argument(
                "No normal map. Set bump_m, hammer_m, panel_m or decal height_m before exporting .normal.png");
        if (kind == Scene && args.value("single_texture", false)) {
            Model copy = model;
            auto atlas =
                singleTexture(copy, maps, decals.get(), args.value("floor_detail", Json::array()),
                              report["singleTexture"]);
            return outputs.add(path, writeGlb(copy, encode(atlas), {}, {}, godot));
        }
        if ((kind == Base || kind == Scene) && base.empty())
            base = encode(maps.base);
        if ((kind == Orm || kind == Scene) && orm.empty())
            orm = encode(maps.orm);
        if ((kind == Normal || kind == Scene) && normals && normal.empty())
            normal = encode(maps.normal);
        if (kind == Scene && scene.empty())
            scene = writeGlb(model, base, orm, normal, godot);
        outputs.add(path, kind == Scene ? scene : kind == Base ? base : kind == Orm ? orm : normal);
    };
    if (bundled) {
        report["files"] = {"model.glb",   "baseColor.png", "orm.png",
                           "preview.png", "recipe.json",   "manifest.json"};
        stage(package / "baseColor.png", Base);
        stage(package / "orm.png", Orm);
        stage(package / "model.glb", Scene);
        stage(package / "preview.png", Render);
        if (normals) {
            stage(package / "normal.png", Normal);
            report["files"].push_back("normal.png");
        }
        if (!maps.displacement.empty()) {
            stage(package / "displacement.png", Displacement);
            report["files"].push_back("displacement.png");
        }
        if (recipe.value("mesh_maps", false))
            for (size_t i = 0; i < MeshCount; ++i) {
                auto name = std::string(meshNames[i]) + ".png";
                outputs.add(package / name, encode(maps.mesh[i]));
                report["files"].push_back(name);
            }
        stage(package / "recipe.json", RecipeFile);
        for (auto &[kind, bytes] : dds.files) {
            auto file = std::string(textureName(kind)) + ".dds";
            report["files"].push_back(file);
            outputs.add(package / file, std::move(bytes));
        }
        if (godot.enabled && args.value("dds", false)) {
            auto script = godotImportScript(report.at("dds").value("emissionScale", 0.f));
            outputs.add(package / "patina_import.gd", Bytes(script.begin(), script.end()));
            report["files"].push_back("patina_import.gd");
            report["godot"]["importScript"] = "patina_import.gd";
        }
        Json manifest = report;
        manifest["sourceWarnings"] = source.warnings;
        manifest["version"] = PATINA_VERSION;
        outputs.addJson(package / "manifest.json", manifest);
    }
    for (const auto &[path, kind] : files)
        stage(path, kind);
    if (bundled || !args.value("inline", true))
        result.png.clear();
}
} // namespace patina
