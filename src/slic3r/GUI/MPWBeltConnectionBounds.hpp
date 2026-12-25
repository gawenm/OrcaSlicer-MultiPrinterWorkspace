#pragma once
#include <algorithm>
#include <cmath>
#include <array>

namespace Slic3r::GUI {
// Accept only a rectangular belt whose X bounds and front edge remain
// unchanged, and whose rear edge extends in +Y. Reject irregular or
// malformed polygons and any shrink. No tolerance widens a printing limit.
template<class Points>
bool mpw_belt_length_expansion(const Points& saved, const Points& current)
{
    const auto rectangle = [](const Points& p, std::array<double, 4>& b) {
        if (p.size() != 4) return false;
        for (const auto& v : p)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y())) return false;
        b = {p[0].x(), p[0].y(), p[0].x(), p[0].y()};
        for (const auto& v : p) {
            b[0] = std::min(b[0], double(v.x()));
            b[1] = std::min(b[1], double(v.y()));
            b[2] = std::max(b[2], double(v.x()));
            b[3] = std::max(b[3], double(v.y()));
        }
        if (b[0] >= b[2] || b[1] >= b[3]) return false;
        unsigned corners = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& v = p[i]; const auto& next = p[(i + 1) % 4];
            if ((v.x() != b[0] && v.x() != b[2]) ||
                (v.y() != b[1] && v.y() != b[3])) return false;
            if ((v.x() == next.x()) == (v.y() == next.y())) return false;
            const unsigned bit = 1u << ((v.x() == b[2] ? 1u : 0u) + (v.y() == b[3] ? 2u : 0u));
            if (corners & bit) return false;
            corners |= bit;
        }
        return corners == 15;
    };
    std::array<double, 4> a{}, b{};
    return rectangle(saved, a) && rectangle(current, b) &&
           a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && b[3] >= a[3];
}
}
