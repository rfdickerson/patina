#include "color.hpp"
#include "assist.hpp"
#include "decals.hpp"
#include <bit>
#include <fstream>
#include <numbers>
#define STB_IMAGE_IMPLEMENTATION
#include "image_reader.hpp"

namespace patina {
namespace {
using std::invalid_argument;
using std::max;
using std::min;
struct Sample {
    Vec3 rgb;
    float a;
};

uint8_t unit(float x) {
    return uint8_t(sat(x) * 255 + .5f);
}
Sample sample(const Artwork &image, Vec2 uv, Vec2 size, float pitch) {
    const auto &levels = image.levels;
    size_t level = 0;
    while (level + 1 < levels.size() &&
           pitch * max(levels[level].w / size.x, levels[level].h / size.y) > 1.5f)
        ++level;
    const auto &l = levels[level];
    float x = std::clamp(uv.x * l.w - .5f, 0.f, float(l.w - 1)),
          y = std::clamp(uv.y * l.h - .5f, 0.f, float(l.h - 1));
    Sample s{};
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            auto *pix = l.rgba.data() + 4 * (min(int(y) + j, l.h - 1) * l.w + min(int(x) + i, l.w - 1));
            float k = (i ? x - int(x) : 1 - (x - int(x))) * (j ? y - int(y) : 1 - (y - int(y))) *
                      pix[3] / 255.f;
            s.rgb += readSrgb(pix) * k;
            s.a += k;
        }
    if (s.a > 0)
        s.rgb = s.rgb / s.a;
    return s;
}

// U is screen right and V is screen down as seen from the signed axis.
// Fit to the whole selection, never to each triangle or its atlas chart.
Projector frame(const Model &model, const std::vector<int> &ids, const std::string &axis) {
    Projector b;
    b.axis = axis.back() == 'x' ? Vec3{1, 0, 0} : axis.back() == 'y' ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
    if (axis.front() == '-')
        b.axis = -b.axis;
    b.u = b.axis.y != 0 ? Vec3{1, 0, 0} : cross({0, 1, 0}, b.axis);
    b.v = cross(b.u, b.axis);
    b.u0 = b.v0 = INFINITY;
    b.front = -INFINITY;
    float u1 = -INFINITY, v1 = -INFINITY;
    for (int id : ids)
        for (auto p : model.triangles[id].p) {
            b.u0 = min(b.u0, dot(p, b.u));
            u1 = max(u1, dot(p, b.u));
            b.v0 = min(b.v0, dot(p, b.v));
            v1 = max(v1, dot(p, b.v));
            b.front = max(b.front, dot(p, b.axis));
        }
    b.width = u1 - b.u0;
    b.height = v1 - b.v0;
    if (!(b.width > 0 && b.height > 0))
        throw invalid_argument("No projected area. Check selection and axis.");
    return b;
}
Vec2 pair(const Json &def, const char *name, Vec2 fallback) {
    if (!def.contains(name))
        return fallback;
    const auto &p = def.at(name);
    return {p[0].get<float>(), p[1].get<float>()};
}
Vec2 fit(const Projector &box, float aspect) {
    float h = .85f * min(box.height, box.width / aspect);
    return {aspect * h, h};
}
Json artInfo(const Artwork &a) {
    return {{"width", a.levels[0].w}, {"height", a.levels[0].h}, {"alphaCoverage", a.coverage}};
}

// Find an unobstructed patch from the requested direction. Rasterizing only the
// selected node would put labels behind hardware or between paired components.
std::shared_ptr<DepthGrid> visiblePatch(const Model &model, const std::vector<int> &ids,
                                        const Projector &b, int w, int h, float facing, float maxDepth,
                                        Vec3 reflect) {
    auto grid = std::make_shared<DepthGrid>(w, h, std::vector<float>(w * h, -INFINITY));
    auto &depth = grid->z;
    std::vector<bool> selected(model.triangles.size()), exposed(w * h);
    for (auto i : ids)
        selected[i] = true;
    auto projectPoint = [&](Vec3 p) -> Vec3 {
        p = p * reflect;
        return {(dot(p, b.u) - b.u0) * w / b.width, (dot(p, b.v) - b.v0) * h / b.height, dot(p, b.axis)};
    };
    for (size_t id = 0; id < model.triangles.size(); ++id) {
        const auto &t = model.triangles[id];
        auto a = projectPoint(t.p[0]), c = projectPoint(t.p[1]), d = projectPoint(t.p[2]);
        auto e = c - a, f = d - a;
        float det = e.x * f.y - e.y * f.x;
        if (std::abs(det) < 1e-8f)
            continue;
        auto normal = normalize(cross(t.p[1] - t.p[0], t.p[2] - t.p[0]));
        if (dot(normal, t.n[0] + t.n[1] + t.n[2]) < 0)
            normal = -normal;
        bool eligible = selected[id] && dot(normal * reflect, b.axis) >= facing;
        int x0 = int(std::clamp(min({a.x, c.x, d.x}), 0.f, float(w)));
        int y0 = int(std::clamp(min({a.y, c.y, d.y}), 0.f, float(h)));
        int x1 = int(std::clamp(max({a.x, c.x, d.x}), -1.f, float(w - 1)));
        int y1 = int(std::clamp(max({a.y, c.y, d.y}), -1.f, float(h - 1)));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float u = ((x + .5f - a.x) * f.y - (y + .5f - a.y) * f.x) / det;
                float v = ((y + .5f - a.y) * e.x - (x + .5f - a.x) * e.y) / det;
                if (u < 0 || v < 0 || u + v > 1)
                    continue;
                float z = a.z + u * e.z + v * f.z;
                if (z > depth[y * w + x]) {
                    depth[y * w + x] = z;
                    exposed[y * w + x] = eligible && b.front - z <= maxDepth;
                }
            }
    }
    for (size_t i = 0; i < depth.size(); ++i)
        if (!exposed[i])
            depth[i] = -INFINITY;
    return grid;
}

