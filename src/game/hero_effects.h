#pragma once
#include <string_view>

#include "game/particles.h"

namespace et {
// What burns, drips and glitters on Cyprien himself: the generators in Objects/Cyprien.Sco that hang on his body.
class HeroEffects {
public:
    HeroEffects() = default;
    explicit HeroEffects(const original::Scene& hero);  // `hero` must outlive this
    // An action of a rule on the hero, 32-42. Orig: EvilTwin.exe 0x004A4890 and following
    void act(int action, bool super);
    void quiet();  // all of it stops, as when he changes. Orig: EvilTwin.exe 0x004A5630
    void clear();  // and nothing stays in the air: another place
    void show(std::string_view generator, bool on);  // for as long as it is asked
    void burst(std::string_view generator);
    // What he is doing now, for the lights and the dust that go with it.
    struct Doing {
        bool super = false, braking = false, charging = false, floating = false, ray = false;
        bool winding = false;  // a fireball
        bool wound = false;    // and it is full-grown
    };
    void follow(const Doing& d, float dt);
    bool burning() const { return fire_ > 0; }
    bool shocked() const { return shocked_; }  // then the lightning "FX.Eclair" plays over him
    // `place`: from the space of his model to the level, both in cm.
    void step(const Mat4& place, float dt);
    void sprites(float alpha, Vec3 eye, float reach, std::vector<Sprite>& out) const { particles_.sprites(alpha, eye, reach, out); }
    const Particles& particles() const { return particles_; }
    int find(std::string_view generator) const;  // -1: not in the file

private:
    const original::Scene* scene_ = nullptr;
    Particles particles_;
    bool shocked_ = false;
    float winding_ = 0;  // seconds
    float fire_ = 0;  // seconds it still burns
};
}  // namespace et
