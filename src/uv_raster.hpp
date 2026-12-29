#pragma once
#include "patina.hpp"

namespace patina {
std::vector<int> raster(const Model &model, int n);
void dilate(Maps &maps, std::vector<int> &owner, int n, int padding);

// Atlas placement and baking must agree on which triangle owns each pixel.
// For placement the raster can cover just the rectangle of one UV island.
struct UvRaster {
    int n, x0, y0, width, height;
    std::vector<int> owner;
    std::vector<float> best;
    UvRaster(int size, int x, int y, int w, int h)
        : n(size), x0(x), y0(y), width(w), height(h), owner(size_t(w) * h, -1),
          best(owner.size(), .501f) {}

    static double area(Vec2 a, Vec2 b, Vec2 c) {
        return (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
    }
    static Vec3 weights(const Triangle &t, Vec2 at) {
        auto &u = t.uv;
        double inv = 1.0 / area(u[0], u[1], u[2]);
        return {float(area(u[1], u[2], at) * inv), float(area(u[2], u[0], at) * inv),
                float(area(u[0], u[1], at) * inv)};
    }

    // Pixel centers decide ownership. At the perimeter retain the nearest
    // intersecting triangle when no center is covered.
    void add(const Triangle &t, int i) {
        Vec2 lo{1, 1}, hi{};
        for (auto u : t.uv) {
            lo = {std::min(lo.x, u.x), std::min(lo.y, u.y)};
            hi = {std::max(hi.x, u.x), std::max(hi.y, u.y)};
        }
        for (int y = std::max(y0, int(lo.y * n)); y <= std::min(y0 + height - 1, int(hi.y * n)); y++)
            for (int x = std::max(x0, int(lo.x * n)); x <= std::min(x0 + width - 1, int(hi.x * n));
                 x++) {
                auto at = size_t(y - y0) * width + x - x0;
                if (best.at(at) == 0)
                    continue;
                Vec2 c{(x + .5f) / n, (y + .5f) / n};
                Vec3 w = weights(t, c);
                float d = 0;
                if (w.x < 0 || w.y < 0 || w.z < 0) {
                    d = 1;
                    for (int k = 0; k < 3; ++k) {
                        auto a = t.uv[k], b = t.uv[(k + 1) % 3];
                        float dx = b.x - a.x, dy = b.y - a.y;
                        float u = sat(((c.x - a.x) * dx + (c.y - a.y) * dy) / (dx * dx + dy * dy));
                        float ex = (c.x - a.x - u * dx) * n, ey = (c.y - a.y - u * dy) * n;
                        d = std::min(d, ex * ex + ey * ey);
                    }
                }
                if (d < best[at]) {
                    owner[at] = i;
                    best[at] = d;
                }
            }
    }
};
} // namespace patina
