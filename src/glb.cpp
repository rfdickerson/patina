#include "patina.hpp"

#include <bit>
#include <charconv>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>

namespace patina {
namespace {
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(size_t) == 8 && sizeof(Vec3) == 12 && sizeof(Vec2) == 8);

void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string("GLB: ") + std::string(message));
}

template <class T> T read(const uint8_t *data) {
    T value;
    std::memcpy(&value, data, sizeof(T));
    return value;
}

size_t natural(const Json &value) {
    require(value.is_number_integer() && value.get<int64_t>() >= 0 &&
                value.get<uint64_t>() <= UINT32_MAX,
            "expected non-negative 32-bit integer");
    return value.get<size_t>();
}

size_t field(const Json &object, const char *key, size_t fallback = 0) {
    return object.contains(key) ? natural(object.at(key)) : fallback;
}

// GLB can interleave attributes. Keep the original bytes for the exporter, including
// normalized integer colors, instead of round-tripping them through floats.
struct Accessor {
    const Json &source;
    const uint8_t *data;
    size_t count, stride, width, component;
    std::string type;

    Accessor(const Json &doc, const Bytes &bin, const Json &index)
        : source(doc.at("accessors").at(natural(index))) {
        require(!source.contains("sparse"), "sparse accessors are unsupported");
        const auto &view = doc.at("bufferViews").at(natural(source.at("bufferView")));
        require(natural(view.at("buffer")) == 0 && !view.contains("extensions"),
                "expected an uncompressed embedded buffer view");
        component = natural(source.at("componentType"));
        size_t size = component == 5120 || component == 5121   ? 1
                      : component == 5122 || component == 5123 ? 2
                      : component == 5125 || component == 5126 ? 4
                                                               : 0;
        type = source.at("type").get<std::string>();
        width = size * (type == "SCALAR" ? 1
                        : type == "VEC2" ? 2
                        : type == "VEC3" ? 3
                        : type == "VEC4" ? 4
                                         : 0);
        count = natural(source.at("count"));
        stride = field(view, "byteStride", width);
        const auto begin = field(view, "byteOffset"), offset = field(source, "byteOffset");
        const auto length = natural(view.at("byteLength"));
        require(width && count && stride >= width && stride <= 252 && begin + length <= bin.size() &&
                    offset + width + (count - 1) * stride <= length,
                "invalid accessor bounds or format");
        data = bin.data() + begin + offset;
    }

    const uint8_t *at(size_t index) const {
        require(index < count, "vertex index out of range");
        return data + stride * index;
    }

    uint32_t vertex(size_t index) const {
        require(type == "SCALAR" && (component == 5121 || component == 5123 || component == 5125),
                "expected unsigned indices");
        auto p = at(index);
        return width == 1 ? *p : width == 2 ? read<uint16_t>(p) : read<uint32_t>(p);
    }

    Vec3 vector(size_t index) const {
        require(type == "VEC3" && component == 5126, "expected float VEC3 positions and normals");
        return read<Vec3>(at(index));
    }

    Vec3 tint(size_t index) const {
        require(type == "VEC3" || type == "VEC4", "expected RGB or RGBA vertex colors");
        auto p = at(index);
        if (component == 5126)
            return read<Vec3>(p);
        require(source.value("normalized", false), "expected normalized integer vertex colors");
        if (component == 5121)
            return Vec3{float(p[0]), float(p[1]), float(p[2])} / 255.f;
        require(component == 5123, "unsupported vertex color encoding");
        return Vec3{float(read<uint16_t>(p)), float(read<uint16_t>(p + 2)),
                    float(read<uint16_t>(p + 4))} /
               65535.f;
    }
};

Vec3 vec3(const Json &array) {
    return {array.at(0).get<float>(), array.at(1).get<float>(), array.at(2).get<float>()};
}

