#include "relief.hpp"
#include "occlusion.hpp"

#include <stdexcept>
#include <thread>

namespace patina {
namespace {
// Gradients are derivatives of metres of displacement with respect to world metres.
// Analytic derivatives keep the same grain across UV chart rotations and splits.
Vec3 grainSlope(Vec3 p, uint32_t seed, float period, float amplitude, float pixel) {
    Vec3 q = p / period;
    auto cell = [](float &x) {
        float k = std::floor(x);
        x -= k;
        if (std::abs(k) > 4294967296.f)
            k = std::fmod(k, 4294967296.f);
        return uint32_t(int64_t(k));
    };
    constexpr uint32_t X = 0x8da6b343u, Y = 0xd8163841u, Z = 0xcb1ab31fu;
    uint32_t key = seed + cell(q.x) * X + cell(q.y) * Y + cell(q.z) * Z;
    auto value = [&](uint32_t offset) {
        uint32_t h = key + offset;
        h = (h ^ (h >> 16)) * 0x7feb352du;
        h = (h ^ (h >> 15)) * 0x846ca68bu;
        return float((h ^ (h >> 16)) >> 8) * (2.f / 16777216.f) - 1;
    };
    auto smooth = [](float x) { return x * x * (3 - 2 * x); };
    auto deriv = [](float x) { return 6 * x * (1 - x); };
    float x = smooth(q.x), y = smooth(q.y), z = smooth(q.z);
    auto slice = [&](uint32_t offset) {
        float a = value(offset), b = value(offset + X), c = value(offset + Y), d = value(offset + Y + X);
        float top = a + x * (b - a), bottom = c + x * (d - c);
        return Vec3{(1 - y) * (b - a) + y * (d - c), bottom - top, top + y * (bottom - top)};
    };
    Vec3 a = slice(0), b = slice(Z), g = mix(a, b, z);
    g.z = b.z - a.z;
    float blur = pixel / period;
    return g * Vec3{deriv(q.x), deriv(q.y), deriv(q.z)} *
           (amplitude / period / (1 + blur * blur * blur * blur));
}

// Shallow hammer strikes in model space. Each dent has a quartic profile
// with zero slope at the lip. The jitter and radius keep every contributing
// centre among the eight grid vertices of the current cell.
constexpr float hammerPitch = .1f;
Vec3 hammerSlope(Vec3 p, uint32_t seed, float period, float depth, float pixel) {
    float fade = sat(2 - 2 * pixel / period);
    if (!fade)
        return {};
    Vec3 q = p / period;
    auto cell = [](float &x) {
        float i = std::floor(x);
        x -= i;
        return uint32_t(int64_t(std::fmod(i, 4294967296.f)));
    };
    constexpr uint32_t X = 0x8da6b343u, Y = 0xd8163841u, Z = 0xcb1ab31fu;
    uint32_t origin = seed + cell(q.x) * X + cell(q.y) * Y + cell(q.z) * Z;
    Vec3 slope{};
    for (int z = 0; z < 2; ++z)
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) {
                uint32_t h = origin + x * X + y * Y + z * Z;
                h = (h ^ (h >> 16)) * 0x7feb352du;
                h = (h ^ (h >> 15)) * 0x846ca68bu;
                h ^= h >> 16;
                auto jitter = [](uint32_t bits) { return (bits & 255) * (.48f / 255) - .24f; };
                Vec3 delta = q - Vec3{x + jitter(h), y + jitter(h >> 8), z + jitter(h >> 16)};
                float radius = .59f + .16f * ((h >> 24) / 255.f);
                float r2 = radius * radius;
                float lip = sat(1 - dot(delta, delta) / r2);
                slope += delta * (4 * lip / r2);
            }
    return slope * (depth / period * fade);
}

struct Detail {
    Vec3 slope{};
    float seam{}, cap{}, rim{};
};

// A compact quartic groove with height and derivative zero at the lip. Broaden
// subpixel features while reducing height to conserve their integrated profile.
void panel(Detail &d, const Finish &f, float x, float y, Vec3 u, Vec3 v, float weight, float pixel) {
    if (weight == 0 || f.panel_m <= pixel)
        return;
    float pitch = f.panel_m;
    x -= pitch * std::round(x / pitch);
    y -= pitch * std::round(y / pitch);
    float half = f.seam_m * .5f;
    float blur2 = .36f * pixel * pixel;
    weight *= sat((pitch / pixel - 1) * .5f);
    if (half > 0 && f.recess_m > 0) {
        float width2 = half * half + blur2, gain = half / std::sqrt(width2);
        float a = sat(1 - x * x / width2), b = sat(1 - y * y / width2);
        float gx = gain * a * a, gy = gain * b * b;
        // Smooth union avoids an extra-deep cut where grooves cross.
        d.seam += weight * (gx + gy - gx * gy) * sat(2 * f.recess_m / half);
        d.slope += (u * (x * a * (1 - gy)) + v * (y * b * (1 - gx))) *
                   (weight * 4 * f.recess_m * gain / width2);
    }
    if (f.rivet_m > 0 && f.rivet_height_m > 0) {
        float radius = f.rivet_m * .5f, radius2 = radius * radius + blur2;
        float inset = half + f.rivet_m;
        x -= std::copysign(inset, x);
        y -= std::copysign(inset, y);
        float dist2 = (x * x + y * y) / radius2;
        float gain = weight * radius * radius / radius2;
        float h = sat(1 - dist2);
        d.slope += (u * x + v * y) * (-4 * f.rivet_height_m * gain * h / radius2);
        d.cap += gain * h * h;
        d.rim += gain * sat(1 - std::abs(dist2 - 1) * 2);
    }
}

Detail evaluate(const Finish &f, Vec3 p, Vec3 n, float pixel) {
    Detail d;
    if (f.panel_m > 0) {
        // Triplanar blending keeps edges continuous over curved Sculta surfaces.
        constexpr Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
        Vec3 w = n * n;
        w = w * w;
        w = w / (w.x + w.y + w.z);
        Vec3 q = p - f.panel_offset_m;
        panel(d, f, q.y, q.z, Y, Z, w.x, pixel);
        panel(d, f, q.z, q.x, Z, X, w.y, pixel);
        panel(d, f, q.x, q.y, X, Y, w.z, pixel);
    }
    if (f.bump_m > 0) {
        d.slope += grainSlope(p, f.seed + 97, f.scale * .25f, f.bump_m * .65f, pixel);
        d.slope += grainSlope(p, f.seed + 647, f.scale * .083f, f.bump_m * .35f, pixel);
    }
    if (f.hammer_m > 0)
        d.slope += hammerSlope(p, f.seed + 2161, f.scale * hammerPitch, f.hammer_m, pixel);
    return d;
}

struct Frame {
    Vec3 p, n, t, b, dx, dy;
    float pixel;
    Vec3 weights;
};

Frame surface(const Triangle &face, int x, int y, int size) {
    Vec2 uv{(x + .5f) / size, (y + .5f) / size};
    auto area = [](Vec2 a, Vec2 b, Vec2 c) {
        return (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
    };
    auto &a = face.uv;
    double inv = 1. / area(a[0], a[1], a[2]);
    Vec3 w{sat(float(area(a[1], a[2], uv) * inv)), sat(float(area(a[2], a[0], uv) * inv)),
           sat(float(area(a[0], a[1], uv) * inv))};
    w = w / (w.x + w.y + w.z);
    auto interp = [&](const auto &v) { return v[0] * w.x + v[1] * w.y + v[2] * w.z; };
    Vec3 e = face.p[1] - face.p[0], f = face.p[2] - face.p[0];
    Vec3 dx = (e * (a[2].y - a[0].y) - f * (a[1].y - a[0].y)) * float(inv / size);
    Vec3 dy = (f * (a[1].x - a[0].x) - e * (a[2].x - a[0].x)) * float(inv / size);
    Vec3 n = normalize(interp(face.n));
    if (dot(n, n) == 0)
        n = normalize(cross(e, f));
    Vec3 t = interp(face.tangent);
    if (dot(t, t) == 0)
        t = dx;
    t = normalize(t - n * dot(n, t));
    Vec3 b = cross(n, t) * (interp(face.handedness) < 0 ? -1.f : 1.f);
    return {interp(face.p), n, t, b, dx, dy, std::sqrt((dot(dx, dx) + dot(dy, dy)) * .5f), w};
}

// Neighbor samples must stay on this UV island. In particular, a decal clipped at
// an island boundary must not turn into a ridge against the zero-filled gutter.
bool continuous(const Triangle &a, const Triangle &b) {
    if (a.part != b.part)
        return false;
    int shared = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (a.uv[i].x == b.uv[j].x && a.uv[i].y == b.uv[j].y && a.p[i].x == b.p[j].x &&
                a.p[i].y == b.p[j].y && a.p[i].z == b.p[j].z)
                ++shared;
    return shared >= 2;
}

Vec2 decalSlope(const Model &model, const std::vector<int> &owner, const std::vector<float> &h, int x,
                int y, int size, const Frame &frame) {
    int i = y * size + x;
    auto valid = [&](int j) {
        int id = owner[j];
        return id == owner[i] || (id >= 0 && continuous(model.triangles[owner[i]], model.triangles[id]));
    };
    auto diff = [&](int coord, int step) {
        bool left = coord > 0 && valid(i - step);
        bool right = coord + 1 < size && valid(i + step);
        return (h[right ? i + step : i] - h[left ? i - step : i]) * (left && right ? .5f : 1.f);
    };
    float xDiff = diff(x, 1), yDiff = diff(y, size);
    // The atlas can be sheared or anisotropic. Invert the full per-texel Jacobian
    // to convert the two finite differences into slopes along tangent and bitangent.
    float a = dot(frame.dx, frame.t), b = dot(frame.dx, frame.b);
    float c = dot(frame.dy, frame.t), d = dot(frame.dy, frame.b), det = a * d - b * c;
    if (std::abs(det) <= 1.e-7f * frame.pixel * frame.pixel)
        return {};
    return {(d * xDiff - b * yDiff) / det, (a * yDiff - c * xDiff) / det};
}

// Estimate the blocked hemisphere from the steepest nearby rise in each
// direction. Sample the composed decal heights, never the shaded base color.
float reliefVisibility(const Model &model, const std::vector<int> &owner, const std::vector<float> &h,
                       int x, int y, int size, const Frame &frame, float radius) {
    int center = y * size + x;
    float blocked = 0;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy)
                continue;
            float pitch = length(frame.dx * float(dx) + frame.dy * float(dy));
            if (pitch <= 0)
                continue;
            float horizon = 0;
            int previous = owner[center];
            // Space distant taps farther apart. Stay on the same chart and
            // use physical distance even where the UV axes have unequal scale.
            for (int r = 1; r * pitch < radius; r += std::max(1, r / 2)) {
                int u = x + dx * r, v = y + dy * r;
                if (u < 0 || u >= size || v < 0 || v >= size)
                    break;
                int i = v * size + u;
                int face = owner[i];
                if (face < 0 || (face != previous &&
                    !continuous(model.triangles[previous], model.triangles[face])))
                    break;
                previous = face;
                float rise = h[i] - h[center];
                if (rise <= 0)
                    continue;
                float distance = pitch * r;
                float fade = 1 - distance / radius;
                horizon = std::max(horizon, fade * rise / std::sqrt(rise * rise + distance * distance));
            }
            blocked += horizon;
        }
    return 1 - blocked / 8;
}

