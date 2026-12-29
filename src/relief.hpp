#pragma once
#include "finish.hpp"

namespace patina {
// Before dilation, convert signed metres of surface relief into glTF +Y normals.
void relief(const Model &model, const Recipe &recipe, Maps &maps, const std::vector<int> &owner,
            const std::vector<float> &decalHeight, const Bytes &deposits, Json &diagnostics);
} // namespace patina