bool finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct Transform {
    // Column-major, matching glTF. Scale may be nonuniform or reflected.
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, t{};

    Vec3 direction(Vec3 p) const { return x * p.x + y * p.y + z * p.z; }
    Vec3 point(Vec3 p) const { return direction(p) + t; }
    Transform operator*(const Transform &m) const {
        return {direction(m.x), direction(m.y), direction(m.z), point(m.t)};
    }
    float determinant() const { return dot(x, cross(y, z)); }
    Vec3 normal(Vec3 n) const {
        // Inverse transpose, with magnitude removed by normalization.
        Vec3 v = cross(y, z) * n.x + cross(z, x) * n.y + cross(x, y) * n.z;
        return normalize(determinant() < 0 ? -v : v);
    }

    // Tangents transform as directions. Undo the linear transform, including
    // reflections, when converting the world-space bake frame back to glTF.
    Vec3 localTangent(Vec3 v) const {
        Vec3 local{dot(cross(y, z), v), dot(cross(z, x), v), dot(cross(x, y), v)};
        return normalize(determinant() < 0 ? -local : local);
    }
    Vec3 localNormal(Vec3 n) const { return normalize({dot(x, n), dot(y, n), dot(z, n)}); }
};

Transform transform(const Json &node) {
    if (node.contains("matrix")) {
        const auto &m = node.at("matrix");
        require(m.size() == 16 && m.at(3) == 0 && m.at(7) == 0 && m.at(11) == 0 && m.at(15) == 1,
                "expected an affine node matrix");
        auto column = [&](int i) -> Vec3 {
            return {m.at(i).get<float>(), m.at(i + 1).get<float>(), m.at(i + 2).get<float>()};
        };
        return {column(0), column(4), column(8), column(12)};
    }
    Transform m;
    if (node.contains("rotation")) {
        const auto &q = node.at("rotation");
        Vec3 v = vec3(q);
        float w = q.at(3).get<float>();
        require(std::abs(dot(v, v) + w * w - 1.f) < .001f, "invalid rotation quaternion");
        auto rotate = [&](Vec3 a) { return a + cross(v, cross(v, a) + a * w) * 2; };
        m.x = rotate(m.x);
        m.y = rotate(m.y);
        m.z = rotate(m.z);
    }
    if (node.contains("scale")) {
        auto s = vec3(node.at("scale"));
        m.x = m.x * s.x;
        m.y = m.y * s.y;
        m.z = m.z * s.z;
    }
    if (node.contains("translation"))
        m.t = vec3(node.at("translation"));
    return m;
}

Material material(const Json &src, size_t index) {
    Material result;
    result.name = src.value("name", "Material_" + std::to_string(index));
    if (src.contains("pbrMetallicRoughness")) {
        const auto &pbr = src.at("pbrMetallicRoughness");
        require(!pbr.contains("baseColorTexture") && !pbr.contains("metallicRoughnessTexture"),
                "expected untextured material factors");
        if (pbr.contains("baseColorFactor")) {
            const auto &base = pbr.at("baseColorFactor");
            result.base = vec3(base);
            result.alpha = base.at(3).get<float>();
        }
        result.metallic = pbr.value("metallicFactor", 1.f);
        result.roughness = pbr.value("roughnessFactor", 1.f);
    }
    if (src.contains("emissiveFactor")) {
        result.emissive = vec3(src.at("emissiveFactor"));
        if (src.contains("extensions") &&
            src.at("extensions").contains("KHR_materials_emissive_strength"))
            result.emissive = result.emissive * src.at("extensions")
                                                    .at("KHR_materials_emissive_strength")
                                                    .value("emissiveStrength", 1.f);
    }
    auto unit = [](float x) { return x >= 0 && x <= 1; };
    require(unit(result.base.x) && unit(result.base.y) && unit(result.base.z) && unit(result.alpha) &&
                unit(result.metallic) && unit(result.roughness) && finite(result.emissive),
            "invalid PBR factors");
    return result;
}

std::optional<Accessor> indices(const Model &m, const Json &primitive) {
    if (primitive.contains("indices"))
        return Accessor(m.doc, m.bin, primitive.at("indices"));
    return std::nullopt;
}

