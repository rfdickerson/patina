#include "finish.hpp"
#include "decals.hpp"
#include "assist.hpp"
#include "occlusion.hpp"

#include <charconv>
#include <set>

namespace patina {
namespace {
using std::invalid_argument;
Json number(double lo, double hi) {
    return {{"type", "number"}, {"minimum", lo}, {"maximum", hi}};
}
float linear(float c) {
    return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
}

Vec3 color(const std::string &s) {
    unsigned rgb = 0;
    auto [end, ec] = std::from_chars(s.data() + 1, s.data() + s.size(), rgb, 16);
    if (s.size() != 7 || s.front() != '#' || ec != std::errc{} || end != s.data() + 7)
        throw invalid_argument("Expected sRGB hex, e.g. #F0E2C8");
    return {linear((rgb >> 16) / 255.f), linear(((rgb >> 8) & 255) / 255.f),
            linear((rgb & 255) / 255.f)};
}

bool glob(std::string_view pattern, std::string_view s) {
    size_t i = 0, j = 0, star = std::string_view::npos, retry = 0;
    while (j < s.size()) {
        if (i < pattern.size() && pattern[i] == '*') {
            star = i++;
            retry = j;
        } else if (i < pattern.size() && (pattern[i] == '?' || pattern[i] == s[j])) {
            ++i;
            ++j;
        } else if (star != std::string_view::npos) {
            i = star + 1;
            j = ++retry;
        } else
            return false;
    }
    while (i < pattern.size() && pattern[i] == '*')
        ++i;
    return i == pattern.size();
}
std::string_view parent(std::string_view path) {
    auto pos = path.rfind('/');
    return pos == path.npos ? std::string_view{} : path.substr(0, pos);
}
std::string_view leaf(std::string_view path) {
    return path.substr(path.rfind('/') + 1);
}
bool matches(const Json &select, const Part &part, const Material &mat) {
    std::string_view path = part.path;
    for (const auto &[key, value] : select.items()) {
        if (key == "surface")
            continue;
        if (key == "emissive") {
            if ((dot(mat.emissive, mat.emissive) > 0) != value.get<bool>())
                return false;
            continue;
        }
        const auto &pattern = value.get_ref<const std::string &>();
        if (key == "group") {
            auto group = parent(path);
            while (!group.empty() && !glob(pattern, group) && !glob(pattern, leaf(group)))
                group = parent(group);
            if (group.empty())
                return false;
        } else if (!glob(pattern, key == "path"   ? path
                                  : key == "part" ? leaf(path)
                                                  : std::string_view(mat.name)))
            return false;
    }
    return true;
}
bool matchesSurface(const Json &select, const Triangle &tri) {
    return !select.contains("surface") || glob(select.at("surface").get_ref<const std::string &>(),
                                               tri.surface.empty() ? "other" : tri.surface);
}

// Each entry owns a bit in MaskStep::fields. The first two blend as linear RGB.
struct PaintProperty {
    const char *key;
    float Finish::*scalar{};
};
constexpr auto paintProperties = std::to_array<PaintProperty>({
    {"color"},
    {"substrate"},
    {"metallic", &Finish::metallic},
    {"roughness", &Finish::roughness},
    {"substrate_metallic", &Finish::substrateMetallic},
    {"substrate_roughness", &Finish::substrateRoughness},
    {"grain", &Finish::grain},
    {"wear", &Finish::wear},
    {"grime", &Finish::grime},
    {"scratches", &Finish::scratches},
    {"heat", &Finish::heat},
    {"dirt", &Finish::dirt},
    {"chips", &Finish::chips},
    {"oxide", &Finish::oxide},
    {"grease", &Finish::grease},
    {"mud", &Finish::mud},
});
static_assert(paintProperties.size() <= 16);
uint16_t paintFields(const Json &layer) {
    uint16_t bits = 0;
    for (size_t k = 0; k < paintProperties.size(); ++k)
        if (layer.contains(paintProperties[k].key))
            bits |= uint16_t(1u << k);
    return bits;
}
Vec3 direction(const std::string &a) {
    float s = a[0] == '-' ? -1.f : 1.f;
    return {a.back() == 'x' ? s : 0, a.back() == 'y' ? s : 0, a.back() == 'z' ? s : 0};
}
void applyFinish(Finish &f, const Json &l, uint8_t layer) {
    if (l.contains("color"))
        f.color = color(l.at("color"));
    if (l.contains("substrate"))
        f.substrate = color(l.at("substrate"));
    for (size_t k = 2; k < paintProperties.size(); ++k) {
        auto [key, member] = paintProperties[k];
        auto &v = f.*member;
        v = l.value(key, v);
    }
    if (l.contains("seam_m"))
        f.seamLayer = layer;
    if (l.contains("rivet_m"))
        f.rivetLayer = layer;
    if (l.contains("scale_m"))
        f.scaleLayer = layer;
    f.seed = l.value("seed", f.seed);
    f.scale = l.value("scale_m", f.scale);
    f.width = l.value("width_m", f.width);
    f.panel_m = l.value("panel_m", f.panel_m);
    f.seam_m = l.value("seam_m", f.seam_m);
    f.recess_m = l.value("recess_m", f.recess_m);
    f.rivet_m = l.value("rivet_m", f.rivet_m);
    f.rivet_height_m = l.value("rivet_height_m", f.rivet_height_m);
    f.bump_m = l.value("bump_m", f.bump_m);
    if (l.contains("panel_offset_m")) {
        const auto &p = l.at("panel_offset_m");
        f.panel_offset_m = {p[0].get<float>(), p[1].get<float>(), p[2].get<float>()};
    }
    if (l.contains("axis"))
        f.axis = direction(l.at("axis"));
}
} // namespace

void blendFinish(Finish &f, const Finish &target, uint16_t fields, float weight) {
    if (fields & 1)
        f.color = mix(f.color, target.color, weight);
    if (fields & 2)
        f.substrate = mix(f.substrate, target.substrate, weight);
    for (size_t k = 2; k < paintProperties.size(); ++k)
        if (fields & (1u << k)) {
            auto member = paintProperties[k].scalar;
            auto &v = f.*member;
            v += (target.*member - v) * weight;
        }
}

Vec3 parseColor(const std::string &value) {
    return color(value);
}

std::vector<int> selection(const Model &model, const Json &selector) {
    std::vector<int> ids;
    for (const auto &part : model.parts) {
        if (!matches(selector, part, model.materials.at(part.material)))
            continue;
        for (size_t i = part.first; i < part.first + part.count; ++i)
            if (matchesSurface(selector, model.triangles[i]))
                ids.push_back(int(i));
    }
    return ids;
}

Json selectorSchema() {
    Json fields = Json::object();
    for (auto key : {"part", "group", "material", "path", "surface"})
        fields[key] = {{"type", "string"}, {"minLength", 1}, {"maxLength", 512}};
    fields["emissive"] = {{"type", "boolean"}};
    return {{"type", "object"},
            {"properties", fields},
            {"additionalProperties", false},
            {"description", "AND of case-sensitive globs (* and ?). Group matches any ancestor; surface "
                            "is a Sculta analytic kind. {} selects all."}};
}

Json uvSchema() {
    return {
        {"uv_mode",
         {{"type", "string"},
          {"enum", {"smart", "legacy", "preserve"}},
          {"description",
           "Unfold curved strips, reproduce the original projection, or reuse TEXCOORD_0."}}},
        {"uv_padding",
         {{"type", "integer"},
          {"minimum", 1},
          {"maximum", 32},
          {"description", "Gutter per island in pixels. In preserve mode only fills unused pixels."}}},
        {"texels_per_meter",
         {{"type", "number"},
          {"minimum", 0},
          {"maximum", 1000000},
          {"description", "Target atlas density in texels/m. Zero fits automatically."}}}};
}

// Use the same plain layer values for discovery and baking. A preset replaces
// the finish while preserving the selected geometry's relief, axis and seed.
const Json &materialPresets() {
    static const Json library = [] {
        Json defaults = {{"chipped_enamel",
                          {{"color", "#EFA632"},
                           {"metallic", 0},
                           {"roughness", .36},
                           {"substrate", "#555D60"},
                           {"substrate_metallic", .94},
                           {"substrate_roughness", .42},
                           {"grain", .27},
                           {"wear", .94},
                           {"chips", .95},
                           {"scratches", .32},
                           {"grime", .32},
                           {"scale_m", .12},
                           {"width_m", .025}}},
                         {"oxidized_aluminum",
                          {{"color", "#A3B1BC"},
                           {"metallic", .93},
                           {"roughness", .38},
                           {"substrate", "#D6DADD"},
                           {"substrate_metallic", .98},
                           {"substrate_roughness", .25},
                           {"grain", .55},
                           {"wear", .75},
                           {"oxide", .92},
                           {"scratches", .52},
                           {"grime", .21},
                           {"scale_m", .14},
                           {"width_m", .019}}},
                         {"greased_steel",
                          {{"color", "#717981"},
                           {"metallic", .96},
                           {"roughness", .32},
                           {"substrate", "#B8BEC2"},
                           {"substrate_metallic", .98},
                           {"substrate_roughness", .21},
                           {"grain", .39},
                           {"wear", .89},
                           {"grease", .94},
                           {"scratches", .63},
                           {"grime", .29},
                           {"scale_m", .16},
                           {"width_m", .018}}},
                         {"muddy_rubber",
                          {{"color", "#262826"},
                           {"metallic", 0},
                           {"roughness", .81},
                           {"substrate", "#454943"},
                           {"substrate_metallic", 0},
                           {"substrate_roughness", .62},
                           {"grain", .73},
                           {"wear", .72},
                           {"mud", .96},
                           {"scratches", .18},
                           {"grime", .24},
                           {"scale_m", .11},
                           {"width_m", .024}}}};
        for (auto &preset : defaults)
            for (auto field : paintProperties)
                if (field.scalar && !preset.contains(field.key))
                    preset[field.key] = 0;
        return defaults;
    }();
    return library;
}

Json recipeSchema() {
    Json hex = {{"type", "string"}, {"minLength", 7}, {"maxLength", 7}, {"description", "sRGB #RRGGBB"}};
    Json fields = {{"select", selectorSchema()},
                   {"name", {{"type", "string"}, {"minLength", 1}, {"maxLength", 64}}},
                   {"color", hex},
                   {"substrate", hex},
                   {"scale_m", number(.00001, 10000)},
                   {"width_m", number(.00001, 1000)},
                   {"axis", {{"type", "string"}, {"enum", {"x", "y", "z", "-x", "-y", "-z"}}}}};
    for (auto field : paintProperties)
        if (field.scalar)
            fields[field.key] = number(0, 1);
    fields["preset"] = {
        {"type", "string"},
        {"description", "Base finish for an unmasked layer. Explicit fields override its defaults."}};
    for (auto it = materialPresets().begin(); it != materialPresets().end(); ++it)
        fields["preset"]["enum"].push_back(it.key());
    Json seed = {{"type", "integer"}, {"minimum", 0}, {"maximum", 4294967295u}};
    fields["seed"] = seed;
    fields["seed"]["description"] =
        "Override the recipe seed for paint, deposits and bump on an unmasked layer.";
    fields["substrate_metallic"]["description"] =
        "Metallic factor under worn paint and scratches. Default 0.93.";
    fields["substrate_roughness"]["description"] =
        "Roughness under worn paint and scratches. Default 0.4.";
    fields["chips"]["description"] = "Flaking paint around convex edges, scaled by wear.";
    fields["oxide"]["description"] = "Chalky oxidation on exposed metal and in creases.";
    fields["grease"]["description"] = "Glossy dark oil that pools in creases.";
    fields["mud"]["description"] = "Earth deposits concentrated in recesses and low on the model.";
    fields["dirt"]["description"] = "Dust, flecks and streaks over paint and decals. Follows axis and "
                                    "accumulates in sheltered areas.";
    for (auto key : {"panel_m", "seam_m", "recess_m", "rivet_m", "rivet_height_m", "bump_m"})
        fields[key] = number(0, 1000);
    fields["panel_offset_m"] = {
        {"type", "array"}, {"minItems", 3}, {"maxItems", 3}, {"items", number(-10000, 10000)}};
    fields["mask"] = {{"type", "string"},
                      {"enum",
                       {"facing", "height", "curvature", "proximity", "exposure", "cavity",
                        "world_normal", "position", "ao", "material_id"}}};
    fields["material_index"] = {{"type", "integer"}, {"minimum", 0}, {"maximum", 16777214}};
    fields["mask_range"] = {
        {"type", "array"},
        {"minItems", 2},
        {"maxItems", 2},
        {"items", number(-100000, 100000)},
        {"description", "Smooth transition from zero to full strength. Reverse to invert."}};
    fields["mask_axis"] = fields.at("axis");
    fields["near_part"] = selectorSchema().at("properties").at("part");
    fields["opacity"] = number(0, 1);
    fields["use_mask"] = fields.at("name");
    Json nodeFields = Json::object();
    for (auto key :
         {"name", "select", "scale_m", "mask_axis", "mask_range", "near_part", "material_index"})
        nodeFields[key] = fields.at(key);
    nodeFields["op"] = fields.at("mask");
    for (auto op : {"noise", "select", "multiply", "add", "subtract", "min", "max", "mix", "copy"})
        nodeFields["op"]["enum"].push_back(op);
    for (auto key : {"a", "b"})
        nodeFields[key] = fields.at("name");
    nodeFields["weight"] = number(0, 1);
    nodeFields["threshold"] = number(-100000, 100000);
    nodeFields["falloff"] = number(0, 100000);
    nodeFields["invert"] = {{"type", "boolean"}};
    nodeFields["seed"] = seed;
    Json node = {{"type", "object"},
                 {"properties", nodeFields},
                 {"required", {"name", "op"}},
                 {"additionalProperties", false}};
    Json layer = {{"type", "object"},
                  {"required", {"select"}},
                  {"properties", fields},
                  {"minProperties", 2},
                  {"additionalProperties", false}};
    Json schema = {{"type", "object"},
                   {"additionalProperties", false},
                   {"properties",
                    {{"seed", seed},
                     {"resolution", {{"type", "integer"}, {"minimum", 256}, {"maximum", 4096}}},
                     {"mesh_maps", {{"type", "boolean"}}},
                     {"ao_radius_m", number(0, 1000)},
                     {"ao_samples", {{"type", "integer"}, {"minimum", 1}, {"maximum", 64}}},
                     {"decals", {{"type", "array"}, {"items", decalSchema()}, {"maxItems", 32}}},
                     {"layers", {{"type", "array"}, {"items", layer}, {"maxItems", 128}}}}}};
    schema["properties"]["masks"] = {{"type", "array"}, {"items", node}, {"maxItems", maxMasks}};
    schema["properties"].update(uvSchema());
    return schema;
}

// Use the same structural constraints for recipes on disk and the MCP input schemas.
void checkSchema(const Json &schema, const Json &value, const std::string &name) {
    auto fail = [&](const std::string &why) { throw invalid_argument(name + ": " + why); };
    auto type = schema.at("type").get<std::string>();
    if (type == "object") {
        if (!value.is_object())
            fail("expected object");
        const auto &fields = schema.at("properties");
        for (auto &key : schema.value("required", std::vector<std::string>{}))
            if (!value.contains(key))
                fail("missing " + key);
        if (value.size() < schema.value("minProperties", 0u))
            fail("layer needs a finish property");
        for (const auto &[key, v] : value.items()) {
            if (!fields.contains(key))
                fail("unknown field '" + key + "'");
            checkSchema(fields.at(key), v, name + "." + key);
        }
    } else if (type == "array") {
        if (!value.is_array() || value.size() > schema.value("maxItems", 128u) ||
            value.size() < schema.value("minItems", 0u))
            fail("expected array with " + std::to_string(schema.value("minItems", 0u)) + " to " +
                 std::to_string(schema.value("maxItems", 128u)) + " entries");
        for (size_t i = 0; i < value.size(); ++i)
            checkSchema(schema.at("items"), value[i], name + "[" + std::to_string(i) + "]");
    } else if (type == "string") {
        if (!value.is_string())
            fail("expected string");
        const auto &s = value.get_ref<const std::string &>();
        if (s.size() < schema.value("minLength", 0u) || s.size() > schema.value("maxLength", 4096u) ||
            s.find('\0') != s.npos)
            fail("invalid string length or NUL character");
    } else if (type == "boolean") {
        if (!value.is_boolean())
            fail("expected boolean");
    } else {
        if (!value.is_number() || (type == "integer" && !value.is_number_integer()))
            fail("expected " + type);
        double x = value.get<double>();
        if (!(x >= schema.at("minimum").get<double>() && x <= schema.at("maximum").get<double>()))
            fail("expected " + schema.at("minimum").dump() + " to " + schema.at("maximum").dump());
    }
    if (schema.contains("enum")) {
        const auto &choices = schema.at("enum");
        if (std::find(choices.begin(), choices.end(), value) == choices.end())
            fail("expected one of " + choices.dump());
    }
}

Recipe compile(const Model &model, const Json &recipe, const ArtworkFiles &art) {
    checkSchema(recipeSchema(), recipe, "recipe");
    std::set<std::string> names;
    for (auto stack : {"layers", "decals", "masks"}) {
        if (!recipe.contains(stack))
            continue;
        for (const auto &item : recipe.at(stack)) {
            if (!item.contains("name"))
                continue;
            auto &name = item.at("name").get_ref<const std::string &>();
            if (!names.insert(name).second)
                throw invalid_argument("Duplicate name '" + name +
                                       "'. Each mask, layer and decal needs a distinct name.");
            if (item.size() == 2 && item.contains("select"))
                throw invalid_argument("Layer '" + name + "' needs a finish property");
        }
    }
    Recipe result;
    result.seed = recipe.value("seed", 0u);
    result.resolution = recipe.value("resolution", 1024);
    result.uv = {recipe.value("uv_mode", "smart"),
                 recipe.value("uv_padding", result.resolution < 1024 ? 1 : 2),
                 recipe.value("texels_per_meter", 0.)};
    if (result.uv.mode == "preserve" && result.uv.density != 0)
        throw invalid_argument(
            "uv_mode=preserve fixes the layout. Remove texels_per_meter or set it to zero.");
    result.aoRadius = recipe.value("ao_radius_m", 0.f);
    if (recipe.value("mesh_maps", false))
        result.mesh.set();
    result.samples = recipe.value("ao_samples", 8);
    result.finishes.resize(model.triangles.size());
    for (const auto &part : model.parts) {
        const auto &mat = model.materials.at(part.material);
        Finish f;
        f.seed = result.seed;
        f.color = mat.base;
        f.metallic = mat.metallic;
        f.roughness = mat.roughness;
        std::fill_n(result.finishes.begin() + part.first, part.count, f);
    }
    std::map<std::string, std::shared_ptr<const DistanceField>> distances;
    size_t references = 0, proximityTriangles = 0;
    auto reference = [&](const Json &node, const char *key) {
        auto name = node.value(key, "");
        auto found = result.maskIds.find(name);
        if (found == result.maskIds.end())
            throw invalid_argument(std::string(key) + " must reference an earlier mask, got '" + name +
                                   "'");
        return found->second;
    };
    auto configure = [&](Mask &m, const Json &l, const std::string &kind) {
        if (kind == "height")
            m.kind = MaskKind::Height;
        if (kind == "curvature")
            m.kind = MaskKind::Curvature;
        if (kind == "cavity")
            m.kind = MaskKind::Cavity;
        if (kind == "position")
            m.kind = MaskKind::Position;
        if (kind == "material_id") {
            m.kind = MaskKind::MaterialId;
            m.material = l.value("material_index", -1);
            if (m.material < 0 || size_t(m.material) >= model.materials.size())
                throw invalid_argument("material_id needs a valid source material_index");
        } else if (l.contains("material_index"))
            throw invalid_argument("material_index requires material_id");
        if (kind == "exposure" || kind == "ao") {
            if (result.aoRadius <= 0)
                throw invalid_argument("Exposure mask requires positive ao_radius_m");
            m.kind = MaskKind::Exposure;
            result.exposure = true;
        }
        if (kind == "proximity") {
            if (!l.contains("near_part"))
                throw invalid_argument("Proximity mask requires near_part");
            auto name = l.at("near_part").get<std::string>();
            auto &tree = distances[name];
            if (!tree) {
                auto ids = selection(model, {{"part", name}});
                if ((proximityTriangles += ids.size()) > 2000000)
                    throw invalid_argument("Proximity targets exceed two million triangles");
                tree = distanceField(model, ids);
            }
            m.kind = MaskKind::Proximity;
            m.near = tree;
            m.low = .2f;
            m.high = 0;
        } else if (l.contains("near_part"))
            throw invalid_argument("near_part requires a proximity mask");
        if (l.contains("mask_axis") && kind != "height" && kind != "facing" && kind != "position" &&
            kind != "world_normal")
            throw invalid_argument("mask_axis requires height, facing, position or world_normal");
        m.axis = direction(l.value("mask_axis", "y"));
        if (l.contains("mask_range")) {
            auto &range = l.at("mask_range");
            m.low = range[0].get<float>();
            m.high = range[1].get<float>();
            if (m.low == m.high || (m.near && std::min(m.low, m.high) < 0))
                throw invalid_argument("Use distinct mask_range endpoints and nonnegative distances");
        }
    };
    // Resolve references once, in declaration order. Cycles and forward references fail here.
    for (const auto &node : recipe.value("masks", Json::array())) {
        const auto op = node.at("op").get<std::string>();
        const int id = int(result.graph.size());
        Mask m;
        configure(m, node, op);
        static const std::map<std::string, MaskKind> operators = {
            {"multiply", MaskKind::Multiply}, {"add", MaskKind::Add}, {"subtract", MaskKind::Subtract},
            {"min", MaskKind::Min},           {"max", MaskKind::Max}, {"mix", MaskKind::Mix},
            {"copy", MaskKind::Reference}};
        if (auto it = operators.find(op); it != operators.end()) {
            m.kind = it->second;
            m.a = reference(node, "a");
            if (op != "copy")
                m.b = reference(node, "b");
            m.weight = node.value("weight", .5f);
        }
        if ((m.a < 0 && node.contains("a")) || (m.b < 0 && node.contains("b")) ||
            (op != "mix" && node.contains("weight")))
            throw invalid_argument("Invalid mask operands for " + op);
        if (op == "noise") {
            m.kind = MaskKind::Noise;
            m.scale = node.value("scale_m", .1f);
            m.seed = result.seed + node.value("seed", 0u);
        } else if (node.contains("scale_m") || node.contains("seed"))
            throw invalid_argument("scale_m and seed require noise");
        if (op == "select") {
            m.kind = MaskKind::Selection;
            if (!node.contains("select"))
                throw invalid_argument("select mask needs a selector");
            auto ids = selection(model, node.at("select"));
            if (ids.empty())
                throw invalid_argument("Mask selector matched no triangles");
            if (result.selected.empty())
                result.selected.resize(model.triangles.size());
            for (int tri : ids)
                result.selected[tri].set(id);
        } else if (node.contains("select"))
            throw invalid_argument("Mask selector requires op=select");
        m.invert = node.value("invert", false);
        m.remap = node.contains("mask_range") || op == "proximity";
        if (node.contains("threshold")) {
            if (node.contains("mask_range") || op == "proximity")
                throw invalid_argument("Use mask_range for proximity or instead of threshold");
            float center = node.at("threshold"), radius = node.value("falloff", 0.f);
            m.low = center - radius;
            m.high = center + radius;
            m.threshold = m.low == m.high;
            m.remap = true;
        } else if (node.contains("falloff"))
            throw invalid_argument("falloff needs threshold");
        result.graphEdges |= op == "curvature" || op == "cavity";
        result.maskIds.emplace(node.at("name").get<std::string>(), id);
        result.graph.push_back(m);
    }
    for (auto &l : recipe.value("layers", Json::array())) {
        // Expand once per layer, before computing which previous mask fields it replaces.
        // The editable recipe keeps its preset name and only the user's overrides.
        if (l.contains("preset")) {
            if (l.contains("mask") || l.contains("use_mask"))
                throw invalid_argument("Set preset on an unmasked layer");
            Json resolved = materialPresets().at(l.at("preset").get<std::string>());
            resolved.update(l);
            l = std::move(resolved);
        }
        const auto &sel = l.at("select");
        auto layer = uint8_t(result.matches.size());
        const bool masked = l.contains("mask") || l.contains("use_mask");
        const auto fields = paintFields(l);
        result.deposits |= l.value("dirt", 0.f) > 0;
        if (masked) {
            if (!fields)
                throw invalid_argument("A mask needs a color, PBR factor or weathering strength");
            for (const auto &[key, value] : l.items())
                if (key != "select" && key != "name" && key != "mask" && key != "mask_axis" &&
                    key != "mask_range" && key != "near_part" && key != "opacity" && key != "use_mask" &&
                    key != "material_index" &&
                    std::ranges::find(paintProperties, key, &PaintProperty::key) == paintProperties.end())
                    throw invalid_argument("Set " + key + " on an unmasked layer");
            if (result.steps.empty())
                result.steps.resize(model.triangles.size());
            result.masks.resize(layer + 1);
            Mask &m = result.masks.back();
            applyFinish(m.target, l, layer + 1);
            m.opacity = l.value("opacity", 1.f);
            if (l.contains("use_mask")) {
                if (l.contains("mask") || l.contains("mask_axis") || l.contains("near_part") ||
                    l.contains("material_index") || l.contains("mask_range"))
                    throw invalid_argument(
                        "use_mask accepts opacity. Put mask options on the named mask.");
                m.kind = MaskKind::Reference;
                m.a = reference(l, "use_mask");
                m.remap = false;
            } else
                configure(m, l, l.at("mask"));
        } else if (l.contains("mask_range") || l.contains("near_part") || l.contains("mask_axis") ||
                   l.contains("opacity") || l.contains("material_index"))
            throw invalid_argument("Mask options require a mask");
        size_t parts = 0, total = 0;
        for (const auto &part : model.parts) {
            if (!matches(sel, part, model.materials.at(part.material)))
                continue;
            size_t before = total;
            for (size_t i = part.first; i < part.first + part.count; i++) {
                if (matchesSurface(sel, model.triangles[i])) {
                    if (masked) {
                        if (++references > 8000000)
                            throw invalid_argument("Too many masked triangles");
                        result.steps[i].push_back({layer, fields});
                    } else {
                        applyFinish(result.finishes[i], l, layer + 1);
                        // A later uniform edit supersedes only those fields on earlier masks.
                        if (!result.steps.empty() && fields)
                            for (auto &step : result.steps[i])
                                step.fields &= ~fields;
                    }
                    ++total;
                }
            }
            parts += total > before;
        }
        if (!total)
            throw invalid_argument("Layer " + l.value("name", std::to_string(result.matches.size())) +
                                   " matched no triangles: " + sel.dump() + ". " + suggest(model, sel));
        result.matches.push_back({{"select", sel}, {"parts", parts}, {"triangles", total}});
        if (masked)
            result.matches.back()["mask"] = l.at(l.contains("use_mask") ? "use_mask" : "mask");
        if (l.contains("preset"))
            result.matches.back()["preset"] = l.at("preset");
        if (l.contains("name"))
            result.matches.back()["name"] = l.at("name");
    }
    for (const auto &f : result.finishes) {
        if (f.rivet_m > 0 && f.panel_m <= 0)
            throw invalid_argument("rivet_m requires a positive panel_m");
        if (f.panel_m > 0 && f.seam_m + 4 * f.rivet_m >= f.panel_m)
            throw invalid_argument("panel_m must exceed seam_m + 4 * rivet_m");
        result.normals |= f.panel_m > 0 || f.bump_m > 0;
    }
    if (recipe.contains("decals") && !recipe.at("decals").empty())
        result.decals = compileDecals(model, recipe.at("decals"), art, result.normals);
    return result;
}

Model isolate(const Model &model, const Json &sel) {
    Model view;
    view.materials = model.materials;
    for (auto part : model.parts) {
        if (!matches(sel, part, model.materials.at(part.material)))
            continue;
        auto start = view.triangles.size();
        for (size_t i = part.first; i < part.first + part.count; ++i) {
            if (!matchesSurface(sel, model.triangles[i]))
                continue;
            Triangle &t = view.triangles.emplace_back(model.triangles[i]);
            t.part = int(view.parts.size());
        }
        if (start != view.triangles.size()) {
            part.first = start;
            part.count = view.triangles.size() - start;
            view.parts.push_back(std::move(part));
        }
    }
    if (view.parts.empty())
        throw invalid_argument("Preview selector matched no triangles. " + suggest(model, sel));
    return view;
}

Json inspect(const Model &model, const Json &sel, bool details) {
    checkSchema(selectorSchema(), sel, "select");
    std::set<std::string> groups, materials;
    Json surfaces = Json::object(), entries = Json::array();
    size_t parts = 0, total = 0;
    for (const auto &part : model.parts) {
        auto &m = model.materials.at(part.material);
        if (!matches(sel, part, m))
            continue;
        size_t count = 0;
        for (size_t i = part.first; i < part.first + part.count; i++) {
            const auto &tri = model.triangles[i];
            if (!matchesSurface(sel, tri))
                continue;
            const auto &k = tri.surface.empty() ? "other" : tri.surface;
            surfaces[k] = surfaces.value(k, 0) + 1;
            ++count;
        }
        if (!count)
            continue;
        ++parts;
        total += count;
        materials.insert(m.name);
        if (!parent(part.path).empty())
            groups.emplace(parent(part.path));
        if (details) {
            Json item = {{"path", part.path}, {"material", m.name}, {"triangles", count}};
            const auto &node = model.doc.at("nodes").at(part.node);
            if (node.contains("extras") && node.at("extras").contains("sculta"))
                item["sculta"] = node.at("extras").at("sculta");
            entries.push_back(std::move(item));
        }
    }
    Json summary = {{"parts", parts},   {"triangles", total},   {"materials", materials},
                    {"groups", groups}, {"surfaces", surfaces}, {"asset", model.doc.at("asset")}};
    if (details) {
        summary["items"] = std::move(entries);
        summary["sourceMaterials"] = Json::array();
        for (const auto &mat : model.materials) {
            if (!materials.contains(mat.name))
                continue;
            summary["sourceMaterials"].push_back(
                {{"name", mat.name},
                 {"linearColor", {mat.base.x, mat.base.y, mat.base.z, mat.alpha}},
                 {"roughness", mat.roughness},
                 {"metallic", mat.metallic},
                 {"emissive", {mat.emissive.x, mat.emissive.y, mat.emissive.z}}});
        }
    }
    return summary;
}
} // namespace patina
