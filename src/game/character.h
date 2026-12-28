#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "game/collision.h"
#include "original/animation.h"
#include "original/logic.h"
#include "original/scene.h"

namespace et {
// Does someone notice the hero? By angle, distance and sight ("CDE\xD4").
struct Sight {
    float cosMin = -1, cosMax = 1, nearest = 0, farthest = 0, maxRise = 1e9f, eyes = 80, target = 80;
    bool angle = false, distance = false, sight = false, front = true, rise = false;
    explicit Sight(const original::LogicObject& data);
    bool sees(Vec3 position, Vec3 direction, Vec3 hero, const CollisionWorld* world) const;  // cm
};
// The node that a mover ("CMV\xD4") moves, or -1.
int moverNode(const original::LogicObject& mover, const original::Scene& scene);

// An inhabitant of a level that acts by itself ("Perso", type 4), nearly always an
// enemy. Everything that makes one different from another comes from the level file;
// see "Enemies" in docs/FORMATS.md. Positions in cm.
class Character {
public:
    // Orig: EvilTwin.exe 0x004A08A0 (one step), 0x004A0230 (change of state)
    enum State {
        Chase = 0, Stand = 1, Wander = 2, Flee = 3, Shoot = 4, Melee = 5, Alert = 6, Die = 7, Hit = 8, Return = 9,
        Pause = 10, HitVince = 11, HeldByJoce = 12, HitFire = 13, HitShock = 14, DieFire = 15, DieShock = 16,
        Victory = 17, Shocked = 18, Thrown = 19, ShotDown = 20, StateCount = 21,
    };
    struct Target { Vec3 feet; bool alive = true; };
    struct Shot { int emitter = -1; float speed = 1100, fall = 0, life = 4, radius = 12; int most = 2; };  // own values without an emitter; cm
    struct Ball { Vec3 position, previous, velocity; float age = 0; };

    // Empty if the object lacks what is needed. The animations are copied from `sets`.
    static std::optional<Character> create(const original::LogicData& data, int object,
                                           const std::vector<original::AnimationSet>& sets, const original::Scene& scene);

    // Some lack the node of the hand they strike with; another of the same kind has it.
    void borrowHand(const Character& other, const original::Scene& scene);

    void activate();    // at its place with full health
    void deactivate();
    void returnHome();  // the hero starts again: those alive forget him
    void step(const Target& hero, const CollisionWorld& world, float dt);
    // Puts its nodes in place, `alpha` between the last two steps; then updateWorld().
    void pose(original::Scene& scene, float alpha) const;
    // After pose(scene, 1): do its hands reach the hero in this step?
    void strike(const original::Scene& scene, const Target& hero);

    // Hits. `points` are taken from its life.
    void hit(State kind, int points);  // Hit, HitVince, HitFire, HitShock or Thrown
    void holdByJoce();
    void releaseByJoce();
    // While he is in the bubble the player may roll him about: this way, flat, at most 1 long.
    // Orig: EvilTwin.exe 0x004AAEB0 (600 cm/s, a hop of 200 to begin with)
    void drive(Vec3 way);
    void shock(int points);
    void endShock();
    void loseLife(int points);
    void die();
    void win();       // the hero died
    void shove(Vec3 speed) { shove_ = speed; }  // cm/s; dies out in a moment
    void setLife(int life) { life_ = life; }
    void setLooking(bool on) { looking_ = on; }
    bool driven() const { return driven_; }
    void setPaused(bool on) { paused_ = on; }
    void setRespawn(bool on) { respawn_ = on; }
    void alarm() { alarm_ = true; }
    void filmed(Vec3 at, Vec3 direction) { position_ = previous_ = at; direction_ = previousDirection_ = direction; }  // a film left it there

    int object() const { return object_; }  // in LogicData
    int root() const { return root_; }      // node
    bool active() const { return active_; }
    bool shown() const { return active_ && !asleep_ && !waiting_; }
    bool alive() const { return shown() && life_ > 0; }
    int life() const { return life_; }
    State state() const { return state_; }
    bool joceDone() const { return joceDone_; }
    bool awake() const { return awake_; }   // sees him or hunts him
    int milestone() const { return milestone_; }
    Vec3 position() const { return position_; }
    Vec3 direction() const { return direction_; }
    int floorMover() const { return mover_; }  // index in CollisionWorld::movers, or -1
    int touchDamage() const { return touchDamage_; }
    int attackDamage() const { return attackDamage_; }
    bool striking() const { return striking_; }       // its hands touch the hero
    bool shotHit() const { return shotHit_; }         // one of its shots did
    bool blowing() const { return blowing_; }         // its breath reaches him
    Vec3 breath() const { return flat_ * breath_; }   // cm/s2
    // Sounds that began in the last step, by id.
    const std::vector<std::uint32_t>& sounds() const { return sounds_; }
    const std::vector<Ball>& shots() const { return shots_; }
    const Shot& shot() const { return shot_; }
    // Room it takes for shots and bodies: an upright cylinder from `low` to `high` above position().
    float radius() const { return radius_; }
    float low() const { return low_; }
    float high() const { return high_; }

private:
    struct Milestone { Vec3 position; float reach; int index; };
    struct Clip {
        int clips[2];  // the second for full speed, or -1
        std::vector<original::CharacterSounds::Cue> cues;
    };

