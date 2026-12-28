#pragma once
#include <utility>

#include "game/player.h"

namespace et {
// The moves in the air that Cyprien and SuperCyprien have besides jumping. Call before() and
// after() around Player::step. Speeds and times come from the rules of Objects/Cyprien.Sco
// (docs/REVERSE_ENGINEERING.md).
class HeroMoves {
public:
    enum class Move {
        None,
        Stomp,    // Cyprien's jump attack, until he lands
        Bounce,   // and bounces up
        Recover,  // and bounces a little
        Wait,     // the super jump: hangs still
        Dive,     // shoots forward and down
        Landed,   // stands in the shock wave
        Flap,     // the flap flap: floats
        FlapEnd,  // time for another
    };
    struct Input {
        bool super = false, action = false, jumpPressed = false, jumpHeld = false;
        float energy = 0;  // what SuperCyprien has left; negative: does not count
    };
    // May change what the player is asked to do.
    void before(const Input& in, Player& p, PlayerInput& pi, const SuperSettings& u, float dt);
    void after(Player& p);
    void stop() { *this = {}; }

    Move move() const { return move_; }
    bool stomping() const { return move_ == Move::Stomp; }
    // The shock wave: how far it has come, in metres, or 0. Orig: EvilTwin.exe 0x004AA230
    float wave() const { return wave_ < 0 ? 0 : 10 * wave_; }
    Vec3 waveAt() const { return waveAt_; }
    int points() const { return stomping() ? 2 : wave_ < 0 ? 1 : 1 + int(wave_ / kWaveTime); }
    float takeCost() { return std::exchange(cost_, 0.0f); }  // energy since the last call
    // Something to see and hear; true once.
    bool takeFlap() { return std::exchange(flapped_, false); }
    bool takeImpact() { return std::exchange(struck_, false); }

private:
    static constexpr float kWaveTime = 0.9f;
    void to(Move m) { move_ = m; time_ = 0; }
    Move move_ = Move::None;
    float time_ = 0, wave_ = -1, cost_ = 0, waveCost_ = 0;
    bool wish_ = false;
    Vec3 flapWay_;
    bool flapped_ = false, struck_ = false;
    Vec3 waveAt_;
};
}  // namespace et
