#include "occlusion.hpp"
#include "occlusion_opencl.hpp"

#include <atomic>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <map>
#include <stdexcept>
#include <thread>

namespace patina {
namespace {
struct Facet {
    Vec3 p, a, b;
    int id;

    float squaredDistance(Vec3 point) const {
        // Project to the plane when inside the triangle, otherwise test its three segments.
        Vec3 q = point - p, n = cross(a, b);
        float u = dot(cross(q, b), n), v = dot(cross(a, q), n);
        if (u >= 0 && v >= 0 && u + v <= dot(n, n)) {
            float h = dot(n, q);
            return h * h / dot(n, n);
        }
        auto segment = [](Vec3 r, Vec3 edge) {
            Vec3 d = r - edge * sat(dot(r, edge) / dot(edge, edge));
            return dot(d, d);
        };
        return std::min({segment(q, a), segment(q, b), segment(q - a, b - a)});
    }

    float center(int axis) const {
        Vec3 c = p + (a + b) * (1.f / 3.f);
        return axis == 0 ? c.x : axis == 1 ? c.y : c.z;
    }

    // Both sides of the surface cast occlusion.
    float hit(Vec3 origin, Vec3 direction, float limit, Vec3 *weights = nullptr) const {
        Vec3 h = cross(direction, b);
        float det = dot(a, h);
        if (det == 0)
            return limit;
        Vec3 s = origin - p;
        float u = dot(s, h) / det;
        if (u < 0 || u > 1)
            return limit;
        Vec3 q = cross(s, a);
        float v = dot(direction, q) / det;
        if (v < 0 || u + v > 1)
            return limit;
        float t = dot(b, q) / det;
        if (!(t > 0 && t < limit))
            return limit;
        if (weights)
            *weights = {1 - u - v, u, v};
        return t;
    }
};

struct Node {
    Vec3 lo, hi;
    int first, count; // A run of facets, or two adjacent child nodes when count is zero.

    void include(Vec3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    bool intersects(Vec3 origin, Vec3 inverse, float limit, Vec3 pad) const {
        Vec3 a = (lo - origin - pad) * inverse, b = (hi - origin + pad) * inverse;
        float nearT = std::max(std::min(a.x, b.x), std::max(std::min(a.y, b.y), std::min(a.z, b.z)));
        float farT = std::min(std::max(a.x, b.x), std::min(std::max(a.y, b.y), std::max(a.z, b.z)));
        return nearT <= farT && nearT < limit && farT > 0;
    }
};

class BVH : public DistanceField {
    std::vector<Facet> facets;
    std::vector<Node> nodes;

    void split(int index, int first, int count) {
        Node n{facets[first].p, facets[first].p, first, count};
        for (int i = first; i < first + count; ++i) {
            const auto &f = facets[i];
            n.include(f.p);
            n.include(f.p + f.a);
            n.include(f.p + f.b);
        }
        if (count > 4) {
            Vec3 extent = n.hi - n.lo;
            int axis = extent.z > std::max(extent.x, extent.y) ? 2 : int(extent.y > extent.x);
            auto begin = facets.begin() + first;
            std::nth_element(
                begin, begin + count / 2, begin + count,
                [axis](const Facet &a, const Facet &b) { return a.center(axis) < b.center(axis); });
            n.count = 0;
            n.first = int(nodes.size());
            nodes.resize(nodes.size() + 2);
            split(n.first, first, count / 2);
            split(n.first + 1, first + count / 2, count - count / 2);
        }
        nodes[index] = n;
    }

  public:
    explicit BVH(const Model &model, const std::vector<int> *ids = nullptr) {
        size_t count = ids ? ids->size() : model.triangles.size();
        facets.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            int id = ids ? (*ids)[i] : int(i);
            const auto &t = model.triangles[id];
            facets.push_back({t.p[0], t.p[1] - t.p[0], t.p[2] - t.p[0], id});
        }
        nodes.resize(1);
        split(0, 0, int(facets.size()));
    }

    float distance(Vec3 p, float limit) const override {
        int stack[32] = {0}, pending = 1;
        float best = limit * limit;
        while (pending) {
            const auto &n = nodes[stack[--pending]];
            Vec3 d = p - Vec3{std::clamp(p.x, n.lo.x, n.hi.x), std::clamp(p.y, n.lo.y, n.hi.y),
                              std::clamp(p.z, n.lo.z, n.hi.z)};
            if (dot(d, d) >= best)
                continue;
            if (n.count) {
                for (int i = n.first; i < n.first + n.count; ++i)
                    best = std::min(best, facets[i].squaredDistance(p));
            } else {
                stack[pending++] = n.first;
                stack[pending++] = n.first + 1;
            }
        }
        return std::sqrt(best);
    }