void addPart(Model &m, Part part, const Transform &world) {
    const auto &mesh = m.doc.at("meshes").at(part.mesh);
    const auto &primitive = mesh.at("primitives").at(part.primitive);
    require(field(primitive, "mode", 4) == 4 && !primitive.contains("targets") &&
                !primitive.contains("extensions"),
            "expected uncompressed static triangle primitives");
    const auto &attrs = primitive.at("attributes");
    m.sourceTangents |= attrs.contains("TANGENT");
    Accessor positions(m.doc, m.bin, attrs.at("POSITION"));
    std::optional<Accessor> normals, colors;
    if (attrs.contains("COLOR_0"))
        colors.emplace(m.doc, m.bin, attrs.at("COLOR_0"));
    if (attrs.contains("NORMAL"))
        normals.emplace(m.doc, m.bin, attrs.at("NORMAL"));
    for (const auto &index : attrs)
        require(Accessor(m.doc, m.bin, index).count == positions.count, "attribute counts differ");
    auto idx = indices(m, primitive);
    size_t count = idx ? idx->count : positions.count;
    require(count % 3 == 0, "incomplete triangle");
    part.count = count / 3;
    part.first = m.triangles.size();
    require(part.count + part.first <= 2000000, "more than 2 million triangles including instances");
    require(std::isfinite(world.determinant()) && world.determinant() != 0, "singular transform");
    int id = int(m.parts.size());
    for (size_t i = 0; i < count; i += 3) {
        auto &tri = m.triangles.emplace_back();
        tri.part = id;
        for (size_t k = 0; k < 3; ++k) {
            size_t vertex = idx ? idx->vertex(i + k) : i + k;
            tri.p[k] = world.point(positions.vector(vertex));
            if (normals)
                tri.n[k] = world.normal(normals->vector(vertex));
            if (colors) {
                tri.tint[k] = colors->tint(vertex);
                require(finite(tri.tint[k]), "non-finite vertex tint");
            }
            require(finite(tri.p[k]) && finite(tri.n[k]), "non-finite vertex");
        }
        if (!normals) {
            Vec3 face = normalize(cross(tri.p[1] - tri.p[0], tri.p[2] - tri.p[0]));
            tri.n.fill(world.determinant() < 0 ? -face : face);
        }
    }
    // Sculta stores [run length, signed 1-based surface index]. A negative
    // reference reverses orientation, zero means no analytic surface.
    if (primitive.contains("extras") && primitive.at("extras").contains("sculta_tri_surfaces")) {
        const auto &runs = primitive.at("extras").at("sculta_tri_surfaces");
        size_t cursor = part.first;
        for (const auto &r : runs) {
            size_t n = natural(r.at(0));
            const auto &ref = r.at(1);
            require(ref.is_number_integer() && ref >= -INT32_MAX && ref <= INT32_MAX,
                    "invalid Sculta surface reference");
            size_t surface = size_t(std::abs(ref.get<int>()));
            require(n && cursor + n <= m.triangles.size(), "bad sculta_tri_surfaces run");
            if (surface) {
                const auto &kind = mesh.at("extras").at("sculta_surfaces").at(surface - 1).at("k");
                for (size_t i = cursor; i < cursor + n; ++i)
                    m.triangles[i].surface = kind.get<std::string>();
            }
            cursor += n;
        }
        require(cursor == m.triangles.size(), "incomplete sculta_tri_surfaces runs");
    }
    m.parts.push_back(std::move(part));
}

void scene(Model &m) {
    auto &doc = m.doc;
    require(doc.at("asset").at("version") == "2.0", "expected glTF 2.0");
    require(!doc.contains("animations") && !doc.contains("skins") && !doc.contains("images") &&
                !doc.contains("textures"),
            "only static GLBs with untextured materials are supported");
    require(doc.at("scenes").size() == 1 && field(doc, "scene") == 0, "expected a single scene");
    if (doc.contains("materials"))
        for (const auto &src : doc.at("materials"))
            m.materials.push_back(material(src, m.materials.size()));
    const auto originalMaterials = m.materials.size();
    const auto &nodes = doc.at("nodes");
    std::vector<bool> seen(nodes.size());
    auto visit = [&](auto &&self, size_t i, const std::string &group, const Transform &parent,
                     size_t depth) -> void {
        const auto &node = nodes.at(i);
        require(!seen.at(i) && depth <= 128, "cyclic, duplicated or excessively nested scene node");
        seen[i] = true;
        require(!node.contains("skin") && !(node.contains("extensions") &&
                                            node.at("extensions").contains("EXT_mesh_gpu_instancing")),
                "skin or GPU-instanced node is unsupported");
        auto world = parent * transform(node);
        std::string name = node.value("name", "Node_" + std::to_string(i));
        if (node.contains("mesh") && !node.contains("name"))
            name = doc.at("meshes").at(natural(node.at("mesh"))).value("name", name);
        auto path = group.empty() ? name : group + "/" + name;
        if (node.contains("mesh")) {
            auto mesh = natural(node.at("mesh"));
            const auto &primitives = doc.at("meshes").at(mesh).at("primitives");
            for (size_t j = 0; j < primitives.size(); ++j) {
                const auto &primitive = primitives.at(j);
                size_t mat = field(primitive, "material", originalMaterials);
                if (!primitive.contains("material") && m.materials.size() == originalMaterials) {
                    doc["materials"].push_back({{"name", "Default"}});
                    m.materials.push_back(material(doc.at("materials").back(), mat));
                }
                require(mat < (primitive.contains("material") ? originalMaterials : m.materials.size()),
                        "invalid material reference");
                addPart(m, {path, int(i), int(mesh), int(j), int(mat)}, world);
            }
        }
        if (node.contains("children"))
            for (const auto &child : node.at("children"))
                self(self, natural(child), path, world, depth + 1);
    };
    for (const auto &root : doc.at("scenes").at(0).at("nodes"))
        visit(visit, natural(root), "", Transform{}, 0);
    require(!m.parts.empty(), "no mesh primitives in scene");
    for (size_t i = 0; i < nodes.size(); ++i)
        require(seen[i] || !nodes.at(i).contains("mesh"), "mesh node outside the scene");
}