// Find room on both sides. Retain the depth maps to avoid spraying through a part.
struct Placement {
    std::shared_ptr<const DepthGrid> primary, mirrored;
};
Placement suggestPlacement(const Model &model, const std::vector<int> &ids, const Projector &b,
                           float aspect, Json &decal, Json &report, float facing = .25f,
                           float maxDepth = INFINITY, Vec3 reflection = {1, 1, 1}) {
    constexpr int side = 320;
    const float pitch = max(b.width / aspect, b.height) / side;
    const int w = std::clamp(int(std::round(b.width / aspect / pitch)), 1, side);
    const int h = std::clamp(int(std::round(b.height / pitch)), 1, side);
    Placement fit;
    fit.primary = visiblePatch(model, ids, b, w, h, facing, maxDepth, {1, 1, 1});
    if (reflection.x < 0 || reflection.y < 0 || reflection.z < 0)
        fit.mirrored = visiblePatch(model, ids, b, w, h, facing, maxDepth, reflection);
    std::vector<bool> exposed(w * h);
    for (int i = 0; i < w * h; ++i) {
        exposed[i] =
            std::isfinite(fit.primary->z[i]) && (!fit.mirrored || std::isfinite(fit.mirrored->z[i]));
        if (fit.mirrored) {
            if (dot(b.u, b.u * reflection) < 0 && b.u0 + (i % w + .5f) * b.width / w < 0)
                exposed[i] = false;
            if (dot(b.v, b.v * reflection) < 0 && b.v0 + (i / w + .5f) * b.height / h < 0)
                exposed[i] = false;
        }
    }
    // In the aspect-corrected grid, the largest inscribed square is the largest
    // candidate with the requested art proportions. Prefer the center on ties.
    int best = 0;
    Vec2 center{};
    float offset = INFINITY;
    std::vector<int> row(w + 1);
    for (int y = 0; y < h; y++) {
        int diagonal = 0;
        for (int x = 0; x < w; x++) {
            int top = row[x + 1];
            int n = exposed[y * w + x] ? 1 + min({top, row[x], diagonal}) : 0;
            row[x + 1] = n;
            diagonal = top;
            Vec2 mid{(x + 1 - .5f * n) / w, (y + 1 - .5f * n) / h};
            float distance = (mid.x - .5f) * (mid.x - .5f) + (mid.y - .5f) * (mid.y - .5f);
            if (n > best || (n == best && distance < offset)) {
                best = n;
                center = mid;
                offset = distance;
            }
        }
    }
    report["visibleFraction"] = double(std::count(exposed.begin(), exposed.end(), true)) / (w * h);
    if (best < 2)
        throw invalid_argument(
            "No usable patch visible on that axis. Try another axis or select a larger part.");
    float span = .88f * best * min(b.width / (w * aspect), b.height / h);
    decal["center"] = {center.x, center.y};
    decal["size_m"] = {span * aspect, span};
    return fit;
}
} // namespace

