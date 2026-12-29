#include "patina.hpp"
#include "uv_raster.hpp"

#include <limits>
#include <map>
#include <numeric>
#include <span>
#include <stdexcept>
#include <tuple>

#define STB_RECT_PACK_IMPLEMENTATION
#include <stb_rect_pack.h>

namespace patina {
namespace {
struct Face {
    Vec3 normal;
    float area;
    std::array<int, 3> twin{-1, -1, -1}; // 3 * neighbor + its opposite corner
};

// Sculta splits vertices along hard normals. Match exact positions within a node, so that
// coincident parts stay separate and a change in vertex normal does not break the bevel mask.
std::vector<Face> topology(Model &model, Json &stats) {
    using Point = std::array<float, 3>;
    using Edge = std::tuple<int, Point, Point>;
    struct Pair {
        int a = -1, b = -1;
    };
    std::map<Edge, Pair> edges;
    auto point = [](Vec3 p) -> Point { return {p.x, p.y, p.z}; };
    auto &tri = model.triangles;
    std::vector<Face> faces;
    faces.reserve(tri.size());
    for (int i = 0; i < int(tri.size()); ++i) {
        auto &t = tri[i];
        t.sourceIndex = i;
        t.edge.fill(0);
        Vec3 n = cross(t.p[1] - t.p[0], t.p[2] - t.p[0]);
        float area = length(n) * .5f;
        if (!(area > 0) || !std::isfinite(area))
            throw std::runtime_error("Cannot unwrap degenerate triangle " + std::to_string(i));
        faces.push_back({normalize(n), area});
        int node = model.parts.at(t.part).node;
        for (int k = 0; k < 3; ++k) {
            auto a = point(t.p[(k + 1) % 3]), b = point(t.p[(k + 2) % 3]);
            auto &pair = edges[{node, std::min(a, b), std::max(a, b)}];
            int &slot = a < b ? pair.a : pair.b;
            slot = slot == -1 ? i * 3 + k : -2;
        }
    }
    int boundary = 0, nonManifold = 0, convex = 0, concave = 0;
    for (auto &[key, pair] : edges) {
        auto [a, b] = pair;
        if (a == -2 || b == -2) {
            ++nonManifold;
            continue;
        }
        if (a == -1 || b == -1) {
            const int index = std::max(a, b);
            tri[index / 3].edge[index % 3] = 1;
            ++boundary;
            continue;
        }
        const int i = a / 3, j = b / 3;
        Vec3 n = faces[i].normal, m = faces[j].normal;
        const auto &t = tri[i];
        faces[i].twin[a % 3] = b;
        faces[j].twin[b % 3] = a;
        float cosine = dot(n, m);
        if (cosine > .9999f)
            continue; // Ignore tessellation edges on planar faces.
        Vec3 direction = t.p[(a + 2) % 3] - t.p[(a + 1) % 3];
        float turn = dot(direction, cross(n, m));
        if (dot(n, t.n[0] + t.n[1] + t.n[2]) < 0)
            turn = -turn; // Mirrored instance.
        if (turn < 0)
            ++concave;
        else
            ++convex;
        tri[i].edge[a % 3] = tri[j].edge[b % 3] = std::copysign(std::sqrt(sat(1 - cosine)), turn);
    }
    stats = {{"boundaryEdges", boundary},
             {"nonManifoldEdges", nonManifold},
             {"convexEdges", convex},
             {"concaveEdges", concave}};
    return faces;
}

using UV = std::array<Vec2, 3>;
double orientation(Vec2 a, Vec2 b, Vec2 c) {
    return (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
}

// A projected chart can double back on itself even with consistently oriented faces.
// Use the separating axis test, allowing shared edges but no shared interior.
bool separated(const UV &a, const UV &b) {
    for (int i = 0; i < 3; ++i) {
        Vec2 p = a[i], q = a[(i + 1) % 3];
        if (orientation(p, q, b[0]) <= 0 && orientation(p, q, b[1]) <= 0 && orientation(p, q, b[2]) <= 0)
            return true;
    }
    return false;
}

struct Chart {
    std::vector<int> members;
    float width{}, height{};
    double detailDensity{};
};

// Find a compact bounding rectangle in the projected plane. For large charts sample
// edge directions from the first few faces, keeping fitting time linear.
void fit(Chart &chart, std::vector<Triangle> &tri) {
    auto rotate = [](Vec2 p, Vec2 axis) -> Vec2 {
        return {p.x * axis.x + p.y * axis.y, p.y * axis.x - p.x * axis.y};
    };
    Vec2 axis{}, origin{};
    float best = std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < std::min<size_t>(chart.members.size(), 12); ++i) {
        const auto &uv = tri[chart.members[i]].uv;
        for (int j = 0; j < 3; ++j) {
            Vec2 a = uv[j], b = uv[(j + 1) % 3];
            float d = std::hypot(b.x - a.x, b.y - a.y);
            Vec2 dir{(b.x - a.x) / d, (b.y - a.y) / d};
            Vec2 lo = rotate(tri[chart.members.front()].uv[0], dir), hi = lo;
            for (int id : chart.members)
                for (Vec2 p : tri[id].uv) {
                    Vec2 q = rotate(p, dir);
                    lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)};
                    hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
                }
            float w = hi.x - lo.x, h = hi.y - lo.y;
            if (w * h < best && w > 0 && h > 0) {
                best = w * h;
                axis = dir;
                origin = lo;
                chart.width = w;
                chart.height = h;
            }
        }
    }
    if (!std::isfinite(best))
        throw std::runtime_error("Cannot fit projected chart");
    for (int id : chart.members)
        for (Vec2 &p : tri[id].uv) {
            Vec2 q = rotate(p, axis);
            p = {q.x - origin.x, q.y - origin.y};
            if (chart.width < chart.height)
                p = {p.y, chart.width - p.x};
        }
    if (chart.width < chart.height)
        std::swap(chart.width, chart.height);
}

