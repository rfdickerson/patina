#include "skybox.hpp"
#include "image_reader.hpp"
#include <fstream>
#include <memory>
#include <numbers>
#include <stdexcept>

namespace patina {
namespace {
constexpr float pi = std::numbers::pi_v<float>;
constexpr Vec3 luma{.2126f, .7152f, .0722f};

// Real spherical harmonics through degree two, with normalization folded into
// the convolution coefficients in projectLights.
std::array<float, 9> basis(Vec3 d) {
    auto [x, y, z] = d;
    return {1, x, y, z, x * y, y * z, z * x, x * x - y * y, 3 * z * z - 1};
}
} // namespace

Skybox::Skybox(const Path &path, float degrees, float exposure, bool backdrop)
    : turns(degrees / 360.f), visible(backdrop) {
    if (!std::filesystem::is_regular_file(path))
        throw std::invalid_argument("Expected a skybox file");
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    auto size = file.tellg();
    if (!file || size <= 0 || size > 64 * 1024 * 1024)
        throw std::invalid_argument("Expected a skybox file up to 64 MiB");
    Bytes bytes(static_cast<size_t>(size));
    int width, height, channels;
    if (!file.seekg(0).read(reinterpret_cast<char *>(bytes.data()), size) ||
        !stbi_is_hdr_from_memory(bytes.data(), int(size)) ||
        !stbi_info_from_memory(bytes.data(), int(size), &width, &height, &channels) || height < 2 ||
        height > 2048 || width != 2 * height)
        throw std::invalid_argument("Expected a 2:1 Radiance HDR skybox up to 4096 x 2048");
    // The decoder accepts short uncompressed RGBE data. Reject a missing or
    // undersized pixel block before decoding that layout.
    std::string_view hdr(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    auto end = hdr.find("\n\n");
    if (end != hdr.npos)
        end = hdr.find('\n', end + 2);
    if (end == hdr.npos)
        throw std::invalid_argument("Invalid skybox header");
    auto data = hdr.substr(end + 1);
    bool rle = width >= 8 && data.starts_with("\x02\x02");
    size_t minimum = rle ? 4 + 8 * ((width + 126) / 127) : width * 4;
    if (data.size() < minimum * height)
        throw std::invalid_argument("Truncated skybox");
    std::unique_ptr<float, decltype(&stbi_image_free)> rgb(
        stbi_loadf_from_memory(bytes.data(), int(size), &width, &height, &channels, 3), stbi_image_free);
    if (!rgb)
        throw std::invalid_argument("Could not decode HDR skybox");
    float gain = std::exp2(exposure);
    Level base{width, height, {}};
    base.pixels.reserve(width * height);
    for (int i = 0; i < width * height; ++i) {
        auto p = rgb.get() + 3 * i;
        // Bound the first moment even at the maximum positive exposure.
        if (std::max({p[0], p[1], p[2]}) > 1.e9f)
            throw std::invalid_argument("Invalid skybox radiance");
        base.pixels.push_back(Vec3{p[0], p[1], p[2]} * gain);
    }
    rgb.reset();
    levels.push_back(std::move(base));
    while (levels.back().width > 1)
        levels.push_back(levels.back().reduce());
    projectLights(*std::ranges::find_if(levels, [](const Level &l) { return l.width <= 128; }));
    // Smooth the lower levels separately so that a small, bright window
    // doesn't turn into large square highlights on brushed surfaces.
    for (size_t i = 1; i < levels.size(); ++i)
        levels[i].smooth();
    // Longitude is undefined at either pole. Collapse each cap to one
    // color so rotating the environment leaves a vertical ray unchanged.
    for (auto &level : levels) {
        for (int x = 0; x < level.width; ++x) {
            level.north += level.pixels[x];
            level.south += level.pixels[(level.height - 1) * level.width + x];
        }
        level.north = level.north / float(level.width);
        level.south = level.south / float(level.width);
    }
}

void Skybox::Level::smooth() {
    std::vector<Vec3> scratch(pixels.size());
    for (int y = 0; y < height; ++y) {
        const auto *row = pixels.data() + y * width;
        for (int x = 0; x < width; ++x) {
            const auto &left = row[x ? x - 1 : width - 1];
            const auto &right = row[x + 1 == width ? 0 : x + 1];
            scratch[y * width + x] = (left + row[x] * 2 + right) * .25f;
        }
    }
    for (int y = 0; y < height; ++y) {
        int above = std::max(0, y - 1), below = std::min(y + 1, height - 1);
        for (int x = 0; x < width; ++x)
            pixels[y * width + x] =
                (scratch[above * width + x] + scratch[y * width + x] * 2 + scratch[below * width + x]) *
                .25f;
    }
}

Skybox::Level Skybox::Level::reduce() const {
    const int w = std::max(1, width / 2), h = std::max(1, height / 2);
    Level dst{w, h, std::vector<Vec3>(w * h)};
    // Integrate in solid angle. Rows near the poles cover less sky. Include
    // the last row and column even for non-power-of-two panoramas.
    for (int y = 0; y < h; ++y) {
        int top = y * height / h, bottom = (y + 1) * height / h;
        float weight = 0;
        for (int j = top; j < bottom; ++j) {
            float area = std::sin(pi * (j + .5f) / height);
            weight += area;
            for (int x = 0; x < w; ++x) {
                int left = x * width / w, right = (x + 1) * width / w;
                Vec3 sum{};
                for (int i = left; i < right; ++i)
                    sum += pixels[j * width + i];
                dst.pixels[y * w + x] += sum * (area / (right - left));
            }
        }
        for (int x = 0; x < w; ++x)
            dst.pixels[y * w + x] = dst.pixels[y * w + x] / weight;
    }
    return dst;
}

void Skybox::projectLights(const Level &map) {
    float total = 0;
    for (int y = 0; y < map.height; ++y) {
        float theta = pi * (y + .5f) / map.height;
        float area = std::sin(theta);
        for (int x = 0; x < map.width; ++x) {
            float phi = 2 * pi * ((x + .5f) / map.width - .5f + turns);
            auto b = basis({area * std::sin(phi), std::cos(theta), area * std::cos(phi)});
            Vec3 radiance = map.pixels[y * map.width + x] * area;
            for (size_t k = 0; k < b.size(); ++k)
                irradiance[k] += radiance * b[k];
            total += area;
        }
    }
    // The first moment gives a world-space direction for the shadow map.
    Vec3 moment{dot(irradiance[1], luma), dot(irradiance[2], luma), dot(irradiance[3], luma)};
    directionality = sat(length(moment) / std::max(1.e-12f, dot(irradiance[0], luma)));
    light = directionality > .001f ? normalize(moment) : Vec3{0, 1, 0};
    // Clamped cosine kernel divided by pi for Lambertian diffuse lighting.
    constexpr float kernel[] = {1, 2, 2, 2, 3.75f, 3.75f, 3.75f, .9375f, .3125f};
    for (size_t k = 0; k < irradiance.size(); ++k)
        irradiance[k] = irradiance[k] * (kernel[k] / total);
}

Vec3 Skybox::diffuse(Vec3 normal) const {
    auto b = basis(normal);
    Vec3 color{};
    for (size_t k = 0; k < b.size(); ++k)
        color += irradiance[k] * b[k];
    return {std::max(0.f, color.x), std::max(0.f, color.y), std::max(0.f, color.z)};
}

Vec3 Skybox::Level::sample(float u, float v) const {
    float x = u * width - .5f, y = v * height - .5f;
    int i = int(std::floor(x)), j = int(y);
    int left = i < 0 ? width - 1 : i, right = i + 1 == width ? 0 : i + 1;
    auto row = [&](int r) { return mix(pixels[r * width + left], pixels[r * width + right], x - i); };
    if (y < 0)
        return mix(row(0), north, -2 * y);
    if (y > height - 1)
        return mix(row(height - 1), south, 2 * (y - height + 1));
    return mix(row(j), row(std::min(j + 1, height - 1)), y - j);
}

Vec3 Skybox::reflection(Vec3 ray, float roughness) const {
    float u = .5f + std::atan2(ray.x, ray.z) / (2 * pi) - turns;
    u -= std::floor(u);
    float v = std::acos(std::clamp(ray.y, -1.f, 1.f)) / pi;
    // Approximate the angular width of the specular lobe with a trilinear
    // footprint. Polished surfaces preserve detail even at low HDR resolutions.
    float width = roughness * roughness * levels.front().width / (1.5f * pi);
    float lod = std::log2(std::max(1.f, width));
    int i = int(lod);
    if (lod == i)
        return levels[i].sample(u, v);
    return mix(levels[i].sample(u, v), levels[i + 1].sample(u, v), lod - i);
}
} // namespace patina
