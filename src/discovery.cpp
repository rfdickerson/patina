#include "discovery.hpp"
#include "assist.hpp"

namespace patina {
namespace {
struct Workflow {
    const char *name;
    const char *description;
    const char *steps;
};
constexpr Workflow workflows[] = {
    {"game-asset", "Texture a static game asset from a GLB or Sculta source and check its maps.",
     "For a pipeline JSON, use inspect topic=pipeline and build with pipeline_file and dry_run=true. "
     "Review target checks and lint, then build to a fresh out directory and report build.json. "
     "For a single mesh, use Patina inspect on the requested source. Read part paths, dimensions and "
     "material names. "
     "Keep a checkpoint before edits. Use inspect topic=materials for reusable presets and defaults. "
     "Use inspect topic=masks to plan a small stack of named masks. "
     "For ships follow panel edges, for buildings vary dirt by height and for robots target joints. "
     "Try eval at resolution 512 with strict, dry_run and preview. Inspect a mask with mask_view. "
     "Apply the validated recipe without dry_run. Check issues, a shaded quad and coverage counts. "
     "If the brief provides aligned high and low meshes use the low source and high_source, then "
     "review atlas.projection.byPart and unmatchedParts. Include the displacement PNG and its "
     "atlas.displacement scale alongside the normal-mapped GLB. For Godot, inspect topic=godot and use "
     "godot=true on the export or bake. Use bake at the target resolution into a fresh directory with "
     "mesh_maps=true, adding dds=true when requested. In compact mode export the GLB, JSON and "
     "requested PNG or DDS paths. Report output paths, triangle count and unresolved warnings."},
    {"finish-sculta", "Finish a Sculta asset and deliver a portable recipe with the model.",
     "Use Patina inspect to check the current model and read the matching part features. If no model is "
     "loaded, "
     "open the requested .sculta or the GLB exported by Sculta with scene=true under the shared root. "
     "Do not reopen an active source unless requested, since this clears paint. "
     "Checkpoint before editing. Use eval code with stable names on the smallest matching surfaces. "
     "Start with a low-resolution dry_run preview and inspect the lint. Apply the approved design at "
     "the requested "
     "resolution with strict=true. Render a quad view, inspect the visible result and fix any misplaced "
     "marks. "
     "Use export paths for a self-contained .glb and portable .json at fresh paths. Report the "
     "filenames and any remaining warnings."},
    {"imagegen-decal", "Fit an original ImageGen emblem or height stamp to a surface.",
     "Use Patina inspect with features=true to confirm the selected part, physical size and projection "
     "axis. "
     "Call imagegen with that selection, subject and mode (decal or height). Use the host image "
     "generator for the "
     "returned prompt. Save its original PNG to a fresh root-relative path and call imagegen again with "
     "that image. "
     "If artwork is already supplied, inspect that PNG directly. Review alpha coverage and the "
     "placement. "
     "Add the returned evalArguments to the active recipe using eval with strict=true and preview=true. "
     "Check edges and orientation in a face-on view. For relief also preview the normal channel. "
     "Adjust center, axis or size if necessary, then report the final stamp settings."},
    {"surface-review", "Review decal coverage, physical detail, normal maps and roughness.",
     "Review the current Patina finish without changing it. Inspect lint=true and the target's "
     "features. "
     "Check the shaded quad view, then use eval preview=true with the relevant part, projection view "
     "and channels coverage (masks and decals), issues (sampling), "
     "base, roughness, normal and relief where applicable. Compare decalTexels, texelsPerMeter and "
     "undersampledTexels "
     "to the smallest features. Check undersampledByPart, zoom around the affected area with focus, "
     "and compare against the previous edit. Distinguish visible defects from advisory warnings. Test "
     "any proposed "
     "edit "
     "with eval dry_run=true, strict=true and preview=true. Report concrete settings and do not write "
     "files."}};

std::string specUri(const std::string &topic) {
    return topic == "quickstart" ? "patina://spec" : "patina://spec/" + topic;
}
constexpr auto sessionUri = "patina://session/recipe";
} // namespace

Json resources() {
    Json list = Json::array();
    for (const auto &topic : helpTopics()) {
        const auto &key = topic.get_ref<const std::string &>();
        list.push_back(
            {{"uri", specUri(key)}, {"name", "Patina " + key}, {"mimeType", "application/json"}});
    }
    list.push_back({{"uri", sessionUri},
                    {"name", "Active source and working recipe"},
                    {"mimeType", "application/json"}});
    return {{"resources", std::move(list)}};
}

Json readResource(const std::string &uri, const Session &session) {
    Json doc;
    if (uri == sessionUri)
        doc = session.snapshot();
    else
        for (const auto &topic : helpTopics()) {
            const auto &key = topic.get_ref<const std::string &>();
            if (specUri(key) == uri) {
                doc = key == "schema" ? recipeSchema() : topicHelp(key);
                break;
            }
        }
    if (doc.is_null())
        return nullptr;
    return {{"contents",
             Json::array({{{"uri", uri}, {"mimeType", "application/json"}, {"text", doc.dump()}}})}};
}

Json prompts() {
    Json list = Json::array();
    for (const auto &flow : workflows) {
        Json args = Json::array({{{"name", "part"},
                                  {"description", "Optional Sculta part name or glob."},
                                  {"required", false}},
                                 {{"name", "brief"},
                                  {"description", "Finish, subject or review criteria."},
                                  {"required", false}}});
        list.push_back(
            {{"name", flow.name}, {"description", flow.description}, {"arguments", std::move(args)}});
    }
    return {{"prompts", std::move(list)}};
}

Json prompt(const Json &params) {
    auto args = params.value("arguments", Json::object());
    if (!args.is_object() || !params.contains("name"))
        return nullptr;
    for (const auto &[key, value] : args.items())
        if ((key != "part" && key != "brief") || !value.is_string() ||
            value.get_ref<const std::string &>().size() > 4096)
            return nullptr;
    for (const auto &flow : workflows)
        if (params.at("name") == flow.name) {
            std::string text = flow.steps;
            if (!args.empty())
                text += "\nRequest details in JSON\n" + args.dump();
            Json message = {{"role", "user"}, {"content", {{"type", "text"}, {"text", text}}}};
            return {{"description", flow.description}, {"messages", Json::array({message})}};
        }
    return nullptr;
}
} // namespace patina
