#include "game/minigame.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace et {
int Pedals::step(float x, float dt) {
    if ((time_ += dt) >= kStretch) { time_ = 0; count_ = 0; }
    switch (phase_) {
        case 0: if (x > kFar) phase_ = 1; break;
        case 1: if (x < kFar) phase_ = 2; break;
        case 2: if (x < -kFar) phase_ = 3; break;
        default:
            if (x <= -kFar) break;
            phase_ = 0;
            return ++count_;
    }
    return -1;
}

namespace {
constexpr float kStill = 0.01f;
}
void Contest::setDifficulty(int d) {
    difficulty_ = std::clamp(d, 1, 5);
    stamina_ = limit_ = settings_.stamina - float(10 * difficulty_ - 10);
}
void Contest::harder() {
    if (difficulty_ < 5) setDifficulty(difficulty_ + 1);
}
void Contest::start() {
    state_ = Running;
    finished_ = false;
    player_ = opponent_ = {};
    pulse_ = -1;
    thinks_ = 0;
    balance_ = 50;
    stamina_ = limit_;
}
float Contest::share(bool opponent) const {
    return settings_.distance > 0 ? std::min((opponent ? opponent_ : player_).covered / settings_.distance, 1.0f) : 0;
}
// The mean of the last ten pulses is the speed to go to; it slows down four times as slowly.
void Contest::run(Side& s, bool slack, float dt) const {
    if (slack)
        for (std::size_t i = 0; i < s.pulses.size(); ++i)
            if (i != s.at) s.pulses[i] /= settings_.decay;
    const float target = 0.1f * std::accumulate(s.pulses.begin(), s.pulses.end(), 0.0f);
    s.speed += (target - s.speed) * dt * settings_.quickness * (target < s.speed ? 0.25f : 1.0f);
}
void Contest::step(float dt, const std::function<float()>& random) {
    // The original also lets them turn before the start; then he could lose before he begins.
    if (state_ != Running) return;
    const auto next = [](Side& s) { s.at = (s.at + 1) % s.pulses.size(); };
    const auto before = [](const Side& s, std::size_t n) { return s.pulses[(s.at + s.pulses.size() - n) % s.pulses.size()]; };

    // Orig: 0x0045E1C0, 0x0045CCC0
    player_.wait += dt;
    if (finished_ || pulse_ < 0) {
        if (player_.wait >= Pedals::kStretch) { next(player_); player_.pulses[player_.at] = 0; player_.wait = 0; }
    } else {
        player_.wait = 0;
        if (pulse_ <= player_.pulses[player_.at]) next(player_);
        player_.pulses[player_.at] = pulse_;
    }
    pulse_ = -1;
    run(player_, finished_ || (before(player_, 2) == 0 && before(player_, 1) == 0), dt);

    // Orig: 0x0045E320, 0x0045CE20, 0x0045E090
    opponent_.wait += dt;
    thinks_ += dt;
    if (stamina_ < 1) {
        opponent_.pulses[opponent_.at] = 0;
        next(opponent_);
    } else if (thinks_ >= Pedals::kStretch && !finished_) {
        thinks_ = opponent_.wait = 0;
        const float most = stamina_ >= 100 ? 1.2f : stamina_ > 90 ? 1.1f : stamina_ > 80 ? 1.0f : stamina_ > 70 ? 0.9f : stamina_ > 60 ? 0.8f : stamina_ > 50 ? 0.7f : 0.6f;
        next(opponent_);
        opponent_.pulses[opponent_.at] = 0.6f + (most - 0.6f) * random();  // assumption: every value as likely
    } else if (opponent_.wait >= Pedals::kStretch) {
        next(opponent_);
        opponent_.pulses[opponent_.at] = 0;
        opponent_.wait = 0;
    }
    run(opponent_, finished_, dt);
    const float v = opponent_.speed, tires = v <= 0.7f ? 0.5f : v < 0.8f ? 1.0f : v < 0.9f ? 2.0f : 3.0f;
    stamina_ = std::clamp(stamina_ - v * v * tires * dt, 0.0f, limit_);

    const bool still = player_.speed <= kStill, stillToo = opponent_.speed <= kStill;
    bool won, lost;
    if (settings_.distance > 0) {
        player_.covered += player_.speed * dt * float(difficulty_);
        opponent_.covered += opponent_.speed * dt * float(difficulty_);
        won = player_.covered >= settings_.distance;
        lost = !won && opponent_.covered >= settings_.distance;
        if (finished_ && won && still) state_ = Won;
        else if (finished_ && lost && stillToo) state_ = Lost;
    } else {
        balance_ = std::clamp(balance_ + float(difficulty_) * (opponentPower() - power()) * 0.01f * dt, 0.0f, 100.0f);
        won = balance_ <= 0;
        lost = balance_ >= 100;
        if (finished_ && (won || lost) && still && stillToo) state_ = won ? Won : Lost;
    }
    if (won || lost) finished_ = true;
    else if (finished_ && still && stillToo) state_ = Abandoned;
}
}  // namespace et
