#pragma once
#include <vector>
#include <cstdint>
#include "game/hero_death.h"
#include "game/hero_moves.h"
#include "original/animation.h"

#include <algorithm>

namespace et {
// Chooses and blends Cyprien's original animations from what the player does.
// Clip names and speeds come from the "CANÉ" objects in Objects/Cyprien.Sco.
class HeroAnimator {
public:
    // Throws std::runtime_error when the file lacks the expected animations.
    HeroAnimator(const std::vector<original::AnimationSet>& sets, const original::Scene& scene, bool super = false);

    struct Input {
        Player::State state = Player::State::Ground;
        Vec3 velocity;
        float facing = 0;
        int jumps = 0;       // Player::jumps()
        bool aiming = false;
        int shots = 0;       // counts fired shots
        bool ray = false, charging = false;  // SuperCyp only
        int hits = 0;            // counts how often he was hurt
        bool hitBehind = false;  // the last time in the back
        enum class Hit { Blow, Shock, Head, Body } hit = Hit::Blow;  // what it was
        int health = 10;
        HeroMoves::Move move = HeroMoves::Move::None;
        Vec3 climbing;           // Player::climbing()
        bool crouching = false, braking = false;  // of the player
        HeroDeath::Way death = HeroDeath::Way::None;
        bool plunging = false, stunned = false;  // falls as fast as he can; came down that way
        float wheel = -1;        // in a contest: how fast he runs in the wheel, 0..1
    };
    void update(const Input& in, float dt);
    // What happened in the last update, for the sounds.
    struct Event { enum Kind { Started, Ended, Left, Right, Landed } kind; std::string clip; };  // for a foot the gait: walk, trot or run
    const std::vector<Event>& events() const { return events_; }
    void apply(original::Scene& scene) const;  // sets the nodes and updates the scene
    const std::string& clip() const { return body_.clips[std::size_t(current_)].name; }
    float stunTime() const { return heavy_ < 0 ? 0 : body_.clips[std::size_t(heavy_)].duration(); }  // seconds he lies there
    float deathTime(HeroDeath::Way way) const;  // seconds, of the animation he dies with
    bool slingshotVisible() const { return aim_ > 0.2f; }
    // Holds the string back: then the powder and the ball glow in it. Orig: Cyprien.Sco, "PCyp.LP.Bnd -> Boule | Poudre"
    bool loaded() const { return !super_ && slingshotVisible() && aimPhase_ < 2; }
    // How far the string is back, in pictures of its animation.
    float drawn() const { return loaded() ? aimPhase_ == 0 ? aimTime_ * 30 : 1000 : 0; }

private:
    void play(int clip, float fade, float startTime = 0);
    int locomotion(float speed);
    void steps(float before);  // which foot came down since then?
    bool finished() const;

    original::AnimationSet body_, sling_;
    original::AnimationBinding bodyBinding_, slingBinding_;
    std::vector<bool> upperBody_;  // per body target
    std::vector<int> fidgets_;  // what he does when left standing, one at a time
    int fidget_ = -1;           // the one of this time
    std::uint32_t dice_ = 1;
    int idle_, walk_, trot_, run_, fall_, hangStart_, hang_, climb_, climbEnd_;
    bool super_;
    void climbs(const Input& in);
    bool special() const { return current_ >= 0 && std::find(special_.begin(), special_.end(), current_) != special_.end(); }
    int charge_ = -1;
    int stomp_[2]{}, bounce_[2]{}, recoverStomp_ = -1;  // Cyprien's jump attack: clip, then the pose it holds
    int dive_ = -1, dived_ = -1, flap_ = -1, flapEnd_ = -1, ray_[3]{-1, -1, -1};  // SuperCyp
    std::vector<int> special_;                          // all those
    // On a wall, by the hand that is up (0 right, 1 left): waits, goes up, down, right, left.
    int wall_[2][5]{};
    int hand_ = 0;
    // By Hit. The first two: from the front, from behind; the others are one clip, or -1.
    int hurt_[2][2], recover_[2][2], stagger_[2];
    int stands_[3], walks_[3], runs_[3];  // well, wounded, nearly dead
    int wounds_ = 0;
    void wounded(int health);
    int die_[3];     // on the ground, in water, falling; -1 when there is none
    int drown_ = -1;
    int plunge_ = -1, heavy_ = -1, skid_ = -1;  // the long fall and how it ends, for SuperCyp too; or -1
    bool dying_ = false;
    int brake_[3];  // starts, slides, stands
    int crouch_[3], up_[3], hold_[3], land_[3];                             // standing, left foot, right foot
    int aimBody_[4], aimSling_[4];                              // draw, hold, fire, lower
    std::vector<Event> events_;
    original::Pose pose_, from_, out_, slingPose_;
    int current_, gait_ = 0, jumpKind_ = 0, foot_ = 0;
    bool ended_ = false;
    float time_ = 0, fade_ = 0, fadeLength_ = 0, airTime_ = 0, idleTime_ = 0;
    float aim_ = 0, aimTime_ = 0, wheelTime_ = 0;
    int aimPhase_ = 3, lastJumps_ = 0, lastShots_ = 0, lastHits_ = 0;
    bool jumped_ = false;
    Player::State last_ = Player::State::Ground;
};
}  // namespace et
