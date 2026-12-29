#pragma once
#include "patina.hpp"

namespace patina {
struct Stencil {
    std::string kind, text;
    int count = 6;
    float thickness = .12f;
};

// UV has its origin at the top left of the decal. Coverage is linear, in [0,1].
float stencil(const Stencil &pattern, Vec2 uv, float pixelWidth);
} // namespace patina
