#include "assist.hpp"
#include "discovery.hpp"
#include "finish.hpp"
#include "pipeline.hpp"
#include <iostream>
#include <charconv>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

namespace patina {
namespace {
using std::invalid_argument;
namespace fs = std::filesystem;
std::string base64(const Bytes &data) {
    constexpr char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve(4 * ((data.size() + 2) / 3));
    for (size_t i = 0; i < data.size(); i += 3) {
        uint32_t v = uint32_t(data[i]) << 16;
        if (i + 1 < data.size())
            v |= uint32_t(data[i + 1]) << 8;
        if (i + 2 < data.size())
            v |= data[i + 2];
        text.push_back(abc[v >> 18]);
        text.push_back(abc[v >> 12 & 63]);
        text.push_back(i + 1 < data.size() ? abc[v >> 6 & 63] : '=');
        text.push_back(i + 2 < data.size() ? abc[v & 63] : '=');
    }
    return text;
}
Json catalog(bool discovery = false, bool compact = false) {
    Json list = Json::array();
    Json path = {{"type", "string"}, {"minLength", 1}};
    Json paths = {{"type", "array"}, {"items", path}, {"minItems", 1}, {"maxItems", 12}};
    Json flag = {{"type", "boolean"}};
    auto integer = [](int lo, int hi) {
        return Json{{"type", "integer"}, {"minimum", lo}, {"maximum", hi}};
    };
    Json part = {{"type", "string"}, {"minLength", 1}, {"maxLength", 512}};
    auto add = [&](std::string name, std::string desc, Json props, Json required = Json::array()) {
        list.push_back({{"name", name},
                        {"description", desc},
                        {"inputSchema",
                         {{"type", "object"},
                          {"additionalProperties", false},
                          {"properties", std::move(props)},
                          {"required", required}}}});
    };
    const Json fields = bakeFields();
    Json edit = fields;
    for (auto key : {"godot", "lightmap_uv", "dds", "view", "size"})
        edit.erase(key);
    for (auto key : {"source", "recipe_file", "high_source"})
        edit[key] = path;
    edit["high_source"]["description"] = "Aligned high-poly .glb or .sculta for normal and displacement "
                                         "transfer. source is the low mesh.";
    auto godotOptions = [&](Json &schema) {
        for (auto key : {"godot", "lightmap_uv"})
            schema[key] = fields.at(key);
    };
    Json shot = edit;
    shot["view"] = fields.at("view");
    shot["size"] = fields.at("size");
    shot["mip"] = integer(0, 12);
    shot["mip"]["description"] = "Render this decoded DDS level. Zero is full resolution.";
    shot["skybox"] = {{"type", "string"},
                      {"minLength", 1},
                      {"description", "2:1 Radiance HDR panorama for shaded previews"}};
    shot["sky_rotation"] = {{"type", "number"},
                            {"minimum", -360},
                            {"maximum", 360},
                            {"description", "Degrees about world +Y"}};
    shot["sky_exposure"] = {{"type", "number"},
                            {"minimum", -16},
                            {"maximum", 16},
                            {"description", "Environment exposure in stops"}};
    shot["backdrop"] = {{"type", "string"}, {"enum", {"skybox", "studio"}}};
    shot["zoom"] = {{"type", "number"}, {"minimum", 1}, {"maximum", 16}};
    shot["focus"] = {{"type", "array"},
                     {"minItems", 2},
                     {"maxItems", 2},
                     {"items", {{"type", "number"}, {"minimum", 0}, {"maximum", 1}}},
                     {"description", "Center [u,v] in the initial view from upper left"}};
    shot["compare"] = {
        {"type", "string"},
        {"enum", {"source", "decals", "previous", "dds"}},
        {"description",
         "Left baseline, right current. dds compares uncompressed and decoded at the same mip."}};
    shot["mask_view"] = {{"type", "string"},
                         {"minLength", 1},
                         {"maxLength", 64},
                         {"description", "Preview a named recipe mask or export it to .mask.png"}};
    shot["channel"] = {{"type", "string"},
                       {"enum",
                        {"shaded", "base", "occlusion", "roughness", "metallic", "normal",
                         "displacement", "relief", "coverage", "issues", "uv", "wireframe"}}};
    for (auto name : meshNames)
        shot["channel"]["enum"].push_back(std::string(name));
    Json render = shot;
    render["select"] = selectorSchema();
    render["part"] = part;
    render["inline"] = flag;
    Json eval = render;
    godotOptions(eval);
    // Keep the full recipe schema available on demand without sending it in every tools/list.
    eval["recipe"] =
        discovery ? Json{{"type", "object"},
                         {"additionalProperties", true},
                         {"description",
                          "Replacement recipe. inspect(topic='schema') gives the full JSON Schema."}}
                  : recipeSchema();
    eval["code"] = {{"type", "string"}, {"minLength", 1}, {"maxLength", 65536}};
    eval["out"] = paths;
    for (auto key : {"preview", "append", "strict", "dry_run", "rebind"})
        eval[key] = flag;
    add("eval",
        "Edit and lint the current finish. Passing source opens a clean .sculta or .glb. "
        "rebind=true reloads current or given source and checks the stored finish on revised geometry. "
        "Example code: settings resolution=512; paint hull part=skin preset=chipped_enamel wear=.3; "
        "decal id part=skin kind=text text=07 height_m=.002; set hull roughness=.4. "
        "inspect topics code, materials, masks, decals and review for examples. Optional recipe or "
        "recipe_file replaces first (append=true "
        "merges). "
        "preview=true embeds PNG. out[] writes like export. strict=true checks actual texel coverage. "
        "Errors roll back. dry_run=true tests without changes or files.",
        eval);
    add("inspect",
        "Pass topic alone for help and examples. Pass source to open a fresh model or omit to query "
        "current recipe. "
        "part glob or features=true returns bounds, axes and finishes. lint=true checks a full bake.",
        {{"source", path},
         {"part", part},
         {"select", selectorSchema()},
         {"details", flag},
         {"lint", flag},
         {"features", flag},
         {"offset", integer(0, 10000000)},
         {"limit", integer(1, 64)},
         {"topic", {{"type", "string"}, {"enum", helpTopics()}}}});
    Json save = render;
    godotOptions(save);
    save["single_texture"] = flag;
    Json tile = {{"type", "array"},
                 {"minItems", 2},
                 {"maxItems", 2},
                 {"items", {{"type", "number"}, {"minimum", .01}, {"maximum", 1000}}}};
    Json floor = {{"type", "object"},
                  {"additionalProperties", false},
                  {"required", {"part", "density"}},
                  {"properties",
                   {{"part", part}, {"density", integer(1, 4096)}, {"grain", part}, {"tile_m", tile}}}};
    save["floor_detail"] = {
        {"type", "array"},
        {"minItems", 1},
        {"maxItems", 16},
        {"items", floor},
        {"description", "Single-texture GLB only. Reproject top faces at density in texels/m. Optional "
                        "grain names an image decal to mirror at tile_m."}};
    save["path"] = path;
    save["paths"] = paths;
    save["out"] = path;
    add("export",
        "Write path or paths[] (legacy out string). .glb full scene, .json recipe with artwork, "
        ".base.png .orm.png .normal.png .displacement.png (high_source) and mesh suffixes like "
        ".curvature.png export raw maps, "
        ".base.dds .orm.dds .normal.dds .emissive.dds "
        "compressed mip chains, other .png rendered. part or select isolates renders "
        "only. "
        "Use inline=false to skip PNG response. New files only.",
        save);
    add("tx",
        "In-memory history, including artwork. Checkpoint by tag (default 'default'). "
        "list shows available tags and undo/redo depths. reset clears all state. Files are unchanged.",
        {{"action",
          {{"type", "string"},
           {"enum", {"checkpoint", "rollback", "undo", "redo", "list", "drop", "reset"}}}},
         {"tag", {{"type", "string"}, {"minLength", 1}, {"maxLength", 128}}}},
        {"action"});
    add("imagegen",
        "Give part or select for a fitted ImageGen decal or height prompt. Have the host generate a "
        "PNG, "
        "repeat with image to check it, then pass evalArguments to eval.",
        {{"source", path},
         {"part", part},
         {"select", selectorSchema()},
         {"subject", path},
         {"image", path},
         {"axis", {{"type", "string"}, {"enum", {"x", "y", "z", "-x", "-y", "-z"}}}},
         {"mode", {{"type", "string"}, {"enum", {"decal", "height"}}}}});
    add("build",
        "Bake targets from a versioned pipeline JSON without changing the active session. "
        "Pass dry_run=true to check all maps in memory or out for a fresh directory. "
        "Optional target selects one package. See inspect(topic='pipeline').",
        {{"pipeline_file", path},
         {"target", {{"type", "string"}, {"minLength", 1}, {"maxLength", 64}}},
         {"out", path},
         {"dry_run", flag}},
        {"pipeline_file"});
    if (compact)
        return list;
    render["out"] = path;
    add("preview", "Render an inline PNG, optionally saving out. Isolate with part or select.", render);
    shot["out"] = path;
    shot["dds"] = fields.at("dds");
    godotOptions(shot);
    godotOptions(edit);
    add("bake",
        "Write a new directory with textured GLB, maps, preview, portable recipe and manifest. dds=true "
        "adds BC7/BC5 mip chains.",
        shot, {"out"});
    add("validate", "Check selection, topology, UV layout and subpixel detail without writing.", edit);
    return list;
}

Json failureReport(const std::string &tool, const std::string &message) {
    std::string topic = tool == "build" ? "pipeline" : "code";
    if (message.contains("godot") || message.contains("Godot") || message.contains("lightmap_uv"))
        topic = "godot";
    else if (message.contains("projection") || message.contains("high_source") ||
             message.contains("match_parts") || message.contains("cage_m"))
        topic = "normals";
    else if (message.contains("dds") || message.contains("DDS") || message.contains("mip"))
        topic = "dds";
    else if (message.contains("uv_") || message.contains("TEXCOORD") || message.contains("UV ") ||
             message.contains("texels_per_meter"))
        topic = "uv";
    else if (message.contains("mask") || message.contains("Mask") || message.contains("near_"))
        topic = "masks";
    else if (message.contains("preset") || message.contains("substrate"))
        topic = "materials";
    else if (message.contains("mirror") || message.contains("cylinder") ||
             message.contains("auto_place"))
        topic = "decals";
    else if (message.contains("compare") || message.contains("zoom") || message.contains("focus") ||
             message.contains("sky") || message.contains("backdrop"))
        topic = "review";
    else if (message.contains("selector") || message.contains("triangles"))
        topic = "selectors";
    else if (message.contains("Output") || message.contains("output") || tool == "export")
        topic = "export";
    else if (tool == "tx")
        topic = "tx";
    else if (message.contains("ecal") || message.contains("texels"))
        topic = "decals";
    else if (tool == "imagegen" || message.contains("PNG"))
        topic = "imagegen";
    else if (message.contains("recipe."))
        topic = "schema";
    else if (message.contains("source") || tool == "inspect")
        topic = "quickstart";
    return {{"tool", tool}, {"error", message}, {"stateUnchanged", true}, {"help", {{"topic", topic}}}};
}

Result run(Session &session, const std::string &name, const Json &args) {
    static const auto tools = catalog();
    for (auto &entry : tools)
        if (entry.at("name") == name) {
            checkSchema(entry.at("inputSchema"), args, name);
            return session.call(name, args);
        }
    throw invalid_argument("Unknown tool " + name);
}

Json error(Json id, int code, const std::string &message) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

// The lean profile returns changed matches, keeping full reports available on inspect(lint=true).
void condense(const std::string &tool, Json &report) {
    if (tool == "tx")
        report.erase("recipe");
    if (tool != "eval" && tool != "export")
        return;
    auto diff = report.find("changes");
    for (std::string stack : {"layers", "decals"}) {
        if (!report.contains(stack))
            continue;
        auto &items = report.at(stack);
        report[stack + "Count"] = items.size();
        Json changed = Json::array();
        if (diff != report.end()) {
            for (size_t i = 0; i < items.size(); i++) {
                const auto &entry = items[i];
                auto key =
                    entry.value("name", (stack == "layers" ? "@layer:" : "@decal:") + std::to_string(i));
                auto relevant = [&](const char *field) {
                    const auto &names = diff->at(field);
                    return std::find(names.begin(), names.end(), key) != names.end();
                };
                if (!report.contains("reboundFrom") && !relevant("added") && !relevant("updated"))
                    continue;
                Json match = {{"name", key}, {"triangles", entry.at("triangles")}};
                if (stack == "layers") {
                    match["parts"] = entry.at("parts");
                    if (entry.contains("mask") && report.at("atlas").contains("maskTexels"))
                        match["maskTexels"] = report.at("atlas").at("maskTexels").at(std::to_string(i));
                } else {
                    if (report.at("atlas").contains("decalTexels"))
                        match["texels"] = report.at("atlas").at("decalTexels").at(i);
                    if (entry.contains("visibleFraction"))
                        for (auto key : {"center", "size_m", "visibleFraction"})
                            match[key] = entry.at(key);
                }
                changed.push_back(std::move(match));
            }
        }
        report.erase(stack);
        if (!changed.empty())
            report[stack + "Changed"] = std::move(changed);
    }
    if (diff != report.end())
        std::erase_if(diff->get_ref<Json::object_t &>(),
                      [](const auto &entry) { return entry.second.empty(); });
    auto &atlas = report.at("atlas");
    report["texelsPerMeter"] = std::round(atlas.at("texelsPerMeter").get<double>() * 100) / 100;
    if (atlas.contains("projection")) {
        auto &projection = atlas.at("projection");
        projection.erase("byPart"); // The full breakdown is available from inspect(lint=true).
        report["projection"] = std::move(projection);
    }
    if (atlas.contains("displacement"))
        report["displacement"] = std::move(atlas.at("displacement"));
    report.erase("atlas");
}

class Server {
    Session session;
    std::string protocol;
    const Json known;
    bool lean;

