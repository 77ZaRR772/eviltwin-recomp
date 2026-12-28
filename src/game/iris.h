#pragma once
#include <algorithm>
#include <array>
#include <vector>

#include "original/animation.h"

namespace et {
// The black that closes over the picture and opens again: a plate with a hole in the shape of
// a head, that turns while it grows or shrinks.
// Orig: Objects/Cyprien.Sco, clips "I_FadeIn" and "I_FadeOut" (backwards) of the object "Tête"
class Iris {
public:
    static constexpr float kClosing = 2.4f, kOpening = 2.7f;  // seconds
    // How far it is closed, 0..1, so long after it began.
    static float closing(float t) { return (3 + 24 * std::clamp(t / kClosing, 0.0f, 1.0f)) / 27; }
    static float opening(float t) { return 1 - std::clamp(t / kOpening, 0.0f, 1.0f); }

    Iris() = default;
    Iris(const original::Scene& scene, const std::vector<original::AnimationSet>& sets);
    bool available() const { return !corners_.empty(); }
    // Triangles in units of the interface: 64 x 48 around the middle, y up.
    using Triangle = std::array<std::array<float, 2>, 3>;
    std::vector<Triangle> triangles(float closed) const;

private:
    std::vector<Vec3> corners_;  // three per triangle
    original::AnimationSet set_;
    int clip_ = -1, target_ = -1;
};
}  // namespace et
