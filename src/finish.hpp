#pragma once
#include "patina.hpp"
#include <memory>
#include <map>
#include <optional>

namespace patina {
struct Finish {
    Vec3 color{}, substrate{.34f, .38f, .42f}, axis{0, 0, 1};
    float metallic{}, roughness{};
    float substrateMetallic = .93f, substrateRoughness = .4f;
    float grain{}, wear{}, grime{}, scratches{}, scoring{}, heat{}, dirt{};
    float chips{}, oxide{}, grease{}, mud{};
    float rust{}, tarnish{}, verdigris{}, brushing{}, wood{}, weave{}, leather{}, salt{};
    uint32_t seed{};
    float width = .015f, scale = .2f;
    float panel_m{}, seam_m = .008f, recess_m = .002f, rivet_m{}, rivet_height_m = .002f, bump_m{}, hammer_m{};
    Vec3 panel_offset_m{};
    uint8_t seamLayer{}, rivetLayer{}, scaleLayer{}; // one-based, 0 denotes a default
};
class DistanceField;
enum class MaskKind {
    Facing,
    Height,
    Curvature,
    Proximity,
    Exposure,
    Cavity,
    Position,
    MaterialId,
    Noise,
    Selection,
    Multiply,
    Add,
    Subtract,
    Min,
    Max,
    Mix,
    Reference
};
struct Mask {
    MaskKind kind{};
    int material{};
    int a = -1, b = -1;
    float scale = .1f, weight = .5f;
    uint32_t seed{};
    bool invert = false, remap = true, threshold = false;
    bool scoped = false; // Only evaluate this proximity node on its selected receivers.
    Vec3 axis{0, 1, 0};
    float low{}, high{1}, opacity{1};
    Finish target;
    std::shared_ptr<const DistanceField> near;
};
inline constexpr size_t maxMasks = 64;
using PaintFields = uint32_t;
struct MaskStep {
    uint8_t layer;
    PaintFields fields;
};
void blendFinish(Finish &f, const Finish &target, PaintFields fields, float weight);
struct DecalSet;
struct Artwork;
using ArtworkFiles = std::map<std::string, std::shared_ptr<const Artwork>>;
struct Projection {
    std::shared_ptr<const Model> high;
    std::string filename;
    float distance = .02f;
    bool matchParts = false;
    std::optional<double> maxProjectionMiss;
    // A stricter review can reuse the ray counts, but must check them again.
    bool sameSampling(const Projection &other) const {
        return high == other.high && distance == other.distance && matchParts == other.matchParts;
    }
    bool operator==(const Projection &) const = default;
};
struct Recipe {
    Projection projection;
    uint32_t seed{};
    int resolution = 1024;
    UvSettings uv;
    float aoRadius = 0, reliefAoRadius = 0;
    int samples = 8;
    MeshSet mesh;
    std::vector<Mask> graph;
    std::map<std::string, int> maskIds;
    std::vector<std::bitset<maxMasks>> selected;
    bool keepUndercoat = false;
    bool graphEdges = false;
    int maskView = -1;
    bool normals = false;
    std::shared_ptr<DecalSet> decals;
    std::vector<Finish> finishes;             // one per triangle
    std::vector<Mask> masks;                  // indexed by recipe layer
    std::vector<std::vector<MaskStep>> steps; // ordered, only allocated for masked recipes
    bool exposure = false;
    bool deposits = false;
    Json matches = Json::array();
};
struct Source {
    Model model;
    Json warnings = Json::array();
    // The UV layout depends on geometry and atlas settings, independent of paint.
    int uvResolution = 0;
    UvSettings uvSettings{};
    Json layout = Json::object();
    bool hasTangents = false;
};

Source loadSource(const Path &path);
Recipe compile(const Model &model, const Json &recipe, const ArtworkFiles &art);
Vec3 parseColor(const std::string &value);
std::vector<int> selection(const Model &model, const Json &selector);
Json inspect(const Model &model, const Json &selector, bool details);
Model isolate(const Model &model, const Json &selector);
Json recipeSchema();
const Json &materialPresets();
Json uvSchema();
Json selectorSchema();
void checkSchema(const Json &schema, const Json &value, const std::string &name);
Maps bake(const Model &model, const Recipe &recipe, Json &diagnostics);

struct Result {
    Json report;
    Bytes png;
};
struct BuildTarget;
class Session {
    struct State {
        std::shared_ptr<Source> source;
        std::string filename;
        Json recipe = Json::object();
        ArtworkFiles art;
        Projection projection;
    };
    Path root;
    State active;
    struct Cache {
        std::weak_ptr<Source> source;
        Json recipe;
        ArtworkFiles art;
        Projection projection;
        MeshSet mesh;
        int maskView = -1;
        Maps maps;
        Json atlas;
    } lastBake;
    std::vector<State> history, future;
    void edit(State &state, const Json &args, const Path &base) const;
    std::map<std::string, State> bookmarks;
    Path resolve(const std::string &name, const Path &base = {}) const;
    void set(State next);
    Result transaction(const Json &args);
    Result build(const Json &args) const;
    Result execute(const std::string &name, const Json &args, const BuildTarget *target);

  public:
    explicit Session(Path base = {}) : root(std::move(base)) {}
    Json snapshot() const;
    Result call(const std::string &name, const Json &args);
};
} // namespace patina
