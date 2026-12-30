#include "patina.hpp"
#include "skybox.hpp"
#include "color.hpp"

#include <limits>
#include <stdexcept>

namespace patina {
namespace {
constexpr Vec3 white{1, 1, 1};
constexpr float empty = -std::numeric_limits<float>::infinity();

// Orthographic cameras keep the scale consistent from nose to tail. Depth increases
// towards the eye and has the same units as x and y in image space.
struct Camera {
    Vec3 eye, right, down;
    Vec2 center;
    float scale;
    int size;

    Camera(const Model &model, Vec3 direction, int pixels) : eye(normalize(direction)), size(pixels) {
        const Vec3 up = std::abs(eye.y) > .99f ? Vec3{0, 0, -1} : Vec3{0, 1, 0};
        right = normalize(cross(up, eye));
        down = cross(right, eye);
        Vec2 lo{-empty, -empty}, hi{empty, empty};
        for (const auto &t : model.triangles)
            for (const auto &p : t.p) {
                float x = dot(right, p), y = dot(down, p);
                lo = {std::min(lo.x, x), std::min(lo.y, y)};
                hi = {std::max(hi.x, x), std::max(hi.y, y)};
            }
        scale = .90f * size / std::max({hi.x - lo.x, hi.y - lo.y, 1.e-10f});
        center = {(.5f * (size - 1)) - .5f * scale * (lo.x + hi.x),
                  (.5f * (size - 1)) - .5f * scale * (lo.y + hi.y)};
    }

    Vec3 project(Vec3 p) const {
        return {center.x + dot(right, p) * scale, center.y + dot(down, p) * scale, dot(eye, p) * scale};
    }
};

struct Hit {
    const Triangle *triangle = nullptr;
    float u{}, v{};
};

// Reuse the depth pass for shadow mapping. Shade only the frontmost triangle at
// each sample, so models with layered internal components stay inexpensive.
std::vector<float> raster(const Model &model, const Camera &camera, Hit *hits = nullptr) {
    int size = camera.size;
    std::vector<float> depth(size * size, empty);
    for (const auto &t : model.triangles) {
        Vec3 a = camera.project(t.p[0]), b = camera.project(t.p[1]), c = camera.project(t.p[2]);
        Vec3 ab = b - a, ac = c - a;
        float det = ab.x * ac.y - ab.y * ac.x;
        if (std::abs(det) < 1.e-8f)
            continue;
        int x0 = std::max(0, int(std::ceil(std::min({a.x, b.x, c.x}))));
        int x1 = std::min(size - 1, int(std::max({a.x, b.x, c.x})));
        int y0 = std::max(0, int(std::ceil(std::min({a.y, b.y, c.y}))));
        int y1 = std::min(size - 1, int(std::max({a.y, b.y, c.y})));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                float u = ((x - a.x) * ac.y - (y - a.y) * ac.x) / det;
                float v = ((y - a.y) * ab.x - (x - a.x) * ab.y) / det;
                if (u < -1.e-6f || v < -1.e-6f || u + v > 1.000001f)
                    continue;
                float z = a.z + u * ab.z + v * ac.z;
                int i = y * size + x;
                if (z > depth[i]) {
                    depth[i] = z;
                    if (hits)
                        hits[i] = {&t, u, v};
                }
            }
    }
    return depth;
}

struct Shadow {
    Camera light;
    std::vector<float> depth;

    Shadow(const Model &model, Vec3 direction, int size)
        : light(model, direction, std::clamp(size, 768, 2048)), depth(raster(model, light)) {}

