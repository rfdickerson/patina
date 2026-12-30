#include "finish.hpp"
#include "occlusion.hpp"
#include "decals.hpp"
#include "relief.hpp"
#include "uv_raster.hpp"
#include "color.hpp"
#include <thread>

namespace patina {
namespace {
uint32_t hash32(uint32_t v) {
    v = (v ^ (v >> 16)) * 0x7feb352du;
    v = (v ^ (v >> 15)) * 0x846ca68bu;
    return v ^ (v >> 16);
}
float fade(float t) {
    return t * t * (3 - 2 * t);
}
float ramp(float a, float b, float t) {
    return fade(sat((t - a) / (b - a)));
}

// Value noise sampled in model space, independent of chart layout and triangle IDs.
float noise(Vec3 p, uint32_t seed) {
    auto index = [](float &x) {
        float i = std::floor(x);
        x = fade(x - i);
        return static_cast<uint32_t>(static_cast<int64_t>(i));
    };
    constexpr uint32_t X = 0x8da6b343u, Y = 0xd8163841u, Z = 0xcb1ab31fu;
    uint32_t h = seed + index(p.x) * X + index(p.y) * Y + index(p.z) * Z;
    auto row = [&](uint32_t k) {
        return ((1 - p.x) * float(hash32(k) >> 8) + p.x * float(hash32(k + X) >> 8)) *
               (1.f / 16777216.f);
    };
    auto plane = [&](uint32_t k) { return (1 - p.y) * row(k) + p.y * row(k + Y); };
    return (1 - p.z) * plane(h) + p.z * plane(h + Z);
}

// Gather nearby sharp edges once per face. A triangulation diagonal must not cut
// off the wear mask on the opposite half of a rectangular panel.
struct Edge {
    Vec3 p, delta;
    float invLen2, turn;
};
struct Region {
    Vec3 lo{INFINITY, INFINITY, INFINITY}, hi = -lo;
    void add(Vec3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    bool misses(Vec3 a, Vec3 b) const {
        return (a.x < lo.x && b.x < lo.x) || (a.x > hi.x && b.x > hi.x) || (a.y < lo.y && b.y < lo.y) ||
               (a.y > hi.y && b.y > hi.y) || (a.z < lo.z && b.z < lo.z) || (a.z > hi.z && b.z > hi.z);
    }
};
struct Features {
    Region bounds;
    std::vector<Edge> edges;
};
std::vector<Features> features(const Model &m, const Recipe &recipe) {
    std::vector<Features> perFace(m.triangles.size());
    for (const auto &part : m.parts) {
        Region box;
        std::vector<Edge> edges;
        for (size_t j = part.first; j < part.first + part.count; ++j) {
            const auto &t = m.triangles[j];
            for (int k = 0; k < 3; ++k) {
                Vec3 p = t.p[(k + 1) % 3], d = t.p[(k + 2) % 3] - p;
                box.add(p);
                if (std::abs(t.edge[k]) > .08f)
                    edges.push_back({p, d, 1.f / dot(d, d), t.edge[k]});
            }
        }
        for (size_t j = part.first; j < part.first + part.count; ++j) {
            auto &out = perFace[j];
            out.bounds = box;
            const Finish &f = recipe.finishes[j];
            if (!recipe.graphEdges && !recipe.mesh[Curvature] && !recipe.mesh[Cavity] && !f.wear &&
                !f.grime && !f.dirt && !f.oxide && !f.grease && !f.mud && !f.rust && !f.tarnish && !f.verdigris &&
                !f.leather && !f.salt && (recipe.steps.empty() || recipe.steps[j].empty()))
                continue;
            Region near;
            for (auto p : m.triangles[j].p)
                near.add(p);
            Vec3 width = Vec3{1, 1, 1} * (f.width * 2.5f);
            near.lo = near.lo - width;
            near.hi += width;
            auto push = [&](const Edge &e) {
                if (!near.misses(e.p, e.p + e.delta))
                    out.edges.push_back(e);
            };
            if (edges.size() <= 4096) {
                for (const auto &e : edges)
                    push(e);
            } else {
                // Bound neighborhood work for dense imported meshes.
                const auto &t = m.triangles[j];
                for (int k = 0; k < 3; ++k) {
                    auto a = t.p[(k + 1) % 3], d = t.p[(k + 2) % 3] - a;
                    if (t.edge[k])
                        push({a, d, 1.f / dot(d, d), t.edge[k]});
                }
            }
        }
    }
    return perFace;
}

Vec2 edgeStrength(const Features &region, Vec3 p, float width) {
    float convex = 0, cavity = 0;
    for (const Edge &e : region.edges) {
        Vec3 d = p - e.p;
        float dist = length(d - e.delta * sat(dot(d, e.delta) * e.invLen2)) / width;
        if (e.turn > 0)
            convex = std::max(convex, e.turn * sat(1 - dist));
        else
            cavity = std::max(cavity, -e.turn * sat(1 - dist * .4f));
    }
    return {convex, cavity};
}

Vec3 unitPosition(const Region &box, Vec3 p) {
    auto axis = [](float v, float lo, float hi) { return hi > lo ? sat((v - lo) / (hi - lo)) : .5f; };
    return {axis(p.x, box.lo.x, box.hi.x), axis(p.y, box.lo.y, box.hi.y), axis(p.z, box.lo.z, box.hi.z)};
}

// Odd multiplication permutes 24-bit codes. Reserve black for unused atlas space.
std::array<uint8_t, 3> materialColor(int index) {
    uint32_t c = (uint32_t(index) + 1) * 0x9e3779u;
    return {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
}

void writeMeshPixel(Maps &maps, const MeshSet &requested, int x, int y, Vec2 edges, Vec3 normal,
                    Vec3 position, int material) {
    auto scalar = [&](MeshChannel channel, float value) {
        std::fill_n(maps.mesh[channel].at(x, y), 3, byte(value));
    };
    auto vector = [&](MeshChannel channel, Vec3 v) {
        auto rgb = maps.mesh[channel].at(x, y);
        rgb[0] = byte(v.x);
        rgb[1] = byte(v.y);
        rgb[2] = byte(v.z);
    };
    if (requested[Curvature])
        scalar(Curvature, .5f + .5f * (edges.x - edges.y));
    if (requested[Cavity])
        scalar(Cavity, edges.y);
    if (requested[Position])
        vector(Position, position);
    if (requested[WorldNormal])
        vector(WorldNormal, normal * .5f + Vec3{.5f, .5f, .5f});
    if (requested[MaterialId]) {
        auto rgb = materialColor(material);
        std::copy(rgb.begin(), rgb.end(), maps.mesh[MaterialId].at(x, y));
    }
}

struct Coverage {
    HitCounts decals{};
    std::array<uint32_t, maxMasks> nodes{};
    std::array<uint32_t, 128> layers{};
    std::array<std::vector<uint32_t>, maxMasks> proximity;
};
void maskPaint(const Recipe &recipe, int id, Finish &f, Vec3 p, Vec3 n, Vec2 edges, float visibility,
               Vec3 position, int material, size_t part, uint8_t *review, Coverage &counts,
               uint8_t *output, uint8_t *single) {
    std::array<float, maxMasks> values;
    auto evaluate = [&](const Mask &m, size_t node) {
        float t = 0;
        switch (m.kind) {
        case MaskKind::Selection:
            t = recipe.selected[id][node] ? 1.f : 0.f;
            break;
        case MaskKind::Noise:
            t = noise(p / m.scale, m.seed);
            break;
        case MaskKind::Multiply:
            t = values[m.a] * values[m.b];
            break;
        case MaskKind::Add:
            t = values[m.a] + values[m.b];
            break;
        case MaskKind::Subtract:
            t = values[m.a] - values[m.b];
            break;
        case MaskKind::Min:
            t = std::min(values[m.a], values[m.b]);
            break;
        case MaskKind::Max:
            t = std::max(values[m.a], values[m.b]);
            break;
        case MaskKind::Mix:
            t = std::lerp(values[m.a], values[m.b], m.weight);
            break;
        case MaskKind::Reference:
            t = values[m.a];
            break;
        case MaskKind::Cavity:
            t = edges.y;
            break;
        case MaskKind::MaterialId:
            t = material == m.material ? 1.f : 0.f;
            break;
        case MaskKind::Position:
            t = dot(position, m.axis);
            break;
        case MaskKind::Height:
            t = dot(p, m.axis);
            break;
        case MaskKind::Facing:
            t = dot(n, m.axis);
            break;
        case MaskKind::Curvature:
            t = edges.x - edges.y;
            break;
        case MaskKind::Proximity:
            // Limit the node itself, even for inverted distances and downstream masks.
            if (m.scoped && !recipe.selected[id][node])
                return 0.f;
            t = m.near->distance(p, std::max(m.low, m.high));
            break;
        case MaskKind::Exposure:
            t = visibility;
            break;
        }
        float v = m.threshold ? float(t >= m.low) : m.remap ? ramp(m.low, m.high, t) : sat(t);
        return m.invert ? 1.f - v : v;
    };
    for (size_t i = 0; i < recipe.graph.size(); ++i) {
        values[i] = evaluate(recipe.graph[i], i);
        if (values[i] > 0) {
            ++counts.nodes[i];
            if (part < counts.proximity[i].size())
                ++counts.proximity[i][part];
        }
        if (output)
            output[i] = byte(values[i]);
    }
    if (single)
        std::fill_n(single, 3, byte(values[recipe.maskView]));
    if (recipe.steps.empty())
        return;
    for (auto step : recipe.steps[id]) {
        if (!step.fields)
            continue;
        const Mask &m = recipe.masks[step.layer];
        float a = m.opacity * evaluate(m, 0);
        if (a > 0) {
            blendFinish(f, m.target, step.fields, a);
            ++counts.layers[step.layer];
            review[0] = std::max(review[0], byte(a));
        }
    }
}

// Blend directional finishes in model space. On end caps the adjacent axis
// supplies a consistent direction instead of collapsing the pattern to a line.
template <class Sample> float planarGrain(Vec3 p, Vec3 n, Vec3 axis, Sample sample) {
    Vec3 side = axis.y ? Vec3{1, 0, 0} : cross({0, 1, 0}, axis);
    Vec3 up = cross(axis, side);
    float x = dot(p, axis), y = dot(p, side), z = dot(p, up);
    Vec3 w{dot(n, axis), dot(n, side), dot(n, up)};
    w = w * w;
    w = w * w;
    float result = 0;
    if (w.x > 0)
        result += w.x * sample(y, z);
    if (w.y > 0)
        result += w.y * sample(x, z);
    if (w.z > 0)
        result += w.z * sample(x, y);
    return result / std::max(w.x + w.y + w.z, 1e-8f);
}

float fract(float x) {
    return x - std::floor(x);
}

// In a 2/2 twill each tow passes over two perpendicular tows, then under
// two. Stagger the crossings by one cell per row to form the diagonal.
float twill(float u, float v) {
    bool over = fract((std::floor(u) - std::floor(v)) * .25f) < .5f;
    float across = fract(over ? v : u);
    float crown = 4 * across * (1 - across);
    return (over ? .9f : .37f) * crown;
}

// The gap between the two nearest grains of hide narrows to zero at each
// crease. A 3D cell field keeps the creases continuous around curved parts.
float hideCrease(Vec3 p, uint32_t seed) {
    Vec3 local{fract(p.x), fract(p.y), fract(p.z)};
    auto cell = [](float x) { return uint32_t(int64_t(std::floor(x))); };
    constexpr uint32_t X = 0x8da6b343u, Y = 0xd8163841u, Z = 0xcb1ab31fu;
    uint32_t h = seed + cell(p.x) * X + cell(p.y) * Y + cell(p.z) * Z;
    float first = 10, second = 10;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                auto bits = hash32(h + x * X + y * Y + z * Z);
                auto jitter = [](uint32_t v) { return .13f + (v & 255) * (.74f / 255); };
                Vec3 d = Vec3{x + jitter(bits), y + jitter(bits >> 8), z + jitter(bits >> 16)} - local;
                float d2 = dot(d, d);
                second = std::min(second, std::max(first, d2));
                first = std::min(first, d2);
            }
    return ramp(.19f, .018f, std::sqrt(second) - std::sqrt(first));
}

// A signed cut profile: dark trench and a polished lip on one side.
// Keep each tapered arc inside its cell. Offset grids break up regular spacing.
float score(float u, float v, float pixel, uint32_t seed, bool directional = false) {
    auto cell = [](float x) { return uint32_t(int64_t(std::floor(x))); };
    uint32_t bits = hash32(seed + cell(u) * 0x8da6b343u + cell(v) * 0xd8163841u);
    auto unit = [&](int shift) { return float((bits >> shift) & 255) / 255; };
    float angle = directional ? .44f * (unit(0) - .5f) : 6.2831853f * unit(0);
    float x = fract(u) - .36f - .28f * unit(8);
    float y = fract(v) - .36f - .28f * unit(16);
    float along = x * std::cos(angle) + y * std::sin(angle);
    float t = along / (.15f + .18f * unit(24));
    if (std::abs(t) >= 1)
        return 0;
    float d = y * std::cos(angle) - x * std::sin(angle) + .018f * t * t;
    float width = .010f * (1 - t * t);
    float radius = std::max(width, pixel * .7f);
    auto line = [&](float center) { return ramp(radius * 1.5f, 0, std::abs(d - center)); };
    return (line(radius * 1.45f) - line(0)) * width / radius;
}

bool patterned(const Finish &f) {
    return f.tarnish || f.scoring || f.brushing || f.wood || f.weave || f.leather;
}

void pattern(const Finish &f, Vec3 q, Vec3 normal, float pixel, float medium, float fine, Vec2 edges,
             Vec3 &color, float &rough) {
    // Fade high frequencies to their mean as the pattern falls below atlas resolution.
    auto detail = [&](float frequency) { return ramp(1.f, .32f, pixel * frequency); };
    if (f.brushing) {
        float lines = planarGrain(q, normal, f.axis, [&](float u, float v) {
            float cut = noise({u * .53f, v * 8.5f, 0}, f.seed + 1613) - .5f;
            float hair = noise({u * 1.4f, v * 26, 0}, f.seed + 1621) - .5f;
            return cut * detail(8.5f) + hair * detail(26) * .53f;
        });
        color = color * (1 + f.brushing * (.76f * lines - .04f));
        rough += f.brushing * (.04f - .44f * lines);
    }
    if (f.wood) {
        // Cut through a warped cylinder of growth rings. The same coordinates
        // yield long fibres on the sides and curved end grain on a cross cut.
        Vec3 axial = f.axis * dot(q, f.axis), radial = q - axial;
        float warp = noise(radial * .68f + axial * .23f, f.seed + 1733) - .5f;
        float radius = length(radial) + .34f * warp + .055f * (medium - .5f);
        float ring = fract(3.6f * radius + .08f * (fine - .5f));
        float late = ramp(.56f, .90f, ring) * ramp(1.f, .94f, ring);
        float pores = noise(radial * 17 + axial * 1.6f, f.seed + 1741) - .5f;
        float band = (late - .23f) * detail(5) + .55f * pores * detail(17) + .38f * warp;
        color = color * (1 - f.wood * (.08f + .68f * band));
        rough += f.wood * (.06f + .27f * band);
    }
    if (f.weave) {
        float phase = fract(float(hash32(f.seed) >> 8) / 16777216.f) * 4;
        float strand = planarGrain(q, normal, f.axis, [&](float u, float v) {
            float x = u * 4 + phase, y = v * 4;
            float d = pixel; // quarter-texel offsets in the four-tows-per-scale grid
            return .25f * (twill(x - d, y - d) + twill(x + d, y - d) + twill(x - d, y + d) +
                           twill(x + d, y + d));
        });
        float sheen = (strand - .42f) * detail(4);
        color = color * (1 + f.weave * (.34f + 2.75f * sheen));
        rough += f.weave * (.055f - .43f * sheen);
    }
    if (f.leather) {
        float crease = hideCrease(q * 6.3f + Vec3{.39f, .31f, .27f} * fine, f.seed + 1847);
        float valley = sat(.26f + (crease - .26f) * detail(7) + .46f * edges.y - .24f * edges.x);
        color = color * (1 + f.leather * (.13f - .62f * valley));
        rough += f.leather * (.34f * valley - .13f);
    }
}

void paint(const Finish &f, const Features &region, Vec3 p, Vec3 normal, float pitch, Vec2 edges,
           float elevation, uint8_t *base, uint8_t *orm) {
    Vec3 color = f.color;
    float rough = f.roughness, metal = f.metallic, ao = 1;
    if (f.grain || f.wear || f.grime || f.scratches || f.heat || f.oxide || f.grease || f.mud ||
        f.rust || f.verdigris || f.salt || patterned(f)) {
        uint32_t seed = f.seed;
        Vec3 q = p / f.scale;
        float medium = noise(q, seed), fine = noise(q * 5.31f, seed + 97);
        float fleck = noise(q * 17.3f, seed + 647);
        float grain = .52f * medium + .32f * fine + .16f * fleck;
        auto [convex, cavity] = edges;
        color = color * (1 + f.grain * (grain - .5f) * .94f);
        rough += f.grain * (grain - .5f) * .88f;
        if (patterned(f))
            pattern(f, q, normal, pitch / f.scale, medium, fine, edges, color, rough);
        if (f.heat) {
            float span = std::abs(dot(region.bounds.hi - region.bounds.lo, f.axis));
            float along = .5f + dot(p - (region.bounds.hi + region.bounds.lo) * .5f, f.axis) /
                                    std::max(span, .00001f);
            float t = along + .15f * (medium - .5f);
            Vec3 oxide = mix({.55f, .22f, .055f}, {.23f, .10f, .31f}, ramp(.36f, .65f, t));
            oxide = mix(oxide, {.045f, .15f, .34f}, ramp(.60f, .81f, t));
            oxide = mix(oxide, {.025f, .027f, .034f}, ramp(.8f, 1.f, t));
            color = mix(color, oxide, f.heat * ramp(.04f, .56f, t));
            rough += f.heat * along * .23f;
        }
        float dust = f.grime * sat(.36f * ramp(.54f, .2f, grain) + cavity * (.55f + fine));
        color = mix(color, {.048f, .035f, .024f}, dust);
        ao -= .45f * cavity * f.grime;
        rough += .4f * dust;
        metal *= 1 - dust;
        // Weather the finish before exposing the substrate. Reuse the same model-space
        // grain across channels so a change of pigment also has a matching highlight.
        auto coat = [&](float coverage, Vec3 pigment, float roughness) {
            color = mix(color, pigment, coverage);
            rough += (roughness - rough) * coverage;
            metal *= 1 - coverage;
        };
        if (f.oxide) {
            float chalk = ramp(.38f, .68f, grain + .34f * cavity - .32f * convex);
            coat(f.oxide * chalk, Vec3{.63f, .68f, .65f} * (.66f + .46f * fleck), .87f);
        }
        if (f.rust) {
            float corrosion = grain + .36f * cavity - .26f * convex;
            float pits = ramp(.54f, .78f, corrosion + .31f * (fleck - .5f));
            Vec3 oxide = mix({.52f, .117f, .023f}, {.082f, .022f, .011f}, pits);
            coat(f.rust * ramp(.39f, .56f, corrosion), oxide * (.57f + .72f * fine), .79f + .18f * pits);
        }
        // Broken islands of brown oxide grow around small pits before green salts
        // appear. Use the same field for reflection, pigment and deposit coverage.
        float bloom = grain + .41f * cavity - .35f * convex;
        if (f.tarnish) {
            float pixel = pitch / f.scale;
            float speck = (noise(q * 111.f, seed + 1931) - .5f) * ramp(.023f, .008f, pixel);
            float pits = (noise(q * 62.f, seed + 1933) - .5f) * ramp(.031f, .012f, pixel);
            float mottling = .27f * (medium - .5f) + .32f * (fine - .5f) +
                             .42f * (fleck - .5f) + .59f * pits + .48f * speck;
            float exposure = sat(.5f + mottling + .48f * cavity - .41f * convex);
            float oxide = f.tarnish * ramp(.32f, .94f, exposure);
            color = mix(color, color * .13f + Vec3{.073f, .021f, .011f}, oxide);
            rough += .15f * oxide + f.tarnish * (.12f * pits + .15f * speck);
            metal *= 1 - .24f * oxide;
            bloom += f.tarnish * (exposure - bloom - .10f);
        }
        if (f.verdigris) {
            Vec3 salts = mix({.012f, .12f, .097f}, {.15f, .55f, .45f}, ramp(.5f, .71f, bloom));
            // Muted green copper salts over dark cuprous oxide.
            Vec3 film = mix({.014f, .034f, .024f}, {.048f, .105f, .073f}, ramp(.5f, .78f, bloom));
            salts = mix(salts, film, f.tarnish);
            coat(f.verdigris * ramp(.46f, .63f, bloom), salts * (.57f + .84f * fleck), .83f);
        }
        if (f.salt) {
            // A thin mineral rim remains at the perimeter of each dried patch.
            float tide = .72f * medium + .22f * fine + .06f * fleck + .17f * cavity - .14f * convex;
            float rim = ramp(.07f, .012f, std::abs(tide - .61f));
            float crust = sat(.79f * rim + .35f * ramp(.57f, .71f, tide) + .47f * cavity);
            coat(f.salt * crust, Vec3{.87f, .87f, .74f} * (.60f + .4f * fleck), .92f);
        }
        if (f.grease) {
            float pool = ramp(.5f, .73f, grain + .39f * cavity - .17f * convex);
            float oil = sat(.12f + .88f * pool + .51f * cavity);
            coat(f.grease * oil, {.023f, .014f, .006f}, .14f);
        }
        if (f.mud) {
            // Use height in the whole asset, so splitting a wheel into parts leaves
            // one continuous splash line. The darker wet mud stays in the tread.
            float clumps = grain + .24f * (fine - .5f) + .22f * (.5f - elevation);
            float silt = ramp(.42f, .63f, clumps + .44f * cavity - .22f * convex);
            float wet = sat(cavity + .66f * (1 - elevation) + .42f * (medium - .5f));
            Vec3 earth = mix({.21f, .115f, .052f}, {.045f, .020f, .009f}, wet);
            coat(f.mud * silt, earth * (.62f + .76f * fleck), .96f - .55f * wet);
        }
        float wear = f.wear * ramp(.41f, .84f, convex + 1.12f * (fine - .48f)) * ramp(0, .12f, convex);
        if (f.chips) {
            float loss = .68f * medium + .21f * fine + .11f * fleck + .57f * convex;
            float chips = ramp(.76f, .81f, loss + .16f * (f.wear - .85f));
            wear = std::max(wear, f.wear * f.chips * chips);
        }
        if (f.scratches) {
            // Narrow, broken streaks along the selected axis, with irregular drift.
            float along = dot(q, f.axis);
            Vec3 stretched =
                (q - f.axis * along) * 7.1f + f.axis * (along * .54f) + Vec3{.25f, .33f, 0} * medium;
            float marks = ramp(.72f, .89f, noise(stretched, seed + 439)) * ramp(.2f, .56f, medium);
            if (f.tarnish) {
                // A tool dragging along the local brushing direction leaves a few
                // parallel cuts, with gaps where the oxide has grown back.
                float pixel = pitch / f.scale;
                float drag = planarGrain(q, normal, f.axis, [&](float u, float v) {
                    auto line = [&](float offset) {
                        return score(u, v + offset, pixel, seed + 523, true);
                    };
                    return line(0) + .64f * line(.032f) + .39f * line(.054f);
                });
                drag *= 1.35f * f.tarnish * f.scratches * ramp(.12f, .035f, pixel) *
                        ramp(.24f, .59f, fine);
                color = color * (1 - .82f * sat(-drag));
                rough += .27f * sat(-drag);
                wear = std::max(wear, sat(drag));
            }
            wear = std::max(wear, f.scratches * marks * (1 - .86f * f.tarnish));
        }
        if (f.scoring) {
            float pixel = pitch / f.scale;
            float cut = planarGrain(q, normal, f.axis, [&](float u, float v) {
                return score(u, v, pixel, seed + 751) +
                       score(v + .31f, u - .43f, pixel, seed + 813) +
                       score(u * 2.4f, v * 2.4f, pixel * 2.4f, seed + 829) +
                       score(u * 1.73f + .37f, v * 1.73f + .51f, pixel * 1.73f, seed + 877);
            });
            cut *= f.scoring * ramp(.12f, .035f, pixel);
            // Small abrasions break up the reflection between the larger cuts.
            float scuff = (noise(q * 62.f, seed + 891) - .5f) * f.scoring *
                          ramp(.052f, .017f, pixel);
            color = color * (1 + .44f * scuff);
            rough += .14f * scuff;
            if (f.tarnish) {
                // The oldest cuts survive in fragments under the oxide film.
                cut *= 1 - f.tarnish * .55f * ramp(.35f, .74f, bloom + .35f * (fleck - .5f));
                float hair = planarGrain(q * 3.6f, normal, f.axis, [&](float u, float v) {
                    return score(u, v, pixel * 3.6f, seed + 977) +
                           score(v + .27f, u + .61f, pixel * 3.6f, seed + 983);
                });
                cut += f.tarnish * f.scoring * hair * ramp(.036f, .012f, pixel);
            }
            float trench = sat(-cut);
            color = color * (1 - .88f * trench);
            rough += .36f * trench;
            wear = std::max(wear, sat(cut));
        }
        color = mix(color, f.substrate, wear);
        rough += (f.substrateRoughness - rough) * wear;
        metal += (f.substrateMetallic - metal) * wear;
    }
    base[0] = srgb(color.x);
    base[1] = srgb(color.y);
    base[2] = srgb(color.z);
    orm[0] = byte(ao);
    orm[1] = byte(rough);
    orm[2] = byte(metal);
}

// A thin surface deposit goes over the markings too. Keep all frequencies in
// model space so the streaks continue across UV islands and part boundaries.
float deposit(const Finish &f, Vec3 p, Vec2 edges, float visibility, uint8_t *base, uint8_t *orm) {
    uint32_t seed = f.seed;
    Vec3 q = p / f.scale;
    float cloud = noise(q * .79f, seed + 1201);
    float grit = noise(q * 6.7f, seed + 1207);
    float fleck = noise(q * 17.2f, seed + 1213);
    Vec3 axial = f.axis * dot(q, f.axis);
    float streak =
        noise((q - axial) * 8.5f + axial * .65f + Vec3{.41f, .73f, .23f} * cloud, seed + 1217);
    float mottling = .46f * cloud + .27f * grit + .17f * fleck + .10f * streak;
    float pockets = sat(1.45f * (1 - visibility) + .85f * edges.y);
    float silt = ramp(.46f, .78f, mottling);
    float runs = ramp(.64f, .92f, streak) * ramp(.29f, .72f, cloud + .2f * (grit - .5f));
    float spots = ramp(.76f, .90f, fleck) * ramp(.32f, .64f, grit);
    float strength =
        f.dirt * sat(.045f + .51f * silt + .48f * runs + .81f * spots + pockets * (.37f + .61f * grit));
    // Earth-coloured dust on exposed faces, darker oil in joints and behind hardware.
    float oil = sat(pockets + .72f * runs + .57f * spots);
    Vec3 pigment = mix({.126f, .074f, .035f}, {.012f, .008f, .006f}, oil);
    Vec3 c = mix(readSrgb(base), pigment, strength);
    base[0] = srgb(c.x);
    base[1] = srgb(c.y);
    base[2] = srgb(c.z);
    orm[1] = byte(std::lerp(orm[1] / 255.f, .91f - .35f * oil, strength));
    orm[2] = byte(orm[2] / 255.f * (1 - strength));
    return f.dirt * (.35f + .65f * grit);
}

} // namespace

// Abrasion in model space keeps scratches continuous across adjacent printed marks.
float inkRetention(Vec3 p, float wear, float edge, uint32_t seed) {
    Vec3 q = p * 36.f;
    float patch = noise(q, seed + 1901);
    float grain = noise(q * 4.6f, seed + 1907);
    float grit = noise(q * 11.2f, seed + 1913);
    float drag = noise({q.x * .55f, q.y * 7.f, (q.z + .17f * q.x) * 9.f}, seed + 1931);
    float damage = .31f * patch + .32f * grain + .23f * grit + .14f * drag;
    float threshold = 1.06f - wear * (.39f + .20f * edge);
    return 1 - ramp(threshold - .055f, threshold + .055f, damage);
}

std::vector<int> raster(const Model &model, int n) {
    UvRaster raster(n, 0, 0, n, n);
    for (int i = 0; i < int(model.triangles.size()); ++i)
        raster.add(model.triangles[i], i);
    return std::move(raster.owner);
}

void dilate(Maps &maps, std::vector<int> &owner, int n, int padding) {
    for (int step = 1; step <= padding; ++step) {
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                auto &cell = owner[y * n + x];
                if (cell != -1)
                    continue;
                for (auto dir :
                     {Vec2{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}}) {
                    int xx = x + int(dir.x), yy = y + int(dir.y);
                    if (xx < 0 || xx >= n || yy < 0 || yy >= n)
                        continue;
                    int src = owner[yy * n + xx];
                    if (src == -1 || src == -step - 1)
                        continue;
                    for (auto m : {&maps.base, &maps.orm, &maps.review, &maps.normal, &maps.emissive,
                                   &maps.mask, &maps.undercoat})
                        if (!m->rgb.empty())
                            std::copy_n(m->at(xx, yy), 3, m->at(x, y));
                    for (auto &image : maps.mesh)
                        if (!image.rgb.empty())
                            std::copy_n(image.at(xx, yy), 3, image.at(x, y));
                    if (auto stride = maps.maskStride)
                        std::copy_n(maps.maskValues.data() + stride * (yy * n + xx), stride,
                                    maps.maskValues.data() + stride * (y * n + x));
                    if (!maps.projectionIssues.empty())
                        maps.projectionIssues[y * n + x] = maps.projectionIssues[yy * n + xx];
                    if (!maps.displacement.empty())
                        maps.displacement[y * n + x] = maps.displacement[yy * n + xx];
                    cell = -step - 1;
                    break;
                }
            }
    }
}

Maps bake(const Model &model, const Recipe &recipe, Json &stats) {
    int n = recipe.resolution;
    Maps maps{Image(n, n), Image(n, n), recipe.normals ? Image(n, n) : Image{}, Image(n, n), {}};
    if (recipe.keepUndercoat)
        maps.undercoat = Image(n, n);
    // Keep all intermediates for fast inspection up to 64 MiB. For larger
    // graphs only render the requested node and retain no extra planes.
    if (!recipe.graph.empty() && recipe.graph.size() * n * n <= 64u * 1024 * 1024) {
        maps.maskStride = recipe.graph.size();
        maps.maskValues.resize(maps.maskStride * n * n);
    } else if (recipe.maskView >= 0)
        maps.mask = Image(n, n);
    Region bounds;
    for (const auto &tri : model.triangles)
        for (auto p : tri.p)
            bounds.add(p);
    for (size_t i = 0; i < MeshCount; ++i)
        if (recipe.mesh[i]) {
            maps.mesh[i] = Image(n, n);
            stats["meshMaps"]["channels"].push_back(std::string(meshNames[i]));
        }
    if (recipe.mesh[Position]) {
        stats["meshMaps"]["min_m"] = {bounds.lo.x, bounds.lo.y, bounds.lo.z};
        stats["meshMaps"]["max_m"] = {bounds.hi.x, bounds.hi.y, bounds.hi.z};
    }
    if (recipe.mesh[MaterialId]) {
        if (model.materials.size() > 0xffffffu)
            throw std::invalid_argument("Too many material IDs for RGB8");
        for (size_t i = 0; i < model.materials.size(); ++i)
            stats["meshMaps"]["materials"].push_back(
                {{"index", i}, {"name", model.materials[i].name}, {"rgb", materialColor(int(i))}});
    }
    auto owner = raster(model, n);
    auto rawAO = recipe.mesh[Ambient] ? &maps.mesh[Ambient] : nullptr;
    if (rawAO) {
        const float radius = recipe.aoRadius > 0 ? recipe.aoRadius : .1f;
        stats["meshMaps"]["ao_radius_m"] = radius;
        stats["meshMaps"]["ao_samples"] = recipe.samples;
        // With material AO disabled, use the still-empty ORM as scratch.
        // Only the separate raw visibility image survives the paint pass.
        if (recipe.aoRadius <= 0)
            occlusion(model, maps.orm, owner, radius, recipe.samples, rawAO);
    }
    // Exposure needs unpainted visibility. Trace once and reuse the factor for final AO.
    Bytes visibility;
    if (recipe.exposure || (recipe.deposits && recipe.aoRadius > 0)) {
        std::fill(maps.orm.rgb.begin(), maps.orm.rgb.end(), 255);
        occlusion(model, maps.orm, owner, recipe.aoRadius, recipe.samples, rawAO);
        visibility.resize(owner.size());
        for (size_t i = 0; i < visibility.size(); ++i)
            visibility[i] = maps.orm.rgb[3 * i];
    }
    auto hood = features(model, recipe);
    int jobs = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 8u));
    std::vector<Coverage> counts(jobs);
    // Bound per-worker memory independently of the number of GLB instances.
    const size_t trackedParts = std::min<size_t>(model.parts.size(), 4096);
    for (size_t i = 0; i < recipe.graph.size(); ++i)
        if (recipe.graph[i].kind == MaskKind::Proximity)
            for (auto &job : counts)
                job.proximity[i].resize(trackedParts);
    std::vector<float> heights;
    Bytes deposits;
    if (recipe.deposits && recipe.normals)
        deposits.resize(owner.size());
    if (recipe.normals && recipe.decals)
        heights.resize(owner.size());
    // Filtering must follow the actual chart size, including detail boosts
    // and nonuniformly scaled source UVs. Keep old recipes reproducible.
    std::vector<float> pitch;
    if (recipe.decals || std::ranges::any_of(recipe.finishes, patterned) ||
        std::ranges::any_of(recipe.masks, [](const Mask &m) { return patterned(m.target); })) {
        pitch.resize(model.triangles.size(),
                     1.f / std::max(stats.at("texelsPerMeter").get<float>(), 1e-8f));
        if (recipe.uv.mode != "legacy")
            for (size_t i = 0; i < pitch.size(); ++i) {
                const auto &t = model.triangles[i];
                auto world = length(cross(t.p[1] - t.p[0], t.p[2] - t.p[0]));
                auto area = std::abs(UvRaster::area(t.uv[0], t.uv[1], t.uv[2]));
                pitch[i] = float(std::sqrt(world / area) / n);
            }
    }
    auto rows = [&](int start) {
        for (int y = start; y < n; y += jobs)
            for (int x = 0; x < n; x++) {
                int index = owner[y * n + x];
                if (index < 0)
                    continue;
                auto &t = model.triangles[index];
                auto w = UvRaster::weights(t, {(x + .5f) / n, (y + .5f) / n});
                w = {sat(w.x), sat(w.y), sat(w.z)};
                auto p = (t.p[0] * w.x + t.p[1] * w.y + t.p[2] * w.z) / (w.x + w.y + w.z);
                Finish f = recipe.finishes[index];
                auto edges = edgeStrength(hood[index], p, f.width);
                auto normal = normalize(t.n[0] * w.x + t.n[1] * w.y + t.n[2] * w.z);
                auto position = unitPosition(bounds, p);
                int material = model.parts[t.part].material;
                if (recipe.mesh.any())
                    writeMeshPixel(maps, recipe.mesh, x, y, edges, normal, position, material);
                if (!recipe.graph.empty() || (!recipe.steps.empty() && !recipe.steps[index].empty())) {
                    maskPaint(recipe, index, f, p, normal, edges,
                              visibility.empty() ? 1 : visibility[y * n + x] / 255.f, position, material,
                              t.part, maps.review.at(x, y), counts[start],
                              maps.maskStride ? maps.maskValues.data() + maps.maskStride * (y * n + x)
                                              : nullptr,
                              maps.mask.rgb.empty() ? nullptr : maps.mask.at(x, y));
                }
                paint(f, hood[index], p, normal, pitch.empty() ? 0 : pitch[index], edges, position.y,
                      maps.base.at(x, y), maps.orm.at(x, y));
                if (recipe.keepUndercoat) {
                    auto *under = maps.undercoat.at(x, y);
                    std::copy_n(maps.base.at(x, y), 3, under);
                    if (f.dirt > 0) {
                        uint8_t orm[3];
                        std::copy_n(maps.orm.at(x, y), 3, orm);
                        deposit(f, p, edges, visibility.empty() ? 1 : visibility[y * n + x] / 255.f,
                                under, orm);
                    }
                }
                if (recipe.decals && recipe.decals->masks[index]) {
                    float h = project(*recipe.decals, index, p, normal, pitch[index], maps.base.at(x, y),
                                      maps.orm.at(x, y), counts[start].decals, maps.review.at(x, y)[1]);
                    if (!heights.empty())
                        heights[y * n + x] = h;
                }
                if (f.dirt > 0) {
                    float amount =
                        deposit(f, p, edges, visibility.empty() ? 1 : visibility[y * n + x] / 255.f,
                                maps.base.at(x, y), maps.orm.at(x, y));
                    if (!deposits.empty())
                        deposits[y * n + x] = byte(amount);
                }
            }
    };
    {
        std::vector<std::jthread> workers;
        for (int j = 0; j < jobs; ++j)
            workers.emplace_back(rows, j);
    }
    for (const auto &[name, id] : recipe.maskIds) {
        size_t hits = 0;
        for (const auto &c : counts)
            hits += c.nodes[id];
        stats["namedMaskTexels"][name] = hits;
        if (recipe.graph[id].kind == MaskKind::Proximity) {
            std::map<std::string, size_t> byPart;
            size_t reported = 0;
            for (size_t i = 0; i < trackedParts; ++i) {
                size_t count = 0;
                for (const auto &job : counts)
                    count += job.proximity[id][i];
                if (count)
                    byPart[model.parts[i].path] += count;
                reported += count;
            }
            stats["proximity"][name] = {
                {"texels", hits}, {"byPart", byPart}, {"unreportedTexels", hits - reported}};
        }
    }
    for (size_t i = 0; i < recipe.matches.size(); ++i) {
        if (!recipe.matches[i].contains("mask"))
            continue;
        size_t hits = 0;
        for (const auto &c : counts)
            hits += c.layers[i];
        stats["maskTexels"][std::to_string(i)] = hits;
    }
    if (recipe.decals) {
        auto &set = *recipe.decals;
        std::vector<size_t> totals(set.matches.size());
        for (size_t i = 0; i < set.stamps.size(); ++i) {
            size_t hits = 0;
            for (const auto &c : counts)
                hits += c.decals[i];
            auto &stamp = set.stamps[i];
            auto index = stamp.entry;
            if (!hits)
                throw std::invalid_argument(
                    "Decal " + set.matches.at(index).value("name", std::to_string(index)) +
                    (stamp.mirrored ? " (mirror)" : "") +
                    " painted no texels. Check placement, depth, alpha or resolution.");
            totals[index] += hits;
            if (stamp.mirrored)
                stats["mirrorTexels"][std::to_string(index)] = hits;
        }
        stats["decalTexels"] = totals;
    }
    if (recipe.normals)
        relief(model, recipe, maps, owner, heights, deposits, stats);
    if (!visibility.empty()) {
        for (size_t i = 0; i < visibility.size(); ++i)
            maps.orm.rgb[3 * i] = uint8_t((maps.orm.rgb[3 * i] * visibility[i] + 127) / 255);
    } else if (recipe.aoRadius > 0)
        occlusion(model, maps.orm, owner, recipe.aoRadius, recipe.samples, rawAO);
    maps.missed.assign(model.triangles.size(), 1);
    for (int t : owner)
        if (t >= 0)
            maps.missed[t] = 0;
    size_t missed = 0;
    stats["missedByPart"] = Json::object();
    for (const auto &part : model.parts) {
        auto start = maps.missed.begin() + part.first;
        auto missing = std::count(start, start + part.count, 1);
        if (missing)
            stats["missedByPart"][part.path] = stats["missedByPart"].value(part.path, 0) + missing;
        missed += missing;
    }
    stats["trianglesWithoutOwnTexel"] = missed;
    dilate(maps, owner, n, stats.at("padding"));
    return maps;
}
} // namespace patina
