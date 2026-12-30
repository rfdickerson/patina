#include "dds.hpp"
#include "color.hpp"
#include "uv_raster.hpp"
#include <bit>

namespace patina {
namespace {
using enum Texture;
struct Channel {
    Texture kind;
    Image Maps::*image;
};
constexpr Channel channels[] = {
    {Base, &Maps::base}, {Orm, &Maps::orm}, {Normal, &Maps::normal}, {Emissive, &Maps::emissive}};

struct Level {
    int size;
    Maps maps;
    std::vector<int> owner;
    // Fraction of the footprint occupied by the winning island. Full at level zero.
    std::vector<float> coverage;
    int mixed = 0;
};

std::array<uint8_t, 3> encode(Texture kind, Vec3 v) {
    if (kind == Normal) {
        v = length(v) > 1.e-6f ? normalize(v) : Vec3{0, 0, 1};
        return {byte(v.x * .5f + .5f), byte(v.y * .5f + .5f), byte(v.z * .5f + .5f)};
    }
    if (kind == Orm)
        return {byte(v.x), byte(std::sqrt(v.y)), byte(v.z)};
    return {srgb(v.x), srgb(v.y), srgb(v.z)};
}
Vec3 read(Texture kind, const uint8_t *p) {
    if (kind == Normal)
        return normalize({p[0] / 127.5f - 1, p[1] / 127.5f - 1, p[2] / 127.5f - 1});
    if (kind == Orm) {
        float r = p[1] / 255.f;
        return {p[0] / 255.f, r * r, p[2] / 255.f};
    }
    return readSrgb(p);
}

Level top(const Model &model, const Maps &maps, const std::set<Texture> &needed) {
    const int n = maps.base.width;
    Level level{n, {}, raster(model, n), {}};
    auto &out = level.maps;
    for (auto [kind, field] : channels)
        if (needed.contains(kind) && kind != Emissive)
            out.*field = maps.*field;
    std::vector<std::array<uint8_t, 3>> lights;
    if (needed.contains(Emissive)) {
        out.emissive = Image(n, n);
        for (const auto &part : model.parts) {
            auto e = model.materials[part.material].emissive;
            out.emissionScale = std::max({out.emissionScale, e.x, e.y, e.z});
        }
        for (const auto &part : model.parts)
            lights.push_back(
                encode(Emissive, model.materials[part.material].emissive / out.emissionScale));
    }
    for (size_t i = 0; i < level.owner.size(); ++i) {
        auto &index = level.owner[i];
        if (index < 0)
            continue;
        const auto &t = model.triangles[index];
        if (!lights.empty())
            std::copy_n(lights[t.part].data(), 3, out.emissive.rgb.data() + 3 * i);
        index = t.uvIsland;
    }
    return level;
}

// Use integer coordinates in units of 1/dstSize source pixels for exact overlap
// at odd sizes. A reduction by floor(n/2) spans at most three samples per axis.
Level reduce(const Level &src) {
    const int n = src.size, d = n / 2;
    Level dst{d, {}, std::vector<int>(d * d, -1), std::vector<float>(d * d)};
    dst.maps.emissionScale = src.maps.emissionScale;
    for (auto [kind, field] : channels)
        if (!(src.maps.*field).rgb.empty())
            dst.maps.*field = Image(d, d);
    for (int y = 0; y < d; ++y)
        for (int x = 0; x < d; ++x) {
            struct Tap {
                int index;
                float weight;
            };
            struct Island {
                int id;
                float weight;
            };
            Tap taps[9];
            Island islands[9];
            int count = 0, groups = 0;
            auto overlap = [&](int i, int s) {
                return std::min((i + 1) * n, (s + 1) * d) - std::max(i * n, s * d);
            };
            for (int sy = y * n / d; sy * d < (y + 1) * n; ++sy)
                for (int sx = x * n / d; sx * d < (x + 1) * n; ++sx) {
                    int i = sy * n + sx, id = src.owner[i];
                    if (id < 0)
                        continue; // Gutters protect BC blocks, never contribute area.
                    float w = float(overlap(x, sx) * overlap(y, sy));
                    if (!src.coverage.empty())
                        w *= src.coverage[i];
                    taps[count++] = {i, w};
                    int k = 0;
                    while (k < groups && islands[k].id != id)
                        ++k;
                    if (k == groups)
                        islands[groups++] = {id, 0};
                    islands[k].weight += w;
                }
            if (!count)
                continue;
            dst.mixed += groups > 1;
            auto best = islands[0];
            for (int k = 1; k < groups; ++k)
                if (islands[k].weight > best.weight)
                    best = islands[k];
            dst.owner[y * d + x] = best.id;
            dst.coverage[y * d + x] = best.weight / float(n * n);
            for (auto [kind, field] : channels) {
                const auto &pixels = (src.maps.*field).rgb;
                if (pixels.empty())
                    continue;
                Vec3 sum{};
                for (int k = 0; k < count; ++k) {
                    auto [i, w] = taps[k];
                    if (src.owner[i] == best.id)
                        sum += read(kind, pixels.data() + 3 * i) * w;
                }
                auto value = encode(kind, sum / best.weight);
                std::copy_n(value.data(), 3, (dst.maps.*field).at(x, y));
            }
        }
    return dst;
}
} // namespace

bool hasEmission(const Model &model) {
    return std::ranges::any_of(
        model.parts, [&](const Part &p) { return length(model.materials[p.material].emissive) > 0; });
}

DdsResult makeDds(const Model &model, const Maps &maps, std::set<Texture> exports, int mip,
                  bool compare) {
    DdsResult result;
    int size = maps.base.width, count = std::bit_width(unsigned(size));
    if (mip >= count)
        throw std::invalid_argument("DDS mip out of range for this resolution");
    auto needed = exports;
    if (mip >= 0) {
        needed.insert({Base, Orm});
        if (!maps.normal.rgb.empty())
            needed.insert(Normal);
        if (hasEmission(model))
            needed.insert(Emissive);
    }
    if (needed.contains(Normal) && maps.normal.rgb.empty())
        throw std::invalid_argument(
            "No normal map for .normal.dds. Add bump_m, hammer_m, panel_m or decal height_m.");
    if (needed.contains(Emissive) && !hasEmission(model))
        throw std::invalid_argument("No emissive materials for .emissive.dds");
    auto current = top(model, maps, needed);
    auto &report = result.report;
    report["mipCount"] = count;
    if (mip >= 0)
        report["previewMip"] = mip;
    if (needed.contains(Emissive))
        report["emissionScale"] = current.maps.emissionScale;
    for (auto kind : needed) {
        report["textures"][textureName(kind)]["format"] = formatName(kind);
        if (exports.contains(kind))
            result.files[kind] = ddsHeader(kind, size);
    }
    size_t offset = ddsHeaderBytes;
    for (int level = 0;; ++level) {
        const int n = current.size;
        bool preview = level == mip;
        report["levels"].push_back({{"size", n},
                                    {"offset", offset},
                                    {"bytes", blockBytes(n)},
                                    {"mixedIslandTexels", current.mixed}});
        offset += blockBytes(n);
        if (preview || !exports.empty()) {
            // A three-texel border covers every block touching the island.
            dilate(current.maps, current.owner, n, std::min(3, n - 1));
            for (auto [kind, field] : channels) {
                if (!needed.contains(kind) || (!preview && !exports.contains(kind)))
                    continue;
                Bytes scratch;
                auto &bytes = exports.contains(kind) ? result.files.at(kind) : scratch;
                compressLevel(current.maps.*field, kind, bytes,
                              preview ? &(result.decoded.*field) : nullptr);
            }
            if (preview) {
                result.decoded.emissionScale = current.maps.emissionScale;
                if (compare)
                    result.reference = current.maps;
            }
        }
        if (n == 1 || (exports.empty() && preview))
            break;
        current = reduce(current);
    }
    for (auto &[kind, bytes] : result.files)
        report["textures"][textureName(kind)]["bytes"] = bytes.size();
    return result;
}
} // namespace patina