void align4(Bytes &data) {
    data.resize((data.size() + 3) & ~size_t(3));
}

template <class T> void append(Bytes &dst, T value) {
    auto p = reinterpret_cast<const uint8_t *>(&value);
    dst.insert(dst.end(), p, p + sizeof(T));
}

// Split only where a shared vertex crosses an atlas seam. Keep all source
// attributes in local coordinates, so the original scene graph still applies.
struct Writer {
    Json doc;
    Bytes bin;
    GodotSettings godot;

    size_t view(const Bytes &data, int target = 0, size_t stride = 0) {
        align4(bin);
        Json v = {{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", data.size()}};
        if (target)
            v["target"] = target;
        if (stride)
            v["byteStride"] = stride;
        bin.insert(bin.end(), data.begin(), data.end());
        doc["bufferViews"].push_back(v);
        return doc["bufferViews"].size() - 1;
    }

    size_t accessor(const Bytes &data, Json a, size_t count, int target, size_t stride = 0) {
        a.erase("byteOffset");
        a["bufferView"] = view(data, target, stride);
        a["count"] = count;
        doc["accessors"].push_back(a);
        return doc["accessors"].size() - 1;
    }

    void primitive(const Model &model, const Part &part, Json &dst, const Transform *world) {
        auto idx = indices(model, dst);
        bool flatNormals = world && !dst.at("attributes").contains("NORMAL");
        std::map<std::tuple<size_t, float, float, std::array<float, 7>>, uint32_t> remap;
        std::vector<size_t> original;
        Bytes uvData, indexData, tangentData, flatData;
        for (size_t i = 0; i < part.count * 3; ++i) {
            auto src = idx ? idx->vertex(i) : i;
            const auto &tri = model.triangles.at(part.first + i / 3);
            auto uv = tri.uv[i % 3];
            require(uv.x >= 0 && uv.x <= 1 && uv.y >= 0 && uv.y <= 1, "atlas UV outside [0,1]");
            // Include the bake frame in the seam key. In particular, a mirrored
            // UV island cannot share a tangent w with the opposite orientation.
            std::array<float, 7> frame{};
            if (world) {
                auto t = tri.tangent[i % 3], n = tri.n[i % 3];
                float w = tri.handedness[i % 3];
                require(finite(t) && std::abs(w) == 1, "missing or invalid atlas tangents");
                frame = {t.x, t.y, t.z, w, n.x, n.y, n.z};
            }
            auto [it, added] =
                remap.emplace(std::tuple{src, uv.x, uv.y, frame}, uint32_t(original.size()));
            if (added) {
                original.push_back(src);
                append(uvData, uv);
                if (world) {
                    auto local = world->localTangent(tri.tangent[i % 3]);
                    auto n = world->localNormal(tri.n[i % 3]);
                    local = normalize(local - n * dot(n, local));
                    require(finite(local) && length(local) > .99f, "invalid local tangent");
                    append(tangentData, local);
                    append(tangentData, tri.handedness[i % 3] * (world->determinant() < 0 ? -1.f : 1.f));
                    if (flatNormals)
                        append(flatData, n);
                }
            }
            append(indexData, it->second);
        }
        Json attrs = Json::object();
        const auto &sourceAttrs = dst.at("attributes");
        for (auto &[key, id] : sourceAttrs.items()) {
            if (model.sourceUvs && key == "TEXCOORD_0")
                continue; // Re-emitted as the active atlas below.
            if (world && key == "TANGENT")
                continue; // The input tangent describes the source UVs, not this atlas.
            Accessor a(model.doc, model.bin, id);
            auto stride = (a.width + 3) & ~size_t(3);
            Bytes data(stride * original.size());
            for (size_t i = 0; i < original.size(); ++i)
                std::memcpy(data.data() + stride * i, a.at(original[i]), a.width);
            auto name = key;
            if (!model.sourceUvs && key.starts_with("TEXCOORD_"))
                name = godot.outputUv(key, sourceAttrs);
            // A shared source accessor may include vertices unused by this
            // primitive. The remapped accessor only references vertices in use.
            auto meta = a.source;
            if (key == "POSITION") {
                Vec3 lo = a.vector(original.front()), hi = lo;
                for (auto v : original) {
                    auto p = a.vector(v);
                    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
                }
                meta["min"] = {lo.x, lo.y, lo.z};
                meta["max"] = {hi.x, hi.y, hi.z};
            } else {
                meta.erase("min");
                meta.erase("max");
            }
            attrs[name] =
                accessor(data, std::move(meta), original.size(), 34962, stride == a.width ? 0 : stride);
        }
        attrs["TEXCOORD_0"] =
            accessor(uvData, {{"componentType", 5126}, {"type", "VEC2"}}, original.size(), 34962);
        if (world)
            attrs["TANGENT"] = accessor(tangentData, {{"componentType", 5126}, {"type", "VEC4"}},
                                        original.size(), 34962);
        if (flatNormals)
            attrs["NORMAL"] =
                accessor(flatData, {{"componentType", 5126}, {"type", "VEC3"}}, original.size(), 34962);
        dst["attributes"] = std::move(attrs);
        dst["indices"] =
            accessor(indexData, {{"componentType", 5125}, {"type", "SCALAR"}}, part.count * 3, 34963);
        dst["material"] = part.material;
    }

    void texture(const char *name, const Bytes &png) {
        doc["images"].push_back({{"name", name}, {"mimeType", "image/png"}, {"bufferView", view(png)}});
        doc["textures"].push_back({{"name", name},
                                   {"source", doc.at("images").size() - 1},
                                   {"sampler", doc.at("samplers").size() - 1}});
    }

    Bytes finish() {
        align4(bin);
        doc.at("buffers").at(0)["byteLength"] = bin.size();
        auto text = doc.dump();
        while (text.size() % 4)
            text.push_back(' ');
        auto length = 28 + bin.size() + text.size();
        require(length <= UINT32_MAX, "output too large");
        Bytes out;
        out.reserve(length);
        for (uint32_t v : {0x46546c67u, 2u, uint32_t(length), uint32_t(text.size()), 0x4e4f534au})
            append(out, v);
        out.insert(out.end(), text.begin(), text.end());
        append(out, uint32_t(bin.size()));
        append(out, 0x004e4942u);
        out.insert(out.end(), bin.begin(), bin.end());
        return out;
    }
};
} // namespace

std::string GodotSettings::outputUv(std::string_view name, const Json &attributes) const {
    // Generated paint occupies set 0. Godot reads lightmaps from set 1.
    uint32_t input;
    auto suffix = name.substr(std::string_view("TEXCOORD_").size());
    auto end = suffix.data() + suffix.size();
    auto [ptr, ec] = std::from_chars(suffix.data(), end, input);
    require(ec == std::errc{} && ptr == end && input < UINT32_MAX, "invalid UV channel");
    if (enabled && input <= unsigned(lightmapUv) &&
        attributes.contains("TEXCOORD_" + std::to_string(lightmapUv)))
        return input == unsigned(lightmapUv) ? "TEXCOORD_1" : "TEXCOORD_" + std::to_string(input + 2);
    return "TEXCOORD_" + std::to_string(input + 1);
}

Model readGlb(const Path &path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        throw std::runtime_error("Cannot open GLB: " + path.string());
    auto size = file.tellg();
    require(size >= 28 && size <= 512 * 1024 * 1024, "expected 28 bytes to 512 MiB");
    file.seekg(0);
    uint32_t h[5], b[2];
    file.read(reinterpret_cast<char *>(h), sizeof(h));
    require(file && h[0] == 0x46546c67 && h[1] == 2 && h[2] == size && h[4] == 0x4e4f534a &&
                h[3] % 4 == 0 && h[3] <= h[2] - 28,
            "invalid header or JSON chunk");
    std::string text(h[3], ' ');
    file.read(text.data(), h[3]);
    file.read(reinterpret_cast<char *>(b), sizeof(b));
    require(file && b[1] == 0x004e4942 && b[0] % 4 == 0 && b[0] == h[2] - 28 - h[3],
            "expected one embedded BIN chunk");
    Model model;
    model.doc = Json::parse(text);
    const auto &buffers = model.doc.at("buffers");
    require(buffers.size() == 1 && !buffers.at(0).contains("uri"), "expected a single embedded buffer");
    auto length = natural(buffers.at(0).at("byteLength"));
    require(length <= b[0] && b[0] - length <= 3, "buffer length disagrees with BIN chunk");
    model.bin.resize(length);
    file.read(reinterpret_cast<char *>(model.bin.data()), length);
    require(file.good(), "truncated binary data");
    scene(model);
    return model;
}

void loadSourceUvs(Model &model) {
    for (const auto &part : model.parts) {
        const auto &primitive = model.doc.at("meshes").at(part.mesh).at("primitives").at(part.primitive);
        const auto &attrs = primitive.at("attributes");
        require(attrs.contains("TEXCOORD_0"), "uv_mode=preserve needs TEXCOORD_0 on " + part.path);
        Accessor uv(model.doc, model.bin, attrs.at("TEXCOORD_0"));
        auto idx = indices(model, primitive);
        require(uv.type == "VEC2" &&
                    (uv.component == 5126 || ((uv.component == 5121 || uv.component == 5123) &&
                                              uv.source.value("normalized", false))),
                "TEXCOORD_0 must be float or normalized unsigned VEC2");
        for (size_t i = 0; i < part.count * 3; ++i) {
            auto p = uv.at(idx ? idx->vertex(i) : i);
            Vec2 value;
            if (uv.component == 5126)
                value = read<Vec2>(p);
            else if (uv.component == 5121)
                value = {p[0] / 255.f, p[1] / 255.f};
            else
                value = {read<uint16_t>(p) / 65535.f, read<uint16_t>(p + 2) / 65535.f};
            require(value.x >= 0 && value.x <= 1 && value.y >= 0 && value.y <= 1,
                    "TEXCOORD_0 outside [0,1] on " + part.path);
            model.triangles[part.first + i / 3].uv[i % 3] = value;
        }
    }
}

void tangents(Model &model) {
    // Average projected dP/du with corner-angle weights, welding only matching
    // UVs, normals and handedness. Hard edges and UV seams stay discontinuous.
    auto key = [](const Triangle &t, int k) {
        Vec3 p = t.p[k], n = t.n[k];
        return std::array{p.x, p.y, p.z, n.x, n.y, n.z, t.uv[k].x, t.uv[k].y, t.handedness[k]};
    };
    for (auto &part : model.parts) {
        std::map<std::array<float, 9>, Vec3> sums;
        for (size_t i = part.first; i < part.first + part.count; ++i) {
            auto &t = model.triangles[i];
            auto a = t.p[1] - t.p[0], b = t.p[2] - t.p[0];
            float dy1 = t.uv[1].y - t.uv[0].y, dy2 = t.uv[2].y - t.uv[0].y;
            double det = double(t.uv[1].x - t.uv[0].x) * dy2 - double(t.uv[2].x - t.uv[0].x) * dy1;
            require(det != 0 && std::isfinite(det), "cannot compute tangents for collapsed UVs");
            float orientation = det < 0 ? -1.f : 1.f;
            auto du = normalize((a * dy2 - b * dy1) * orientation);
            // A reflected node reverses the face winding relative to its normals.
            bool reversed = dot(cross(a, b), t.n[0] + t.n[1] + t.n[2]) < 0;
            t.handedness.fill(reversed ? -orientation : orientation);
            for (int k = 0; k < 3; ++k) {
                Vec3 n = t.n[k];
                require(length(n) > .99f, "cannot compute tangents without a valid surface normal");
                Vec3 e = t.p[(k + 1) % 3] - t.p[k], f = t.p[(k + 2) % 3] - t.p[k];
                float angle = std::atan2(length(cross(e, f)), dot(e, f));
                Vec3 projected = du - n * dot(du, n);
                if (length(projected) < 1.e-6f)
                    projected = cross(n, std::abs(n.x) < .9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
                t.tangent[k] = normalize(projected);
                sums[key(t, k)] += t.tangent[k] * angle;
            }
        }
        for (size_t i = part.first; i < part.first + part.count; ++i) {
            auto &t = model.triangles[i];
            for (int k = 0; k < 3; ++k) {
                auto sum = sums.at(key(t, k)), n = t.n[k];
                if (length(sum) > 1.e-6f)
                    t.tangent[k] = normalize(sum - n * dot(sum, n));
            }
        }
    }
}

Bytes writeGlb(const Model &model, const Bytes &basePng, const Bytes &ormPng, const Bytes &normalPng,
               GodotSettings godot) {
    Writer writer{model.doc, {}, godot};
    auto &doc = writer.doc;
    doc["accessors"] = Json::array();
    doc["bufferViews"] = Json::array();
    auto &meshes = doc.at("meshes");
    std::vector<bool> used(meshes.size());
    std::vector<Transform> world;
    if (!normalPng.empty() || (!model.sourceUvs && model.sourceTangents)) {
        world.resize(doc.at("nodes").size());
        auto visit = [&](auto &&self, size_t i, const Transform &parent) -> void {
            const auto &node = doc.at("nodes").at(i);
            world[i] = parent * transform(node);
            if (node.contains("children"))
                for (const auto &child : node.at("children"))
                    self(self, natural(child), world[i]);
        };
        for (const auto &root : doc.at("scenes").at(0).at("nodes"))
            visit(visit, natural(root), Transform{});
    }
    for (const auto &part : model.parts) {
        // Instances share the source mesh but can have different finishes and
        // atlas placement. Keep the first mesh index and clone only repeats.
        auto &ref = doc.at("nodes").at(part.node).at("mesh");
        if (part.primitive == 0) {
            if (used.at(part.mesh)) {
                ref = meshes.size();
                meshes.push_back(model.doc.at("meshes").at(part.mesh));
            }
            used[part.mesh] = true;
        }
        auto &dst = meshes.at(natural(ref)).at("primitives").at(part.primitive);
        // UV0 changes invalidate imported tangents even on a paint-only export.
        const bool frame =
            !normalPng.empty() || (!model.sourceUvs && dst.at("attributes").contains("TANGENT"));
        writer.primitive(model, part, dst, frame ? &world.at(part.node) : nullptr);
    }
    require(std::find(used.begin(), used.end(), false) == used.end(), "unreferenced source mesh");
    // Keep the default sampler free of automatic cross-island mip filtering.
    doc["samplers"].push_back(
        {{"wrapS", 33071}, {"wrapT", 33071}, {"magFilter", 9729}, {"minFilter", godot.minFilter()}});
    writer.texture("Patina Base Color", basePng);
    if (!ormPng.empty())
        writer.texture("Patina ORM", ormPng);
    if (!normalPng.empty())
        writer.texture("Patina Normal", normalPng);
    for (size_t i = 0; i < model.materials.size(); ++i) {
        auto &mat = doc.at("materials").at(i);
        auto &pbr = mat["pbrMetallicRoughness"];
        pbr["baseColorFactor"] = {1, 1, 1, model.materials[i].alpha};
        pbr["baseColorTexture"] = {{"index", 0}};
        if (ormPng.empty()) {
            pbr["roughnessFactor"] = model.materials[i].roughness;
            pbr["metallicFactor"] = model.materials[i].metallic;
            continue;
        }
        pbr["roughnessFactor"] = 1;
        pbr["metallicFactor"] = 1;
        pbr["metallicRoughnessTexture"] = {{"index", 1}};
        mat["occlusionTexture"] = {{"index", 1}};
        if (!normalPng.empty())
            mat["normalTexture"] = {{"index", 2}};
    }
    return writer.finish();
}
} // namespace patina
