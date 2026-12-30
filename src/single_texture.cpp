#include "single_texture.hpp"
#include "color.hpp"
#include "decals.hpp"
#include "uv_raster.hpp"
#include <thread>

namespace patina {
namespace {
constexpr int border = 8, limit = 16384;
struct Floor {
    std::vector<int> faces;
    float left = INFINITY, back = INFINITY, top = -INFINITY, density;
    int x{}, y{}, w{}, h{};
    const Artwork *grain = nullptr;
    Vec2 tile{};
};
Floor measure(const Model &model, const Json &spec, const DecalSet *decals) {
    Floor f;
    f.density = spec.at("density");
    auto ids = selection(model, {{"part", spec.at("part")}});
    float right = -INFINITY, front = -INFINITY;
    for (int i : ids)
        for (auto p : model.triangles[i].p)
            f.top = std::max(f.top, p.y);
    for (int i : ids) {
        const auto &t = model.triangles[i];
        if (t.n[0].y + t.n[1].y + t.n[2].y <= 0 ||
            !std::ranges::all_of(t.p, [&](Vec3 p) { return p.y == f.top; }))
            continue;
        f.faces.push_back(i);
        for (auto p : t.p) {
            f.left = std::min(f.left, p.x);
            f.back = std::min(f.back, p.z);
            right = std::max(right, p.x);
            front = std::max(front, p.z);
        }
    }
    if (f.faces.empty())
        throw std::invalid_argument("No horizontal top face for " + spec.dump());
    auto extent = [&](float metres) {
        float pixels = std::ceil(metres * f.density);
        if (!(pixels >= 1 && pixels <= limit - 2 * border))
            throw std::invalid_argument("Floor exceeds texture limit");
        return int(pixels) + 2 * border;
    };
    f.w = extent(right - f.left);
    f.h = extent(front - f.back);
    if (spec.contains("grain") || spec.contains("tile_m")) {
        if (decals && spec.contains("grain") && spec.contains("tile_m"))
            for (auto &stamp : decals->stamps)
                if (stamp.art && decals->matches.at(stamp.entry).value("name", "") ==
                                     spec.at("grain").get<std::string>())
                    f.grain = stamp.art.get();
        if (!f.grain)
            throw std::invalid_argument("Supply an image decal name in grain and its tile_m size");
        f.tile = {spec["tile_m"][0], spec["tile_m"][1]};
    }
    return f;
}

void paintFloor(const Floor &f, const Model &model, const Maps &maps, const DecalSet *decals,
                Image &dst) {
    // Local square UVs let us rasterize rectangular strips with the bake's
    // usual edge rules, without a second full-size triangle ID buffer.
    int n = std::max(f.w, f.h);
    std::vector<Triangle> local;
    for (int i : f.faces) {
        auto &t = local.emplace_back(model.triangles[i]);
        for (int k = 0; k < 3; k++)
            t.uv[k] = {((t.p[k].x - f.left) * f.density + border) / n,
                       ((t.p[k].z - f.back) * f.density + border) / n};
    }
    int jobs = int(std::clamp(std::thread::hardware_concurrency(), 1u, 8u));
    auto work = [&](int job) {
        HitCounts hits{};
        constexpr int rows = 32;
        for (int y0 = job * rows; y0 < f.h; y0 += jobs * rows) {
            int start = std::max(0, y0 - border), end = std::min(f.h, y0 + rows + border);
            UvRaster strip(n, 0, start, f.w, end - start);
            for (size_t j = 0; j < local.size(); j++)
                strip.add(local[j], int(j));
            for (int y = y0; y < std::min(f.h, y0 + rows); y++)
                for (int x = 0; x < f.w; x++) {
                    auto index = [&](int a, int b) { return strip.owner[(b - start) * f.w + a]; };
                    int u = x, v = y, id = index(x, y);
                    // Extend the perimeter so bilinear filtering cannot pull in black.
                    if (id < 0) {
                        for (int r = 1; r <= border && id < 0; r++)
                            for (int dy : {-r, 0, r})
                                for (int dx : {-r, 0, r}) {
                                    int a = x + dx, b = y + dy;
                                    if (a >= 0 && a < f.w && b >= start && b < end && index(a, b) >= 0) {
                                        u = a;
                                        v = b;
                                        id = index(a, b);
                                    }
                                }
                        if (id < 0)
                            continue;
                    }
                    auto w = UvRaster::weights(local[id], {(u + .5f) / n, (v + .5f) / n});
                    int face = f.faces[id];
                    const auto &uv = model.triangles[face].uv;
                    int size = maps.base.width;
                    float sx = (uv[0].x * w.x + uv[1].x * w.y + uv[2].x * w.z) * size - .5f;
                    float sy = (uv[0].y * w.x + uv[1].y * w.y + uv[2].y * w.z) * size - .5f;
                    int ix = int(std::floor(sx)), iy = int(std::floor(sy));
                    Vec3 c{};
                    float ao = 0;
                    for (int j = 0; j < 2; j++)
                        for (int i = 0; i < 2; i++) {
                            int a = std::clamp(ix + i, 0, size - 1), b = std::clamp(iy + j, 0, size - 1);
                            float k = (i ? sx - ix : 1 - (sx - ix)) * (j ? sy - iy : 1 - (sy - iy));
                            c += readSrgb(maps.undercoat.at(a, b)) * k;
                            ao += maps.orm.at(a, b)[0] * k / 255.f;
                        }
                    auto *pixel = dst.at(f.x + x, f.y + y);
                    pixel[0] = srgb(c.x);
                    pixel[1] = srgb(c.y);
                    pixel[2] = srgb(c.z);
                    Vec3 p{f.left + (u + .5f - border) / f.density, f.top,
                           f.back + (v + .5f - border) / f.density};
                    if (decals) {
                        uint8_t orm[3]{}, coverage = 0;
                        project(*decals, face, p, {0, 1, 0}, 1 / f.density, pixel, orm, hits, coverage);
                    }
                    c = readSrgb(pixel) * ao;
                    if (f.grain)
                        c = c * grainDetail(*f.grain, {p.x, p.z}, f.tile, 1 / f.density);
                    pixel[0] = srgb(c.x);
                    pixel[1] = srgb(c.y);
                    pixel[2] = srgb(c.z);
                }
        }
    };
    std::vector<std::jthread> workers;
    for (int j = 0; j < jobs; j++)
        workers.emplace_back(work, j);
}
} // namespace

Image singleTexture(Model &model, const Maps &maps, const DecalSet *decals, const Json &specs,
                    Json &report) {
    int n = maps.base.width, width = n, height = n;
    std::vector<Floor> floors;
    std::vector<bool> assigned(model.triangles.size());
    for (const auto &spec : specs) {
        auto &f = floors.emplace_back(measure(model, spec, decals));
        for (int id : f.faces) {
            if (assigned[id])
                throw std::invalid_argument("Overlapping floor_detail selections");
            assigned[id] = true;
        }
        width = std::max(width, f.w);
    }
    // Pack short floors next to the original square before starting another row.
    std::ranges::sort(floors, {}, &Floor::h);
    if (!floors.empty() && floors.front().h <= n && floors.front().w + n <= 8192)
        width = std::max(width, n + floors.front().w);
    int x = n, y = 0;
    for (auto &f : floors) {
        if (x + f.w > width) {
            x = 0;
            y = height;
        }
        f.x = x;
        f.y = y;
        x += f.w;
        height = std::max(height, y + f.h);
    }
    if (height > limit || int64_t(width) * height > 170000000)
        throw std::invalid_argument("Single texture too large. Reduce floor density.");
    report = {{"width", width}, {"height", height}, {"floors", specs}};
    Image dst(width, height);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            Vec3 c = readSrgb(maps.base.at(i, j)) * (maps.orm.at(i, j)[0] / 255.f);
            auto p = dst.at(i, j);
            p[0] = srgb(c.x);
            p[1] = srgb(c.y);
            p[2] = srgb(c.z);
        }
    // Estimate each material's constant response from its occupied texels.
    std::vector<Vec3> sums(model.materials.size());
    auto owners = raster(model, n);
    for (size_t i = 0; i < owners.size(); i++)
        if (owners[i] >= 0) {
            auto material = model.parts[model.triangles[owners[i]].part].material;
            sums[material] += Vec3{maps.orm.rgb[3 * i + 1] / 255.f, maps.orm.rgb[3 * i + 2] / 255.f, 1};
        }
    for (size_t i = 0; i < sums.size(); i++)
        if (auto s = sums[i]; s.z > 0) {
            model.materials[i].roughness = sat(s.x / s.z);
            model.materials[i].metallic = sat(s.y / s.z);
        }
    for (auto &f : floors)
        paintFloor(f, model, maps, decals, dst);
    if (!floors.empty()) {
        for (auto &t : model.triangles)
            for (auto &uv : t.uv)
                uv = {uv.x * n / width, uv.y * n / height};
        for (auto &f : floors)
            for (auto id : f.faces) {
                auto &t = model.triangles[id];
                for (int k = 0; k < 3; k++)
                    t.uv[k] = {(f.x + border + (t.p[k].x - f.left) * f.density) / width,
                               (f.y + border + (t.p[k].z - f.back) * f.density) / height};
            }
        if (model.sourceTangents)
            tangents(model);
    }
    return dst;
}
} // namespace patina
