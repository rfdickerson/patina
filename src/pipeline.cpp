#include "pipeline.hpp"
#include "finish.hpp"

#include <set>

namespace patina {
using std::invalid_argument;
namespace fs = std::filesystem;

// The CLI, MCP and pipeline share the same bake option definitions.
Json bakeFields() {
    Json flag = {{"type", "boolean"}};
    auto integer = [](int lo, int hi) {
        return Json{{"type", "integer"}, {"minimum", lo}, {"maximum", hi}};
    };
    Json edit = {{"resolution", integer(256, 4096)}};
    edit.update(uvSchema());
    edit["cage_m"] = {{"type", "number"},
                      {"minimum", .000001},
                      {"maximum", 10000},
                      {"description", "Outward and inward projection range in metres, default 0.02"}};
    edit["dds"] = flag;
    edit["mesh_maps"] = flag;
    edit["mesh_maps"]["description"] = "Bake all six raw mesh maps as PNGs in a package.";
    edit["match_parts"] = flag;
    edit["match_parts"]["description"] = "Only project between identical full part paths.";
    edit["max_projection_miss"] = {
        {"type", "number"},
        {"minimum", 0},
        {"maximum", 1},
        {"description", "Maximum fraction of missed rays per low part. Requires high_source. "
                        "Use 0 for no misses or 1 to clear the limit."}};

    edit["godot"] = flag;
    edit["godot"]["description"] =
        "Godot 4 GLB with mip filtering and lightmap UV2. Bake with dds for an import script.";
    edit["lightmap_uv"] = integer(0, INT32_MAX);
    edit["lightmap_uv"]["description"] =
        "Source TEXCOORD index for Godot UV2. Defaults to set 1 when available.";

    edit["view"] = {
        {"type", "string"},
        {"enum", {"iso", "low-iso", "rear-iso", "front", "back", "top", "left", "right", "quad"}}};
    edit["size"] = integer(64, 2048);
    return edit;
}

namespace {
Json object(Json properties, Json required = Json::array()) {
    return {{"type", "object"},
            {"additionalProperties", false},
            {"properties", std::move(properties)},
            {"required", std::move(required)}};
}

// The same target name must denote one safe directory on Linux and Windows.
std::string targetKey(std::string name) {
    constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyz0123456789";
    for (auto &c : name)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    if (!letters.contains(name.front()) ||
        !std::ranges::all_of(name, [&](char c) { return letters.contains(c) || c == '-' || c == '_'; }))
        throw invalid_argument("Expected a target name matching [A-Za-z0-9][A-Za-z0-9_-]*");
    if (name == "con" || name == "prn" || name == "aux" || name == "nul" ||
        (name.size() == 4 && (name.starts_with("com") || name.starts_with("lpt")) &&
         name.back() >= '1' && name.back() <= '9'))
        throw invalid_argument("Reserved target name " + name);
    return name;
}

Json targetSummary(const std::string &name, const Json &checks, Json &report) {
    Json target = {{"name", name}, {"checks", checks}};
    for (auto key : {"source", "high_source", "triangles", "highTriangles", "parts", "resolution",
                     "checked", "normalMap", "displacementMap", "lint", "files"})
        if (report.contains(key))
            target[key] = std::move(report.at(key));
    auto &atlas = report.at("atlas");
    if (atlas.contains("projection")) {
        // Per-part data remains available in the individual package manifest.
        target["projection"] = std::move(atlas.at("projection"));
        target["projection"].erase("byPart");
    }
    if (atlas.contains("displacement"))
        target["displacement"] = std::move(atlas.at("displacement"));
    return target;
}
} // namespace

Json pipelineSchema() {
    Json path = {{"type", "string"}, {"minLength", 1}, {"maxLength", 4096}};
    Json flag = {{"type", "boolean"}};
    Json count = {{"type", "integer"}, {"minimum", 0}, {"maximum", INT32_MAX}};
    Json checks = object({{"max_triangles", count},
                          {"max_warnings", count},
                          {"require_normal", flag},
                          {"require_displacement", flag}});
    checks["properties"]["max_warnings"]["description"] =
        "Maximum number of entries in the full bake lint array.";
    Json fields = {{"source", path},
                   {"high_source", path},
                   {"recipe_file", path},
                   {"code", {{"type", "string"}, {"minLength", 1}, {"maxLength", 65536}}},
                   {"bake", object(bakeFields())},
                   {"checks", checks}};
    auto target = object(fields, {"name"});
    target["properties"]["name"] = {
        {"type", "string"},
        {"minLength", 1},
        {"maxLength", 64},
        {"pattern", "^[A-Za-z0-9][A-Za-z0-9_-]*$"},
        {"description", "Unique directory name, ignoring case. Avoid Windows device names."}};
    fields["version"] = {{"type", "integer"}, {"minimum", 1}, {"maximum", 1}};
    fields["targets"] = {{"type", "array"}, {"minItems", 1}, {"maxItems", 8}, {"items", target}};
    auto schema = object(fields, {"version", "targets"});
    schema["description"] = "Each target needs a source. It inherits root fields, overriding bake and "
                            "checks by key. Input paths are relative to this file.";
    schema["anyOf"] =
        Json::array({Json{{"required", {"source"}}},
                     Json{{"properties", {{"targets", {{"items", {{"required", {"source"}}}}}}}}}});
    return schema;
}

void BuildTarget::verify(const Json &report) const {
    auto check = [&](const std::string &key, const Json &actual) {
        if (!checks.contains(key))
            return;
        const auto &expected = checks.at(key);
        if (actual.is_boolean() ? (!expected.get<bool>() || actual.get<bool>()) : actual <= expected)
            return;
        Json details = {{"check", key}, {"actual", actual}, {"expected", expected}};
        if (key == "max_warnings")
            details["lint"] = report.at("lint");
        throw BuildFailure(key + " expected " + expected.dump() + ", got " + actual.dump(),
                           std::move(details));
    };
    check("max_triangles", report.at("triangles"));
    check("max_warnings", report.at("lint").size());
    check("require_normal", report.at("normalMap"));
    check("require_displacement", report.at("displacementMap"));
}

Result Session::build(const Json &args) const {
    const bool dry = args.value("dry_run", false);
    if (dry == args.contains("out"))
        throw invalid_argument("Choose dry_run=true or a fresh out directory");
    const auto path = resolve(args.at("pipeline_file"));
    const auto pipeline = readDocument(path, "pipeline");
    checkSchema(pipelineSchema(), pipeline, "pipeline");
    const auto &targets = pipeline.at("targets");
    const auto selected = args.value("target", "");
    std::set<std::string> names;
    for (const auto &target : targets) {
        const auto name = target.at("name").get<std::string>();
        if (!names.insert(targetKey(name)).second)
            throw invalid_argument("Duplicate target name " + name);
        if (!target.contains("source") && !pipeline.contains("source"))
            throw invalid_argument("Target '" + name + "' needs a source");
    }
    if (!selected.empty() &&
        !std::ranges::any_of(targets, [&](const Json &t) { return t.at("name") == selected; }))
        throw invalid_argument("Unknown target '" + selected + "'");

    Json report = {{"pipeline_file", args.at("pipeline_file")},
                   {"version", PATINA_VERSION},
                   {"dry_run", dry},
                   {"targets", Json::array()}};
    Path destination = path.parent_path();
    if (!dry) {
        destination = resolve(args.at("out")).lexically_normal();
        if (fs::exists(destination) && !(fs::is_directory(destination) && fs::is_empty(destination)))
            throw invalid_argument("Output exists. Choose an empty build directory");
        report["out"] = args.at("out");
    }

    Outputs batch;
    for (const auto &target : targets) {
        const auto name = target.at("name").get<std::string>();
        if (!selected.empty() && selected != name)
            continue;
        auto merged = [&](const char *field) {
            Json options = pipeline.value(field, Json::object());
            if (target.contains(field))
                options.update(target.at(field));
            return options;
        };
        const auto bake = merged("bake");
        auto options = bake;
        for (auto key : {"source", "high_source", "recipe_file", "code"}) {
            if (target.contains(key))
                options[key] = target.at(key);
            else if (pipeline.contains(key))
                options[key] = pipeline.at(key);
        }
        options["out"] = name;
        // A dry run also exercises preview rendering, GLB packing and optional compression.
        // Discard its encoded bytes before starting the next target.
        Outputs trial;
        BuildTarget job{path.parent_path(), destination / name, dry ? trial : batch, merged("checks")};
        try {
            auto result = Session(root).execute("bake", options, &job);
            auto summary = targetSummary(name, job.checks, result.report);
            summary["bake"] = bake;
            if (options.contains("recipe_file"))
                summary["recipe_file"] = options.at("recipe_file");
            report["targets"].push_back(std::move(summary));
        } catch (const std::exception &e) {
            Json details = {{"target", name}};
            if (auto failure = dynamic_cast<const BuildFailure *>(&e))
                details.update(failure->details);
            throw BuildFailure("Target '" + name + "': " + e.what(), std::move(details));
        }
    }
    if (!dry) {
        batch.addJson(destination / "build.json", report);
        batch.commit();
    }
    return {std::move(report), {}};
}
} // namespace patina
