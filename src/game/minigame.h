#pragma once
#include <array>
#include <functional>

namespace et {
// Counts how often he swings from right to left and back within one stretch of time, as
// the original does for the stick (once round) and for two buttons (one after the other).
// Orig: EvilTwin.exe 0x0042FE30 (once round), 0x00430000 (two buttons)
class Pedals {
public:
    static constexpr float kStretch = 0.8f, kFar = 0.6f;
    // `sideways` from -1 to 1. The number so far when one was completed in this step, else -1.
    int step(float sideways, float dt);

private:
    int phase_ = 0, count_ = 0;
    float time_ = 0;
};

// The two contests of the flying city: who turns fastest? At the helm (type 85) one pushes
// the other back, with the propellers (type 86) the first to cover the distance wins.
// Orig: EvilTwin.exe 0x0045E720, 0x0045E590 (85), 0x0045D380, 0x0045D200 (86)
class Contest {
public:
    enum State { Rest = 0, Running = 1, Abandoned = 2, Won = 3, Lost = 4 };
    struct Settings { float power = 100, stamina = 100, quickness = 6, decay = 1.1f, distance = 0; };  // distance 0: the helm

    explicit Contest(const Settings& s) : settings_(s) { setDifficulty(1); }
    void setDifficulty(int d);  // Orig: 0x0045DFF0
    void harder();              // Orig: 0x0045E040
    void start();
    void abandon() { finished_ = true; }
    void pedal(int count) { pulse_ = float(count); }  // Pedals::step()
    void step(float dt, const std::function<float()>& random);  // random: 0..1

    State state() const { return state_; }
    int difficulty() const { return difficulty_; }
    bool finished() const { return finished_; }
    float speed() const { return player_.speed; }
    float opponentSpeed() const { return opponent_.speed; }
    float power() const { return settings_.power * player_.speed; }  // 100 and more: as fast as the pictures go
    float opponentPower() const { return stamina_ * opponent_.speed; }
    float balance() const { return balance_; }  // 0: he won, 100: he lost
    float share(bool opponent) const;           // how far each got, 0..1

private:
    struct Side {
        std::array<float, 10> pulses{};
        std::size_t at = 0;
        float speed = 0, wait = 0, covered = 0;
    };
    void run(Side& s, bool slack, float dt) const;

    Settings settings_;
    State state_ = Rest;
    int difficulty_ = 1;
    bool finished_ = false;
    Side player_, opponent_;
    float pulse_ = -1, stamina_ = 0, limit_ = 0, thinks_ = 0, balance_ = 50;
};
}  // namespace et