std::shared_ptr<const Artwork> readArtwork(const Path &path) {
    namespace fs = std::filesystem;
    if (!fs::is_regular_file(path) || fs::file_size(path) > 32 * 1024 * 1024)
        throw invalid_argument("Expected an existing PNG up to 32 MiB");
    auto art = std::make_shared<Artwork>();
    auto &bytes = art->original;
    bytes.resize(fs::file_size(path));
    std::ifstream file(path, std::ios::binary);
    int w = 0, h = 0, channels = 0;
    if (bytes.empty() || !file.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) ||
        stbi_is_hdr_from_memory(bytes.data(), int(bytes.size())) ||
        !stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &channels) || w <= 0 || h <= 0 ||
        int64_t(w) * h > 16777216)
        throw invalid_argument("Expected a PNG of at most 16 megapixels");
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> data(
        stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &channels, 4), stbi_image_free);
    if (!data)
        throw invalid_argument("Could not decode PNG");
    uint64_t alpha = 0;
    for (int i = 0; i < w * h; i++)
        alpha += data.get()[4 * i + 3];
    if (!alpha)
        throw invalid_argument("Artwork is completely transparent");
    art->coverage = float(alpha / (255. * w * h));
    art->levels.push_back({w, h, Bytes(data.get(), data.get() + w * h * 4)});
    // Alpha-weighted filtering avoids a dark rectangle around transparent artwork.
    while (w > 1 || h > 1) {
        const auto &src = art->levels.back().rgba;
        Artwork::Level dst{(w + 1) / 2, (h + 1) / 2, {}};
        dst.rgba.resize(size_t(dst.w) * dst.h * 4);
        for (int y = 0; y < dst.h; ++y)
            for (int x = 0; x < dst.w; ++x) {
                unsigned c[3]{}, a = 0, count = 0;
                for (int j = 2 * y; j < min(h, 2 * y + 2); j++)
                    for (int i = 2 * x; i < min(w, 2 * x + 2); i++) {
                        auto p = src.data() + 4 * (j * w + i);
                        for (int k = 0; k < 3; k++)
                            c[k] += p[k] * p[3];
                        a += p[3];
                        ++count;
                    }
                auto p = dst.rgba.data() + 4 * (y * dst.w + x);
                for (int k = 0; k < 3; k++)
                    p[k] = a ? uint8_t((c[k] + a / 2) / a) : 0;
                p[3] = uint8_t((a + count / 2) / count);
            }
        w = dst.w;
        h = dst.h;
        art->levels.push_back(std::move(dst));
    }
    return art;
}

Json decalSchema() {
    auto range = [](double lo, double hi) {
        return Json{{"type", "number"}, {"minimum", lo}, {"maximum", hi}};
    };
    auto xy = [&](double lo, double hi) {
        return Json{{"type", "array"}, {"minItems", 2}, {"maxItems", 2}, {"items", range(lo, hi)}};
    };
    Json fields = {
        {"select", selectorSchema()},
        {"name", {{"type", "string"}, {"minLength", 1}, {"maxLength", 64}}},
        {"kind",
         {{"type", "string"},
          {"enum",
           {"image", "height", "text", "stripe", "hazard", "chevron", "ring", "target", "arrow"}}}},
        {"axis",
         {{"type", "string"},
          {"enum", {"x", "-x", "y", "-y", "z", "-z"}},
          {"description", "View from signed glTF axis, default y"}}},
        {"image",
         {{"type", "string"},
          {"minLength", 1},
          {"description", "PNG relative to recipe, or MCP root for inline recipes"}}},
        {"text", {{"type", "string"}, {"minLength", 1}, {"maxLength", 48}}},
        {"count", {{"type", "integer"}, {"minimum", 1}, {"maximum", 64}}},
        {"thickness", range(.001, 1)},
        {"angle", range(-360, 360)},
        {"center", xy(-2, 3)},
        {"size", xy(.00001, 20)},
        {"size_m", xy(.000001, 100000)},
        {"projection", {{"type", "string"}, {"enum", {"planar", "cylinder"}}}},
        {"origin_m",
         {{"type", "array"}, {"minItems", 3}, {"maxItems", 3}, {"items", range(-100000, 100000)}}},
        {"radius_m", range(.000001, 100000)},
        {"mirror", {{"type", "string"}, {"enum", {"x", "y", "z"}}}},
        {"auto_place", {{"type", "boolean"}}},
        {"depth_m", range(.000001, 100000)},
        {"min_facing", range(0, 1)},
        {"height_m", range(-10, 10)},
        {"roughness", range(0, 1)},
        {"metallic", range(0, 1)},
        {"opacity", range(.001, 1)},
        {"wear", range(0, 1)},
        {"color", {{"type", "string"}, {"minLength", 7}, {"maxLength", 7}}}};
    return {
        {"type", "object"},
        {"additionalProperties", false},
        {"properties", fields},
        {"required", {"kind", "select"}},
        {"description",
         "Ordered planar or cylindrical decal. center and size are fractions of selected bounds, [0,0] "
         "upper left. Positive angle rotates clockwise. Signed height_m adds relief."}};
}