bool sameSurface(const Triangle &a, const Triangle &b) {
    return a.part == b.part && a.surface == b.surface;
}

// Lay the next face flat against its neighbor, copying the two shared
// corners exactly. The parallel and perpendicular distances are in metres.
UV unfold(const Triangle &t, const Face &face, int k, const UV &previous, int opposite) {
    Vec2 a = previous[(opposite + 2) % 3], b = previous[(opposite + 1) % 3];
    Vec3 origin = t.p[(k + 1) % 3], edge = t.p[(k + 2) % 3] - origin;
    double len2 = dot(edge, edge);
    double along = dot(t.p[k] - origin, edge) / len2, across = 2. * face.area / len2;
    double x = double(b.x) - a.x, y = double(b.y) - a.y;
    UV uv;
    uv[(k + 1) % 3] = a;
    uv[(k + 2) % 3] = b;
    uv[k] = {float(a.x + x * along - y * across), float(a.y + y * along + x * across)};
    return uv;
}

// Keep straight sleeves in one piece. Split sweeping arcs near their middle
// when the empty corners of the bounding box would waste too much atlas.
void fitStrip(std::span<const int> ids, std::vector<Triangle> &tri, const std::vector<Face> &faces,
              std::vector<Chart> &charts) {
    Chart chart{{ids.begin(), ids.end()}};
    fit(chart, tri);
    double area = 0;
    for (int id : ids)
        area += faces[id].area;
    if (ids.size() >= 8 && chart.width * chart.height > 1.45 * area) {
        size_t cut = ids.size() / 2;
        float best = std::numeric_limits<float>::infinity();
        for (size_t i = ids.size() / 3; i <= 2 * ids.size() / 3; ++i) {
            int id = ids[i];
            for (int k = 0; k < 3; ++k) {
                int edge = faces[id].twin[k];
                if (edge < 0 || edge / 3 != ids[i - 1])
                    continue;
                float cost = length(tri[id].p[(k + 1) % 3] - tri[id].p[(k + 2) % 3]) *
                             (1 + std::abs(2.f * i / ids.size() - 1));
                if (cost < best) {
                    best = cost;
                    cut = i;
                }
            }
        }
        fitStrip(ids.first(cut), tri, faces, charts);
        fitStrip(ids.subspan(cut), tri, faces, charts);
    } else
        charts.push_back(std::move(chart));
}