struct ProjectionCounts {
    int hits{}, misses{}, changed{}, crossPart{};

    void add(const ProjectionCounts &other) {
        hits += other.hits;
        misses += other.misses;
        changed += other.changed;
        crossPart += other.crossPart;
    }

    Json report() const {
        int samples = hits + misses;
        return {{"hitTexels", hits},
                {"missedTexels", misses},
                {"changedTexels", changed},
                {"crossPartTexels", crossPart},
                {"missFraction", samples ? Json(double(misses) / samples) : Json(nullptr)}};
    }
};

struct Counts {
    std::vector<ProjectionCounts> projection;
    float minDisplacement{}, maxDisplacement{};
    int seams{}, rivets{}, bump{}, hammer{}, decals{}, perturbed{}, undersampled{};
};

Json projectionReport(const Model &model, const std::vector<Counts> &counts) {
    // One path may span several GLB primitives. Merge them before checking a part's budget.
    std::map<std::string, ProjectionCounts> paths;
    ProjectionCounts total;
    for (size_t i = 0; i < model.parts.size(); ++i) {
        auto &part = paths[model.parts[i].path];
        for (auto &job : counts) {
            part.add(job.projection[i]);
            total.add(job.projection[i]);
        }
    }
    if (!total.hits)
        throw std::invalid_argument("No high_source hits. Check alignment, cage_m and match_parts.");
    auto report = total.report();
    auto &byPart = report["byPart"] = Json::object();
    for (auto &[path, part] : paths)
        byPart[path] = part.report();
    return report;
}