namespace {
void cylinderFrame(Stamp &s, const Json &d, const Model &model, const std::vector<int> &ids) {
    auto &b = s.box;
    s.cylinder = true;
    s.origin = b.u * (b.u0 + .5f * b.width) + b.v * (b.v0 + .5f * b.height);
    if (d.contains("origin_m")) {
        auto &o = d.at("origin_m");
        s.origin = {o[0].get<float>(), o[1].get<float>(), o[2].get<float>()};
    }
    if (d.contains("mirror") && !(d.contains("origin_m") && d.contains("radius_m")))
        throw invalid_argument(
            "Mirrored cylinders require origin_m and radius_m for the first cylinder");
    b.v0 = INFINITY;
    for (int id : ids)
        for (auto p : model.triangles[id].p) {
            b.v0 = min(b.v0, dot(p, b.axis));
            s.radius = max(s.radius, length(cross(p - s.origin, b.axis)));
        }
    s.radius = d.value("radius_m", s.radius);
    b.width = 2 * std::numbers::pi_v<float> * s.radius;
    b.u0 = -.5f * b.width;
    b.height = b.front - b.v0;
    if (!(b.height > 0 && s.radius > 0))
        throw invalid_argument("Cylinder needs length along axis and a positive radius");
}

int addProjection(DecalSet &result, const Model &model, const std::vector<int> &ids, Stamp s) {
    int facing = 0;
    float extentX = (std::abs(s.cosine) * s.size.x + std::abs(s.sine) * s.size.y) * .5f;
    float extentY = (std::abs(s.sine) * s.size.x + std::abs(s.cosine) * s.size.y) * .5f;
    for (int id : ids) {
        const auto &t = model.triangles[id];
        auto outside = [&](Vec3 dir, float edge) {
            return std::ranges::all_of(t.p, [&](Vec3 p) { return dot(p * s.reflection, dir) > edge; });
        };
        Vec3 down = s.cylinder ? s.box.axis : s.box.v;
        if (outside(down, s.center.y + extentY) || outside(-down, -s.center.y + extentY))
            continue;
        if (!s.cylinder) {
            Vec3 n = normalize(cross(t.p[1] - t.p[0], t.p[2] - t.p[0]));
            if (dot(n, t.n[0] + t.n[1] + t.n[2]) < 0)
                n = -n;
            if (dot(n * s.reflection, s.box.axis) + 1e-6f < s.facing ||
                outside(s.box.u, s.center.x + extentX) || outside(-s.box.u, -s.center.x + extentX) ||
                outside(-s.box.axis, s.depth - s.box.front))
                continue;
        }
        result.masks[id] |= uint64_t{1} << result.stamps.size();
        ++facing;
    }
    if (!facing)
        throw invalid_argument(
            "Decal " + result.matches[s.entry].value("name", std::to_string(s.entry)) +
            (s.mirrored ? " (mirror)" : "") +
            " has no facing triangles in its projection box. Check axis, depth or placement.");
    result.stamps.push_back(std::move(s));
    return facing;
}
} // namespace

