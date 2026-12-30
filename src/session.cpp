#include "finish.hpp"
#include "assist.hpp"
#include "decals.hpp"
#include "delivery.hpp"
#include "pipe.hpp"
#include "pipeline.hpp"

#include <fstream>
#include <set>

namespace patina {
namespace fs = std::filesystem;
using std::invalid_argument;

Json readDocument(const Path &p, const std::string &kind) {
    if (!fs::is_regular_file(p) || fs::file_size(p) > 1024 * 1024 ||
        asciiLower(p.extension().u8string()) != u8".json")
        throw invalid_argument("Expected a .json " + kind + " up to 1 MiB");
    std::ifstream file(p);
    std::vector<std::set<std::string>> fields;
    return Json::parse(file, [&](int depth, Json::parse_event_t event, Json &value) {
        if (depth > 40)
            throw invalid_argument(kind + " nesting too deep");
        // Reject ambiguous overrides before the JSON parser silently keeps the last value.
        if (kind == "pipeline") {
            if (event == Json::parse_event_t::object_start)
                fields.emplace_back();
            else if (event == Json::parse_event_t::object_end)
                fields.pop_back();
            else if (event == Json::parse_event_t::key &&
                     !fields.back().insert(value.get_ref<const std::string &>()).second)
                throw invalid_argument("Duplicate pipeline field " + value.dump());
        }
        return true;
    });
}
namespace {
Json summary(const Source &source) {
    auto &model = source.model;
    Json report = {{"parts", model.parts.size()}, {"triangles", model.triangles.size()}};
    if (!source.warnings.empty()) {
        report["sourceWarningCount"] = source.warnings.size();
        report["firstSourceWarning"] = source.warnings.front();
    }
    return report;
}

std::set<std::string> images(const Json &recipe) {
    std::set<std::string> result;
    if (recipe.contains("decals"))
        for (auto &d : recipe.at("decals"))
            if (d.contains("image"))
                result.insert(d.at("image"));
    return result;
}

struct Entry {
    const Json &item;
    size_t index;
    std::string_view stack;
};
auto entries(const Json &doc) {
    std::map<std::string, Entry> result;
    for (std::string stack : {"layers", "decals", "masks"}) {
        if (!doc.contains(stack))
            continue;
        size_t i = 0;
        for (auto &item : doc.at(stack)) {
            auto fallback = (stack == "layers" ? "@layer:" : "@decal:") + std::to_string(i);
            result.emplace(item.value("name", fallback), Entry{item, i++,
                                                               stack == "layers"  ? "layers"
                                                               : stack == "masks" ? "masks"
                                                                                  : "decals"});
        }
    }
    return result;
}

Json changes(const Json &previous, const Json &now) {
    Json diff = Json::object();
    for (auto key : {"added", "removed", "updated", "moved", "settings"})
        diff[key] = Json::array();
    auto before = entries(previous), after = entries(now);
    for (auto &[name, item] : before)
        if (!after.contains(name))
            diff["removed"].push_back(name);
    for (auto &[name, item] : after) {
        if (!before.contains(name))
            diff["added"].push_back(name);
        else {
            auto &old = before.at(name);
            if (old.item != item.item)
                diff["updated"].push_back(name);
            if (old.stack != item.stack || old.index != item.index)
                diff["moved"].push_back(name);
        }
    }
    for (auto key : {"resolution", "uv_mode", "uv_padding", "texels_per_meter", "seed", "ao_radius_m",
                     "ao_samples", "relief_ao_m", "mesh_maps"})
        if (previous.contains(key) != now.contains(key) ||
            (now.contains(key) && previous.at(key) != now.at(key)))
            diff["settings"].push_back(key);
    return diff;
}

Json warnings(const Source &source, const Json &atlas) {
    Json result = Json::array();
    auto warn = [&](std::string_view code, size_t count, std::string_view hint) {
        if (count)
            result.push_back({{"code", code}, {"count", count}, {"hint", hint}});
    };
    warn("source", source.warnings.size(), "Check firstSourceWarning and the original Sculta model.");
    warn("nonManifoldEdges", atlas.value("nonManifoldEdges", 0u),
         "Check for overlapping faces before painting seams.");
    warn("boundaryEdges", atlas.value("boundaryEdges", 0u),
         "Check whether these open edges are intentional.");
    if (atlas.contains("trianglesWithoutOwnTexel"))
        warn("trianglesWithoutOwnTexel", atlas.at("trianglesWithoutOwnTexel").get<size_t>(),
             "See atlas.missedByPart and the yellow faces in channel=issues. Increase resolution if "
             "possible.");
    else
        warn("subpixelTriangles", atlas.value("subpixelTriangles", 0u),
             "Raise resolution or run strict to measure actual coverage.");
    if (atlas.contains("relief"))
        warn("undersampledTexels", atlas.at("relief").value("undersampledTexels", 0u),
             "See atlas.undersampledByPart for layer edits and channel=issues for red areas. Dry-run "
             "proposed widths.");
    if (atlas.contains("projection")) {
        const auto &rays = atlas.at("projection");
        warn("unmatchedProjectionParts", rays.at("unmatchedParts").size(),
             "See atlas.projection.unmatchedParts. Restore matching full paths in high_source.");
        warn("projectionMisses", rays.value("missedTexels", 0u),
             "See atlas.projection.byPart and magenta areas in channel=issues. Check part paths, "
             "alignment and cage_m.");
        warn("crossPartProjectionHits", rays.value("crossPartTexels", 0u),
             "Cyan areas in channel=issues sampled a different part path. Check atlas.projection.byPart "
             "and use match_parts for paired meshes.");
    }
    if (atlas.contains("maskTexels"))
        for (const auto &[index, count] : atlas.at("maskTexels").items())
            if (count == 0)
                result.push_back(
                    {{"code", "emptyMask"},
                     {"layerIndex", std::stoi(index)},
                     {"hint", "Check mask_range, direction, opacity or a later override."}});
    return result;
}

void describeProjection(const Projection &projection, Json &report) {
    if (projection.high) {
        report["high_source"] = projection.filename;
        report["cage_m"] = projection.distance;
        report["match_parts"] = projection.matchParts;
        report["highTriangles"] = projection.high->triangles.size();
        if (projection.maxProjectionMiss)
            report["max_projection_miss"] = *projection.maxProjectionMiss;
    }
}

Json checkPairs(const Model &low, const Projection &projection, bool full) {
    if (!projection.matchParts)
        return Json::array();
    std::set<std::string_view> donors, missing;
    for (const auto &part : projection.high->parts)
        donors.insert(part.path);
    bool paired = false;
    for (const auto &part : low.parts) {
        if (donors.contains(part.path))
            paired = true;
        else
            missing.insert(part.path);
    }
    if (!missing.empty() && ((!paired && full) || projection.maxProjectionMiss))
        throw invalid_argument("No high_source matches for '" + std::string(*missing.begin()) +
                               "'. Check full part paths with match_parts enabled.");
    return missing;
}

void checkProjectionLimit(const Json &rays, double limit) {
    // A global hit rate can hide the complete loss of a small part. Report the worst offender.
    const auto &parts = rays.at("byPart");
    auto worst = parts.end();
    double largest = limit;
    for (auto it = parts.begin(); it != parts.end(); ++it) {
        auto &fraction = it->at("missFraction");
        if (!fraction.is_null() && fraction.get<double>() > largest) {
            largest = fraction.get<double>();
            worst = it;
        }
    }
    if (worst != parts.end())
        throw BuildFailure("Projection miss fraction " + Json(largest).dump() + " for '" + worst.key() +
                               "' exceeds max_projection_miss " + Json(limit).dump() +
                               ". Inspect channel=issues and check alignment or cage_m.",
                           {{"check", "max_projection_miss"},
                            {"actual", largest},
                            {"expected", limit},
                            {"part", worst.key()}});
}

void prepare(Source &source, const Recipe &recipe, bool writeScene = false) {
    // A failed unwrap can leave partial UVs. Invalidate the key first, including for dry runs.
    if (source.uvResolution != recipe.resolution || source.uvSettings != recipe.uv) {
        source.uvResolution = 0;
        source.hasTangents = false;
        source.layout = unwrap(source.model, recipe.resolution, recipe.uv);
        source.uvSettings = recipe.uv;
        source.uvResolution = recipe.resolution;
    }
    const bool replaceTangents = writeScene && !source.model.sourceUvs && source.model.sourceTangents;
    if ((recipe.normals || replaceTangents) && !source.hasTangents) {
        tangents(source.model);
        source.hasTangents = true;
    }
}
} // namespace

Json Session::snapshot() const {
    Json report = {{"source", active.filename}, {"recipe", active.recipe}};
    describeProjection(active.projection, report);
    return report;
}

Path Session::resolve(const std::string &name, const Path &base) const {
    Path p(std::u8string(name.begin(), name.end()));
    if (!base.empty() && p.has_root_path())
        throw invalid_argument("Use relative paths for pipeline inputs and recipe artwork");
    if (root.empty())
        return fs::absolute(base / p);
    if (p.has_root_path() || name.find(':') != name.npos)
        throw invalid_argument("Use paths relative to the MCP root");
    auto target = fs::weakly_canonical((base.empty() ? root : base) / p);
    auto relative = target.lexically_relative(root);
    if (relative.empty() || *relative.begin() == ".." || relative == ".")
        throw invalid_argument("Path outside MCP root");
    return target;
}

void Session::set(State next) {
    if (active.source == next.source && active.recipe == next.recipe && active.art == next.art &&
        active.projection == next.projection)
        return;
    if (active.source)
        history.push_back(active);
    if (history.size() > 8)
        history.erase(history.begin());
    future.clear();
    active = std::move(next);
}

Result Session::transaction(const Json &args) {
    std::string action = args.at("action");
    std::string tag = args.value("tag", "default");
    if (action == "checkpoint") {
        if (!active.source)
            throw invalid_argument("No active source");
        if (bookmarks.size() >= 8 && !bookmarks.contains(tag))
            throw invalid_argument("Eight checkpoints in use. List and drop an unused tag.");
        bookmarks[tag] = active;
    } else if (action == "rollback" || action == "drop") {
        if (!bookmarks.contains(tag))
            throw invalid_argument("Unknown checkpoint '" + tag + "'. Use tx list.");
        if (action == "rollback")
            set(bookmarks.at(tag));
        else
            bookmarks.erase(tag);
    } else if (action == "undo" || action == "redo") {
        auto &from = action == "undo" ? history : future;
        auto &to = action == "undo" ? future : history;
        if (from.empty())
            throw invalid_argument("Nothing to " + action);
        to.push_back(std::move(active));
        active = std::move(from.back());
        from.pop_back();
    } else if (action == "reset") {
        active = {};
        lastBake = {};
        history.clear();
        future.clear();
        bookmarks.clear();
    }
    Json tags = Json::array();
    for (const auto &[key, state] : bookmarks)
        tags.push_back(key);
    Json report = {{"source", active.filename},
                   {"undoDepth", history.size()},
                   {"redoDepth", future.size()},
                   {"checkpoints", bookmarks.size()},
                   {"tags", tags}};
    describeProjection(active.projection, report);
    if (action != "list")
        report["recipe"] = active.recipe;
    return {std::move(report), {}};
}

void Session::edit(State &state, const Json &args, const Path &base) const {
    const bool file = args.contains("recipe_file"), append = args.value("append", false);
    if (file && args.contains("recipe"))
        throw invalid_argument("Choose recipe or recipe_file");
    if (append && !file && !args.contains("recipe"))
        throw invalid_argument("append requires recipe or recipe_file. Code already edits in place.");
    Path folder;
    std::set<std::string> incomingImages;
    if (file || args.contains("recipe")) {
        Json incoming;
        if (file) {
            auto path = resolve(args.at("recipe_file"), base);
            incoming = readDocument(path, "recipe");
            folder = path.parent_path();
        } else
            incoming = args.at("recipe");
        checkSchema(recipeSchema(), incoming, "recipe");
        // Pipeline edits resolve artwork beside the pipeline. Give images in a nested
        // recipe their own path before applying edits so two "mark.png" files stay distinct.
        if (!base.empty() && file && folder != base && incoming.contains("decals")) {
            for (auto &decal : incoming.at("decals")) {
                if (!decal.contains("image"))
                    continue;
                const auto &key = decal.at("image").get_ref<const std::string &>();
                Path image(std::u8string(key.begin(), key.end()));
                if (image.has_root_path())
                    throw invalid_argument("A recipe image must use a relative path");
                auto path = (folder.lexically_relative(base) / image).generic_u8string();
                decal["image"] = std::string(path.begin(), path.end());
            }
            folder = base;
        }
        incomingImages = images(incoming);
        if (append) {
            for (auto key : {"layers", "decals", "masks"})
                if (incoming.contains(key)) {
                    for (auto &item : incoming.at(key))
                        state.recipe[key].push_back(item);
                    incoming.erase(key);
                }
            state.recipe.update(incoming);
        } else {
            state.recipe = std::move(incoming);
            state.art.clear();
        }
    }
    if (args.contains("code"))
        applyCode(state.recipe, args.at("code").get_ref<const std::string &>());
    for (auto key : {"resolution", "uv_mode", "uv_padding", "texels_per_meter", "mesh_maps"})
        if (args.contains(key))
            state.recipe[key] = args.at(key);
    checkSchema(recipeSchema(), state.recipe, "recipe");
    const auto used = images(state.recipe);
    std::erase_if(state.art, [&](const auto &entry) { return !used.contains(entry.first); });
    size_t bytes = 0;
    for (const auto &key : used) {
        // Decode only new assets. Snapshots keep their PNGs even after files on disk change.
        bool supplied = incomingImages.contains(key);
        if (supplied || !state.art.contains(key)) {
            auto art = readArtwork(resolve(key, file && supplied ? folder : base));
            if (state.art.contains(key)) {
                if (state.art.at(key)->original != art->original)
                    throw invalid_argument(
                        "Artwork path conflict. Rename the PNG or replace the recipe.");
            } else if (active.art.contains(key) && active.art.at(key)->original == art->original)
                state.art[key] = active.art.at(key);
            else
                state.art[key] = std::move(art);
        }
        auto &art = *state.art.at(key);
        bytes += art.original.size() + art.levels[0].rgba.size();
        if (bytes > 128 * 1024 * 1024)
            throw invalid_argument("Combined artwork exceeds 128 MiB");
    }
}

Result Session::call(const std::string &name, const Json &args) {
    return name == "build" ? build(args) : execute(name, args, nullptr);
}

Result Session::execute(const std::string &name, const Json &args, const BuildTarget *target) {
    if (name == "tx")
        return transaction(args);
    if (args.contains("topic")) {
        if (args.size() != 1)
            throw invalid_argument("Pass topic alone to inspect help");
        return {topicHelp(args.at("topic")), {}};
    }
    if (args.contains("select") && args.contains("part"))
        throw invalid_argument("Use part or select. For multiple filters put part inside select.");
    Json sel =
        args.contains("part") ? Json{{"part", args.at("part")}} : args.value("select", Json::object());
    bool dry = args.value("dry_run", false);
    if (dry && args.contains("out"))
        throw invalid_argument("dry_run cannot write outputs. Use preview=true.");
    const bool rebind = args.value("rebind", false);
    if (rebind && !active.source)
        throw invalid_argument("rebind requires an active source and keeps its current finish");
    if (rebind && (args.contains("recipe_file") || args.contains("recipe")) &&
        !args.value("append", false))
        throw invalid_argument(
            "rebind retains the current recipe. Use code to patch it or append=true to extend it.");
    const Path base = target ? target->base : Path{};
    State state = active;
    if (rebind || args.contains("source")) {
        if (!rebind)
            state = {};
        state.filename = args.value("source", active.filename);
        state.source = std::make_shared<Source>(loadSource(resolve(state.filename, base)));
    }
    if (!state.source)
        throw invalid_argument("Pass source to open a .sculta or .glb, or inspect topic='quickstart'");
    auto &projection = state.projection;
    if (args.contains("high_source")) {
        projection.filename = args.at("high_source");
        auto high = loadSource(resolve(projection.filename, base));
        // Only world geometry is needed after import.
        high.model.doc = nullptr;
        high.model.bin = Bytes{};
        projection.high = std::make_shared<Model>(std::move(high.model));
    }
    if (!projection.high && (args.contains("cage_m") || args.contains("match_parts") ||
                             args.contains("max_projection_miss")))
        throw invalid_argument("cage_m, match_parts and max_projection_miss require high_source");
    projection.distance = args.value("cage_m", projection.distance);
    projection.matchParts = args.value("match_parts", projection.matchParts);
    if (args.contains("max_projection_miss")) {
        projection.maxProjectionMiss = args.at("max_projection_miss").get<double>();
        if (*projection.maxProjectionMiss == 1)
            projection.maxProjectionMiss.reset();
    }
    auto &source = *state.source;
    auto &model = source.model;
    Result result{summary(source), {}};
    auto &report = result.report;
    report["source"] = state.filename;
    describeProjection(projection, report);
    if (rebind)
        report["reboundFrom"] = active.filename;
    if (name == "imagegen") {
        if (!args.contains("select") && !args.contains("part"))
            throw invalid_argument("Give a part or select for ImageGen");
        ArtworkFiles art;
        if (args.contains("image")) {
            std::string path = args.at("image");
            art[path] = readArtwork(resolve(path));
        }
        auto request = args;
        request["select"] = sel;
        report.update(imagegen(model, request, art));
        set(std::move(state));
        return result;
    }

    bool inspecting = name == "inspect";
    bool lint = args.value("lint", false);
    if (inspecting) {
        bool list = args.value("features", false) || args.contains("part") || args.contains("offset") ||
                    args.contains("limit");
        auto details = args.value("details", !list && !sel.empty());
        report.update(inspect(model, sel, details));
        if (list) {
            report["features"] = features(model, sel, compile(model, state.recipe, state.art),
                                          args.value("offset", 0u), args.value("limit", 16u));
            if (details)
                report["recipe"] = state.recipe;
        } else
            report["recipe"] = state.recipe;
        if (report.at("parts") == 0)
            report["hint"] = suggest(model, sel);
        if (!lint) {
            set(std::move(state));
            return result;
        }
    } else
        edit(state, args, base);

    auto recipe = compile(model, state.recipe, state.art);
    recipe.projection = projection;
    recipe.normals |= bool(projection.high);
    report["layers"] = recipe.matches;
    report["normalMap"] = recipe.normals;
    report["displacementMap"] = bool(projection.high);
    if (recipe.decals)
        report["decals"] = recipe.decals->matches;
    report["resolution"] = recipe.resolution;
    Delivery plan;
    plan.configureGodot(model, recipe.uv, args, report);
    recipe.keepUndercoat = args.contains("floor_detail");
    if (recipe.keepUndercoat) {
        if (!args.value("single_texture", false) || recipe.uv.mode == "preserve")
            throw invalid_argument("floor_detail requires single_texture and generated UVs");
        plan.decals = recipe.decals;
    }
    plan.render = name == "preview" || args.value("preview", false);
    if (name == "eval") {
        report["changes"] =
            changes(!rebind && args.contains("source") ? Json::object() : active.recipe, state.recipe);
        report["dry_run"] = dry;
    }
    if (name == "bake") {
        report["out"] = args.at("out");
        plan.package = target ? target->package : resolve(args.at("out")).lexically_normal();
        if (!target && fs::exists(plan.package) &&
            !(fs::is_directory(plan.package) && fs::is_empty(plan.package)))
            throw invalid_argument("Output exists. Choose an empty bake directory");
        plan.render = true;
    } else {
        if (name == "export" &&
            int(args.contains("out")) + int(args.contains("path")) + int(args.contains("paths")) != 1)
            throw invalid_argument("Export requires exactly one of path, paths or out");
        for (auto key : {"out", "path", "paths"}) {
            if (!args.contains(key))
                continue;
            auto &value = args.at(key);
            report["out"] = value;
            if (value.is_array())
                for (auto &path : value)
                    plan.add(resolve(path));
            else
                plan.add(resolve(value), name == "preview");
        }
    }
    if (args.value("single_texture", false) &&
        (plan.files.size() != 1 || plan.files.front().second != Product::Scene))
        throw invalid_argument("single_texture requires one .glb output");
    if (!projection.high && (args.value("channel", "") == "displacement" ||
                             std::ranges::any_of(plan.files, [](const auto &file) {
                                 return file.second == Product::Displacement;
                             })))
        throw invalid_argument("Displacement requires an aligned high_source");
    if (!args.contains("skybox") &&
        (args.contains("sky_rotation") || args.contains("sky_exposure") || args.contains("backdrop")))
        throw invalid_argument("sky_rotation, sky_exposure and backdrop require a skybox");
    if (!inspecting && !plan.render &&
        (args.contains("select") || args.contains("part") || args.contains("view") ||
         args.contains("channel") || args.contains("size") || args.contains("focus") ||
         args.contains("zoom") || args.contains("compare") || args.contains("skybox") ||
         args.contains("mip")))
        throw invalid_argument(
            "View options require a rendered PNG. Add preview=true to eval or request a .png output.");
    if (args.contains("skybox")) {
        if (args.value("channel", "shaded") != "shaded")
            throw invalid_argument("A skybox requires the shaded channel");
        float yaw = args.value("sky_rotation", 0.f), ev = args.value("sky_exposure", 0.f);
        auto backdrop = args.value("backdrop", "skybox");
        plan.skybox.emplace(resolve(args.at("skybox")), yaw, ev, backdrop == "skybox");
        report.update({{"skybox", args.at("skybox")},
                       {"sky_rotation", yaw},
                       {"sky_exposure", ev},
                       {"backdrop", backdrop}});
    }
    if (args.contains("mask_view")) {
        auto name = args.at("mask_view").get<std::string>();
        auto it = recipe.maskIds.find(name);
        if (it == recipe.maskIds.end())
            throw invalid_argument("Unknown named mask '" + name + "'");
        if (args.contains("channel") || args.contains("mip") || args.contains("compare") ||
            args.contains("skybox"))
            throw invalid_argument("mask_view requires a standalone mask preview or export");
        if (!plan.render && !plan.rawMask)
            throw invalid_argument("Use mask_view with preview or .mask.png output");
        recipe.maskView = it->second;
        report["mask_view"] = name;
    } else if (plan.rawMask)
        throw invalid_argument("A .mask.png export requires mask_view");
    recipe.mesh |= plan.mesh;
    auto previewMap = meshIndex(args.value("channel", "shaded"));
    if (previewMap < MeshCount)
        recipe.mesh.set(previewMap);
    const bool full = rebind || lint || args.value("strict", false) || plan.render ||
                      plan.requiresMaps || projection.maxProjectionMiss ||
                      args.contains("max_projection_miss");
    auto unmatched = checkPairs(model, projection, full);
    const bool writeScene =
        !plan.package.empty() ||
        std::ranges::any_of(plan.files, [](const auto &file) { return file.second == Product::Scene; });
    prepare(source, recipe, writeScene);
    Maps before;
    bool compareDds = args.value("compare", "") == "dds";
    if (args.contains("mip") || compareDds) {
        if (args.contains("compare") && !compareDds)
            throw invalid_argument("A DDS mip supports only compare=dds");
        if ((recipe.resolution >> args.value("mip", 0)) == 0)
            throw invalid_argument("DDS mip out of range for this resolution");
        auto channel = args.value("channel", "shaded");
        if (previewMap < MeshCount || channel == "issues" || channel == "uv" || channel == "wireframe" ||
            channel == "displacement" || channel == "coverage")
            throw invalid_argument("DDS mip previews require a material channel");
    }
    if (args.contains("compare") && !compareDds) {
        const auto &mode = args.at("compare");
        Json baseline = Json::object();
        const ArtworkFiles *art = &state.art;
        Projection priorProjection = projection;
        if (mode == "previous") {
            const State *prior = &active;
            if (active.source == state.source && active.recipe == state.recipe &&
                active.art == state.art && active.projection == projection)
                prior = history.empty() ? nullptr : &history.back();
            if (!prior || prior->source != state.source)
                throw invalid_argument("compare=previous requires a prior edit on the same model");
            priorProjection = prior->projection;
            baseline = prior->recipe;
            art = &prior->art;
        } else if (mode == "decals") {
            baseline = state.recipe;
            baseline.erase("decals");
        }
        // Both sides of the comparison sample the same mesh and UV layout.
        for (auto key : {"resolution", "uv_mode", "uv_padding", "texels_per_meter"}) {
            baseline.erase(key);
            if (state.recipe.contains(key))
                baseline[key] = state.recipe.at(key);
        }
        auto original = compile(model, baseline, *art);
        if (mode != "source") {
            original.projection = priorProjection;
            original.normals |= bool(priorProjection.high);
        }
        original.mesh.reset();
        if (previewMap < MeshCount)
            original.mesh.set(previewMap);
        prepare(source, original);
        auto layout = source.layout;
        before = bake(model, original, layout);
    }
    Json atlas = source.layout;
    if (full) {
        bool hit =
            (!recipe.keepUndercoat || !lastBake.maps.undercoat.rgb.empty()) &&
            lastBake.source.lock() == state.source && lastBake.recipe == state.recipe &&
            (recipe.maskView < 0 || lastBake.maps.maskStride || lastBake.maskView == recipe.maskView) &&
            lastBake.mesh == recipe.mesh && lastBake.art == state.art &&
            lastBake.projection.sameSampling(projection);
        if (!hit) {
            auto maps = bake(model, recipe, atlas);
            lastBake = {state.source, state.recipe,    state.art,       projection,
                        recipe.mesh,  recipe.maskView, std::move(maps), atlas};
        } else
            atlas = lastBake.atlas;
        if (projection.maxProjectionMiss)
            checkProjectionLimit(atlas.at("projection"), *projection.maxProjectionMiss);
        if (recipe.maskView >= 0 && lastBake.maps.maskStride &&
            (lastBake.maps.mask.rgb.empty() || lastBake.maskView != recipe.maskView)) {
            auto &maps = lastBake.maps;
            int n = recipe.resolution;
            if (maps.mask.rgb.empty())
                maps.mask = Image(n, n);
            for (int i = 0; i < n * n; ++i)
                std::fill_n(maps.mask.rgb.data() + 3 * i, 3,
                            maps.maskValues[i * maps.maskStride + recipe.maskView]);
            lastBake.maskView = recipe.maskView;
        }
        if (name != "bake")
            report["cacheHit"] = hit;
    }
    if (projection.high)
        atlas["projection"]["unmatchedParts"] = std::move(unmatched);
    report["checked"] = full ? "texels" : "layout";
    report["lint"] = warnings(source, atlas);
    report["atlas"] = std::move(atlas);
    if (target)
        target->verify(report);
    if (plan.render || !plan.files.empty()) {
        Outputs outputs;
        plan.stage(target ? target->outputs : outputs, source, state.recipe, state.art, lastBake.maps,
                   args, sel, result, args.contains("compare") && !compareDds ? &before : nullptr);
        if (!target)
            outputs.commit();
    }
    // No mutation of the user-visible stack until every command, render and file has succeeded.
    if (!dry && !target)
        set(std::move(state));
    return result;
}
} // namespace patina
