#pragma once
#include <vector>

#include "game/collision.h"
#include "original/logic.h"
#include "original/scene.h"

namespace et {
// The dark spots on the ground below characters and bonuses ("ASH\xC1", type 13).
// Orig: EvilTwin.exe 0x00493530 (load), 0x004939C0 (step), 0x004CA3E0 (place)
class Shadows {
public:
    struct Shadow {
        int node = -1;    // the spot
        int owner = -1;   // the node that throws it; -1: whoever asks
        bool bonus = false;
        // "asha": the size high up and on the ground, and what counts as high (cm).
        float far = 1, near = 1, height = 0;
        float size(float drop) const;  // cm above the ground
    };
    Shadows() = default;
    Shadows(const original::LogicData& logic, const original::Scene& scene);

    const std::vector<Shadow>& all() const { return all_; }
    const Shadow* find(int node) const;
    // Where the spot lies for something at `at` (metres): the transform from the
    // space of its mesh to the world. False if there is no ground below.
    static bool place(const Shadow& s, Vec3 at, const CollisionWorld& ground, Mat4& out);

private:
    std::vector<Shadow> all_;
};
}  // namespace et
