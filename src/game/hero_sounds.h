#pragma once
#include <string>
#include <vector>

#include "game/combat.h"
#include "game/hero_animator.h"
#include "game/sounds.h"

namespace et {
// What Cyprien and SuperCyp sound like. Which sound belongs to what is from the
// "KLC" and "KML" objects of Objects/Cyprien.Sco ("PCyp.Snd.So.Imp" and so on);
// those that name an animation are read from the file (SoundBank::clipCues).
class HeroSounds {
public:
    explicit HeroSounds(SoundSet& sounds) : sounds_(sounds) {}

    struct Input {
        bool super = false, charging = false;
        bool winding = false;  // SuperCyp holds a fireball
        bool shot = false;     // SuperCyp let it go
        Player::State state = Player::State::Ground;
        int jumps = 0;
        bool flap = false;   // beat his wings
        bool stomp = false;  // came down with the jump attack
        bool ray = false;
        bool aimed = false;   // the slingshot at his eye
        bool drawn = false;   // its string is on the way back
        bool zooming = false;
        bool burning = false;
    };
    void update(const Input& in, const std::vector<HeroAnimator::Event>& events);
    void impact(const Slingshot::Impact& i);
    void struck(Vec3 at, bool dead);  // a shot that did harm, louder than one at a wall
    void collected(int type);  // Item
    void balls(unsigned bits);  // which of Dave's balls are there
    void hurt(bool super, HeroAnimator::Input::Hit hit = HeroAnimator::Input::Hit::Blow);
    void transform(bool toSuper);
    void quiet();  // stops what goes on by itself: a new place, or he died

private:
    void hold(bool& now, bool on, const char* name);
    SoundSet& sounds_;
    Input last_;
    float air_ = 0;
    bool ball_[5] = {};
    bool charge_ = false, grow_ = false, ray_ = false, string_ = false, burn_ = false, scorch_ = false, zoom_ = false, aimed_ = false;
};
}  // namespace et
