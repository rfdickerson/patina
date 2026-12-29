#pragma once
#include "patina.hpp"
#include <map>
#include <set>

namespace patina {
enum class Texture { Base, Orm, Normal, Emissive };
inline constexpr size_t ddsHeaderBytes = 4 + 124 + 20;

struct DdsResult {
    std::map<Texture, Bytes> files;
    Maps decoded, reference;
    Json report;
};

// mip=-1 means export only. Preview-only requests encode just the selected level.
DdsResult makeDds(const Model &model, const Maps &maps, std::set<Texture> exports, int mip,
                  bool compare);
bool hasEmission(const Model &model);
const char *textureName(Texture kind);

// All supported formats use one 16-byte block per 4x4 texels.
size_t blockBytes(int size);
const char *formatName(Texture kind);
Bytes ddsHeader(Texture kind, int size);
void compressLevel(const Image &src, Texture kind, Bytes &bytes, Image *decoded);
} // namespace patina