std::shared_ptr<DecalSet> compileDecals(const Model &model, const Json &entries, const ArtworkFiles &art,
                                        bool &normals, uint32_t seed) {
    auto result = std::make_shared<DecalSet>();
    result->seed = seed;
    result->masks.resize(model.triangles.size());
    for (const auto &d : entries) {
        auto ids = selection(model, d.at("select"));
        if (ids.empty())
            throw invalid_argument("Decal " + d.value("name", std::to_string(result->matches.size())) +
                                   " matched no triangles: " + d.at("select").dump() + ". " +
                                   suggest(model, d.at("select")));
        Stamp s;
        s.entry = result->matches.size();
        auto axis = d.value("axis", "y");
        s.box = frame(model, ids, axis);
        if (d.value("projection", "planar") == "cylinder")
            cylinderFrame(s, d, model, ids);
        else if (d.contains("origin_m") || d.contains("radius_m"))
            throw invalid_argument("origin_m and radius_m require projection=cylinder");
        s.pattern = {d.at("kind").get<std::string>(), d.value("text", ""), d.value("count", 6),
                     d.value("thickness", .12f)};
        auto &kind = s.pattern.kind;
        if ((kind == "height" || kind == "image") != d.contains("image"))
            throw invalid_argument("Only image and height decals require an image path");
        if ((kind == "text") != d.contains("text"))
            throw invalid_argument("Provide text only for a text stencil");
        if (kind == "text" && (s.pattern.text.find_first_not_of(
                                   "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 /.-") != std::string::npos ||
                               s.pattern.text.find_first_not_of(' ') == std::string::npos))
            throw invalid_argument("Stencil alphabet is A-Z, digits, space, /, . and -");
        if (d.contains("size") && d.contains("size_m"))
            throw invalid_argument("Choose size or size_m");
        s.facing = d.value("min_facing", .25f);
        s.depth = d.value("depth_m", s.cylinder ? .25f * s.radius : INFINITY);
        s.height = d.value("height_m", 0.f);
        if (kind == "height" && s.height == 0)
            throw invalid_argument("A grayscale height stamp needs nonzero height_m");
        normals |= s.height != 0;
        s.wear = d.value("wear", 0.f);
        s.opacity = d.value("opacity", 1.f);
        s.roughness = d.value("roughness", .48f);
        s.metallic = d.value("metallic", 0.f);
        s.color = parseColor(d.value("color", "#FFFFFF"));
        float angle = d.value("angle", 0.f) * std::numbers::pi_v<float> / 180;
        s.cosine = std::cos(angle);
        s.sine = std::sin(angle);
        auto center = pair(d, "center", {.5f, .5f});
        float aspect = kind == "text" ? .8f * s.pattern.text.size() : 1.f;
        if (d.contains("image")) {
            s.art = art.at(d.at("image").get<std::string>());
            aspect = float(s.art->levels[0].w) / s.art->levels[0].h;
        }
        s.size = pair(d, "size_m", fit(s.box, aspect));
        if (d.contains("size")) {
            auto v = pair(d, "size", {});
            s.size = {v.x * s.box.width, v.y * s.box.height};
        }
        Json report = {{"kind", kind}, {"axis", axis}};
        auto plane = d.value("mirror", "");
        Vec3 reflection{plane == "x" ? -1.f : 1.f, plane == "y" ? -1.f : 1.f, plane == "z" ? -1.f : 1.f};
        Placement fitDepth;
        if (d.value("auto_place", false)) {
            if (s.cylinder || d.contains("center") || d.contains("size") || d.contains("size_m"))
                throw invalid_argument("auto_place fits a planar decal. Omit center, size and size_m");
            float w = std::abs(s.cosine) * aspect + std::abs(s.sine);
            float h = std::abs(s.sine) * aspect + std::abs(s.cosine);
            Json placement;
            fitDepth = suggestPlacement(model, ids, s.box, w / h, placement, report, s.facing, s.depth,
                                        reflection);
            s.front = fitDepth.primary;
            center = pair(placement, "center", {});
            float height = pair(placement, "size_m", {}).y / h;
            s.size = {height * aspect, height};
        }
        s.center = {s.box.u0 + s.box.width * center.x, s.box.v0 + s.box.height * center.y};
        report["center"] = {center.x, center.y};
        report["size_m"] = {s.size.x, s.size.y};
        if (s.cylinder) {
            report["projection"] = "cylinder";
            report["radius_m"] = s.radius;
            report["origin_m"] = {s.origin.x, s.origin.y, s.origin.z};
        }
        if (s.art)
            report["artwork"] = artInfo(*s.art);
        if (d.contains("name"))
            report["name"] = d.at("name");
        result->matches.push_back(report);
        int total = addProjection(*result, model, ids, s);
        if (d.contains("mirror")) {
            s.mirrored = true;
            s.flipText = kind == "text";
            s.reflection = reflection;
            s.front = fitDepth.mirrored;
            result->matches.back()["mirror"] = plane;
            total += addProjection(*result, model, ids, s);
        }
        result->matches.back()["triangles"] = total;
    }
    return result;
}

