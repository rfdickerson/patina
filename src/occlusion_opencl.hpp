#pragma once
#include "patina.hpp"
#include <functional>
#include <span>

namespace patina {
// Build the same rotated sampling basis on the CPU for both tracers.
struct RayFrame {
    Vec3 origin;
    int self = -1;
    Vec3 x, y, normal;
};

#ifdef PATINA_OPENCL
struct LinearNode {
    Vec3 lo, hi;
    // Leaf range [first, end), or first = -1 and end skips both children.
    int first, end;
};

using PrepareFrames = std::function<void(size_t, std::span<RayFrame>)>;

std::vector<float> traceOpenCL(std::span<const LinearNode> nodes, std::span<const std::byte> facets,
                               std::span<const Vec3> rays, float radius, size_t pixels,
                               const PrepareFrames &prepare);
#endif
} // namespace patina
