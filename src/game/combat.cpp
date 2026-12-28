#include "game/combat.h"

namespace et {
Vec3 ballisticDirection(Vec3 from, Vec3 target, float speed, float g) {
    const Vec3 d = target - from;
    const float x = std::sqrt(d.x * d.x + d.y * d.y), z = d.z, v2 = speed * speed;
    const float disc = v2 * v2 - g * (g * x * x + 2 * z * v2);
    if (g <= 0 || x < 1e-3f || disc < 0) return normalize(d);
    const float tan = (v2 - std::sqrt(disc)) / (g * x);
    return normalize({d.x / x, d.y / x, tan});
}

float rayEnemy(const Enemy& e, Vec3 from, Vec3 dir, float maxDistance, float radius, bool* head) {
    if (e.skin) {
        const float more = std::max(0.0f, (e.def.hitboxScale - 1) * e.def.hitboxRadius);
        const MeshHit h = e.skin->cast(from - (e.feet - e.skinFeet), dir, maxDistance, radius + more);
        if (head) *head = false;
        return h.hit ? h.distance : -1;
    }
    const float r = e.radius() + radius;
    const float h = e.def.hitboxHeight * e.def.hitboxScale;
    const float lo = std::min(e.radius(), h * 0.5f), hi = std::max(h - e.radius(), h * 0.5f);
    // March to the capsule: distance to a capsule never overestimates the way to go.
    float t = 0;
    for (int i = 0; i < 128 && t <= maxDistance; ++i) {
        const Vec3 p = from + dir * t;
        const Vec3 axis = e.feet + Vec3{0, 0, std::clamp(p.z - e.feet.z, lo, hi)};
        const float d = length(p - axis) - r;
        if (d < 1e-3f) {
            if (head) *head = p.z - e.feet.z > h * 0.75f;
            return t;
        }
        t += d;
    }
    return -1;
}

void Slingshot::step(bool aiming, bool fireHeld, Vec3 muzzle, Vec3 target, std::vector<Enemy>& enemies,
                     const SlingshotSettings& s, const CollisionWorld& w, float dt) {
    cooldown_ = std::max(0.0f, cooldown_ - dt);
    if (plane()) aiming = fireHeld = false;  // he has both hands full
    if (aiming && fireHeld && cooldown_ <= 0) {
        charging_ = true;
        charge = std::min(1.0f, charge + dt / s.chargeTime);
    } else {
        if (charging_ && aiming) {
            const bool flown = kind == ShotKind::Steph;
            const float speed = flown ? lerp(3.0f, 4.98f, charge) : lerp(s.minSpeed, std::max(s.minSpeed, s.maxSpeed), charge);
            shots.push_back({muzzle, muzzle, (flown ? normalize({target.x - muzzle.x, target.y - muzzle.y, 0}) : ballisticDirection(muzzle, target, speed, s.gravity)) * speed,
                             s.damage * lerp(s.minChargeDamage, 1.0f, charge), 0, kind, s.bounces, thing});
            firedCharge = charge;
            cooldown_ = s.cooldown;
            ++fired;
        }
        charging_ = false;  // lowering the slingshot cancels the shot
        charge = 0;
    }

    for (Projectile& p : shots) {
        p.previous = p.position;
        p.age += dt;
        const bool flown = p.kind == ShotKind::Steph;
        const float fall = flown ? 0 : s.gravity;
        if (flown) p.velocity += wind * dt;
        const Vec3 move = p.velocity * dt - Vec3{0, 0, 0.5f * fall * dt * dt};
        const float dist = length(move);
        const Vec3 dir = normalize(move);
        p.velocity.z -= fall * dt;
        float limit = dist;
        const RayHit wall = w.cast(p.position, dir, dist, s.projectileRadius);
        if (wall.hit) limit = wall.distance;
        Enemy* victim = nullptr;
        bool head = false;
        for (Enemy& e : enemies) {
            bool h = false;
            const float t = e.alive() ? rayEnemy(e, p.position, dir, limit, s.projectileRadius, &h) : -1;
            if (t >= 0) { limit = t; victim = &e; head = h; }
        }
        p.position += dir * limit;
        if (victim) {
            victim->health -= p.damage * (head ? victim->def.headMultiplier : 1.0f);
            victim->flash = 0.15f;
        }
        if (!victim && wall.hit && p.bounces > 0 && length(wall.normal) > 0.5f) {
            --p.bounces;
            p.velocity = (p.velocity - wall.normal * (2 * dot(p.velocity, wall.normal))) * 0.8f;
            impacts.push_back({p.position, p.kind, wall.mover, -1, 0});
        } else if (victim || wall.hit) {
            impacts.push_back({p.position, p.kind, victim ? -1 : wall.mover, victim ? victim->id : -1, p.damage * (head ? victim->def.headMultiplier : 1.0f)});
            p.age = 1e9f;
        }
    }
    std::erase_if(shots, [](const Projectile& p) { return p.age > (p.kind == ShotKind::Fireball ? 10.0f : p.kind == ShotKind::Steph ? 30.0f : 4.0f); });  // as the original
    for (Enemy& e : enemies) e.flash = std::max(0.0f, e.flash - dt);
}

const Projectile* Slingshot::plane() const {
    for (const Projectile& p : shots)
        if (p.kind == ShotKind::Steph && p.age < 1e8f) return &p;
    return nullptr;
}
// The turns of "PCyp.Ctl.X >> Plane.X" and "Y": 0.03 and 0.02 radians in each of 30 frames a second.
void Slingshot::steer(float right, float up, float dt) {
    for (Projectile& p : shots) {
        if (p.kind != ShotKind::Steph) continue;
        const float speed = length(p.velocity);
        if (speed < 1e-3f) continue;
        const Vec3 d = p.velocity * (1 / speed);
        const float yaw = std::atan2(-d.x, d.y) - right * 0.9f * dt;
        const float pitch = std::clamp(std::asin(std::clamp(d.z, -1.0f, 1.0f)) + up * 0.6f * dt, -1.3f, 1.3f);
        p.velocity = Vec3{-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)} * speed;
    }
}
void Slingshot::dropPlane() { std::erase_if(shots, [](const Projectile& p) { return p.kind == ShotKind::Steph; }); }
Vec3 aimPoint(Vec3 eye, Vec3 forward, float skip, const std::vector<Enemy>& enemies, const CollisionWorld& w) {
    const Vec3 from = eye + forward * skip;  // start at the player, not behind them
    float best = w.cast(from, forward, 150.0f, 0.0f).distance;
    for (const Enemy& e : enemies) {
        const float t = e.alive() ? rayEnemy(e, from, forward, best, 0.0f) : -1;
        if (t >= 0) best = t + e.radius() * 0.5f;
    }
    return from + forward * best;
}

