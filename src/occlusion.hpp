#pragma once
#include "patina.hpp"
#include <memory>

namespace patina {
class NormalProjector {
  public:
    virtual ~NormalProjector() = default;
    virtual Vec3 sample(Vec3 position, Vec3 normal, int part) const = 0;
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
