#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <bitset>
#include <string_view>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace patina {
using Json = nlohmann::json;
using Bytes = std::vector<uint8_t>;
using Path = std::filesystem::path;

inline std::u8string asciiLower(std::u8string text) {
    for (auto &c : text)
        if (c >= u8'A' && c <= u8'Z')
            c += u8'a' - u8'A';
    return text;
}

struct Vec2 {
    float x{}, y{};
};
struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 v) const { return {x + v.x, y + v.y, z + v.z}; }
    Vec3 operator-(Vec3 v) const { return {x - v.x, y - v.y, z - v.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(Vec3 v) const { return {x * v.x, y * v.y, z * v.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return *this * (1 / s); }
    Vec3 &operator+=(Vec3 v) { return *this = *this + v; }
};
inline float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) {
    return std::sqrt(dot(a, a));
}
inline Vec3 normalize(Vec3 a) {
    float d = length(a);
    return d > 0 ? a / d : Vec3{};
}
inline float sat(float a) {
    return std::clamp(a, 0.f, 1.f);
}
inline Vec3 mix(Vec3 a, Vec3 b, float t) {
    return a + (b - a) * t;
}

struct Material {
    std::string name;
    Vec3 base{1, 1, 1}, emissive{}; // Linear light, including emissive strength
    float metallic{1}, roughness{1}, alpha{1};
};
struct Part {
    std::string path; // e.g. Peregrine/Bridge/windscreen
    int node{}, mesh{}, primitive{}, material{};
    size_t first{}, count{}; // Contiguous triangles, one part per primitive per node
};
struct Triangle {
    std::array<Vec3, 3> p{}, n{};                                // World positions (metres), normals
    std::array<Vec3, 3> tint{{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}}}; // Linear COLOR_0 multipliers
    std::array<Vec2, 3> uv{};                                    // Normalized, top-left origin
    std::array<Vec3, 3> tangent{};                               // World-space tangent for TEXCOORD_0
    std::array<float, 3> handedness{};
    std::array<float, 3> edge{}; // Opposite corner i, +convex / -concave, [-1,1]
    int part{};
    uint8_t uvSeams{};   // Bit k marks a cut across the edge opposite corner k.
    int uvIsland{};      // Connected component in the final UV layout.
    int sourceIndex{};   // stable atlas lookup after isolating a subset for preview
    std::string surface; // Sculta analytic kind ("plane", "cone", ...) or empty
};
struct Model {
    Json doc;
    Bytes bin;
    std::vector<Material> materials;
    std::vector<Part> parts;
    std::vector<Triangle> triangles;
    bool sourceUvs = false;
    bool sourceTangents = false;
};
struct Image {
    int width{}, height{};
    Bytes rgb; // RGB8 row-major, top-left
    Image() = default;
    Image(int w, int h) : width(w), height(h), rgb(size_t(w) * h * 3) {}
    uint8_t *at(int x, int y) { return rgb.data() + 3 * (size_t(y) * width + x); }
    const uint8_t *at(int x, int y) const { return rgb.data() + 3 * (size_t(y) * width + x); }
};
enum MeshChannel { Curvature, Cavity, WorldNormal, Position, Ambient, MaterialId, MeshCount };
using MeshSet = std::bitset<MeshCount>;
inline constexpr std::array<std::string_view, MeshCount> meshNames{"curvature", "cavity", "world_normal",
                                                                   "position",  "ao",     "material_id"};
inline size_t meshIndex(std::string_view name) {
    return std::find(meshNames.begin(), meshNames.end(), name) - meshNames.begin();
}
enum class ProjectionIssue : uint8_t { None, Miss, CrossPart };
inline constexpr int displacementZero = 32768;
inline constexpr int displacementRange = 32767;
struct Maps {
    Image base, orm; // sRGB base color, linear occlusion/roughness/metallic
    Image normal;    // Linear tangent-space normal, glTF +Y, optional
    Image review;    // Mask strength, decal coverage and undersampling. Never exported to GLB.
    std::vector<uint8_t> missed;
    std::vector<ProjectionIssue> projectionIssues{}; // Only allocated for high-to-low review.
    // Linear, at normal atlas resolution. One code step is cage_m / displacementRange metres.
    std::vector<uint16_t> displacement{};
    // DDS previews can sample baked emission instead of the GLB material factor.
    Image emissive{};
    float emissionScale = 1;
    std::array<Image, MeshCount> mesh{};
    Image mask{};
    // Interleaved R8 previews, with the same island padding as the color atlas.
    Bytes maskValues{};
    size_t maskStride{};
    Image undercoat{}; // Optional pre-decal paint for dense floor exports.
};

Model readGlb(const Path &path);
struct GodotSettings {
    bool enabled = false;
    int lightmapUv = 1;

    int minFilter() const { return enabled ? 9987 : 9729; }
    std::string outputUv(std::string_view name, const Json &attributes) const;
};
Bytes writeGlb(const Model &model, const Bytes &basePng, const Bytes &ormPng,
               const Bytes &normalPng = {}, GodotSettings godot = {});
void tangents(Model &model);
struct UvSettings {
    std::string mode = "smart";
    int padding{};
    double density{};
    bool operator==(const UvSettings &) const = default;
};
void loadSourceUvs(Model &model);
Json unwrap(Model &model, int resolution, const UvSettings &uv);
class Skybox;
Image preview(const Model &model, const Maps &maps, int size, const std::string &view,
              std::string_view channel = "shaded", float zoom = 1, Vec2 focus = {.5f, .5f},
              const Skybox *skybox = nullptr);
} // namespace patina
