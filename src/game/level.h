#pragma once
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "assets/vfs.h"
#include "game/collision.h"
#include "game/logic.h"
#include "game/traps.h"
#include "game/shadows.h"
#include "original/animation.h"
#include "original/scene.h"

namespace et {
// Original files use centimetres; the engine works in metres.
inline constexpr float kMetresPerUnit = 0.01f;

struct Model {
    original::Scene scene;
    std::vector<original::AnimationSet> animations;
    std::optional<original::Scene> sky;
    // "GUI": what hangs in front of the screen camera, such as the credits of the opening film.
    std::unique_ptr<original::Scene> screen;
};
// Loads the named scene, or with an empty name the first one that has meshes and is not the sky.
Model loadModel(const Vfs& vfs, std::string_view path, std::string_view sceneName, original::LogicData* logic = nullptr,
                original::SoundBank* sounds = nullptr);

struct SpawnPoint {
    std::string name;
    Vec3 position;
    float yaw = 0;
};
// A scene of the story, or the end of the game: he only plays his part in it.
inline bool isStory(std::string_view path) { return path.starts_with("cines/") || path == "main/gameover.scn"; }

class Level {
public:
    original::Scene scene;
    std::optional<original::Scene> sky;  // "Ciel": drawn first, from the same camera
    std::unique_ptr<original::Scene> screen;  // "GUI" of a level with generators on it, or null
    CollisionWorld collision;
    CollisionWorld cameraCollision;  // what is visible, so the camera never sees the outside of a wall
    std::vector<SpawnPoint> spawns;
    float killZ = -30;  // below this the player is lost

    // Loads a .Scn; throws std::runtime_error with a readable message. The scenario
    // and the values kept from earlier visits may be null.
    static Level load(const Vfs& vfs, std::string_view path, const original::Scenario* scenario = nullptr,
                      const Persistent* saved = nullptr, const HeroModel& hero = {},
                      bool openEdges = false);  // without needlessWalls()
    // The exact shape of whoever is within `reach` metres of `near`, as last posed, for shots.
    void fitEnemies(Vec3 near, float reach);
    original::SoundBank sounds;  // to be taken by whoever plays them
    Logic logic;
    Traps traps;  // of the special shots
    Shadows shadows;
    // Runs the logic and moves what it moves. In `in` the caller sets what the hero
    // does; the parts about the level (what he stands on or touches) are filled in here.
    void step(LogicInput in, Vec3 feet, int platform, const std::vector<Slingshot::Impact>& impacts, float dt,
              float pointDamage = 10);  // how much damage of a shot takes one point of life
    // Puts the scene in the state to draw: `alpha` between the last two steps.
    void animate(float alpha, float frameTime);
    float time() const { return time_; }
    bool animated() const { return !actors_.empty() || logic.moving(); }
    struct Pickup {
        original::SceneBonus bonus;
        Vec3 position;
        bool taken = false;
        float wait = 0;  // seconds until it is back
        bool hidden = false;  // until a rule shows it
    };
    std::vector<Pickup> pickups;
    struct Wound { int character; Vec3 at; bool dead; };
    std::vector<Wound> wounds;   // who lost life; the reader clears it
    float knockback = 0;         // m/s for who is hit by a shot
    std::vector<Enemy> enemies;  // where the characters can be hit; `id` is their place in Logic::characters
    // Takes the first one that touches a player with these feet, or null. Bonuses
    // that come back do so in step().
    Pickup* collect(Vec3 feet);
    void restart();  // after he died
    Vec3 place(int node) const;  // metres
    struct Extent { Vec3 middle; float radius; };
    Extent extent(int node) const;  // of what is drawn or bumped into at or below it
    SpawnPoint at(int node) const;  // on the floor there, facing against the direction of the node
    // Where an entry of Default.sce puts him.
    SpawnPoint enterAt(const original::Scenario::Entry& e) const;
    // Lets a point down to the floor below it, or to the nearest floor around it.
    Vec3 toFloor(Vec3 p) const;

private:
    struct Actor {  // a character or object that repeats one animation
        original::AnimationSet set;
        original::AnimationBinding binding;
        int clip;
        float time = 0;
    };
    struct Part {  // the shape behind a mover
        CollisionWorld Level::* world;
        int mover;
        std::vector<Vec3> vertices;  // at the start, in metres
        std::vector<std::array<std::uint32_t, 3>> triangles;
        Mat4 rest, turned;           // transform at the start and of the current mesh
        std::uint8_t surface = 0;
    };
    void placeMovers(bool moved);
    struct Skin { std::shared_ptr<const TriangleMesh> mesh; Vec3 feet; };
    std::map<int, Skin> skins_;                // by place in Logic::characters
    std::map<int, std::vector<int>> bodies_;   // the meshes they consist of
    std::vector<Actor> actors_;
    std::vector<Part> parts_;
    float time_ = 0;
};
}  // namespace et
