#pragma once
#include "finish.hpp"

namespace patina {
// Remaps only the delivery copy. The session keeps its regular PBR atlas and UVs.
Image singleTexture(Model &model, const Maps &maps, const DecalSet *decals, const Json &floors,
                    Json &report);
} // namespace patina