    template <class Visit>
    float trace(Vec3 origin, Vec3 direction, float radius, Visit visit, Vec3 pad = {}) const {
        auto inv = [](float d) { return d == 0 ? 1.e30f : 1.f / d; };
        Vec3 inverse{inv(direction.x), inv(direction.y), inv(direction.z)};
        // Median splits bound depth by the bit width of the facet count.
        int stack[32] = {0};
        int pending = 1;
        float limit = radius;
        while (pending) {
            const auto &n = nodes[stack[--pending]];
            if (!n.intersects(origin, inverse, limit, pad))
                continue;
            if (!n.count) {
                stack[pending++] = n.first;
                stack[pending++] = n.first + 1;
            } else {
                for (int i = n.first; i < n.first + n.count; ++i)
                    limit = visit(facets[i], limit);
            }
        }
        return limit;
    }

    float trace(Vec3 origin, Vec3 direction, int self, float radius) const {
        return trace(origin, direction, radius, [&](const Facet &f, float limit) {
            return f.id == self ? limit : f.hit(origin, direction, limit);
        });
    }

#ifdef PATINA_OPENCL
    // Flatten in CPU traversal order. On a miss, jump over the entire subtree
    // without keeping a private stack per GPU work item.
    std::vector<float> traceGpu(const std::vector<Vec3> &rays, float radius, size_t pixels,
                                const PrepareFrames &prepare) const {
        static_assert(sizeof(Facet) == 40 && offsetof(Facet, id) == 36);
        std::vector<LinearNode> linear;
        linear.reserve(nodes.size());
        auto append = [&](auto &visit, int i) -> void {
            const auto &n = nodes[i];
            size_t index = linear.size();
            linear.push_back({n.lo, n.hi, n.first, n.first + n.count});
            if (!n.count) {
                visit(visit, n.first + 1);
                visit(visit, n.first);
                linear[index].first = -1;
                linear[index].end = int(linear.size());
            }
        };
        append(append, 0);
        return traceOpenCL(linear, std::as_bytes(std::span(facets)), rays, radius, pixels, prepare);
    }
#endif
};

// Solve in the donor's coordinate frame to keep the 16-bit height accurate even
// far from the origin. On an edge retry, also check containment and return weights.
double preciseHit(const Triangle &low, Vec3 w, const Triangle &high, Vec3 direction, Vec3 *weights) {
    using Point = std::array<double, 3>;
    auto local = [&](Vec3 v) -> Point {
        auto a = high.p[0];
        return {double(v.x) - a.x, double(v.y) - a.y, double(v.z) - a.z};
    };
    auto det = [](Point a, Point b, Point c) {
        return a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
               a[2] * (b[0] * c[1] - b[1] * c[0]);
    };
    // Solve p + t*d = u*a + v*b for the signed distance and the two
    // donor coordinates. Keeping p on the low face avoids subtracting the cage.
    Point a = local(high.p[1]), b = local(high.p[2]), d{direction.x, direction.y, direction.z};
    double denom = det(a, d, b);
    if (denom == 0)
        return std::numeric_limits<double>::infinity();
    Point p = local(low.p[0]), q = local(low.p[1]), r = local(low.p[2]);
    double sum = double(w.x) + w.y + w.z;
    for (int i = 0; i < 3; ++i)
        p[i] = (p[i] * w.x + q[i] * w.y + r[i] * w.z) / sum;
    if (weights) {
        double u = det(p, d, b) / denom, v = det(d, p, a) / denom;
        constexpr double epsilon = 1e-10; // Barycentric roundoff, independent of model scale.
        if (u < -epsilon || v < -epsilon || u + v > 1 + epsilon)
            return std::numeric_limits<double>::infinity();
        *weights = {float(1 - u - v), float(u), float(v)};
    }
    return det(b, p, a) / denom;
}

class Projector final : public NormalProjector {
    const Model &high;
    BVH tree;
    float distance;
    std::vector<int> lowKeys, highKeys;

