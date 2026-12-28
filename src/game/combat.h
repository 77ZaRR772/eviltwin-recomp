#pragma once
#include <memory>
#include <vector>

#include "core/settings.h"
#include "game/collision.h"

namespace et {
struct Enemy {
    EnemyDef def;
    Vec3 feet;
    float health = 0, flash = 0;
    int id = -1;  // who it is, for the caller
    std::shared_ptr<const TriangleMesh> skin;  // what is drawn of it, if known: a shot has to touch that
    Vec3 skinFeet;                             // where it stood then
    bool alive() const { return health > 0; }
    float radius() const { return def.hitboxRadius * def.hitboxScale; }
};
enum class ShotKind { Plain, Vince, Joce, Steph, Dave, Fireball };
struct Projectile {
    Vec3 position, previous, velocity;
    float damage = 0, age = 0;
    ShotKind kind = ShotKind::Plain;
    int bounces = 0;
    int thing = -1;  // what he held when it left
};

// Launch direction that makes a projectile under gravity pass through `target`
// (low arc). Falls back to a straight shot when the target is out of range.
Vec3 ballisticDirection(Vec3 from, Vec3 target, float speed, float gravity);

// Distance along a ray to an enemy's (vertical capsule) hitbox, or -1.
float rayEnemy(const Enemy& e, Vec3 from, Vec3 dir, float maxDistance, float radius, bool* head = nullptr);

class Slingshot {
public:
    std::vector<Projectile> shots;
    struct Impact { Vec3 position; ShotKind kind; int mover = -1; int enemy = -1; float damage = 0; };
    std::vector<Impact> impacts;  // where shots ended; the reader clears it
    float charge = 0;  // 0..1
    int fired = 0;     // counts shots
    float firedCharge = 0;  // of the last one
    ShotKind kind = ShotKind::Plain;  // of the next one
    int thing = -1;                   // and what he holds

    // A shot of Steph's is a paper plane that is flown, seen from behind, until it strikes something.
    // Orig: EvilTwin.exe 0x004AB250 (off it goes), 0x004AB590 (flies), 0x004AB390 (over)
    const Projectile* plane() const;
    void steer(float right, float up, float dt);  // the stick, -1..1
    void dropPlane();                             // he was hit
    Vec3 wind;  // metres/s2, on the plane only

    // Hold to charge, release to fire at whatever the reticle is on.
    void step(bool aiming, bool fireHeld, Vec3 muzzle, Vec3 target, std::vector<Enemy>& enemies,
              const SlingshotSettings& s, const CollisionWorld& w, float dt);

private:
    float cooldown_ = 0;
    bool charging_ = false;
};
// Holds on to one enemy, so that the camera and the shots follow it.
struct LockTarget { int key = 0; Vec3 at; };
class LockOn {
public:
    bool active() const { return active_; }
    int key() const { return key_; }
    Vec3 at() const { return at_; }
    // Where to shoot for something that flies this fast to arrive together with him.
    Vec3 ahead(Vec3 from, float speed) const;
    void toggle(Vec3 eye, Vec3 forward, const std::vector<LockTarget>& all, const CollisionWorld& w, float range);
    // To the nearest one on that side: -1 left, 1 right.
    void next(int side, Vec3 eye, const std::vector<LockTarget>& all, const CollisionWorld& w, float range);
    // Lets go of what is gone, too far or long out of sight.
    void step(Vec3 eye, const std::vector<LockTarget>& all, const CollisionWorld& w, float range, float dt);
    void release() { active_ = false; }

private:
    void hold(const LockTarget& t);
    bool active_ = false;
    int key_ = 0;
    Vec3 at_, velocity_;
    float hidden_ = 0;
};
// What the centre of the screen points at: nearest wall or enemy.
Vec3 aimPoint(Vec3 eye, Vec3 forward, float skip, const std::vector<Enemy>& enemies, const CollisionWorld& w);
}  // namespace et