int sharedEdge(const Face &face, int neighbor) {
    for (int k = 0; k < 3; ++k)
        if (face.twin[k] >= 0 && face.twin[k] / 3 == neighbor)
            return k;
    throw std::logic_error("Nonadjacent faces in UV strip");
}

// Engine bands and annular bevels often have a regular sequence of paired
// triangles. A straight ribbon avoids packing the hole in the center. Preserve
// each quad's area and reject the fit if it distorts an edge or a face too much.
bool ribbon(std::span<const int> path, std::vector<Triangle> &tri, const std::vector<Face> &faces) {
    if (path.size() % 2)
        return false;
    auto across = [&](int a, int b) { return sharedEdge(faces[a], b); };
    float height = 0;
    for (size_t i = 0; i < path.size(); i += 2) {
        int id = path[i], k = across(id, i ? path[i - 1] : path.back());
        height += length(tri[id].p[(k + 1) % 3] - tri[id].p[(k + 2) % 3]);
    }
    height *= 2.f / path.size();
    float x = 0;
    for (size_t i = 0; i < path.size(); i += 2) {
        int a = path[i], b = path[i + 1];
        int left = across(a, i ? path[i - 1] : path.back()),
            right = across(b, path[(i + 2) % path.size()]);
        int diagonal = across(a, b), reverse = across(b, a);
        float next = x + (faces[a].area + faces[b].area) / height;
        auto &u = tri[a].uv, &v = tri[b].uv;
        u[(left + 1) % 3] = {x, height};
        u[(left + 2) % 3] = {x, 0};
        v[(right + 1) % 3] = {next, 0};
        v[(right + 2) % 3] = {next, height};
        // The diagonal must connect opposite ends of the two cross sections.
        if ((left + 3 - diagonal) % 3 != (right + 3 - reverse) % 3)
            return false;
        u[left] = v[(reverse + diagonal + 3 - left) % 3];
        v[right] = u[(diagonal + reverse + 3 - right) % 3];
        for (int id : {a, b}) {
            auto &t = tri[id];
            float ratio = .5f * (next - x) * height / faces[id].area;
            if (ratio < .8f || ratio > 1.25f)
                return false;
            for (int k = 0; k < 3; ++k) {
                int j = (k + 1) % 3;
                float l = std::hypot(t.uv[k].x - t.uv[j].x, t.uv[k].y - t.uv[j].y);
                float d = length(t.p[k] - t.p[j]);
                if (l < .8f * d || l > 1.25f * d)
                    return false;
            }
        }
        x = next;
    }
    return true;
}

