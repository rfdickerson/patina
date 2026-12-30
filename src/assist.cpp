#include "assist.hpp"
#include "pipeline.hpp"

#include <numeric>
#include <set>
#include <stdexcept>
#include <string_view>

namespace patina {
namespace {
// Fold case and separators for suggestions only. The actual selector stays strict.
std::string fold(std::string_view text) {
    std::string result;
    for (char c : text)
        if (c != ' ' && c != '_' && c != '-')
            result += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return result;
}

// Minimum edits to turn a glob into one matching this name. A '*' consumes
// zero or more characters for free and '?' consumes any single character.
int distance(const std::string &pattern, const std::string &name) {
    if (pattern == name)
        return 0;
    if (!pattern.empty() && name.find(pattern) != name.npos)
        return 1;
    std::vector<int> row(name.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (char c : pattern) {
        int previous = row[0];
        row[0] += c != '*';
        for (size_t i = 1; i < row.size(); ++i) {
            int next = row[i];
            row[i] = c == '*' ? std::min(row[i], row[i - 1])
                              : std::min({1 + row[i], 1 + row[i - 1],
                                          previous + int(c != '?' && c != name[i - 1])});
            previous = next;
        }
    }
    return row.back();
}

std::string closest(const Model &m, const std::vector<int> &ids, const std::string &key,
                    const std::string &query) {
    auto pattern = fold(query);
    std::set<std::string_view> names;
    int last = -1;
    for (int i : ids) {
        auto &tri = m.triangles[i];
        if (key == "surface") {
            names.insert(tri.surface.empty() ? std::string_view("other")
                                             : std::string_view(tri.surface));
            continue;
        }
        if (last == tri.part)
            continue;
        last = tri.part;
        const auto &part = m.parts[last];
        std::string_view path = part.path;
        if (key == "path")
            names.insert(path);
        if (key == "part")
            names.insert(path.substr(path.rfind('/') + 1));
        if (key == "material")
            names.insert(m.materials[part.material].name);
        if (key == "group")
            while (path.find('/') != path.npos) {
                path = path.substr(0, path.rfind('/'));
                names.insert(query.find('/') == query.npos ? path.substr(path.rfind('/') + 1) : path);
            }
    }
    std::pair<int, size_t> best{10000, 0};
    std::string_view chosen;
    for (auto name : names) {
        if (name.empty() || name.size() > 128)
            continue;
        std::pair score{distance(pattern, fold(name)), name.size()};
        if (score < best) {
            best = score;
            chosen = name;
        }
    }
    return std::string(chosen);
}

double rounded(float value) {
    return std::round(double(value) * 1.e6) / 1.e6;
}

Json xyz(Vec3 v) {
    return {rounded(v.x), rounded(v.y), rounded(v.z)};
}

struct Range {
    float lo = 1, hi = 0;
    void add(float v) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    Json value() const {
        if (rounded(lo) == rounded(hi))
            return rounded(lo);
        return {rounded(lo), rounded(hi)};
    }
};

Json describe(const Model &model, const Recipe &recipe, const std::vector<int> &ids, size_t begin,
              size_t end) {
    const auto &part = model.parts[model.triangles[ids[begin]].part];
    std::set<std::string> surfaces;
    Vec3 lo = model.triangles[ids[begin]].p[0], hi = lo;
    Range roughness, metallic;
    std::array<double, 6> area{};
    for (size_t i = begin; i < end; ++i) {
        auto &t = model.triangles[ids[i]];
        auto &f = recipe.finishes.at(ids[i]);
        roughness.add(f.roughness);
        metallic.add(f.metallic);
        surfaces.insert(t.surface.empty() ? "other" : t.surface);
        for (auto p : t.p) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        // Same facing threshold and reflected-node convention as a default decal.
        // Rank by projected area, leaving visibility testing to imagegen.
        Vec3 n = cross(t.p[1] - t.p[0], t.p[2] - t.p[0]);
        if (dot(n, t.n[0] + t.n[1] + t.n[2]) < 0)
            n = -n;
        float threshold = length(n) * (.25f - 1.e-6f);
        std::array values{n.x, -n.x, n.y, -n.y, n.z, -n.z};
        for (size_t k = 0; k < values.size(); ++k)
            if (values[k] >= threshold)
                area[k] += values[k];
    }
    constexpr std::array labels{"x", "-x", "y", "-y", "z", "-z"};
    std::array order{0, 1, 2, 3, 4, 5};
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return area[a] > area[b]; });
    Json axes = Json::array();
    for (int k : order)
        if (area[k] > 0)
            axes.push_back(labels[k]);
    return {{"path", part.path},           {"material", model.materials[part.material].name},
            {"triangles", end - begin},    {"bounds_m", {xyz(lo), xyz(hi)}},
            {"size_m", xyz(hi - lo)},      {"axes", axes},
            {"surfaces", surfaces},        {"roughness", roughness.value()},
            {"metallic", metallic.value()}};
}
} // namespace

