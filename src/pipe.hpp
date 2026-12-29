#pragma once
#include "patina.hpp"

namespace patina {
// Apply a batch to a private working copy. The caller validates the resulting
// recipe against the scene and commits it only if the entire operation succeeds.
void applyCode(Json &recipe, const std::string &code);
} // namespace patina
