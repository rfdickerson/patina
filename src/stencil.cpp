#include "stencil.hpp"

#include <string_view>

namespace patina {
namespace {
// Monospaced sign lettering drawn on a 6 x 9 grid. Each xy pair is a stroke
// vertex, '/' lifts the pen. Chamfered corners leave room for stencil bridges.
std::string_view strokes(char c) {
    // clang-format off
    switch (c) {
    case 'A': return "09 20 40 69/15 55";
    case 'B': return "09 00 50 61 63 54 04/54 65 68 59 09";
    case 'C': return "62 61 50 10 01 08 19 59 68 67";
    case 'D': return "09 00 40 62 67 49 09";
    case 'E': return "60 00 09 69/04 54";
    case 'F': return "60 00 09/04 54";
    case 'G': return "62 61 50 10 01 08 19 59 68 65 35";
    case 'H': return "00 09/04 64/60 69";
    case 'I': return "10 50/30 39/19 59";
    case 'J': return "30 60 68 59 19 08 07";
    case 'K': return "00 09/05 60/33 69";
    case 'L': return "00 09 69";
    case 'M': return "09 00 35 60 69";
    case 'N': return "09 00 69 60";
    case 'O': return "10 50 61 68 59 19 08 01 10";
    case 'P': return "09 00 50 61 64 55 05";
    case 'Q': return "10 50 61 67 49 19 08 01 10/46 69";
    case 'R': return "09 00 50 61 63 54 04/34 69";
    case 'S': return "62 61 50 10 01 03 14 54 65 68 59 19 08 07";
    case 'T': return "00 60/30 39";
    case 'U': return "00 08 19 59 68 60";
    case 'V': return "00 39 60";
    case 'W': return "00 19 35 59 60";
    case 'X': return "00 69/09 60";
    case 'Y': return "00 35 60/35 39";
    case 'Z': return "00 60 09 69";
    case '0': return "10 50 61 68 59 19 08 01 10/16 53";
    case '1': return "02 20 30 39/09 69";
    case '2': return "02 01 10 50 61 63 07 09 69";
    case '3': return "00 50 61 63 54 24/54 65 68 59 09";
    case '4': return "59 50 06 66";
    case '5': return "60 00 04 54 65 68 59 19 08 07";
    case '6': return "50 20 02 08 19 59 68 65 54 04";
    case '7': return "00 60 29";
    case '8': return "14 03 01 10 50 61 63 54 14 05 08 19 59 68 65 54";
    case '9': return "19 49 67 61 50 10 01 03 14 64";
    case '/': return "09 60";
    case '-': return "14 54";
    default: return {};
    }
    // clang-format on
}

// Clip the stroke against an octagonal pen at both ends. The diagonal
// faces keep adjacent horizontal and chamfered strokes flush.
float stroke(float x, float y, Vec2 a, Vec2 b) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float across = std::abs((x - a.x) * dy - (y - a.y) * dx) / std::sqrt(dx * dx + dy * dy);
    float u = x - (a.x + b.x) * .5f, v = y - (a.y + b.y) * .5f;
    float axis = std::max(std::abs(u) - std::abs(dx) * .5f, std::abs(v) - std::abs(dy) * .5f);
    float bevel =
        std::max(std::abs(u + v) - std::abs(dx + dy) * .5f, std::abs(u - v) - std::abs(dx - dy) * .5f);
    return std::max(across, std::max(axis, bevel * .70710678f));
}

float letter(char c, float x, float y, float radius) {
    if (c == '.')
        return std::max(std::abs(x - 3), std::abs(y - 8.7f)) - radius * 1.3f;
    auto path = strokes(c);
    float d = 20;
    Vec2 previous{};
    for (size_t i = 0; i + 1 < path.size(); i += 3) {
        Vec2 p{float(path[i] - '0'), float(path[i + 1] - '0')};
        if (i && path[i - 1] != '/')
            d = std::min(d, stroke(x, y, previous, p));
        previous = p;
    }
    d -= radius;
    // Open up every enclosed counter so the lettering can be cut as a stencil.
    if ((y < 1.8f && std::string_view("ABDOPQR089").contains(c)) ||
        (y > 7.2f && std::string_view("BDO068").contains(c)))
        d = std::max(d, .48f - std::abs(x - 3));
    if (c == '4' && y > 5)
        d = std::max(d, .48f - std::abs(x - 2.5f));
    return d;
}

float textDistance(const Stencil &s, Vec2 uv) {
    if (s.text.empty())
        return 1;
    float u = uv.x * float(s.text.size());
    size_t index = std::min(size_t(u), s.text.size() - 1);
    // At a physical aspect ratio of 0.8 per character the grid cells are square.
    float x = (u - float(index) - .5f) * 8.8f + 3;
    float y = (uv.y - .5f) * 11 + 4.5f;
    return letter(s.text[index], x, y, std::min(.92f, s.thickness * 5.5f)) / 11;
}
} // namespace

float stencil(const Stencil &s, Vec2 uv, float pixelWidth) {
    float x = std::abs(uv.x - .5f), y = std::abs(uv.y - .5f);
    float border = std::max(x, y) - .5f;
    if (border > 0)
        return 0;
    float d = -1;
    if (s.kind == "hazard") {
        // One complete diagonal band per repeat, with equal painted and clear widths.
        float phase = uv.x * s.count + uv.y - .5f;
        d = (std::abs(phase - std::floor(phase) - .5f) - .25f) * .70710678f;
    } else if (s.kind == "chevron") {
        float phase = uv.x * s.count;
        float center = .79f - 1.16f * y;
        d = std::abs(phase - std::floor(phase) - center) * .65294f - std::min(.13f, s.thickness);
    } else if (s.kind == "ring") {
        float r = std::sqrt(x * x + y * y);
        d = std::abs(r - (.48f - .5f * s.thickness)) - .5f * s.thickness;
    } else if (s.kind == "target") {
        float r = std::sqrt(x * x + y * y), a = std::min(x, y), b = std::max(x, y);
        float w = std::min(.16f, s.thickness);
        float ring = std::max(std::abs(r - .35f) - .38f * w, .85f * w - a);
        float ticks = std::max(a - .29f * w, .18f - b);
        d = std::min({r - .7f * w, ring, ticks});
    } else if (s.kind == "arrow") {
        float shaft = std::max(uv.x - .55f, y - s.thickness);
        float head = std::max(.5f - uv.x, (y + uv.x - 1) * .70710678f);
        d = std::min(shaft, head);
    } else if (s.kind == "text") {
        d = textDistance(s, uv);
    } else if (s.kind != "stripe") {
        return 0;
    }
    return sat(.5f - d / std::max(1.e-6f, pixelWidth));
}
} // namespace patina
