#pragma once
#include <array>
#include <optional>

#include "game/combat.h"
#include "game/particles.h"
#include "original/scene.h"

namespace et {
class ShotEffects;

// What two of the special shots leave behind where no rule of the level wants them:
// the root of Vince's, which holds whoever walks into it, and the ball of Dave's, which shelters Cyprien.
// Orig: EvilTwin.exe 0x004AAD00 (lands), 0x004AAB50 (roots), 0x004AB940 (lands), 0x004AB7D0 (balls),
// 0x004A64C0 (the balls), places in cm
class Traps {
public:
    static constexpr int kMost = 5;                             // of each
    static constexpr float kRootLasts = 15, kBallLasts = 10;    // seconds
    static constexpr float kBallReach = 100;                    // cm
    static constexpr float kHeroMiddle = 40;                    // above where his model stands, cm
    struct One { Vec3 at; float age = 0; };
    void plant(ShotKind kind, Vec3 at);  // nothing for other kinds
    void step(float dt);
    bool grips(Vec3 who) const;          // one of the roots
    bool shelters(Vec3 feet) const;      // one of the balls
    const std::array<std::optional<One>, kMost>& roots() const { return roots_; }
    const std::array<std::optional<One>, kMost>& balls() const { return balls_; }

private:
    std::array<std::optional<One>, kMost> roots_, balls_;
    int root_ = 0, ball_ = 0;  // where the next one goes
};

// What is to be seen of them.
class TrapLooks {
public:
    TrapLooks() = default;
    explicit TrapLooks(const original::Scene& hero);  // `hero` must outlive this
    void step(const Traps& traps, ShotEffects& shots, float dt);
    void clear();
    void sprites(float alpha, Vec3 eye, float reach, std::vector<Sprite>& out) const { particles_.sprites(alpha, eye, reach, out); }
    unsigned balls() const { return balls_; }  // one bit each, for the sounds

private:
    struct Light { int generator = -1; Vec3 offset; };
    const original::Scene* scene_ = nullptr;
    Particles particles_;
    std::array<std::array<Light, 3>, Traps::kMost> lights_{};
    std::array<float, Traps::kMost> glow_{};  // until a root shows again
    unsigned balls_ = 0;
};
}  // namespace et