  public:
    Projector(const Model &low, const Model &detail, float range, bool match)
        : high(detail), tree(detail), distance(range) {
        if (match) {
            std::map<std::string, int> keys;
            for (const auto &part : low.parts)
                lowKeys.push_back(keys.try_emplace(part.path, int(keys.size())).first->second);
            for (const auto &part : high.parts) {
                auto it = keys.find(part.path);
                highKeys.push_back(it == keys.end() ? -1 : it->second);
            }
        }
    }

    NormalHit sample(Vec3 position, Vec3 normal, const Triangle &face, Vec3 weights) const override {
        // Cast from the outer cage so raised details win over their backing surface.
        Vec3 origin = position + normal * distance;
        Vec3 direction = normal * -1;
        NormalHit result;
        const Triangle *donor = nullptr;
        auto matches = [&](const Triangle &t) {
            return lowKeys.empty() || lowKeys[face.part] == highKeys[t.part];
        };
        auto accept = [&](const Triangle &t, Vec3 w, float displacement) {
            auto n = normalize(t.n[0] * w.x + t.n[1] * w.y + t.n[2] * w.z);
            if (dot(n, normal) <= 0)
                return false;
            donor = &t;
            result = {n, t.part, displacement};
            return true;
        };
        tree.trace(origin, direction, distance * 2, [&](const Facet &f, float limit) {
            const Triangle &t = high.triangles[f.id];
            if (!matches(t))
                return limit;
            Vec3 w;
            float hit = f.hit(origin, direction, limit, &w);
            return hit < limit && accept(t, w, distance - hit) ? hit : limit;
        });
        if (donor) {
            // Refine only the winning hit, without altering donor selection or normals.
            double hit = preciseHit(face, weights, *donor, direction, nullptr);
            if (std::abs(hit) < distance)
                result.displacement = float(-hit);
        } else {
            // Pad only the broad-phase boxes. The signed distance from the
            // low surface must still be strictly inside the original cage.
            float pad = 8 * std::numeric_limits<float>::epsilon() * (length(position) + distance);
            double best = distance;
            tree.trace(origin, direction, distance * 2,
                       [&](const Facet &f, float limit) {
                           const auto &t = high.triangles[f.id];
                           if (!matches(t))
                               return limit;
                           Vec3 w;
                           double hit = preciseHit(face, weights, t, direction, &w);
                           // preciseHit already measures from the low surface, along -normal.
                           if (hit > -distance && hit < best && accept(t, w, float(-hit)))
                               best = hit;
                           return limit;
                       },
                       {pad, pad, pad});
        }
        return result;
    }
};

// Conservative edge samples may be outside the exact triangle. Clamp them onto the
// surface instead of casting from the extrapolated plane.
Vec3 weights(const std::array<Vec2, 3> &uv, Vec2 p) {
    auto area = [](Vec2 a, Vec2 b, Vec2 c) {
        return (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
    };
    double total = area(uv[0], uv[1], uv[2]);
    auto weight = [&](int i) { return sat(float(area(uv[(i + 1) % 3], uv[(i + 2) % 3], p) / total)); };
    Vec3 w{weight(0), weight(1), weight(2)};
    return w / (w.x + w.y + w.z);
}

RayFrame rayFrame(const Triangle &t, int id, Vec2 uv, uint32_t pixel, float radius) {
    Vec3 w = weights(t.uv, uv);
    Vec3 p = t.p[0] * w.x + t.p[1] * w.y + t.p[2] * w.z;
    Vec3 n = normalize(t.n[0] * w.x + t.n[1] * w.y + t.n[2] * w.z);
    Vec3 face = normalize(cross(t.p[1] - t.p[0], t.p[2] - t.p[0]));
    if (dot(face, n) < 0)
        face = -face;
    if (dot(n, n) == 0)
        n = face;
    float bias = std::max(radius * 1.e-4f, length(p) * 1.e-6f);
    p += face * bias;

    // Rotate a fixed cosine-weighted spiral per pixel to break up sampling bands.
    // No random stream is shared between worker threads.
    pixel = (pixel ^ (pixel >> 16)) * 0x7feb352du;
    pixel = (pixel ^ (pixel >> 15)) * 0x846ca68bu;
    float angle = float(pixel >> 8) * (2.f * std::numbers::pi_v<float> / 16777216.f);
    Vec3 u = normalize(cross(n, std::abs(n.y) < .9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    Vec3 v = cross(n, u);
    Vec3 x = u * std::cos(angle) + v * std::sin(angle), y = cross(n, x);
    return {p, id, x, y, n};
}

template <class Process> void parallelRows(int rows, Process process) {
    std::atomic<int> row{0};
    auto worker = [&] {
        for (;;) {
            int y = row.fetch_add(1, std::memory_order_relaxed);
            if (y >= rows)
                break;
            process(y);
        }
    };
    std::vector<std::jthread> workers;
    for (unsigned i = 1; i < std::min(8u, std::thread::hardware_concurrency()); ++i)
        workers.emplace_back(worker);
    worker();
}
} // namespace

std::unique_ptr<NormalProjector> normalProjector(const Model &low, const Model &high, float distance,
                                                 bool matchParts) {
    return std::make_unique<Projector>(low, high, distance, matchParts);
}

std::shared_ptr<const DistanceField> distanceField(const Model &model, const std::vector<int> &ids) {
    if (ids.empty())
        throw std::invalid_argument("near_part matched no triangles");
    return std::make_shared<BVH>(model, &ids);
}

void occlusion(const Model &model, Image &orm, const std::vector<int> &owner, float radius, int samples,
               Image *raw) {
    if (samples <= 0 || radius <= 0 || model.triangles.empty())
        return;
    if (owner.size() != size_t(orm.width) * orm.height)
        throw std::runtime_error("Invalid occlusion coverage buffer");
    const char *setting = std::getenv("PATINA_AO_BACKEND");
    std::string_view backend = setting && *setting ? setting : "cpu";
    if (backend != "cpu" && backend != "auto" && backend != "opencl")
        throw std::invalid_argument("PATINA_AO_BACKEND must be cpu, auto or opencl");
#ifndef PATINA_OPENCL
    if (backend == "opencl")
        throw std::runtime_error("OpenCL AO is unavailable in this build. Rebuild with -DPATINA_OPENCL=ON");
#endif
    BVH tree(model);
    std::vector<Vec3> rays;
    for (int i = 0; i < samples; ++i) {
        float r2 = (i + .5f) / samples, angle = i * 2.39996323f;
        rays.push_back(
            {std::sqrt(r2) * std::cos(angle), std::sqrt(r2) * std::sin(angle), std::sqrt(1 - r2)});
    }
    auto frame = [&](int x, int y, int index) {
        int id = owner[index];
        Vec2 uv{(x + .5f) / orm.width, (y + .5f) / orm.height};
        return rayFrame(model.triangles[id], id, uv, index, radius);
    };
    std::vector<float> sums;
#ifdef PATINA_OPENCL
    // Startup dominated small CLI bakes on the test GPU. Use the upper bound
    // on ray count to avoid a separate coverage scan.
    if (backend == "opencl" || (backend == "auto" && owner.size() * rays.size() >= 1024 * 1024)) {
        auto prepare = [&](size_t start, std::span<RayFrame> frames) {
            parallelRows(int((frames.size() + orm.width - 1) / orm.width), [&](int row) {
                int begin = row * orm.width, end = std::min(begin + orm.width, int(frames.size()));
                for (int i = begin; i < end; ++i) {
                    int pixel = int(start) + i;
                    frames[i] = owner[pixel] < 0 ? RayFrame{}
                                                 : frame(pixel % orm.width, pixel / orm.width, pixel);
                }
            });
        };
        try {
            // Only apply AO after every tile succeeds. Retrying a partial
            // result would multiply painted occlusion twice.
            sums = tree.traceGpu(rays, radius, owner.size(), prepare);
        } catch (const std::exception &) {
            if (backend == "opencl")
                throw;
        }
    }
#endif
    parallelRows(orm.height, [&](int y) {
        for (int x = 0; x < orm.width; ++x) {
            int index = y * orm.width + x;
            if (owner[index] < 0)
                continue;
            float sum = 0;
            if (!sums.empty())
                sum = sums[index];
            else {
                auto f = frame(x, y, index);
                for (Vec3 r : rays)
                    sum += tree.trace(f.origin, f.x * r.x + f.y * r.y + f.normal * r.z, f.self, radius);
            }
            // Linear distance falloff. Hits at the radius have no effect.
            float factor = sat(sum / (radius * float(rays.size())));
            if (raw)
                std::fill_n(raw->at(x, y), 3, uint8_t(255 * factor + .5f));
            auto &ao = orm.rgb[index * 3];
            ao = uint8_t(ao * factor + .5f);
        }
    });
}
} // namespace patina
