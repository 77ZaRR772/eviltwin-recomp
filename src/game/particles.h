#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/math.h"
#include "original/scene.h"

namespace et {
class CollisionWorld;

struct Sprite {  // faces the camera, unless `facing` says otherwise; metres
    const original::SceneEmitter* emitter;
    Vec3 position;
    float width, height, angle, intensity;
    Vec3 turn;  // of a sprite that does not face the camera: about its x and y axis (rad)
};

// The particle generators of a level ("CGE\xCE"): fire, smoke, rain, sparks.
// Orig: EvilTwin.exe 0x0043D4E0 (step), 0x0043D2B0 (birth), 0x0043D170 (one burst),
// 0x0043D260 (on), 0x0043D460 (off), 0x004031A0 (start of a level)
class Particles {
public:
    Particles() = default;
    explicit Particles(const original::Scene& scene);
    int find(std::uint32_t id) const;  // of the generator in the file, or -1
    // One more of the same kind, to be put anywhere. Returns its number.
    int copy(int generator);
    void startAmbient();  // all that burn from the start
    void on(int generator);
    void burst(int generator);
    void off(int generator);  // what already flies may finish
    void suspend(int generator, bool pause);
    void place(int generator, Vec3 at);  // cm
    // For those that can aim: at the hero from now on, or no longer.
    void aim(int generator, bool on) { generators_[std::size_t(generator)].aimed = on; }
    void lead(int generator, bool on) { generators_[std::size_t(generator)].leads = on; }
    // Another speed than that of the file, cm/s.
    void setVelocity(int generator, Vec3 v) { generators_[std::size_t(generator)].velocity = v; }
    void clear();
    // Where the nodes of the scene stand in the level (cm), for the generators of the hero.
    void setBase(const Mat4& place) { base_ = place; }

    struct Generator {
        const original::SceneEmitter* emitter;
        bool on = false, ending = false, paused = false;
        bool placed = false;
        Vec3 position;          // cm
        Vec3 velocity;          // cm/s, at first that of the emitter
        bool aimed = false, leads = false;
        bool struck = false;    // did one of its particles hit something in the last step?
        Vec3 struckAt;
        bool struckHero = false;
        std::optional<Vec3> mark;  // where a particle would come down now, just off the surface
        std::vector<int> struckNodes;
        struct Particle {
            Vec3 position, previous, velocity, acceleration, pivot;
            float age, size;
            Vec3 angle, spin;
            int bounces;
            std::uint32_t number;
        };
        std::vector<Particle> particles;
        float owed = 0, pulse = 0;
        bool pulseOn = false;
        int left = 0;  // of a burst
    };
    const Generator& operator[](int i) const { return generators_[std::size_t(i)]; }
    std::size_t size() const { return generators_.size(); }
    // Is it blowing right now, not merely finishing or between two puffs?
    bool blowing(int generator) const;

    // `hero`: his feet in cm, or null. `world` is in metres and may be null.
    void step(const original::Scene& scene, const CollisionWorld* world, const Vec3* hero, float dt);
    // Between the last two steps; those further than `reach` metres from `eye` are left out.
    void sprites(float alpha, Vec3 eye, float reach, std::vector<Sprite>& out) const;

private:
    void birth(const original::Scene& scene, Generator& g);
    bool strike(const CollisionWorld* world, const Vec3* hero, Generator& g, Generator::Particle& p);  // true: it is gone
    float random();  // 0..1
    std::vector<Generator> generators_;
    Vec3 aimedSpeed(const Generator& g) const;
    std::optional<Vec3> comesDown(const original::Scene& scene, const CollisionWorld* world, const Generator& g) const;
    std::optional<Vec3> hero_;  // his feet in the last step, cm
    Vec3 heroSpeed_;            // cm/s
    std::uint32_t seed_ = 1, born_ = 0;
    std::optional<Mat4> base_;
    Mat4 frameOf(const original::Scene& scene, int node) const {
        const Mat4& m = scene.nodes[std::size_t(node)].world;
        return base_ ? m * *base_ : m;
    }
};
}  // namespace et