Vec3 grainDetail(const Artwork &art, Vec2 uv, Vec2 tile, float pitch) {
    auto mirror = [](float p) { return std::abs(std::remainder(p, 2.f)); };
    uv = {mirror(uv.x / tile.x), mirror(uv.y / tile.y)};
    auto fine = sample(art, uv, tile, pitch);
    auto broad = sample(art, uv, tile, std::max(pitch, 16.f * tile.x / art.levels.front().w));
    auto d = (fine.rgb - broad.rgb) * (2.f * fine.a);
    auto gain = [](float x) { return std::clamp(1 + x, .48f, 1.52f); };
    return {gain(d.x), gain(d.y), gain(d.z)};
}

float project(const DecalSet &set, int id, Vec3 position, Vec3 normal, float pitch, uint8_t *base,
              uint8_t *orm, HitCounts &hits, uint8_t &coverage) {
    float relief = 0;
    for (uint64_t bits = set.masks[id]; bits; bits &= bits - 1) {
        int i = std::countr_zero(bits);
        const Stamp &s = set.stamps[i];
        Vec3 p = position * s.reflection;
        float x, y;
        if (s.cylinder) {
            Vec3 d = p - s.origin;
            Vec3 radial = d - s.box.axis * dot(s.box.axis, d);
            float r = length(radial);
            if (r <= 0 || std::abs(r - s.radius) > s.depth ||
                dot(normal * s.reflection, radial / r) + 1e-6f < s.facing)
                continue;
            float theta = std::atan2(dot(radial, s.box.u), -dot(radial, s.box.v));
            // Use the shortest signed arc so artwork can straddle the back seam.
            x = std::remainder(theta * s.radius - s.center.x, s.box.width);
            y = dot(p, s.box.axis) - s.center.y;
        } else {
            if (s.box.front - dot(p, s.box.axis) > s.depth)
                continue;
            if (s.front) {
                const auto &grid = *s.front;
                float du = s.box.width / grid.width, dv = s.box.height / grid.height;
                int col = std::clamp(int((dot(p, s.box.u) - s.box.u0) / du), 0, grid.width - 1);
                int row = std::clamp(int((dot(p, s.box.v) - s.box.v0) / dv), 0, grid.height - 1);
                float z = grid.z[row * grid.width + col];
                if (!std::isfinite(z) || z - dot(p, s.box.axis) > max(du, dv) / max(.1f, s.facing))
                    continue;
            }
            x = dot(p, s.box.u) - s.center.x;
            y = dot(p, s.box.v) - s.center.y;
        }
        Vec2 uv{.5f + (s.cosine * x + s.sine * y) / s.size.x,
                .5f + (s.cosine * y - s.sine * x) / s.size.y};
        if (uv.x < 0 || uv.y < 0 || uv.x > 1 || uv.y > 1)
            continue;
        if (s.flipText) {
            Vec3 down = s.cylinder ? s.box.axis : s.box.v;
            if (dot(down, down * s.reflection) < 0)
                uv.y = 1 - uv.y;
            else
                uv.x = 1 - uv.x;
        }
        // Probe the actual ink contour, including internal holes in lettering and artwork.
        bool wraps = s.cylinder && s.size.x >= s.box.width && std::abs(s.sine) <= 1e-6f;
        auto inkAt = [&](Vec2 at) -> Sample {
            if (wraps && (at.x < 0 || at.x > 1))
                at.x -= std::floor(at.x);
            if (at.x < 0 || at.x > 1 || at.y < 0 || at.y > 1)
                return {};
            if (s.art) {
                Sample ink = sample(*s.art, at, s.size, pitch);
                return {ink.rgb * s.color, ink.a};
            }
            float inset = (.5f - std::abs(at.y - .5f)) * s.size.y;
            if (!wraps)
                inset = min(inset, (.5f - std::abs(at.x - .5f)) * s.size.x);
            return {s.color, min(sat(.5f + inset / pitch),
                                 stencil(s.pattern, at, pitch / min(s.size.x, s.size.y)))};
        };
        Sample ink = inkAt(uv);
        float a = ink.a * s.opacity;
        if (s.wear > 0 && a > 0) {
            float radius = min(.012f, .065f * min(s.size.x, s.size.y));
            float du = radius / s.size.x, dv = radius / s.size.y;
            float inner = min({inkAt({uv.x - du, uv.y}).a, inkAt({uv.x + du, uv.y}).a,
                               inkAt({uv.x, uv.y - dv}).a, inkAt({uv.x, uv.y + dv}).a});
            a *= inkRetention(position, s.wear, sat(ink.a - inner), set.seed);
        }
        if (a < .5f / 255)
            continue;
        ++hits[i];
        coverage = max(coverage, unit(a));
        if (s.pattern.kind == "height") {
            // Height is scalar data. Decode numeric PNG samples rather than applying
            // the sRGB transfer function used for visible paint.
            float l =
                (.2126f * srgb(ink.rgb.x) + .7152f * srgb(ink.rgb.y) + .0722f * srgb(ink.rgb.z)) / 255;
            relief += a * s.height * l;
            continue;
        }
        relief += a * s.height;
        Vec3 paint = mix(readSrgb(base), ink.rgb, a);
        base[0] = srgb(paint.x);
        base[1] = srgb(paint.y);
        base[2] = srgb(paint.z);
        orm[1] = unit(orm[1] / 255.f * (1 - a) + a * s.roughness);
        orm[2] = unit(orm[2] / 255.f * (1 - a) + a * s.metallic);
    }
    return relief;
}

