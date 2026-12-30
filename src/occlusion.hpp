#pragma once
#include "patina.hpp"
#include <memory>

namespace patina {
struct NormalHit {
    Vec3 normal{};
    int part = -1;
    float displacement{}; // Metres along the low surface normal, positive outwards.
};
class NormalProjector {
  public:
    virtual ~NormalProjector() = default;
    virtual NormalHit sample(Vec3 position, Vec3 normal, const Triangle &face, Vec3 weights) const = 0;
};
std::unique_ptr<NormalProjector> normalProjector(const Model &low, const Model &high, float distance,
                                                 bool matchParts);

class DistanceField {
  public:
    virtual ~DistanceField() = default;
    virtual float distance(Vec3 point, float limit) const = 0;
};
std::shared_ptr<const DistanceField> distanceField(const Model &, const std::vector<int> &ids);
// Multiply the red (AO) channel at covered texels before gutter dilation.
// owner maps texels to triangle indices (-1 for uncovered), radius is in metres.
void occlusion(const Model &model, Image &orm, const std::vector<int> &owner, float radius, int samples,
               Image *raw = nullptr);
} // namespace patina
