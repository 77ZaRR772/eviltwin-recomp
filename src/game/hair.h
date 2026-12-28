#pragma once
#include <array>
#include <string_view>
#include <vector>

#include "original/logic.h"
#include "original/scene.h"

namespace et {
// Cyprien's hair ("AHAI"): each lock is a chain from the scalp to the tips. What his head
// moves goes into the first link and travels down the chain, one link per step, and the
// vertices of the lock lag behind by half of it.
// Orig: EvilTwin.exe 0x0048BEC0 (the step), 0x0048B500 (the data)
class Hair {
public:
    // The hair `object` of the model file on the skin of node `skin`. Nothing happens without both.
    void load(const original::Scene& scene, int skin, const original::LogicData& logic, std::string_view object);
    // Moves the vertices of the skin in `scene`; `place` puts the model in the world (cm).
    void step(original::Scene& scene, const Mat4& place, float dt);
    bool loaded() const { return !locks_.empty(); }
    static constexpr float kStep = 1.0f / 30;  // the original moved it once per picture

private:
    struct Point { Vec3 rest; std::vector<std::uint32_t> vertices; };  // of the skin's mesh
    struct Link { std::vector<Point> points; Vec3 sway; };
    struct Lock { std::vector<Link> links; Vec3 root; };  // root: where it was, in the world
    std::vector<Lock> locks_;
    int mesh_ = -1, bone_ = -1;
    float gain_ = 0, most_ = 0, least_ = 0, due_ = 0;  // gain, and the squares of the longest and shortest sway
    bool started_ = false;
};
}  // namespace et
