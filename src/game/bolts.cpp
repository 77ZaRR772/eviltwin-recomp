#include "game/bolts.h"

#include <algorithm>
#include <cmath>

namespace et {
Bolts::Bolts(const original::Scene& scene) {
    for (const original::SceneBolt& k : scene.bolts) {
        Bolt b;
        b.kind = &k;
        b.target = k.atHero ? kHero : k.target ? scene.findAttached(k.target) : -1;
        b.to = k.end;
        if (k.node >= 0) {  // Orig: EvilTwin.exe 0x0041CEA0
            const auto& m = scene.nodes[std::size_t(k.node)].world.m;
            b.from = {m[3][0], m[3][1], m[3][2]};
        }
        b.first = lerp(b.from, b.to, 0.333f);
        b.second = lerp(b.from, b.to, 0.666f);
        b.lines.assign(std::size_t(k.count), std::vector<Vec3>(std::size_t(k.pieces) + 1));
        b.wait.assign(std::size_t(k.count), 0.0f);
        bolts_.push_back(std::move(b));
    }
}
int Bolts::find(std::uint32_t id) const {
    for (std::size_t i = 0; i < bolts_.size(); ++i)
        if (id && bolts_[i].kind->id == id) return int(i);
    return -1;
}
void Bolts::startAmbient() {
    for (Bolt& b : bolts_) b.on = b.kind->flags & original::SceneBolt::kAmbient;
}
void Bolts::bend(int bolt, Vec3 first, Vec3 second) {
    Bolt& b = bolts_[std::size_t(bolt)];
    b.first = first;
    b.second = second;
    std::fill(b.wait.begin(), b.wait.end(), 0.0f);
}
std::uint32_t Bolts::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return seed_ >> 8;
}
void Bolts::shape(Bolt& b, std::vector<Vec3>& line) {
    const original::SceneBolt& k = *b.kind;
    const std::size_t n = line.size() - 1;
    line[0] = k.curved ? Vec3{} : b.from;
    line[n] = k.curved ? Vec3{} : b.to;
    // Each halfway point is thrown off by the full amplitude, one way or the other, along every axis.
    float throwOff = k.amplitude;
    for (std::size_t half = n / 2; half > 0; half /= 2, throwOff *= k.roughness)
        for (std::size_t i = half; i < n; i += 2 * half) {
            line[i] = (line[i - half] + line[i + half]) * 0.5f;
            for (int a = 0; a < 3; ++a) line[i][a] += random() & 0x400 ? throwOff : -throwOff;
        }
    if (!k.curved) return;
    for (std::size_t i = 0; i <= n; ++i) {
        const float t = float(i) / float(n), u = 1 - t;
        line[i] = line[i] + b.from * (u * u * u) + b.first * (3 * u * u * t) + b.second * (3 * u * t * t) + b.to * (t * t * t);
    }
}
void Bolts::step(const original::Scene& scene, const Vec3* hero, float dt) {
    using original::SceneBolt;
    for (Bolt& b : bolts_) {
        if (!b.on) continue;
        const SceneBolt& k = *b.kind;
        const auto place = [&](int node) {
            const auto& m = scene.nodes[std::size_t(node)].world.m;
            return Vec3{m[3][0], m[3][1], m[3][2]};
        };
        const Vec3 from = k.node >= 0 ? place(k.node) : b.from;
        Vec3 to = b.to;
        bool aims = b.target >= 0 || (b.target == kHero && hero);
        if (aims) {
            to = b.target == kHero ? *hero : place(b.target);
            if (k.flags & SceneBolt::kOffset)
                to = k.flags & SceneBolt::kTurnsAlong && b.target >= 0 ? transformPoint(k.offset, scene.nodes[std::size_t(b.target)].world) : to + k.offset;
            if (k.flags & SceneBolt::kJitters) {
                b.jitter += dt * k.jumps;
                if (b.jitter >= 1) {  // to any point at this distance
                    b.jitter = std::fmod(b.jitter, 1.0f);
                    const float a = float(random() % 4096) / 4096 * 2 * kPi, h = float(random() % 4096) / 4096 * 2 * kPi;
                    to = to + Vec3{-std::sin(h) * std::cos(a), std::cos(h) * std::cos(a), std::sin(a)} * k.reach;
                } else {
                    aims = false;
                }
            }
        }
        if (!aims) to = b.to;
        const bool moved = length(from - b.from) + length(to - b.to) > 0.01f;
        b.from = from;
        b.to = to;
        for (std::size_t i = 0; i < b.lines.size(); ++i) {
            b.wait[i] -= dt;
            if (!moved && b.wait[i] > 0) continue;
            b.wait[i] = k.rate > 0 ? float(random() % 2000) / 1000 / k.rate : 1e9f;
            shape(b, b.lines[i]);
        }
    }
}
std::vector<Vec3> Bolts::ribbon(const std::vector<Vec3>& line, float halfWidth, bool welded, Vec3 eye) {
    std::vector<Vec3> out;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        Vec3 side = cross(line[i + 1] - line[i], eye - line[i]);
        side = side * (halfWidth / std::max(length(side), 1e-6f));
        const Vec3 a = welded && i ? out[out.size() - 2] : line[i] - side, b = welded && i ? out[out.size() - 1] : line[i] + side;
        for (const Vec3& p : {a, b, line[i + 1] - side, line[i + 1] + side}) out.push_back(p);
    }
    return out;
}
}  // namespace et