    float visibility(Vec3 p, Vec3 n) const {
        // Offset in world space along the normal to avoid striping at grazing angles.
        Vec3 q = light.project(p + n * (1.8f / light.scale));
        int x = int(q.x + .5f), y = int(q.y + .5f);
        if (x < 1 || x >= light.size - 1 || y < 1 || y >= light.size - 1)
            return 1;
        float lit = 0;
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
                lit += sat(1.5f + q.z - depth[(y + j) * light.size + x + i]);
        return lit / 9;
    }
};

Vec3 bilinear(int width, int height, Vec2 uv, auto read) {
    float x = std::clamp(width * uv.x - .5f, 0.f, float(width - 1));
    float y = std::clamp(height * uv.y - .5f, 0.f, float(height - 1));
    int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
    return mix(mix(read(x0, y0), read(x1, y0), x - x0), mix(read(x0, y1), read(x1, y1), x - x0), y - y0);
}

Vec3 sample(const Image &image, Vec2 uv, bool srgb) {
    return bilinear(image.width, image.height, uv, [&](int x, int y) {
        auto p = image.at(x, y);
        return srgb ? readSrgb(p) : Vec3{p[0] / 255.f, p[1] / 255.f, p[2] / 255.f};
    });
}

// Contact shadows between separate parts are absent from the individual material
// masks. Estimate them using nearby visible geometry inside a small hemisphere.
struct Contacts {
    struct Tap {
        int x, y;
    };
    std::array<Tap, 24> taps;
    std::vector<float> depth;
    const Camera &camera;

    Contacts(const Model &model, const Camera &view, Hit *hits)
        : depth(raster(model, view, hits)), camera(view) {
        for (int i = 0; i < int(taps.size()); ++i) {
            float angle = i * 2.39996323f; // golden angle
            float distance = 1 + .0009f * view.size * i;
            taps[i] = {int(std::round(distance * std::cos(angle))),
                       int(std::round(distance * std::sin(angle)))};
        }
    }