std::string suggest(const Model &model, const Json &selector) {
    if (selector.empty() || !selection(model, selector).empty())
        return {};
    // Prefer a correction that keeps every other filter. If several filters are
    // independently wrong, offer an existing name and advise checking one at a time.
    for (bool scoped : {true, false}) {
        std::string hint;
        for (auto &[key, value] : selector.items()) {
            Json other = selector;
            other.erase(key);
            if (!scoped && !selection(model, {{key, value}}).empty())
                continue;
            auto ids = selection(model, scoped ? other : Json::object());
            if (ids.empty())
                continue;
            Json replacement;
            if (key == "emissive" || key == "fastener")
                replacement = !value.get<bool>();
            else {
                auto name = closest(model, ids, key, value.get_ref<const std::string &>());
                if (name.empty())
                    continue;
                replacement = name;
            }
            if (!hint.empty())
                hint += scoped ? " or " : ", ";
            hint += key + "=" + replacement.dump();
            if (hint.size() > 64)
                break;
        }
        if (!hint.empty())
            return "Try " + hint +
                   (scoped ? ". Match case and numeric prefixes." : ". Check each filter separately.");
    }
    return "Check individual filters with inspect. All conditions must match the same triangle.";
}

Json features(const Model &model, const Json &selector, const Recipe &recipe, size_t offset,
              size_t limit) {
    checkSchema(selectorSchema(), selector, "select");
    if (!limit)
        throw std::invalid_argument("Expected a positive feature limit");
    auto ids = selection(model, selector);
    size_t total = 0;
    Json items = Json::array();
    // selection preserves primitive order. Bounds and finish ranges refer only
    // to matched triangles, even when a surface filter clips a part.
    for (size_t begin = 0; begin < ids.size();) {
        size_t end = begin + 1;
        while (end < ids.size() && model.triangles[ids[end]].part == model.triangles[ids[begin]].part)
            ++end;
        if (total >= offset && items.size() < limit)
            items.push_back(describe(model, recipe, ids, begin, end));
        ++total;
        begin = end;
    }
    size_t next = offset + items.size();
    Json report = {{"total", total},
                   {"offset", offset},
                   {"nextOffset", next < total ? Json(next) : Json(nullptr)},
                   {"items", std::move(items)}};
    if (!total)
        report["hint"] = suggest(model, selector);
    return report;
}

const Json &helpTopics() {
    static const Json topics = {"quickstart", "code",   "selectors", "materials", "decals",  "normals",
                                "imagegen",   "export", "tx",        "limits",    "schema",  "masks",
                                "review",     "uv",     "dds",       "godot",     "pipeline"};
    return topics;
}