  public:
    Server(Path base, bool compact)
        : session(std::move(base)), known(catalog(true, compact)), lean(compact) {}
    Json handle(const Json &msg) {
        if (!msg.is_object() || !msg.contains("jsonrpc") || msg.at("jsonrpc") != "2.0" ||
            !msg.contains("method") || !msg.at("method").is_string())
            return error(nullptr, -32600, "Bad request");
        if (!msg.contains("id"))
            return nullptr;
        Json id = msg.at("id"), params = msg.value("params", Json::object()), result;
        const auto &method = msg.at("method");
        if (!id.is_string() && !id.is_number_integer())
            return error(nullptr, -32600, "Expected string or integer id");
        if (!params.is_object())
            return error(id, -32602, "Expected params object");
        // Clients probe for stateless MCP before falling back to the initialize handshake.
        // This server keeps a single working recipe and history per stdio process.
        if (method == "server/discover")
            return error(id, -32601, "Use initialize for Patina's session-based MCP server");
        if (method == "initialize") {
            if (!params.contains("protocolVersion") || !params.at("protocolVersion").is_string())
                return error(id, -32602, "Expected string protocolVersion");
            constexpr std::array versions{"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"};
            protocol = params.at("protocolVersion");
            if (std::ranges::find(versions, protocol) == versions.end())
                protocol = versions.back();
            result = {
                {"protocolVersion", protocol},
                {"capabilities",
                 {{"tools", Json::object()},
                  {"resources", Json::object()},
                  {"prompts", Json::object()}}},
                {"serverInfo", {{"name", "patina"}, {"version", PATINA_VERSION}}},
                {"instructions",
                 "Use root-relative paths. Start with inspect(topic='quickstart') or "
                 "inspect(source=...,part='*'). "
                 "Omit source after opening. eval(code=...,preview=true) edits and renders, tx undoes. "
                 "Use export(paths=[...]) for GLB, maps and portable JSON. "
                 "Use build(pipeline_file=...,dry_run=true) to check game asset pipelines."}};
            if (lean)
                result.at("instructions").get_ref<std::string &>() +=
                    " In compact mode use eval(strict=true,dry_run=true) for validation and "
                    "inspect(lint=true) for full diagnostics on the active finish.";
        } else if (method == "ping")
            result = Json::object();
        else if (protocol.empty())
            return error(id, -32002, "Initialize first");
        else if (method == "resources/list")
            result = resources();
        else if (method == "resources/templates/list")
            result = {{"resourceTemplates", Json::array()}};
        else if (method == "resources/read") {
            if (!params.contains("uri") || !params.at("uri").is_string())
                return error(id, -32602, "Expected resource URI");
            result = readResource(params.at("uri"), session);
            if (result.is_null())
                return error(id, -32002, "Unknown Patina resource");
        } else if (method == "prompts/list")
            result = prompts();
        else if (method == "prompts/get") {
            result = prompt(params);
            if (result.is_null())
                return error(id, -32602,
                             "Expected a Patina prompt name with optional part and brief strings");
        } else if (method == "tools/list")
            result = {{"tools", known}};
        else if (method == "tools/call") {
            if (!params.contains("name") || !params.at("name").is_string())
                return error(id, -32602, "Expected tool name");
            if (params.contains("arguments") && !params.at("arguments").is_object())
                return error(id, -32602, "Expected tool arguments object");
            const std::string tool = params.at("name");
            if (!std::ranges::any_of(known, [&](const Json &item) { return item.at("name") == tool; }))
                return error(id, -32602, "Unknown tool " + tool);
            try {
                auto output = run(session, params.at("name"), params.value("arguments", Json::object()));
                if (lean)
                    condense(tool, output.report);
                Json content = Json::array({{{"type", "text"}, {"text", output.report.dump()}}});
                if (!output.png.empty())
                    content.push_back(
                        {{"type", "image"}, {"mimeType", "image/png"}, {"data", base64(output.png)}});
                result = {{"content", std::move(content)}, {"isError", false}};
                if (protocol >= "2025-06-18")
                    result["structuredContent"] = std::move(output.report);
            } catch (const std::exception &e) {
                Json failure = failureReport(tool, e.what());
                if (auto build = dynamic_cast<const BuildFailure *>(&e))
                    failure.update(build->details);
                result = {{"isError", true},
                          {"content",
                           Json::array({{{"type", "text"},
                                         {"text", failure.dump(-1, ' ', false,
                                                               Json::error_handler_t::replace)}}})}};
                if (protocol >= "2025-06-18")
                    result["structuredContent"] = std::move(failure);
            }
        } else
            return error(id, -32601, "Unknown method");
        return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
    }
};

int serve(const Path &root, bool compact) {
    if (!fs::is_directory(root))
        throw invalid_argument("Expected an existing MCP root directory");
    Server server(fs::canonical(root), compact);
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    std::string line;
    while (std::getline(std::cin, line)) {
        Json reply;
        try {
            if (line.size() > 1024 * 1024)
                throw invalid_argument("Request exceeds 1 MiB");
            reply = server.handle(Json::parse(line, [](int depth, Json::parse_event_t, Json &) {
                if (depth > 40)
                    throw invalid_argument("Nesting too deep");
                return true;
            }));
        } catch (const std::exception &e) {
            reply = error(nullptr, -32700, e.what());
        }
        if (!reply.is_null())
            std::cout << reply.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
    }
    return 0;
}

constexpr auto usage = "Patina " PATINA_VERSION R"(  |  procedural finishes for GLB and Sculta
  patina --version
  patina inspect  --topic quickstart|code|selectors|materials|masks|decals|review|normals|imagegen|export|tx|limits|schema|uv|dds|godot|pipeline
  patina inspect  MODEL [--details] [--select JSON | --part GLOB] [--features] [--lint]
  patina imagegen MODEL --select JSON [--subject TEXT] [--mode decal|height] [--axis x|y|z] [--image FILE.png]
  patina eval     MODEL [--recipe FILE] [--code TEXT] [--strict] [--dry-run] [--out PATH ...]
  patina validate MODEL [--recipe FILE] [--resolution N]
  patina preview  MODEL [options] [--select JSON] [--channel CHANNEL] --out FILE.png
  patina export   MODEL [options] --out FILE.glb
  patina bake     MODEL [options] [--dds] --out DIRECTORY
  patina build    PIPELINE.json [--target NAME] (--dry-run | --out DIRECTORY)
  patina mcp [--root DIRECTORY] [--compact]
  patina schema [pipeline]

MODEL is a .sculta source or a static untextured .glb.
Smart materials: inspect --topic materials lists presets and defaults.
Normal and displacement transfer: --high-source MODEL [--cage-m 0.02] [--match-parts] [--max-projection-miss 0..1]
Standalone GLB: export --single-texture [--floor-detail JSON]
Raw atlases: *.base.png, *.orm.png, *.normal.png, *.displacement.png (16-bit, requires --high-source)
Godot 4: --godot [--lightmap-uv INDEX] on validate, eval, export and bake. Add --dds to bake for an import script.
Options: --mesh-maps --recipe FILE.json --resolution 256..4096
UV atlas: --uv-mode smart|legacy|preserve --uv-padding 1..32 --texels-per-meter NUMBER
Preview and bake: --size 64..2048 --view iso|low-iso|rear-iso|quad|front|back|left|right|top
Preview channels: shaded|base|occlusion|roughness|metallic|normal|displacement|relief|coverage|issues|uv|wireframe
Named masks: --mask-view NAME for a rendered preview or .mask.png atlas
Mesh channels and .NAME.png exports: curvature|cavity|world_normal|position|ao|material_id
Inspection: --zoom 1..16 --focus [0.5,0.5] --compare source|decals|dds
DDS: bake --dds adds all BC7/BC5 maps with mips. Use --mip LEVEL for a decoded preview.
Individual exports: *.base.dds, *.orm.dds, *.normal.dds, *.emissive.dds
Shaded lighting: --skybox FILE.hdr [--sky-rotation DEGREES] [--sky-exposure EV] [--backdrop skybox|studio]
Use fresh output paths. See examples/ for recipes.
)";

int cli(const std::vector<std::string> &args) {
    if (args.size() < 2 || args[1] == "--help" || args[1] == "-h") {
        std::cout << usage;
        return 0;
    }
    auto &name = args[1];
    if (name == "--version" && args.size() == 2) {
        std::cout << "Patina " PATINA_VERSION "\n";
        return 0;
    }
    if (name == "schema") {
        if (args.size() > 3 || (args.size() == 3 && args[2] != "pipeline"))
            throw invalid_argument("Usage: patina schema [pipeline]");
        std::cout << (args.size() == 3 ? pipelineSchema() : recipeSchema()).dump(2) << '\n';
        return 0;
    }
    if (name == "mcp") {
        bool compact = false;
        Path base;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--compact" && !compact)
                compact = true;
            else if (args[i] == "--root" && base.empty() && i + 1 < args.size() &&
                     !args[i + 1].empty()) {
                const auto &s = args[++i];
                base = Path(std::u8string(s.begin(), s.end()));
            } else
                throw invalid_argument("Usage: patina mcp [--root directory] [--compact]");
        }
        return serve(base.empty() ? fs::current_path() : base, compact);
    }
    if (args.size() < 3 || name == "tx")
        throw invalid_argument(usage);
    bool topic = name == "inspect" && args[2] == "--topic";
    Json opts = topic ? Json::object() : Json{{name == "build" ? "pipeline_file" : "source", args[2]}};
    for (size_t i = topic ? 2 : 3; i < args.size(); ++i) {
        auto key = args[i];
        if (!key.starts_with("--"))
            throw invalid_argument("Expected a --flag");
        key.erase(0, 2);
        if (key == "recipe")
            key = "recipe_file";
        if (key == "dry-run")
            key = "dry_run";
        if (key == "sky-rotation" || key == "sky-exposure")
            key[3] = '_';
        if (key == "mask-view" || key == "mesh-maps" || key == "high-source" || key == "cage-m" ||
            key == "match-parts" || key == "max-projection-miss" || key == "lightmap-uv" ||
            key == "single-texture" || key == "floor-detail" || key == "uv-mode" ||
            key == "uv-padding" || key == "texels-per-meter")
            std::replace(key.begin(), key.end(), '-', '_');
        if (opts.contains(key) && !(name == "eval" && key == "out"))
            throw invalid_argument("Duplicate option " + key);
        if (key == "details" || key == "strict" || key == "dry_run" || key == "features" ||
            key == "lint" || key == "dds" || key == "match_parts" || key == "mesh_maps" ||
            key == "single_texture" || key == "godot") {
            opts[key] = true;
            continue;
        }
        if (++i == args.size())
            throw invalid_argument("Missing value for " + key);
        const auto &s = args[i];
        if (key == "size" || key == "resolution" || key == "uv_padding" || key == "limit" ||
            key == "offset" || key == "mip" || key == "lightmap_uv") {
            int value;
            auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
            if (ec != std::errc{} || end != s.data() + s.size())
                throw invalid_argument("Invalid integer");
            opts[key] = value;
        } else if (key == "select" || key == "focus" || key == "zoom" || key == "sky_rotation" ||
                   key == "sky_exposure" || key == "cage_m" || key == "texels_per_meter" ||
                   key == "max_projection_miss" || key == "floor_detail")
            opts[key] = Json::parse(s);
        else if (name == "eval" && key == "out")
            opts["out"].push_back(s);
        else
            opts[key] = s;
    }
    if (name == "preview" && !opts.contains("out"))
        throw invalid_argument("Specify --out preview.png");
    Session session;
    auto r = run(session, name, opts);
    std::cout << r.report.dump(2) << '\n';
    return 0;
}
} // namespace
} // namespace patina

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) try {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) {
        auto s = std::filesystem::path(argv[i]).u8string();
        args.emplace_back(s.begin(), s.end());
    }
#else
int main(int argc, char **argv) try {
    std::vector<std::string> args(argv, argv + argc);
#endif
    return patina::cli(args);
} catch (const std::exception &e) {
    nlohmann::json report{{"error", e.what()}};
    if (auto build = dynamic_cast<const patina::BuildFailure *>(&e))
        report.update(build->details);
    std::cerr << report.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
    return 1;
}
