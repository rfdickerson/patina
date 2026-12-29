#pragma once
#include "patina.hpp"
#include <memory>

namespace patina {
class DistanceField {
  public:
    virtual ~DistanceField() = default;
    virtual float distance(Vec3 point, float limit) const = 0;
};
std::shared_ptr<const DistanceField> distanceField(const Model &, const std::vector<int> &ids);
// Multiply the red (AO) channel at covered texels before gutter dilation.
// owner maps texels to triangle indices (-1 for uncovered), radius is in metres.
void occlusion(const Model &model, Image &orm, const std::vector<int> &owner, float radius, int samples);
} // namespace patina
