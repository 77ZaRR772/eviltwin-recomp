#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "game/bolts.h"
#include "game/character.h"
#include "game/particles.h"
#include "original/animation.h"
#include "original/logic.h"
#include "original/scene.h"

namespace et {
// The eight great enemies, each an object type of its own in the original. What they
// do is written out here per boss; numbers, animations and places come from the level
// file. Properties, actions and events are those the rules of the level use; see
// "Eindbazen" in docs/ENTITIES.md. Positions in cm.
class Boss {
public:
    // What a boss sees and can touch during one call.
    struct World {
        original::Scene& scene;
        const CollisionWorld* collision;
        Particles& particles;
        Bolts& bolts;
        Vec3 hero;  // his feet
        bool alive = true;
        std::function<int(std::uint32_t)> life;       // of the character with this file id
        std::function<void(int, bool)> show;          // a node, both to see and to bump into
        std::function<void(int, bool)> solid;         // only to bump into; true: as in the file
        std::function<void(int)> restore;             // as in the file
        std::function<void(int, float)> fade;         // its opacity
        float shake = 0;                              // out: cm that the camera is thrown up
        std::optional<Vec3> placeHero;                // out: put him there
        int standingOn = -1;                          // node, or -1
        std::vector<int> struck;                      // nodes that his shots hit in this step
        float dt = 0;
    };
    // Null if the object is no boss or lacks what it needs. The animations are copied from `sets`.
    static std::unique_ptr<Boss> create(const original::LogicData& data, int object, const std::vector<original::AnimationSet>& sets,
                                        const original::Scene& scene, const Particles& particles, const Bolts& bolts);
    virtual ~Boss() = default;

    void activate(World& w);
    void deactivate(World& w);
    void reset(World& w);                   // as at the start of the level, not active
    virtual void heroRestarted(World&) {}   // he died and starts again
    virtual void filmed(const Vec3*, const Vec3*) {}  // a film left it there, looking that way; either can be null
    void act(int action, std::uint32_t value, World& w);
    std::uint32_t property(int index) const;  // raw 32 bits
    void setProperty(int index, std::uint32_t value, World& w);
    void step(World& w);
    // Puts its nodes in place, `alpha` between the last two steps; then updateWorld().
    void pose(original::Scene& scene, float alpha) const;
    bool happens(int event) const { return event >= 0 && event < 32 && events_ >> event & 1; }  // in the last step, to the hero

    // Which properties the rules hear about when it becomes active; one bit each.
    virtual std::uint32_t announces() const { return ~0u; }
    // Does this action of the rules hurt it, or bring that nearer, as things stand?
    virtual bool vulnerable(int) const { return false; }
    virtual int target() const { return -1; }  // a node to strike that no rule mentions
    // Was it reset since the last call? That goes unnoticed by the rules.
    bool takeReset() { return std::exchange(wasReset_, false); }

    int object() const { return object_; }
    int state() const { return state_; }
    bool active() const { return active_; }
    bool shown() const { return shown_; }
    int root() const { return bodies_.empty() ? own_.empty() ? -1 : own_.front() : bodies_.front().root; }
    std::vector<int> moves() const;  // the nodes it moves
    bool owns(const original::Scene& scene, int node) const;  // is it part of this boss?
    std::vector<std::uint32_t> sounds;  // that began in the last step, by id

    // One animated skeleton and the clip it plays.
    struct Puppet {
        original::AnimationSet set;
        original::AnimationBinding binding;
        std::vector<std::size_t> segment;  // per clip: which part it plays next
        int clip = -1;
        float at = 0, before = 0;          // frames
        bool ended = false, playing = false;
        original::Pose from;               // what it did before, to fade from
        float fade = 1;
        std::vector<original::CharacterSounds::Cue> cues;
        std::vector<int> others;  // nodes of the set that it leaves alone
        int part = 0;             // of the clip, that plays now

        int find(std::uint32_t id) const;
        void play(int clip, bool blend = true);
        void playOver(const Puppet& base, int clip);  // for some of the nodes that `base` moves
        void hold(int clip, bool atEnd);
        void step(float dt, std::vector<std::uint32_t>& sounds);
        void pose(original::Scene& scene, float alpha) const;
        bool done() const { return fade >= 1 && ended; }  // came to its end in this step
        // Only the nodes with this in their name, or without one only those the clip really moves.
        void restrictTo(const original::Scene& scene, std::string_view name, int clip = -1);
        const original::Clip::Segment& now() const { return set.clips[std::size_t(clip)].segments[std::size_t(part)]; }
        float progress() const;                           // 0..1 of the part it plays
    };
    // What moves as a whole.
    struct Body {
        int root = -1;
        Vec3 position, previous, direction{0, 1, 0}, before{0, 1, 0}, start, startDirection;
        float handRadius = 0;
        struct Hand { int node = -1; Vec3 offset; bool on = false; } hands[2];
        void put(Vec3 p, Vec3 d) { position = previous = p; direction = before = d; }
        void pose(original::Scene& scene, float alpha) const;
    };

    explicit Boss(int object) : object_(object) {}

protected:
    virtual void onReset(World& w) = 0;
    virtual void onActivate(World&) {}
    virtual void onDeactivate(World&) {}
    virtual void onAct(int action, std::uint32_t value, World& w) = 0;
    virtual std::uint32_t get(int index) const = 0;
    virtual void onSet(int, std::uint32_t, World&) {}
    virtual void onStep(World& w) = 0;
    virtual void onPose(original::Scene&, float) const {}

    // Steps towards him: how far the direction points at him, and on which side he is.
    static float facing(const Body& b, Vec3 target);  // cosine over the ground plan, the height counting in the distance
    static float side(const Body& b, Vec3 target);    // above 0: to its right
    static void turnTo(Body& b, Vec3 target, float base, float more, float dt);
    bool handsTouch(const Body& b, const World& w, int hand) const;
    static void blow(World& w, const std::vector<int>& generators);   // on, or once more for those that burst
    static void quiet(World& w, const std::vector<int>& generators);
    static bool hit(const World& w, const std::vector<int>& generators);  // did they touch the hero?
    // Where a node is by the pose as it stands, before updateWorld().
    static Mat4 worldOf(const original::Scene& scene, int node);
    static void put(original::Scene& scene, int node, const Mat4& world);
    void happen(int event) { events_ |= 1u << event; }
    void show(World& w, bool on);
    float random();  // 0..1

    std::vector<Puppet> puppets_;
    std::vector<Body> bodies_;
    std::vector<int> own_;      // other nodes that are part of it, with all below
    std::vector<int> touched_;  // nodes of the level that it must know apart when they are hit
    int object_ = -1, state_ = -1;
    bool active_ = false, shown_ = true, wasReset_ = false;

private:
    std::uint32_t events_ = 0, seed_ = 4711;
};

// Helpers to read the data of a boss.
struct BossParts {
    const original::LogicData& data;
    const original::LogicObject& object;
    const std::vector<original::AnimationSet>& sets;
    const original::Scene& scene;
    const Particles& particles;
    const Bolts& bolts;

    std::vector<std::uint32_t> ids(std::uint32_t tag) const;  // of its references, in file order
    const original::LogicObject* part(std::uint32_t tag, std::uint32_t id) const;
    bool body(std::size_t index, Boss::Body& b) const;                // by its number among the movers
    std::optional<Boss::Puppet> puppet(std::uint32_t clip) const;     // with the set that has this clip
    std::vector<int> generators(const std::vector<std::uint32_t>& ids) const;  // those that exist
};
}  // namespace et