namespace {
bool sees(const CollisionWorld& w, Vec3 eye, Vec3 at) {
    const float d = length(at - eye);
    return d < 0.1f || w.cast(eye, (at - eye) * (1 / d), d, 0).distance > d - 1.2f;
}
}  // namespace

void LockOn::hold(const LockTarget& t) {
    active_ = true;
    key_ = t.key;
    at_ = t.at;
    velocity_ = {};
    hidden_ = 0;
}
void LockOn::toggle(Vec3 eye, Vec3 forward, const std::vector<LockTarget>& all, const CollisionWorld& w, float range) {
    if (active_) return release();
    const LockTarget* best = nullptr;
    float least = 1e9f;
    for (const LockTarget& t : all) {
        const float d = length(t.at - eye), c = d > 0 ? dot(t.at - eye, forward) / d : 1;
        if (d > range || c < 0.6f) continue;
        const float score = (1 - c) * 40 + d * 0.25f;  // the middle of the screen first, then the nearest
        if (score < least && sees(w, eye, t.at)) least = score, best = &t;
    }
    if (best) hold(*best);
}
void LockOn::next(int side, Vec3 eye, const std::vector<LockTarget>& all, const CollisionWorld& w, float range) {
    if (!active_) return;
    const float now = std::atan2(-(at_.x - eye.x), at_.y - eye.y);
    const LockTarget* best = nullptr;
    float least = kPi * 0.6f;
    for (const LockTarget& t : all) {
        if (t.key == key_ || length(t.at - eye) > range) continue;
        const float off = -std::remainder(std::atan2(-(t.at.x - eye.x), t.at.y - eye.y) - now, 2 * kPi) * float(side);
        if (off > 0 && off < least && sees(w, eye, t.at)) least = off, best = &t;
    }
    if (best) hold(*best);
}
void LockOn::step(Vec3 eye, const std::vector<LockTarget>& all, const CollisionWorld& w, float range, float dt) {
    if (!active_ || dt <= 0) return;
    for (const LockTarget& t : all) {
        if (t.key != key_) continue;
        const Vec3 v = (t.at - at_) * (1 / dt);
        velocity_ = length(v) < 40 ? velocity_ + (v - velocity_) * expBlend(8, dt) : Vec3{};
        at_ = t.at;
        hidden_ = sees(w, eye, at_) ? 0 : hidden_ + dt;
        if (hidden_ > 1.5f || length(at_ - eye) > range * 1.3f) release();
        return;
    }
    release();
}
Vec3 LockOn::ahead(Vec3 from, float speed) const {
    return at_ + velocity_ * std::min(length(at_ - from) / std::max(speed, 1.0f), 1.0f);
}
}  // namespace et