Json topicHelp(const std::string &topic) {
    Json examples = Json::array();
    auto call = [&](const char *name, Json args) {
        examples.push_back({{"name", name}, {"arguments", std::move(args)}});
    };
    const auto &topics = helpTopics();
    if (topic == "schema")
        return {{"topic", topic}, {"schema", recipeSchema()}};
    std::string usage;
    if (topic == "quickstart") {
        usage = "Paths are relative to the MCP root. Examples use the package or repository root. "
                "Loading a .sculta or untextured .glb resets edits. "
                "Omit source to keep working. Ask inspect for another topic.";
        call("inspect", {{"source", "examples/service-panel.glb"}, {"part", "skin"}});
        call("eval", {{"code", "settings resolution=512\npaint hull part=skin color=#EDD9BD wear=.24"},
                      {"preview", true},
                      {"view", "top"},
                      {"size", 512}});
        call("inspect", {{"topic", "code"}});
    } else if (topic == "pipeline") {
        usage = "Use build with a version 1 JSON file. Give each named target a source or inherit "
                "one from the root. Paths in the file are relative to it. Recipe artwork stays "
                "relative to the recipe. Target fields replace shared settings, merging bake and "
                "checks by key. Patina applies recipe_file, code, then bake settings. "
                "dry_run checks actual packages without writes. Supply out instead to publish "
                "all selected packages together under out/<name>/ and finish with build.json. "
                "The active session is unchanged.";
        call("build", {{"pipeline_file", "examples/relay.pipeline.json"},
                       {"target", "review"},
                       {"dry_run", true}});
        call("build", {{"pipeline_file", "examples/relay.pipeline.json"}, {"out", "out/relay-build"}});
    } else if (topic == "code") {
        usage =
            "Separate commands by newline or semicolon. Use bare values or JSON quotes. settings edits "
            "global fields. mask, paint and decal create or replace named entries. set edits fields, "
            "null "
            "unsets. move reorders one stack from index 0. Address unnamed entries as @layer:0 or "
            "@decal:0. remove deletes one, clear resets all. strict bakes, dry_run skips writes and "
            "commits. Use rebind=true to reload the current or supplied source and check this finish on "
            "revised geometry.";
        call("eval", {{"code", R"(settings seed=1 resolution=512
paint hull part=skin color=#EDD9BD wear=.24
decal badge part=skin kind=text text="07" center=[.5,.5] size_m=[.5,.3]
set hull roughness=.42
set badge angle=-15
move badge 0)"},
                      {"strict", true},
                      {"dry_run", true}});
    } else if (topic == "selectors") {
        usage =
            "AND of case-sensitive * and ? globs. part matches a leaf, path the full path, group any "
            "ancestor, material the original name including numbers, surface the Sculta kind or other. "
            "fastener and emissive are boolean. Use all=true in code or select={} in JSON. Features report selected "
            "world bounds [min,max] in XYZ metres, axes by projected area before occlusion, and layer "
            "values or [min,max] before texture effects. Pass nextOffset as offset for more.";
        call("inspect", {{"part", "*"}, {"limit", 4}});
        call("inspect", {{"features", true}, {"select", {{"surface", "plane"}, {"emissive", false}}}});
    } else if (topic == "materials") {
        usage =
            "Pick a name from presets and paint a named layer. Try aged_brass for blue-green "
            "verdigris in recesses, rusted_iron for rough orange pits or salt_stained_paint for "
            "pale deposits on enamel. Unmasked presets set the finish defaults before your edits. "
            "Use set to tune the layer. Explicit overrides persist when "
            "switching presets. Remove an override with null. "
            "Use sRGB #RRGGBB for color and substrate. Metallic, roughness and effect strengths "
            "range from 0 to 1. Set substrate_metallic and substrate_roughness for exposed areas. "
            "width_m controls edge wear and scale_m sets pattern size. axis directs brushing, "
            "wood grain, weave, heat, streaks and scratches. Layer seed overrides the recipe seed "
            "for this surface's paint, dirt and bump. Grime collects under markings. Dirt adds "
            "deposits over decals, seams and rivets. Set ao_radius_m above zero for contact shading. "
            "With mask or use_mask, blend only the preset's paint fields and your paint overrides. "
            "Set scale_m, width_m, seed, axis and relief on an unmasked layer. See topic masks to "
            "apply a preset near a joint.";
        call("eval", {{"source", "examples/peregrine.glb"},
                      {"code", "paint hull material=\"06 Ceramic\" preset=chipped_enamel "
                               "color=#158D91 scale_m=.28 wear=.8 seed=42"},
                      {"preview", true}});
        call("eval", {{"code", "set hull preset=brushed_steel color=null brushing=.82 axis=x"},
                      {"compare", "previous"},
                      {"preview", true}});
        call("eval",
             {{"source", "examples/service-panel.glb"},
              {"code",
               "settings ao_radius_m=.12 ao_samples=8\npaint coat part=skin color=#225966 "
               "substrate=#B4C0BC metallic=.25 roughness=.44 grain=.22 wear=.65 grime=.28 dirt=.35 "
               "width_m=.012"}});
    } else if (topic == "masks") {
        usage =
            "Use mask=facing (signed normal), height (metres), curvature (signed crease), "
            "proximity (distance to anchor triangles in metres), or exposure (visibility with positive "
            "ao_radius_m). Mesh masks also accept cavity, world_normal (facing), position "
            "(normalized XYZ), ao (exposure) and material_id with material_index. "
            "mask_range=[zero,full] ramps smoothly. Reverse for the inverse. mask_axis defaults to "
            "y for facing, world_normal, height and position. "
            "Mask color, substrate, roughness, metallic, substrate_roughness, substrate_metallic, "
            "wear, grime, dirt, scratches, scoring, heat, grain, chips, oxide, grease, mud, rust, tarnish, verdigris, "
            "brushing, wood, weave, leather or salt with optional opacity. "
            "Keep dimensions, axis and relief settings on unmasked layers. Check atlas.maskTexels "
            "by layer index. Define up to 64 named masks in order. op accepts the same inputs, "
            "select with a selector, noise with scale_m and seed, copy with a, or multiply, add, "
            "subtract, min, max and mix with earlier names a and b. mix accepts weight. "
            "Use threshold with optional falloff or mask_range, then invert=true. Paint with "
            "use_mask=NAME. Preview mask_view=NAME or write .mask.png. See atlas.namedMaskTexels. "
            "Proximity requires one or more of near_path, near_part, near_group, near_material, "
            "near_surface, near_fastener and near_emissive. All must match the anchor. Use mask_range for "
            "distance. Ordinary selectors on a named proximity mask restrict the receiving "
            "surface even with invert=true. Check atlas.proximity[NAME].texels, .byPart and "
            ".unreportedTexels for coverage.";
        call("eval",
             {{"code",
               "mask rim op=curvature mask_range=[.05,.6]\nmask chips op=noise scale_m=.04 seed=2\nmask "
               "broken op=multiply a=rim b=chips\npaint steel part=skin use_mask=broken metallic=.9"},
              {"mask_view", "broken"},
              {"preview", true}});
        call("eval", {{"code", "paint shade part=skin mask=proximity near_part=bolts "
                               "mask_range=[.28,.03] color=#97421D opacity=.6"},
                      {"preview", true},
                      {"channel", "coverage"},
                      {"view", "top"}});
        call("eval", {{"source", "examples/harbor-keeper/keeper.sculta"},
                      {"code", "mask contact op=proximity path=Keeper/Lift/lift_piston "
                               "near_path=Keeper/Lift/lift_cuff mask_range=[.042,.004]\n"
                               "paint oil all=true use_mask=contact preset=greased_steel "
                               "color=#402213 roughness=.17"},
                      {"part", "lift_*"},
                      {"mask_view", "contact"},
                      {"preview", true}});
    } else if (topic == "uv") {
        usage = "uv_mode=smart unfolds strips, packs islands and protects small faces. Use legacy "
                "for the 0.4 projection or preserve for non-overlapping TEXCOORD_0 in [0,1]. "
                "uv_padding is 1..32 pixels per island. texels_per_meter=0 fits automatically. "
                "Check atlas.coverage, seamEdges and trianglesWithoutOwnTexel after strict baking. "
                "Channel uv shows a checker with orange cuts and red missed faces.";
        call("eval", {{"code", "settings uv_mode=smart uv_padding=2 texels_per_meter=0"},
                      {"preview", true},
                      {"channel", "uv"},
                      {"dry_run", true}});
    } else if (topic == "review") {
        usage = "For close-ups set zoom=1..16 and focus=[u,v] measured from upper left in the original "
                "view. For shaded views use skybox (2:1 Radiance .hdr), sky_rotation in degrees and "
                "sky_exposure in stops. Use backdrop=studio to hide only the panorama. "
                "Compare puts source, a version without decals (decals) or the previous same-model edit "
                "(previous) "
                "on the left and the result on the right. Channel coverage shows orange masks and cyan "
                "stamps. "
                "Channel issues shows red undersampled detail and yellow faces with no dedicated texel. "
                "Magenta marks missed normal rays and cyan marks hits on different part paths. "
                "Inspect atlas.undersampledByPart and missedByPart. Test proposed code with strict=true "
                "and dry_run=true.";
        call("eval", {{"preview", true},
                      {"channel", "coverage"},
                      {"view", "top"},
                      {"zoom", 2},
                      {"focus", {.5, .5}},
                      {"compare", "decals"}});
    } else if (topic == "decals") {
        usage =
            "Decals follow material layers. Choose image, height, text, stripe, hazard, chevron, "
            "ring, arrow or target. axis looks from x -x y -y z -z, default y. center is [u,v] "
            "from upper left. Use fractional size or size_m in metres. angle is clockwise in "
            "degrees. Limit depth_m or "
            "increase min_facing to exclude unwanted faces. Signed height_m raises or engraves. "
            "auto_place=true chooses a visible planar patch without center or size. mirror=x, y or z "
            "adds a reflected copy across the world origin with readable text. projection=cylinder "
            "wraps U around axis, V along it. size=[1,.2] makes a band. Specify origin_m=[x,y,z] "
            "and radius_m for paired cylinders, depth_m for radial tolerance.";
        call(
            "eval",
            {{"code",
              R"(decal label part=skin kind=text text="BAY 07" axis=y center=[.5,.5] size_m=[.96,.2] color=#182D42 height_m=.002)"},
             {"preview", true},
             {"view", "top"}});
        call("eval", {{"code", "decal band part=engine_band kind=hazard projection=cylinder axis=z "
                               "origin_m=[2.65,.02,0] radius_m=1.02 size=[1,.72] mirror=x count=16"},
                      {"preview", true},
                      {"view", "right"}});
    } else if (topic == "normals") {
        usage =
            "Pass source=low.glb and high_source=high.sculta for high-to-low normal and displacement "
            "baking. Compare topology with channel=wireframe. The displacement channel shows signed "
            "geometry offsets. Bake writes displacement.png as linear grayscale16. Decode metres "
            "as (code - 32768) * cage_m / 32767. Positive is outward. Misses are neutral. "
            "Bump, panel and decal height affect normals only. "
            "cage_m sets the range on either side in metres (default 0.02). "
            "match_parts=true restricts hits to identical part paths. Check atlas.projection.byPart "
            "and unmatchedParts. max_projection_miss limits the missed fraction per part, including "
            "on cached bakes. Use 0 for perfect coverage or 1 to clear the limit. "
            "Panel seams, bump or decal height enable linear glTF +Y tangent normals. panel_m sets grid "
            "pitch and panel_offset_m shifts XYZ. Pitch must exceed seam_m + 4*rivet_m. recess_m sets "
            "groove depth, rivet_m head diameter, rivet_height_m rise. Check relief for features below "
            "two texels.";
        call("eval",
             {{"code", "paint plate part=skin panel_m=.48 seam_m=.012 recess_m=.003 rivet_m=.024 "
                       "rivet_height_m=.004 bump_m=.0005"},
              {"preview", true},
              {"view", "top"},
              {"channel", "relief"}});
    } else if (topic == "imagegen") {
        usage =
            "Plan a stamp with imagegen. Pass its imagegen object to the host generator. Save a "
            "transparent "
            "decal or opaque grayscale height PNG under the MCP root. Repeat with image, then pass the "
            "returned evalArguments to eval. Preview to confirm coverage. The second example uses "
            "bundled art.";
        Json args = {{"select", {{"part", "skin"}}},
                     {"subject", "a navy falcon and an orange star"},
                     {"axis", "y"},
                     {"mode", "decal"}};
        call("imagegen", args);
        args["image"] = "examples/falcon.png";
        call("imagegen", args);
    } else if (topic == "godot") {
        usage = "Pass godot=true on eval or export for this request. The GLB uses "
                "clamp and linear mip filtering. Generated UVs put source TEXCOORD_1 in Godot UV2 "
                "when present. Set lightmap_uv to require a specific source set. Preserve mode keeps "
                "UV numbering. Check godot.uvLayouts and missingLightmapParts before export. "
                "For custom mips use build with a pipeline target setting godot=true and dds=true "
                "under bake. The full profile also accepts godot on validate and bake. Copy the GLB, "
                "DDS files and patina_import.gd together into the project. Set the GLB's Import "
                "Script to patina_import.gd and reimport with built-in StandardMaterial3D materials.";
        call("eval", {{"source", "examples/service-panel.glb"},
                      {"recipe_file", "examples/service-panel.json"},
                      {"godot", true},
                      {"dry_run", true}});
        call("export", {{"source", "examples/service-panel.glb"},
                        {"recipe_file", "examples/service-panel.json"},
                        {"godot", true},
                        {"path", "results/godot-panel.glb"}});
    } else if (topic == "dds") {
        usage = "Export .base.dds and .emissive.dds as sRGB BC7, .orm.dds as linear BC7 and .normal.dds "
                "as +Y BC5. "
                "All include mips through 1x1. Multiply decoded emission by dds.emissionScale. "
                "The full profile has bake with dds=true for all available maps alongside GLB and PNG. "
                "Set mip=0 or higher to render a decoded level. compare=dds puts the uncompressed level "
                "on the left.";
        call("export",
             {{"paths", {"results/panel.base.dds", "results/panel.orm.dds", "results/check.png"}},
              {"mip", 2},
              {"compare", "dds"}});
    } else if (topic == "export") {
        usage =
            "Use path or paths with export, or an out array with eval. A .glb embeds the full scene. "
            "For one GLB with one embedded color image, set single_texture=true. Optional floor_detail "
            "reprojects decals on horizontal tops, e.g. [{\"part\":\"Concrete\",\"density\":320}]. "
            "A .json saves a recipe with PNGs. Request .base.png .orm.png .normal.png for raw atlases. "
            "With high_source add .displacement.png for signed geometry offsets. See topic normals. "
            "See topic dds for BC7/BC5 textures and mip previews or godot for the Godot 4 preset. "
            "Mesh suffixes .curvature.png .cavity.png .world_normal.png .position.png .ao.png "
            ".material_id.png also work as preview channels without dots or png. Set mesh_maps=true "
            "on bake to export all six. "
            "Other PNGs show the requested view and channel. part/select filters rendered views only. "
            "Use fresh paths. The full profile also has bake for a directory with manifest.";
        call("export", {{"paths", {"results/panel.glb", "results/panel.json", "results/panel.png"}},
                        {"view", "top"},
                        {"inline", false}});
    } else if (topic == "tx") {
        usage =
            "Snapshots keep the model, recipe and artwork in memory. Use the same tag for checkpoint "
            "and rollback, or omit tag for both. undo and redo step through edits, list shows "
            "checkpoints, drop removes a tag, reset clears the session. Files on disk are unaffected.";
        call("tx", {{"action", "checkpoint"}, {"tag", "clean"}});
        call("eval", {{"code", "paint test part=skin grime=.6"}});
        call("tx", {{"action", "rollback"}, {"tag", "clean"}});
    } else if (topic == "limits") {
        usage = "Static untextured triangle GLBs, one scene, or .sculta via the installed CLI. "
                "Code up to 64 KiB and 512 statements, names up to 64 bytes. Max 128 layers, 32 decals, "
                "PNG 32 MiB and 16 megapixels each. Resolution 256..4096, preview 64..2048, AO 1..64 "
                "samples. "
                "Preview and AO treat surfaces as opaque. Lint warnings are advisory. Invalid edits "
                "roll back.";
        call("inspect", {{"lint", true}});
    } else {
        throw std::invalid_argument("Unknown help topic. Choose one of " + topics.dump());
    }
    Json report = {{"topic", topic}, {"usage", usage}, {"examples", std::move(examples)}};
    if (topic == "quickstart")
        report["topics"] = topics;
    if (topic == "materials")
        report["presets"] = materialPresets();
    if (topic == "pipeline")
        report["schema"] = pipelineSchema();
    return report;
}
} // namespace patina