    float visibility(int x, int y, Vec3 n) const {
        Vec3 normal{dot(n, camera.right), dot(n, camera.down), dot(n, camera.eye)};
        int side = camera.size;
        float z = depth[y * side + x], radius = std::max(4.f, side * .045f), occlusion = 0;
        for (auto t : taps) {
            if (x + t.x < 0 || x + t.x >= side || y + t.y < 0 || y + t.y >= side)
                continue;
            float dz = depth[(y + t.y) * side + x + t.x] - z;
            if (std::abs(dz) >= radius)
                continue;
            Vec3 ray{float(t.x), float(t.y), dz};
            float d = length(ray);
            occlusion += sat(dot(normal, ray) / d - .12f) * sat(1 - d / radius);
        }
        return std::max(.28f, 1 - 3.2f * occlusion / taps.size());
    }
};

Vec2 texcoord(Hit h) {
    const auto &uv = h.triangle->uv;
    float w = 1 - h.u - h.v;
    return {uv[0].x * w + uv[1].x * h.u + uv[2].x * h.v, uv[0].y * w + uv[1].y * h.u + uv[2].y * h.v};
}
Vec3 emission(const Model &model, const Maps &maps, const Triangle &t, Vec2 uv) {
    if (maps.emissive.rgb.empty())
        return model.materials[model.parts[t.part].material].emissive;
    return sample(maps.emissive, uv, true) * maps.emissionScale;
}

// Studio rig follows the camera. A warm area light reveals the base color while
// the cool rim and overhead softbox make metal and roughness changes legible.
Vec3 shade(const Model &model, const Maps &maps, const Contacts &contacts, const Shadow &key, int x,
           int y, Hit h, std::string_view channel, const Skybox *skybox) {
    const Camera &camera = contacts.camera;
    const Triangle &t = *h.triangle;
    float w = 1 - h.u - h.v;
    Vec3 p = t.p[0] * w + t.p[1] * h.u + t.p[2] * h.v;
    Vec3 n = normalize(t.n[0] * w + t.n[1] * h.u + t.n[2] * h.v);
    Vec2 uv = texcoord(h);
    if (channel == "uv" || channel == "wireframe") {
        bool wire = channel == "wireframe";
        if (!wire && maps.missed.at(t.sourceIndex))
            return {1, .015f, .01f};
        // Screen-space widths keep the edges readable at different zoom levels.
        float distance = 2;
        for (int k = 0; k < 3; ++k)
            if (wire || (t.uvSeams & (1 << k))) {
                Vec3 a = camera.project(t.p[(k + 1) % 3]), b = camera.project(t.p[(k + 2) % 3]);
                float d = std::abs((b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x));
                distance = std::min(distance, d / std::max(1.e-8f, std::hypot(b.x - a.x, b.y - a.y)));
            }
        float light = .32f + .68f * std::abs(dot(n, key.light.eye));
        if (wire)
            return mix(Vec3{.12f, .27f, .32f}, Vec3{.8f, .96f, .94f}, sat(1.15f - distance)) *
                   (.45f + .55f * light);
        const bool odd = (int(uv.x * 128) ^ int(uv.y * 128)) & 1;
        Vec3 color = (odd ? Vec3{.035f, .14f, .19f} : Vec3{.29f, .55f, .59f}) * light;
        return mix(color, {1, .33f, .045f}, sat(1.35f - distance));
    }
    if (auto i = meshIndex(channel); i < MeshCount) {
        const auto &image = maps.mesh[i];
        if (i == MaterialId) {
            auto rgb = image.at(std::clamp(int(uv.x * image.width), 0, image.width - 1),
                                std::clamp(int(uv.y * image.height), 0, image.height - 1));
            return Vec3{float(rgb[0]), float(rgb[1]), float(rgb[2])} / 255.f;
        }
        return sample(image, uv, false);
    }
    if (channel == "mask")
        return sample(maps.mask, uv, false);
    if (channel == "normal")
        return sample(maps.normal, uv, false);
    if (channel == "displacement")
        return bilinear(maps.normal.width, maps.normal.height, uv, [&](int col, int row) {
            return white * (maps.displacement[row * maps.normal.width + col] / 65535.f);
        });
    if (channel == "base")
        return sample(maps.base, uv, false);
    Vec3 orm = sample(maps.orm, uv, false);
    if (channel == "metallic")
        return white * orm.z;
    if (channel == "roughness")
        return white * orm.y;
    if (channel == "occlusion")
        return white * orm.x;
    Vec3 base = sample(maps.base, uv, true);
    base = base * (t.tint[0] * w + t.tint[1] * h.u + t.tint[2] * h.v);
    if (channel == "coverage" || channel == "issues") {
        auto review = sample(maps.review, uv, false);
        float light = .24f + .76f * std::abs(dot(n, key.light.eye));
        Vec3 neutral = white * (.08f + .36f * dot(base, {.2126f, .7152f, .0722f})) * light;
        if (channel == "issues") {
            if (maps.missed.at(t.sourceIndex))
                return {1, .72f, .025f};
            if (!maps.projectionIssues.empty()) {
                // Categorical data, so use the nearest texel even when relief is undersampled.
                int size = maps.review.width;
                int col = std::clamp(int(uv.x * size), 0, size - 1);
                int row = std::clamp(int(uv.y * size), 0, size - 1);
                auto issue = maps.projectionIssues[row * size + col];
                if (issue == ProjectionIssue::Miss)
                    return {1, .01f, 1};
                if (issue == ProjectionIssue::CrossPart)
                    return {.01f, 1, 1};
            }
            return mix(neutral, {1, .029f, .03f}, review.z);
        }
        Vec3 masks = mix(neutral, Vec3{1, .26f, .02f} * (.5f + .5f * light), review.x);
        return mix(masks, {.01f, .92f, .97f}, review.y);
    }
    float rough = orm.y, metal = orm.z;
    if (channel == "relief") {
        base = white * .46f;
        metal = .17f;
        rough = .41f;
    }
    Vec3 v = camera.eye, l = key.light.eye;
    bool back = dot(n, v) < 0;
    Vec3 surface = back ? -n : n;
    if (!maps.normal.rgb.empty()) {
        Vec3 tangent = t.tangent[0] * w + t.tangent[1] * h.u + t.tangent[2] * h.v;
        tangent = normalize(tangent - n * dot(n, tangent));
        // glTF uses a linear +Y normal map. All corners of one triangle have
        // the same handedness, including under a reflected instance transform.
        Vec3 bitangent = cross(n, tangent) * t.handedness[0];
        Vec3 map = sample(maps.normal, uv, false) * 2.f - white;
        n = normalize(tangent * map.x + bitangent * map.y + n * map.z);
    }
    if (back)
        n = -n;
    // Shadow bias and contact occlusion still depend on the physical surface.
    float ao = orm.x * contacts.visibility(x, y, surface);
    float nv = sat(dot(n, v)), nl = sat(dot(n, l));
    Vec3 f0 = mix(white * .04f, base, metal), diffuse = base * (1 - metal);
    Vec3 r = n * (2 * nv) - v;
    float fresnel = std::pow(1 - nv, 5.f) * (1 - rough * .62f);
    if (skybox) {
        Vec3 F = mix(f0, white, fresnel);
        Vec3 reflected = skybox->reflection(r, rough);
        float shadow = nl > 0 ? skybox->directionality * (1 - key.visibility(p, surface)) : 0;
        Vec3 indirect = skybox->diffuse(n) * diffuse * (white - F) * (1 - shadow);
        return (indirect + reflected * F) * ao + emission(model, maps, t, uv);
    }
    float sky = .5f - .5f * dot(n, camera.down);
    Vec3 fill = mix({.065f, .085f, .115f}, {.32f, .40f, .52f}, sky);
    Vec3 rim = normalize(camera.right * .78f - camera.down * .39f - v * .48f);
    fill += Vec3{.29f, .47f, .70f} * sat(dot(n, rim));
    float strip = dot(r, camera.down) + .74f;
    float width = .065f + rough * .45f;
    float box = (1 - rough) / (1 + strip * strip / (width * width));
    Vec3 env = fill * .62f + Vec3{.82f, .96f, 1.17f} * (box * 2.15f);
    env += Vec3{.67f, .83f, 1.07f} * (1.8f * std::pow(sat(dot(r, rim)), 10.f));
    Vec3 color = (fill * diffuse + env * mix(f0, white, fresnel)) * ao;
    if (nl > 0) {
        // GGX with a finite highlight width for the large key light.
        float nh = sat(dot(n, normalize(l + v)));
        float a2 = rough * rough * rough * rough + .022f;
        float d = nh * nh * (a2 - 1) + 1;
        float visibility = .5f / std::max(.01f, nl * std::sqrt(nv * nv * (1 - a2) + a2) +
                                                    nv * std::sqrt(nl * nl * (1 - a2) + a2));
        Vec3 spec = f0 * (visibility * a2 / (d * d));
        color += (diffuse + spec) * Vec3{1.32f, 1.20f, 1.06f} * (nl * key.visibility(p, surface));
    }
    return channel == "relief" ? color : color + emission(model, maps, t, uv);
}

uint8_t display(float x) {
    // Gentle shoulder preserves detail on ceramic and emissive parts.
    if (x > .55f)
        x = 1.f - .45f / (1 + (x - .55f) / .45f);
    float s = x < .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.f / 2.4f) - .055f;
    return uint8_t(sat(s) * 255 + .5f);
}