// A smooth chain of triangles can be developed without foreshortening, even
// through a full turn. Branching, folded or very large patches use projection.
void unfoldStrips(std::vector<Triangle> &tri, const std::vector<Face> &faces,
                  std::vector<bool> &assigned, std::vector<Chart> &charts) {
    std::vector<bool> seen(faces.size());
    std::vector<int> group, path;
    auto connected = [&](int i, int edge) {
        return edge >= 0 && sameSurface(tri[i], tri[edge / 3]) &&
               dot(faces[i].normal, faces[edge / 3].normal) >= .68f;
    };
    for (int seed = 0; seed < int(faces.size()); ++seed) {
        if (seen[seed])
            continue;
        group.assign(1, seed);
        seen[seed] = true;
        bool branch = false, curved = false;
        int start = -1, seam = -1;
        float shortest = std::numeric_limits<float>::infinity();
        for (size_t pos = 0; pos < group.size(); ++pos) {
            int i = group[pos], degree = 0;
            for (int k = 0; k < 3; ++k) {
                int edge = faces[i].twin[k];
                if (!connected(i, edge))
                    continue;
                ++degree;
                int j = edge / 3;
                if (!seen[j]) {
                    seen[j] = true;
                    group.push_back(j);
                }
                bool bend = dot(faces[i].normal, faces[j].normal) < .9999f;
                float d = length(tri[i].p[(k + 1) % 3] - tri[i].p[(k + 2) % 3]);
                if ((bend && !curved) || (bend == curved && d < shortest)) {
                    shortest = d;
                    seam = 3 * i + k;
                }
                curved |= bend;
            }
            branch |= degree > 2;
            if (degree == 1)
                start = i;
        }
        if (branch || (!curved && start >= 0) || group.size() < 4 || group.size() > 512)
            continue;
        bool closed = start < 0;
        int prev = -1;
        if (start < 0) {
            start = seam / 3;
            prev = faces[start].twin[seam % 3] / 3;
        }
        path.assign(1, start);
        while (path.size() < group.size()) {
            int i = path.back(), k = 0;
            while (k < 3 && (!connected(i, faces[i].twin[k]) || faces[i].twin[k] / 3 == prev))
                ++k;
            if (k == 3)
                break;
            path.push_back(faces[i].twin[k] / 3);
            prev = i;
        }
        if (path.size() != group.size())
            continue;
        if (!closed || !ribbon(path, tri, faces)) {
            if (!curved)
                continue;
            const auto &p = tri[start].p;
            Vec3 u = normalize(p[1] - p[0]), v = cross(faces[start].normal, u);
            tri[start].uv = {Vec2{}, Vec2{length(p[1] - p[0]), 0},
                             Vec2{dot(p[2] - p[0], u), dot(p[2] - p[0], v)}};
            size_t pos = 1;
            for (; pos < path.size(); ++pos) {
                int i = path[pos - 1], j = path[pos], k = sharedEdge(faces[i], j);
                UV uv = unfold(tri[j], faces[j], faces[i].twin[k] % 3, tri[i].uv, k);
                if (!(orientation(uv[0], uv[1], uv[2]) > 0) ||
                    std::any_of(path.begin(), path.begin() + pos, [&](int id) {
                        return !separated(uv, tri[id].uv) && !separated(tri[id].uv, uv);
                    }))
                    break;
                tri[j].uv = uv;
            }
            if (pos != path.size())
                continue;
        }
        fitStrip(path, tri, faces, charts);
        for (int i : path)
            assigned[i] = true;
    }
}

