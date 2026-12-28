#include "game/invisible_walls.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace et {
std::vector<bool> needlessWalls(const std::vector<Vec3>& v, const std::vector<std::array<std::uint32_t, 3>>& t,
                                const Surfaces& surfaces, const TriangleMesh& drawn) {
    std::vector<bool> out(t.size(), false);
    if (t.empty() || drawn.size() == 0) return out;
    const TriangleMesh solid(v, t);
    std::vector<Vec3> normal(t.size());
    std::vector<float> area(t.size(), 0);
    std::vector<int> group(t.size());
    std::iota(group.begin(), group.end(), 0);
    const auto top = [&](int i) {
        while (group[std::size_t(i)] != i) i = group[std::size_t(i)] = group[std::size_t(group[std::size_t(i)])];
        return i;
    };
    // Upright triangles that share a corner and lie in one plane are one wall.
    std::map<std::array<int, 3>, std::vector<int>> corners;
    for (std::size_t i = 0; i < t.size(); ++i) {
        const Vec3 a = v[t[i][0]], n = cross(v[t[i][1]] - a, v[t[i][2]] - a);
        area[i] = length(n) * 0.5f;
        if (area[i] < 1e-5f) { area[i] = 0; continue; }
        normal[i] = normalize(n);
        if (std::fabs(normal[i].z) > 0.35f) { area[i] = 0; continue; }
        for (const std::uint32_t c : t[i]) {
            const Vec3 p = v[c];
            std::vector<int>& here = corners[{int(std::lround(p.x * 100)), int(std::lround(p.y * 100)), int(std::lround(p.z * 100))}];
            for (const int other : here)
                if (std::fabs(dot(normal[i], normal[std::size_t(other)])) > 0.95f) group[std::size_t(top(int(i)))] = top(other);
            here.push_back(int(i));
        }
    }
    std::map<int, std::vector<std::size_t>> walls;
    for (std::size_t i = 0; i < t.size(); ++i)
        if (area[i] > 0) walls[top(int(i))].push_back(i);

    constexpr float kOpen = 12, kBorder = 200;  // metres; square metres, the shell around a whole level
    const float bottom = solid.min().z - 1;
    const auto floorUnder = [&](Vec3 p) { return solid.cast(p, {0, 0, -1}, p.z - bottom, 0).hit; };
    for (const auto& [unused, wall] : walls) {
        bool keep = false;
        for (const std::size_t i : wall) keep |= (i < surfaces.size() && surfaces[i] & kClimbs) || area[i] > kBorder;
        int samples = 0, seen = 0, front = 0, back = 0, frontOpen = 0, backOpen = 0, frontStand = 0, backStand = 0;
        for (std::size_t k = 0; k < wall.size() && !keep; ++k) {
            const std::size_t i = wall[k];
            const Vec3 a = v[t[i][0]], b = v[t[i][1]] - a, c = v[t[i][2]] - a;
            const int n = std::clamp(int(std::sqrt(area[i])), 1, 8);
            const Vec3 side = normalize(Vec3{normal[i].x, normal[i].y, 0});
            for (int x = 0; x < n; ++x)
                for (int y = 0; x + y < n; ++y) {
                    const Vec3 p = a + b * ((float(x) + 0.33f) / float(n)) + c * ((float(y) + 0.33f) / float(n));
                    ++samples;
                    seen += drawn.cast(p + side * 0.6f, -side, 1.2f, 0.1f).hit || drawn.cast(p - side * 0.6f, side, 1.2f, 0.1f).hit;
                    // Is it open air on that side, and does one stand right at the wall there?
                    frontOpen += !drawn.cast(p, side, kOpen, 0.2f).hit;
                    backOpen += !drawn.cast(p, -side, kOpen, 0.2f).hit;
                    frontStand += solid.cast(p + side * 0.5f, {0, 0, -1}, 2.5f, 0).hit;
                    backStand += solid.cast(p - side * 0.5f, {0, 0, -1}, 2.5f, 0).hit;
                    for (const float far : {0.5f, 1.5f, 3.0f, 6.0f, 10.0f}) {
                        front += floorUnder(p + side * far);
                        back += floorUnder(p - side * far);
                    }
                }
            keep = seen * 10 > std::max(samples, 20) || (front > 0 && back > 0);
        }
        if (keep || seen * 10 > samples || (front > 0) == (back > 0)) continue;
        const int open = front > 0 ? backOpen : frontOpen, stand = front > 0 ? frontStand : backStand;
        if (open * 20 < samples * 19 || stand == 0) continue;
        for (const std::size_t i : wall) out[i] = true;
    }
    return out;
}
}  // namespace et
