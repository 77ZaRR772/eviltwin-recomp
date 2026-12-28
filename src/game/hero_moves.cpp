#include "game/hero_moves.h"

#include <algorithm>
#include <cmath>

namespace et {
namespace {
// Speeds are one and a half times those of the rules, see PhysicsSettings.
constexpr float kWait = 0.15f,  // the original waits 0.4
                 kDiveForward = 22.5f, kDiveDown = 12, kLanded = 0.82f;  // "SCyp.Rodeo.Wait", "SCyp.Move.Rodeo", "- Rodeo.Rcp -"
constexpr float kFlapEnd = 0.12f, kFlapPush = 1.5f;                                  // "- FlapFlap.Rcp -", "SCyp.Flap.Axel"
constexpr float kBounce = 7.5f, kSmallBounce = 1.5f, kRecover = 0.3f;    // "PCyp.RodA.Bcl & Sol", "PCyp.RodR.Bcl & Sol"
// A little hop as he rolls over, so that he has finished his roll ("- CypRodA -", 0.53 s) and comes
// down sitting. Measured on a recording of the original: 0.47 s from the button to the ground.
constexpr float kStompHop = 3;
}  // namespace

void HeroMoves::before(const Input& in, Player& p, PlayerInput& pi, const SuperSettings& u, float dt) {
    time_ += dt;
    wish_ = in.jumpPressed;
    const bool air = p.state == Player::State::Air;
    if (p.held()) move_ = Move::None;
    const bool free = move_ == Move::None || move_ == Move::Flap || move_ == Move::FlapEnd;
    if (air && in.action && free) {
        pi.dropPressed = false;
        wish_ = false;
        if (!in.super) {
            to(Move::Stomp);
            p.velocity.z = std::max(p.velocity.z, kStompHop);
        } else {
            to(Move::Wait);
            waveCost_ = u.jumpAttackCost;
        }
    }
    const bool canFlap = in.super && air && (in.energy < 0 || in.energy > u.flapCost);
    const auto flap = [&] {
        to(Move::Flap);
        flapWay_ = directionFrom(p.facing, 0) * kFlapPush;
        p.push(flapWay_);
        cost_ += u.flapCost;
        flapped_ = true;
        wish_ = false;
    };
    switch (move_) {
        case Move::None:
            if (canFlap && wish_ && p.velocity.z < 1) flap();
            break;
        case Move::Flap:
            if (time_ >= u.flapTime) {
                p.push(-flapWay_);
                to(Move::FlapEnd);
            }
            break;
        case Move::FlapEnd:
            if (canFlap && (wish_ || (in.jumpHeld && time_ >= kFlapEnd))) flap();
            else if (time_ >= kFlapEnd) to(Move::None);
            break;
        case Move::Wait:
            if (time_ >= kWait) {
                to(Move::Dive);
                p.push(directionFrom(p.facing, 0) * kDiveForward - Vec3{0, 0, kDiveDown});
            } else {
                p.halt();
            }
            break;
        case Move::Landed:
            if (time_ >= kLanded) to(Move::None);
            break;
        case Move::Recover:
            if (time_ >= kRecover && !air) to(Move::None);
            break;
        default: break;
    }
    if (move_ == Move::Flap || move_ == Move::Wait) pi.hover = true;
    if (move_ == Move::Stomp) pi.jumpHeld = true;  // letting go of the button does not cut the hop short
    if (move_ != Move::None && move_ != Move::Flap && move_ != Move::FlapEnd) {
        pi.steers = false;
        pi.jumpPressed = false;
    }
    if (air && in.super) pi.jumpPressed = false;
    if (wave_ >= 0) {
        cost_ += waveCost_ * std::min(dt, kWaveTime - wave_) / kWaveTime;
        wave_ += dt;
        if (wave_ >= kWaveTime) wave_ = -1;
    }
}

void HeroMoves::after(Player& p) {
    if (p.held()) move_ = Move::None;
    if (p.state != Player::State::Ground) return;
    switch (move_) {
        case Move::Stomp:
            struck_ = true;
            to(Move::Bounce);
            p.launch(kBounce);
            break;
        case Move::Bounce:
            to(Move::Recover);
            p.launch(kSmallBounce);
            break;
        case Move::Dive:
            struck_ = true;
            to(Move::Landed);
            wave_ = 0;
            waveAt_ = p.position;
            break;
        case Move::Flap: case Move::FlapEnd: to(Move::None); break;
        default: break;
    }
}
}  // namespace et