// The texel footprint is affine within a triangle. Attribute each failed test to
// the last layer that supplied its width, even when other layers override color.
void recommendations(const Model &model, const Recipe &recipe, const Maps &maps,
                     const std::vector<int> &owner, Json &report) {
    struct Issue {
        float current{}, needed{};
        size_t texels{};
    };
    using Key = std::tuple<int, std::string, std::string>;
    std::map<Key, Issue> issues;
    // Several parts may inherit a single setting. Choose a width that covers
    // the worst footprint, and validate the combined change against all panels.
    struct Target {
        double seam{}, rivet{}, scale{};
    };
    std::array<Target, 129> targets{};
    std::vector<int> counts(model.triangles.size());
    for (size_t i = 0; i < owner.size(); ++i)
        if (owner[i] >= 0 && maps.review.rgb[3 * i + 2])
            ++counts[owner[i]];
    for (size_t i = 0; i < counts.size(); ++i) {
        if (!counts[i])
            continue;
        const auto &t = model.triangles[i];
        const auto &f = recipe.finishes[i];
        const auto &path = model.parts[t.part].path;
        float limit = 2 * surface(t, 0, 0, recipe.resolution).pixel;
        auto add = [&](const char *field, int layer, float value, float minimum) {
            if (value >= minimum)
                return;
            auto &issue = issues[{layer, path, field}];
            issue.current = value;
            issue.needed = std::max(issue.needed, minimum);
            issue.texels += counts[i];
            auto &target = targets[layer];
            auto &width = std::string_view(field) == "seam_m"    ? target.seam
                          : std::string_view(field) == "rivet_m" ? target.rivet
                                                                 : target.scale;
            width = std::max(width, std::ceil(double(minimum) * 100000.) / 100000.);
        };
        if (f.panel_m > 0 && f.recess_m > 0 && f.seam_m > 0)
            add("seam_m", f.seamLayer, f.seam_m, limit);
        if (f.panel_m > 0 && f.rivet_height_m > 0 && f.rivet_m > 0)
            add("rivet_m", f.rivetLayer, f.rivet_m, limit);
        if (f.hammer_m > 0)
            add("scale_m", f.scaleLayer, f.scale, limit / hammerPitch);
        else if (f.bump_m > 0)
            add("scale_m", f.scaleLayer, f.scale, 4 * limit);
    }
    bool fits = true;
    for (const auto &f : recipe.finishes) {
        float seam = std::max(f.seam_m, float(targets[f.seamLayer].seam));
        float rivet = std::max(f.rivet_m, float(targets[f.rivetLayer].rivet));
        if ((f.panel_m > 0 && seam + 4 * rivet >= f.panel_m) || targets[f.scaleLayer].scale > 10000)
            fits = false;
    }
    auto &details = report["undersampledByPart"] = Json::array();
    for (const auto &[key, issue] : issues) {
        auto &[layer, path, field] = key;
        double minimum = std::ceil(double(issue.needed) * 100000.) / 100000.;
        Json entry = {{"path", path},
                      {"field", field},
                      {"value_m", issue.current},
                      {"suggested_m", minimum},
                      {"texels", issue.texels}};
        if (layer) {
            auto address = "@layer:" + std::to_string(layer - 1);
            entry["layer"] = recipe.matches.at(layer - 1).value("name", address);
            entry["layerIndex"] = layer - 1;
            if (fits)
                entry["code"] = "set " + address + " " + field + "=" + Json(minimum).dump();
        } else
            entry["layer"] = "default";
        details.push_back(std::move(entry));
    }
    std::string edits;
    for (size_t layer = 1; layer < targets.size(); ++layer) {
        auto &t = targets[layer];
        if (!t.seam && !t.rivet && !t.scale)
            continue;
        if (!edits.empty())
            edits += '\n';
        edits += "set @layer:" + std::to_string(layer - 1);
        if (t.seam)
            edits += " seam_m=" + Json(t.seam).dump();
        if (t.rivet)
            edits += " rivet_m=" + Json(t.rivet).dump();
        if (t.scale)
            edits += " scale_m=" + Json(t.scale).dump();
    }
    if (fits && !edits.empty())
        report["suggestedCode"] = edits;
    if (!fits)
        report["samplingHint"] = "Increase resolution or panel_m before widening detail.";
    else if (targets[0].scale || targets[0].seam)
        report["samplingHint"] = "Set explicit widths for defaults on the affected parts.";
}
} // namespace