// Blur only actual emissive surfaces. A small grid keeps the halo radius
// consistent across preview sizes and leaves bright paint unmodified.
struct Glow {
    static constexpr int cells = 80;
    std::vector<Vec3> blur;
    float scale;

    Glow(const Model &model, const Maps &maps, const std::vector<Hit> &hits, int side)
        : scale(float(cells) / side) {
        if (std::ranges::none_of(model.materials, [](auto &m) { return length(m.emissive) > 0; }))
            return;
        std::vector<Vec3> light(cells * cells);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                if (auto *t = hits[y * side + x].triangle)
                    light[int((y + .5f) * scale) * cells + int((x + .5f) * scale)] +=
                        emission(model, maps, *t, texcoord(hits[y * side + x]));
        blur.resize(light.size());
        for (int y = 2; y < cells - 2; ++y)
            for (int x = 2; x < cells - 2; ++x)
                for (int j = -2; j <= 2; ++j)
                    for (int i = -2; i <= 2; ++i) {
                        float kernel = std::exp(-.5f * (i * i + j * j)) * .015f * scale * scale;
                        blur[y * cells + x] += light[(y + j) * cells + x + i] * kernel;
                    }
    }

    Vec3 sampleAt(float x, float y) const {
        if (blur.empty())
            return {};
        float u = x * scale - .5f, v = y * scale - .5f;
        int a = std::clamp(int(u), 0, cells - 2), b = std::clamp(int(v), 0, cells - 2),
            i = b * cells + a;
        return mix(mix(blur[i], blur[i + 1], u - a), mix(blur[i + cells], blur[i + cells + 1], u - a),
                   v - b);
    }
};

