#pragma once
#include "patina.hpp"

namespace patina {
inline uint8_t byte(float v) {
    return static_cast<uint8_t>(sat(v) * 255 + .5f);
}
inline uint8_t srgb(float v) {
    return byte(v <= .0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.f / 2.4f) - .055f);
}
inline Vec3 readSrgb(const uint8_t *rgb) {
    static const auto linear = [] {
        std::array<float, 256> values{};
        for (size_t i = 0; i < values.size(); ++i) {
            float v = i / 255.f;
            values[i] = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
        }
        return values;
    }();
    return {linear[rgb[0]], linear[rgb[1]], linear[rgb[2]]};
}
} // namespace patina