std::vector<Chart> project(std::vector<Triangle> &tri, const std::vector<Face> &faces, bool smart,
                           Json &stats) {
    std::vector<int> order(faces.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return faces[a].area > faces[b].area; });
    std::vector<bool> assigned(faces.size());
    std::vector<Chart> charts;
    if (smart) {
        unfoldStrips(tri, faces, assigned, charts);
        stats["stripCharts"] = charts.size();
    }
    for (int seed : order) {
        if (assigned[seed])
            continue;
        auto &chart = charts.emplace_back();
        Vec3 origin = tri[seed].p[0], normal = faces[seed].normal;
        Vec3 u = normalize(tri[seed].p[1] - origin), v = cross(normal, u);
        auto add = [&](int i) {
            if (i < 0 || assigned[i] || dot(normal, faces[i].normal) < .60f)
                return;
            UV uv;
            for (int k = 0; k < 3; ++k) {
                Vec3 p = tri[i].p[k] - origin;
                uv[k] = {dot(p, u), dot(p, v)};
            }
            if (orientation(uv[0], uv[1], uv[2]) <= 0) {
                if (i == seed)
                    throw std::runtime_error("Cannot project triangle " + std::to_string(i));
                return;
            }
            for (int j : chart.members)
                if (!separated(uv, tri[j].uv) && !separated(tri[j].uv, uv))
                    return;
            tri[i].uv = uv;
            assigned[i] = true;
            chart.members.push_back(i);
        };
        add(seed);
        // Bound the number of overlap tests per face on very large smooth meshes.
        for (size_t j = 0; j < chart.members.size() && chart.members.size() < 512; ++j)
            for (int edge : faces[chart.members[j]].twin)
                if (edge >= 0 && sameSurface(tri[seed], tri[edge / 3]))
                    add(edge / 3);
        fit(chart, tri);
    }
    return charts;
}
// Validate authored UVs before rasterizing, including overlaps between parts
// or instances. Reverse only the temporary copy for the separating-axis test.
void validateSource(const Model &model) {
    struct Box {
        Vec2 lo{1, 1}, hi{};
        int id;
    };
    std::vector<Box> boxes;
    auto oriented = [&](int id) {
        UV uv = model.triangles[id].uv;
        double area = orientation(uv[0], uv[1], uv[2]);
        if (area == 0)
            throw std::invalid_argument("Collapsed TEXCOORD_0 at triangle " + std::to_string(id));
        if (area < 0)
            std::swap(uv[1], uv[2]);
        return uv;
    };
    for (int i = 0; i < int(model.triangles.size()); ++i) {
        Box b;
        b.id = i;
        for (Vec2 p : oriented(i)) {
            b.lo = {std::min(b.lo.x, p.x), std::min(b.lo.y, p.y)};
            b.hi = {std::max(b.hi.x, p.x), std::max(b.hi.y, p.y)};
        }
        boxes.push_back(b);
    }
    std::sort(boxes.begin(), boxes.end(), [](auto &a, auto &b) { return a.lo.x < b.lo.x; });
    std::vector<Box> active;
    for (auto &b : boxes) {
        auto uv = oriented(b.id);
        std::erase_if(active, [&](const Box &a) { return a.hi.x <= b.lo.x; });
        for (auto &a : active) {
            if (b.lo.y >= a.hi.y || a.lo.y >= b.hi.y)
                continue;
            auto other = oriented(a.id);
            if (!separated(uv, other) && !separated(other, uv))
                throw std::invalid_argument("Overlapping TEXCOORD_0 at triangles " +
                                            std::to_string(a.id) + " and " + std::to_string(b.id) +
                                            ". Use uv_mode=smart.");
        }
        active.push_back(b);
    }
}

// A thin facet can slip between pixel centers even with adequate UV area.
// Probe subpixel insets without moving a corner outside its packed rectangle.
// Keep the original coordinates unless more faces really get samples.
bool alignToGrid(Model &model, const Chart &chart, int resolution, int x, int y, int w, int h) {
    if (chart.members.size() < 2 || w * h < int(chart.members.size()) || w * h > 65536)
        return false;
    UvRaster probe(resolution, x, y, w, h);
    std::vector<UV> initial;
    for (int id : chart.members)
        initial.push_back(model.triangles[id].uv);
    auto place = [&](float dx, float dy) {
        for (size_t i = 0; i < initial.size(); ++i) {
            auto &uv = model.triangles[chart.members[i]].uv;
            uv = initial[i];
            for (Vec2 &p : uv) {
                p.x += (std::max(dx, 0.f) - std::abs(dx) * (p.x * resolution - x) / w) / resolution;
                p.y += (std::max(dy, 0.f) - std::abs(dy) * (p.y * resolution - y) / h) / resolution;
            }
        }
    };
    std::vector<uint8_t> covered(initial.size());
    auto hits = [&]() {
        std::fill(probe.owner.begin(), probe.owner.end(), -1);
        std::fill(probe.best.begin(), probe.best.end(), .501f);
        std::fill(covered.begin(), covered.end(), 0);
        for (int i = 0; i < int(initial.size()); ++i)
            probe.add(model.triangles[chart.members[i]], i);
        for (int i : probe.owner)
            if (i >= 0)
                covered[i] = 1;
        return std::count(covered.begin(), covered.end(), 1);
    };
    auto best = hits();
    if (best == int(initial.size()))
        return false;
    Vec2 shift{};
    constexpr float steps[] = {0.f, .25f, -.25f, .5f, -.5f, .75f, -.75f};
    for (float i : steps)
        for (float j : steps) {
            if (i == 0 && j == 0)
                continue;
            float dx = i * std::min(1.f, w * .1f), dy = j * std::min(1.f, h * .1f);
            place(dx, dy);
            auto count = hits();
            if (count > best) {
                if (count == int(initial.size()))
                    return true;
                shift = {dx, dy};
                best = count;
            }
        }
    place(shift.x, shift.y);
    return shift.x != 0 || shift.y != 0;
}

