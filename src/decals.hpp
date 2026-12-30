#pragma once
#include "finish.hpp"
#include "stencil.hpp"

namespace patina {
struct Artwork {
    struct Level {
        int w, h;
        Bytes rgba;
    };
    Bytes original;
    std::vector<Level> levels;
    float coverage{};
};
struct Projector {
    Vec3 u, v, axis;
    float u0{}, v0{}, width{}, height{}, front{};
};
struct DepthGrid {
    int width{}, height{};
    std::vector<float> z;
};
struct Stamp {
    Stencil pattern;
    Projector box;
    Vec2 center, size;
    float cosine{}, sine{}, opacity{}, wear{}, depth{}, facing{}, height{}, roughness{}, metallic{};
    Vec3 color;
    size_t entry{};
    bool mirrored{}, cylinder{}, flipText{};
    Vec3 reflection{1, 1, 1}, origin{};
    float radius{};
    std::shared_ptr<const Artwork> art;
    std::shared_ptr<const DepthGrid> front;
};
struct DecalSet {
    uint32_t seed{};
    std::vector<Stamp> stamps;
    std::vector<uint64_t> masks;
    Json matches = Json::array();
};
using HitCounts = std::array<uint32_t, 64>;
Json decalSchema();
std::shared_ptr<const Artwork> readArtwork(const Path &file);
std::shared_ptr<DecalSet> compileDecals(const Model &, const Json &, const ArtworkFiles &,
                                        bool &normals, uint32_t seed);
float inkRetention(Vec3 p, float wear, float edge, uint32_t seed);
Json imagegen(const Model &, const Json &, const ArtworkFiles &);
Vec3 grainDetail(const Artwork &art, Vec2 uv, Vec2 tile, float pitch);
float project(const DecalSet &, int id, Vec3 p, Vec3 n, float metresPerPixel, uint8_t *base,
              uint8_t *orm, HitCounts &, uint8_t &coverage);
} // namespace patina
