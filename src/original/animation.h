#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "original/scene.h"

namespace et::original {
struct Quat { float x = 0, y = 0, z = 0, w = 1; };
Quat slerp(Quat a, Quat b, float t);
// Orig: fnx_core.dll 0x10011E20 FNX_MATRIX::Set_Rotation
Mat4 rotationMatrix(Quat q);

struct NodePose {
    Vec3 position, scale{1, 1, 1};
    Quat rotation;
};
using Pose = std::vector<NodePose>;  // one entry per AnimationSet target
void blend(Pose& into, const Pose& other, float weight);  // weight 1 = other

// A named part of an animation ("CANÉ" chunk), e.g. "ZzGrdRun".
struct Clip {
    std::string name;
    std::uint32_t id = 0;
    int animation = 0;  // -1: a group that plays `parts`
    bool loop = false;
    float start = 0, length = 0, fps = 30;  // in frames
    float duration() const { return fps > 0 ? length / fps : 0; }
    // For the game logic. Orig: EvilTwin.exe 0x00425F40 (step)
    struct Segment { float start = 0, length = 0, fps = 30; bool loop = false, stop = true, reset = true; };
    std::vector<Segment> segments;     // the first repeats start, length and fps
    std::vector<std::uint32_t> parts;  // ids of clips, of other sets
    bool backwards = false;
};

template <class T> struct Track {
    struct Key { float time; T value, in, out; };
    std::vector<Key> keys;  // a single key is a constant
    bool spline = false;
};

// Animations of one skeleton or object. File: "MANI" in a "CMNÉ" list.
struct AnimationSet {
    struct Tracks { std::vector<Track<Vec3>> position, scale; std::vector<Track<Quat>> rotation; };
    std::vector<std::uint32_t> targets;  // node ids
    std::vector<Tracks> animations;
    std::vector<Clip> clips;
    std::vector<Clip> groups;  // clips with animation -1
    // Mixes two clips by a value of 0 to 100, for instance standing and walking by
    // speed ("CBG\xD0").
    struct Blend { std::uint32_t id; std::array<std::uint32_t, 2> clips; };
    std::vector<Blend> blends;

    int findClip(std::string_view name) const;
    int idle() const;  // the clip of someone who just stands there, or -1
    void sample(int animation, float frame, Pose& out) const;
    // `seconds` since the clip started; loops or holds the last frame.
    void sampleClip(const Clip& c, float seconds, Pose& out) const;
};
std::vector<AnimationSet> parseAnimations(const Chunk& root);

// Connects a set to the nodes of a scene.
class AnimationBinding {
public:
    AnimationBinding(const AnimationSet& set, const Scene& scene);
    bool empty() const { return count_ == 0; }
    const std::vector<int>& nodes() const { return nodes_; }
    void apply(const Pose& pose, Scene& scene) const;  // call scene.updateWorld() afterwards

private:
    std::vector<int> nodes_;  // per target, -1 = not in this scene
    int count_ = 0;
};
}  // namespace et::original