void packCharts(Model &model, std::vector<Chart> &charts, int resolution, const UvSettings &uv,
                Json &stats) {
    const int padding = uv.padding;
    const bool smart = uv.mode == "smart";
    double boxArea = 0;
    for (auto &chart : charts) {
        // Match draw order for the rasterizer's tie break on shared edges.
        if (smart)
            std::sort(chart.members.begin(), chart.members.end());
        boxArea += double(chart.width) * chart.height;
        for (int id : chart.members) {
            const auto &t = model.triangles[id].uv;
            double area = orientation(t[0], t[1], t[2]) * .5;
            // Area alone misses long, thin triangles between two pixel rows.
            double longest = 0;
            for (int k = 0; k < 3; ++k) {
                Vec2 a = t[k], b = t[(k + 1) % 3];
                longest = std::max(longest, double(std::hypot(a.x - b.x, a.y - b.y)));
            }
            chart.detailDensity =
                std::max({chart.detailDensity, std::sqrt(1.25 / area), .4 * longest / area});
        }
    }
    // Protect tiny features while limiting both local magnification and the
    // atlas budget spent on a single sliver in an otherwise large chart.
    auto scale = [&](const Chart &chart, double density) {
        if (!smart || uv.density > 0 || density >= chart.detailDensity)
            return density;
        double budget = resolution / 48.;
        return std::min(
            {density * (1 + std::min(4., density * std::sqrt(boxArea) / 1024.)), chart.detailDensity,
             std::sqrt(density * density + budget * budget / (double(chart.width) * chart.height))});
    };
    std::vector<stbrp_node> nodes(resolution);
    std::vector<stbrp_rect> rects(charts.size()), packed;
    int arrangement = 0;
    auto rotate = [](const Chart &chart, int mode) {
        return mode == 1 || (mode == 2 && chart.width > chart.height * 3);
    };
    auto pack = [&](double density, int mode) {
        stbrp_context context;
        stbrp_init_target(&context, resolution, resolution, nodes.data(), resolution);
        for (int i = 0; i < int(charts.size()); ++i) {
            auto &chart = charts[i];
            double d = scale(chart, density);
            auto extent = [&](float size) {
                return std::max(1, int(std::ceil(std::min(double(resolution), size * d)))) + 2 * padding;
            };
            rects[i] = {i, extent(chart.width), extent(chart.height), 0, 0, 0};
            if (rotate(chart, mode))
                std::swap(rects[i].w, rects[i].h);
        }
        if (!stbrp_pack_rects(&context, rects.data(), int(rects.size())))
            return false;
        packed = rects;
        arrangement = mode;
        return true;
    };
    if (!pack(0, 0))
        throw std::invalid_argument("Atlas too small for " + std::to_string(charts.size()) +
                                    " padded charts. Increase resolution or reduce uv_padding.");
    double low = 0;
    for (int mode = 0; mode < (smart ? 3 : 1); ++mode) {
        if (uv.density > 0) {
            if (pack(uv.density, mode)) {
                low = uv.density;
                break;
            }
            continue;
        }
        double high = resolution / std::sqrt(boxArea);
        for (int i = 0; i < 16; ++i) {
            double mid = (low + high) * .5;
            if (pack(mid, mode))
                low = mid;
            else
                high = mid;
        }
    }
    if (uv.density > 0 && low == 0)
        throw std::invalid_argument("Requested texels_per_meter does not fit. Increase resolution or "
                                    "use zero to fit automatically.");

    int boosted = 0, rotated = 0, aligned = 0;
    for (auto &r : packed) {
        const auto &chart = charts[r.id];
        const bool turn = rotate(chart, arrangement);
        boosted += scale(chart, low) > low;
        rotated += turn;
        // Keep every vertex inside the chart's own pixel cells, even at 1x1.
        float w = r.w - 2 * padding - .02f, h = r.h - 2 * padding - .02f;
        for (int id : chart.members)
            for (Vec2 &p : model.triangles[id].uv) {
                float u = p.x / chart.width, v = p.y / chart.height;
                p.x = (r.x + padding + .01f + w * (turn ? v : u)) / resolution;
                p.y = (r.y + padding + .01f + h * (turn ? 1 - u : v)) / resolution;
            }
        if (smart && !uv.density && chart.detailDensity > low * .5)
            aligned += alignToGrid(model, chart, resolution, r.x + padding, r.y + padding,
                                   r.w - 2 * padding, r.h - 2 * padding);
    }
    stats["alignedCharts"] = aligned;
    stats.update({{"texelsPerMeter", low}, {"boostedCharts", boosted}, {"rotatedCharts", rotated}});
}