void panel(Image &out, int x0, int y0, int width, int height, Vec3 direction, const Model &model,
           const Maps &maps, std::string_view channel, float zoom, Vec2 focus, const Skybox *skybox) {
    const bool raw = channel != "shaded" && channel != "relief" && channel != "issues" &&
                     channel != "coverage" && channel != "uv";
    int samples = width <= 1024 ? 2 : 1;
    int side = std::max(width, height) * samples;
    Camera camera(model, direction, side);
    if (zoom != 1 || focus.x != .5f || focus.y != .5f) {
        float mid = .5f * (side - 1);
        camera.center.x = mid + zoom * (camera.center.x - focus.x * (side - 1));
        camera.center.y = mid + zoom * (camera.center.y - focus.y * (side - 1));
        camera.scale *= zoom;
    }
    Shadow key(model,
               skybox ? skybox->light : camera.eye * .67f - camera.down * .79f - camera.right * .57f,
               side);
    std::vector<Hit> hits(side * side);
    Contacts contacts(model, camera, hits.data());
    Glow glow(model, maps, hits, side);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float dx = (x + .5f) / width - .5f, dy = (y + .5f) / height - .5f;
            Vec3 bg =
                mix({.003f, .005f, .009f}, {.029f, .041f, .058f}, std::exp(-7 * (dx * dx + dy * dy)));
            if (skybox && skybox->visible) {
                // The mesh stays orthographic. Frame a softly focused angular
                // window on the background using the same crop as the model.
                Vec3 ray = -camera.eye + camera.right * (focus.x - .5f + dx / zoom) +
                           camera.down * (focus.y - .5f + dy / zoom);
                bg = skybox->reflection(normalize(ray), .095f / std::sqrt(zoom));
            }
            Vec3 color{};
            for (int j = 0; j < samples; ++j)
                for (int i = 0; i < samples; ++i) {
                    int xx = x * samples + i, yy = y * samples + j;
                    const auto &hit = hits[yy * side + xx];
                    color += hit.triangle
                                 ? shade(model, maps, contacts, key, xx, yy, hit, channel, skybox)
                                 : bg;
                }
            color = color / float(samples * samples);
            if (channel == "shaded")
                color += glow.sampleAt((x + .5f) * samples, (y + .5f) * samples);
            auto pixel = out.at(x0 + x, y0 + y);
            auto encode = [raw](float v) { return raw ? uint8_t(sat(v) * 255 + .5f) : display(v); };
            pixel[0] = encode(color.x);
            pixel[1] = encode(color.y);
            pixel[2] = encode(color.z);
        }
}
} // namespace

Image preview(const Model &model, const Maps &maps, int size, const std::string &view,
              std::string_view channel, float zoom, Vec2 focus, const Skybox *skybox) {
    if (channel == "normal" && maps.normal.rgb.empty())
        throw std::invalid_argument(
            "Recipe has no normal map. Add panel_m, hammer_m, bump_m, or a raised or recessed decal.");
    if (channel == "displacement" && maps.displacement.empty())
        throw std::invalid_argument("Displacement requires an aligned high_source");
    if (size < 2 || size > 2048)
        throw std::runtime_error("preview size must be between 2 and 2048");
    Image output(size, size);
    constexpr Vec3 iso{-.86f, .83f, -1}, rear{.74f, .66f, 1}, top{0, 1, 0}, side{1, 0, 0};
    if (view == "quad") {
        int half = size / 2;
        panel(output, 0, 0, half, half, iso, model, maps, channel, zoom, focus, skybox);
        panel(output, half, 0, size - half, half, rear, model, maps, channel, zoom, focus, skybox);
        panel(output, 0, half, half, size - half, side, model, maps, channel, zoom, focus, skybox);
        panel(output, half, half, size - half, size - half, top, model, maps, channel, zoom, focus,
              skybox);
    } else {
        Vec3 eye;
        if (view == "iso")
            eye = iso;
        else if (view == "low-iso")
            eye = {-.82f, .16f, -1};
        else if (view == "rear-iso")
            eye = rear;
        else if (view == "top")
            eye = top;
        else if (view == "front")
            eye = {0, 0, -1};
        else if (view == "back")
            eye = {0, 0, 1};
        else if (view == "left")
            eye = -side;
        else if (view == "right")
            eye = side;
        else
            throw std::runtime_error(
                "view must be iso, low-iso, rear-iso, front, back, left, right, top or quad");
        panel(output, 0, 0, size, size, eye, model, maps, channel, zoom, focus, skybox);
    }
    return output;
}
} // namespace patina