void relief(const Model &model, const Recipe &recipe, Maps &maps, const std::vector<int> &owner,
            const std::vector<float> &decalHeight, const Bytes &deposits, Json &diagnostics) {
    int size = recipe.resolution;
    if (owner.size() != size_t(size) * size || maps.normal.rgb.size() != 3 * owner.size() ||
        (!decalHeight.empty() && decalHeight.size() != owner.size()) ||
        (!deposits.empty() && deposits.size() != owner.size()))
        throw std::runtime_error("Mismatched relief buffers");
    auto jobs = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    const auto &projection = recipe.projection;
    auto projector = projection.high ? normalProjector(model, *projection.high, projection.distance,
                                                       projection.matchParts)
                                     : nullptr;
    std::vector<Counts> counts(jobs);
    if (projector) {
        maps.projectionIssues.resize(owner.size());
        maps.displacement.assign(owner.size(), displacementZero);
        for (auto &job : counts) {
            job.projection.resize(model.parts.size());
            job.minDisplacement = projection.distance;
            job.maxDisplacement = -projection.distance;
        }
    }
    auto worker = [&](int job) {
        auto count = std::move(counts[job]);
        for (int y = job; y < size; y += jobs)
            for (int x = 0; x < size; ++x) {
                int index = owner[y * size + x];
                auto out = maps.normal.at(x, y);
                out[0] = out[1] = 128;
                out[2] = 255;
                if (index < 0)
                    continue;
                const Finish &f = recipe.finishes[index];
                if (!projector && !f.panel_m && !f.bump_m && !f.hammer_m && decalHeight.empty())
                    continue;
                Frame frame = surface(model.triangles[index], x, y, size);
                auto detail = evaluate(f, frame.p, frame.n, frame.pixel);
                Vec2 decal{};
                if (!decalHeight.empty())
                    decal = decalSlope(model, owner, decalHeight, x, y, size, frame);
                Vec3 n = normalize(Vec3{-dot(detail.slope, frame.t) - decal.x,
                                        -dot(detail.slope, frame.b) - decal.y, 1});
                if (projector) {
                    int part = model.triangles[index].part;
                    auto &rays = count.projection[part];
                    auto hit =
                        projector->sample(frame.p, frame.n, model.triangles[index], frame.weights);
                    if (hit.part < 0) {
                        ++rays.misses;
                        maps.projectionIssues[y * size + x] = ProjectionIssue::Miss;
                    } else {
                        ++rays.hits;
                        // Keep geometric displacement separate from finish-only normal detail.
                        count.minDisplacement = std::min(count.minDisplacement, hit.displacement);
                        count.maxDisplacement = std::max(count.maxDisplacement, hit.displacement);
                        auto code =
                            std::lround(hit.displacement / projection.distance * displacementRange);
                        maps.displacement[y * size + x] = uint16_t(displacementZero + code);
                        if (!projection.matchParts &&
                            model.parts[part].path != projection.high->parts[hit.part].path) {
                            ++rays.crossPart;
                            maps.projectionIssues[y * size + x] = ProjectionIssue::CrossPart;
                        }
                        auto high = hit.normal;
                        Vec3 base{dot(high, frame.t), dot(high, frame.b), dot(high, frame.n)};
                        rays.changed += base.z < .99999f;
                        // Reorient the procedural normal from +Z onto the transferred normal.
                        Vec3 axis = base + Vec3{0, 0, 1};
                        Vec3 reflected{-n.x, -n.y, n.z};
                        n = normalize(axis * (dot(axis, reflected) / axis.z) - reflected);
                    }
                }
                auto encode = [](float v) { return uint8_t(sat(v * .5f + .5f) * 255 + .5f); };
                out[0] = encode(n.x);
                out[1] = encode(n.y);
                out[2] = encode(n.z);
                if (recipe.reliefAoRadius > 0 && !decalHeight.empty()) {
                    float visibility = reliefVisibility(model, owner, decalHeight, x, y, size, frame,
                                                        recipe.reliefAoRadius);
                    auto &ao = maps.orm.at(x, y)[0];
                    ao = uint8_t(ao * visibility + .5f);
                }
                if (detail.seam || detail.rim || detail.cap) {
                    float shade = 1 - .22f * detail.seam - .10f * detail.rim + .035f * detail.cap;
                    if (!deposits.empty()) {
                        // Dirt settles in panel cuts and around the rivet, leaving its crown clean.
                        float recess = sat(2.8f * detail.seam + .92f * detail.rim);
                        float trapped = deposits[y * size + x] / 255.f * recess;
                        shade *= 1 - .73f * trapped;
                        auto *orm = maps.orm.at(x, y);
                        orm[1] = uint8_t(std::lerp(float(orm[1]), 212.f, trapped) + .5f);
                        orm[2] = uint8_t(orm[2] * (1 - trapped) + .5f);
                    }
                    auto color = maps.base.at(x, y);
                    for (int k = 0; k < 3; ++k)
                        color[k] = uint8_t(std::min(255.f, color[k] * shade + .5f));
                    auto &ao = maps.orm.at(x, y)[0];
                    ao = uint8_t(ao * (1 - .4f * detail.seam - .2f * detail.rim) + .5f);
                }
                count.seams += detail.seam > .004f;
                count.rivets += detail.cap + detail.rim > .004f;
                count.bump += f.bump_m > 0;
                count.hammer += f.hammer_m > 0;
                count.decals += decal.x != 0 || decal.y != 0;
                count.perturbed += out[0] != 128 || out[1] != 128 || out[2] != 255;
                float limit = 2 * frame.pixel;
                bool undersampled =
                    (f.panel_m > 0 && ((f.recess_m > 0 && f.seam_m > 0 && f.seam_m < limit) ||
                                       (f.rivet_height_m > 0 && f.rivet_m > 0 && f.rivet_m < limit))) ||
                    (f.bump_m > 0 && f.scale * .25f < limit) ||
                    (f.hammer_m > 0 && f.scale * hammerPitch < limit);
                if (undersampled) {
                    maps.review.at(x, y)[2] = 255;
                    ++count.undersampled;
                }
            }
        counts[job] = std::move(count);
    };
    {
        std::vector<std::jthread> threads;
        for (int j = 1; j < jobs; ++j)
            threads.emplace_back(worker, j);
        worker(0);
    }
    auto sum = [&](int Counts::*field) {
        int total = 0;
        for (auto &c : counts)
            total += c.*field;
        return total;
    };
    if (projector) {
        diagnostics["projection"] = projectionReport(model, counts);
        float lo = projection.distance, hi = -projection.distance;
        for (const auto &job : counts) {
            lo = std::min(lo, job.minDisplacement);
            hi = std::max(hi, job.maxDisplacement);
        }
        diagnostics["displacement"] = {
            {"format", "gray16"},
            {"bitDepth", 16},
            {"zeroCode", displacementZero},
            {"metersPerCode", double(projection.distance) / displacementRange},
            {"min_m", lo},
            {"max_m", hi}};
    }
    diagnostics["relief"] = {{"seamTexels", sum(&Counts::seams)},
                             {"rivetTexels", sum(&Counts::rivets)},
                             {"bumpTexels", sum(&Counts::bump)},
                             {"hammerTexels", sum(&Counts::hammer)},
                             {"decalSlopeTexels", sum(&Counts::decals)},
                             {"perturbedTexels", sum(&Counts::perturbed)},
                             {"undersampledTexels", sum(&Counts::undersampled)}};
    if (sum(&Counts::undersampled))
        recommendations(model, recipe, maps, owner, diagnostics);
}
} // namespace patina