// Derive the seam count from the actual exported coordinates, including
// seams that cut open a tube without splitting it into multiple islands.
void measure(Model &model, const std::vector<Face> &faces, int resolution, Json &stats) {
    auto same = [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; };
    int seams = 0, charts = 0, subpixel = 0;
    double coverage = 0, areaM = 0, seamLength = 0;
    std::vector<bool> seen(faces.size());
    std::vector<int> stack;
    for (int seed = 0; seed < int(faces.size()); ++seed) {
        if (seen[seed])
            continue;
        ++charts;
        stack.push_back(seed);
        seen[seed] = true;
        while (!stack.empty()) {
            int i = stack.back();
            stack.pop_back();
            auto &t = model.triangles[i];
            t.uvSeams = 0;
            t.uvIsland = charts - 1;
            double area = orientation(t.uv[0], t.uv[1], t.uv[2]) * .5;
            if (model.sourceUvs)
                area = std::abs(area);
            if (!(area > 0))
                throw std::runtime_error("UV precision exhausted at triangle " + std::to_string(i));
            coverage += area;
            areaM += faces[i].area;
            subpixel += area * resolution * resolution < 1;
            for (int k = 0; k < 3; ++k) {
                int edge = faces[i].twin[k];
                if (edge < 0) {
                    t.uvSeams |= 1 << k;
                    continue;
                }
                int j = edge / 3;
                const auto &other = model.triangles[j].uv;
                if (!same(t.uv[(k + 1) % 3], other[(edge + 2) % 3]) ||
                    !same(t.uv[(k + 2) % 3], other[(edge + 1) % 3])) {
                    t.uvSeams |= 1 << k;
                    if (i < j) {
                        ++seams;
                        seamLength += length(t.p[(k + 1) % 3] - t.p[(k + 2) % 3]);
                    }
                } else if (!seen[j]) {
                    stack.push_back(j);
                    seen[j] = true;
                }
            }
        }
    }
    if (model.sourceUvs)
        stats["texelsPerMeter"] = resolution * std::sqrt(coverage / areaM);
    stats.update({{"charts", charts},
                  {"seamEdges", seams},
                  {"seamLength_m", seamLength},
                  {"coverage", coverage},
                  {"subpixelTriangles", subpixel}});
}
} // namespace

Json unwrap(Model &model, int resolution, const UvSettings &uv) {
    if (model.triangles.empty() || resolution <= 0 || uv.padding < 0 || uv.padding >= resolution / 2)
        throw std::runtime_error("Invalid atlas dimensions or empty model");
    Json stats;
    auto faces = topology(model, stats);
    stats.update({{"uvMode", uv.mode}, {"padding", uv.padding}});
    model.sourceUvs = uv.mode == "preserve";
    if (model.sourceUvs) {
        loadSourceUvs(model);
        validateSource(model);
    } else {
        auto charts = project(model.triangles, faces, uv.mode == "smart", stats);
        packCharts(model, charts, resolution, uv, stats);
    }
    measure(model, faces, resolution, stats);
    return stats;
}
} // namespace patina