Json imagegen(const Model &model, const Json &args, const ArtworkFiles &art) {
    auto select = args.at("select");
    auto ids = selection(model, select);
    if (ids.empty())
        throw invalid_argument("ImageGen selector matched no triangles. " + suggest(model, select));
    auto axis = args.value("axis", "y");
    auto box = frame(model, ids, axis);
    bool height = args.value("mode", "decal") == "height";
    std::string subject = args.value("subject", "an original bold industrial courier emblem");
    std::string prompt =
        height ? "A single front-facing square grayscale height stamp of " + subject +
                     ". Black is zero elevation, white is raised. Midgray for slopes. Flat black "
                     "border. No shadows, lighting, perspective, color, labels or normal-map blue."
               : "One isolated flat decal of " + subject +
                     ". Transparent background, genuine alpha, square canvas, sharp silhouette, large "
                     "simple forms for small-scale printing. No lighting, cast shadows, perspective, "
                     "backing plate or frame.";
    std::string file = args.value("image", height ? "height.png" : "decal.png");
    Json d = {{"kind", height ? "height" : "image"},
              {"select", select},
              {"axis", axis},
              {"image", file},
              {"height_m", height ? .004 : .0005}};
    Json report = {
        {"imagegen", {{"prompt", prompt}, {"transparent_background", !height}}},
        {"projectedBounds_m", {box.width, box.height}},
        {"instructions",
         "Use the agent's built-in ImageGen tool. Save its PNG under the workspace root. Pass "
         "evalArguments to Patina eval, then preview. Adjust center, size_m or angle if needed."}};
    float aspect = 1;
    if (args.contains("image")) {
        const auto &a = *art.at(file);
        aspect = float(a.levels[0].w) / a.levels[0].h;
        report["artwork"] = artInfo(a);
        report["instructions"] =
            "PNG inspected. Pass evalArguments to Patina eval, then preview from the specified axis.";
        if (!height && a.coverage >= .9999f)
            report["warning"] = "Opaque PNG will paint its entire rectangle. Request a transparent "
                                "background for isolated emblems.";
    }
    suggestPlacement(model, ids, box, aspect, d, report);
    report["evalArguments"] = {{"append", true}, {"recipe", {{"decals", Json::array({d})}}}};
    return report;
}
} // namespace patina
