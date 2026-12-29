#pragma once
#include "patina.hpp"

namespace patina {
class Skybox {
    struct Level {
        int width, height;
        std::vector<Vec3> pixels;
        Vec3 north{}, south{};
        Vec3 sample(float u, float v) const;
        Level reduce() const;
        void smooth();
    };
    std::vector<Level> levels;
    float turns;
    std::array<Vec3, 9> irradiance{};
    void projectLights(const Level &map);

  public:
    Vec3 light;
    float directionality{};
    bool visible;
    Skybox(const Path &path, float degrees, float exposure, bool backdrop);
    Vec3 reflection(Vec3 ray, float roughness) const;
    Vec3 diffuse(Vec3 normal) const;
};
} // namespace patina