    float random();
    bool sees(const std::vector<Sight>& d, const Target& hero, const CollisionWorld& w);
    void change(State s);
    bool finished() const;           // the animation of this state
    bool checkDeath();
    void newGoal();
    int nearestMilestone(Vec3 p) const;
    int neighbour(int milestone, bool forward) const;
    void chooseOnPath(Vec3 target, bool away);
    void steer(const Target& hero);
    void turn(float dt);
    void move(const CollisionWorld& w, float dt);
    void animate(float dt);
    void sample(const Clip& c, float time, original::Pose& out) const;
    void fire(const Target& hero);
    void hear();  // which sounds are due?

    // From the level file.
    int object_ = -1, root_ = -1, handNode_ = -1;
    std::uint32_t flags_ = 0, flags2_ = 0;
    int fullLife_ = 1, touchDamage_ = 1, attackDamage_ = 1, wanderMode_ = 0, attacks_ = 0, fleeLife_ = 0;
    float acceleration_ = 3, wanderScale_ = 0, turnBase_ = 1, turnMore_ = 3;
    float standTime_ = 0, wanderTime_ = 0, fleeTime_ = 0, pauseTime_ = 0, shootTime_ = 0, respawnTime_ = 0;
    float joceTime_ = 10, vinceTime_ = 10, attackPause_ = 0, immune_ = 1, loseTime_ = 0, homeReach_ = 0, tooClose_ = 0;
    float sleepDistance_ = 0, handRadius_ = 0, probe_ = 0;
    State onSight_ = Chase, afterHit_ = Chase;
    std::array<float, StateCount> speed_{}, fps_{};
    std::uint32_t speedAnimated_ = 0;  // states whose animation follows the speed
    std::array<std::vector<Clip>, StateCount> clips_;
    float shotFirst_ = 0, shotLength_ = 0, strikeFirst_ = 0, strikeLength_ = 0;
    Vec3 flat_{0, 1, 0};  // direction without its height
    float breath_ = 0;
    Vec3 shove_;
    bool blows_ = false, blowing_ = false, shotDone_ = false;
    bool shoots_ = false, canRespawn_ = false, flies_ = false, floats_ = false;
    int respawns_ = 0, maxRespawns_ = 5;  // how often it came back, and may
    void revive();                        // as activate(), but keeps count
    Vec3 start_, startDirection_, home_, wanderCentre_, hand_;
    std::vector<Sight> melee_, shoot_, see_;
    std::vector<Milestone> path_;
    float radius_ = 40, low_ = 0, high_ = 120;
    original::AnimationSet set_;
    std::optional<original::AnimationBinding> binding_;

    // While playing.
    State state_ = Stand;
    int life_ = 1, mover_ = -1, milestone_ = -1, onPath_ = -1, attacksDone_ = 0;
    bool active_ = false, asleep_ = false, waiting_ = false, joceDone_ = false, awake_ = false, looking_ = true, driven_ = false;
    Vec3 drive_;
    bool paused_ = false, respawn_ = true, alarm_ = false, forward_ = true, halted_ = false, hittable_ = true;
    bool struckNow_ = false, striking_ = false, shotHit_ = false, afterHitPending_ = false, grounded_ = false, blocked_ = false;
    float time_ = 0, lost_ = 0, pause_ = 0, currentSpeed_ = 0, fall_ = 0, sinceHit_ = 0;
    Vec3 position_, previous_, direction_{0, 1, 0}, previousDirection_{0, 1, 0}, wanted_{0, 1, 0}, goal_;
    std::vector<Ball> shots_;
    Shot shot_;
    std::vector<std::uint32_t> sounds_;
    const Clip* clip_ = nullptr;
    float clipTime_ = 0, clipBefore_ = 0, mix_ = 0;
    original::Pose from_;  // what it did before, to fade from
    float fade_ = 1;
    std::uint32_t seed_ = 1;
};
}  // namespace et
