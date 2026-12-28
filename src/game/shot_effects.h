#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "game/combat.h"
#include "game/particles.h"
#include "original/scene.h"

namespace et {
// The lights of the slingshot, from the particle settings in Cyprien.Sco.
class ShotEffects {
public:
    ShotEffects() = default;
    explicit ShotEffects(const original::Scene& hero);  // `hero` must outlive this
    bool available() const { return looks_[0].shot != nullptr; }
    // Call after Slingshot::step with the same time step; takes over its impacts.
    void step(Slingshot& sling, float dt);
    std::vector<Sprite> sprites(const Slingshot& sling, float alpha) const;
    // One burst of a generator of the hero file, e.g. "PCyp.FX.Bonus".
    // `most` limits it: the original spreads them over time and space, here they overlap.
    void burst(std::string_view emitter, Vec3 at, int most);
    void clear() { particles_.clear(); flames_.clear(); }

private:
    struct Particle {
        const original::SceneEmitter* emitter;
        Vec3 position, previous, velocity;
        float age, angle, spin;
    };
    void burst(const original::SceneEmitter* e, Vec3 at, int most = 1000);
    float random();  // 0..1
    struct Look { const original::SceneEmitter *shot = nullptr, *trail = nullptr, *impact = nullptr, *flash = nullptr; int most = 1000; };
    std::array<Look, 6> looks_{};  // by ShotKind
    const original::Scene* scene_ = nullptr;
    std::vector<Particle> particles_;
    // What burns behind the fireballs: three generators for each of five.
    static constexpr std::size_t kFlames = 3;
    Particles flames_;
    // The ordinary shot while he holds one of four things: by the number of the thing.
    std::vector<std::pair<int, original::SceneEmitter>> things_;
    std::vector<int> flame_;
    float trailTime_ = 0;
    std::uint32_t seed_ = 1;
};
}  // namespace et
