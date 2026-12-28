#include "game/particles.h"

#include <algorithm>
#include <cmath>

#include "game/collision.h"

namespace et {
namespace {
using original::SceneEmitter;
constexpr float kMetres = 0.01f;
constexpr float kFrames = 30;  // some forces of the original work per frame of its 30 Hz
constexpr float kHeroRadius = 28, kHeroHeight = 110;

Vec3 turnAxis(Vec3 v, int axis, float a) {
    const int i = (axis + 1) % 3, j = (axis + 2) % 3;
    const float c = std::cos(a), s = std::sin(a), x = v[i], y = v[j];
    v[i] = x * c - y * s;
    v[j] = x * s + y * c;
    return v;
}
// Orig: EvilTwin.exe 0x00439160 (places), 0x0043A6B0 (speeds)
Vec3 spread(const SceneEmitter::Spread& s, const auto& random) {
    using Shape = SceneEmitter::Spread::Shape;
    if (s.shape == Shape::Box) return {s.box.x * (2 * random() - 1), s.box.y * (2 * random() - 1), s.box.z * (2 * random() - 1)};
    const float b = (2 * random() - 1) * kPi;
    float a = 0;
    if (s.shape == Shape::Ball) a = (2 * random() - 1) * kPi;
    if (s.shape == Shape::Dome) a = random();
    const float size = lerp(s.least, s.most, random());
    if (s.shape == Shape::Ring) return Vec3{std::cos(b), std::sin(b), 0} * size;
    return Vec3{-std::sin(b) * std::cos(a), std::cos(b) * std::cos(a), std::sin(a)} * size;
}
}  // namespace

Particles::Particles(const original::Scene& scene) {
    generators_.reserve(scene.emitters.size());
    for (const SceneEmitter& e : scene.emitters) {
        Generator g{};
        g.emitter = &e;
        g.velocity = e.velocity;
        g.aimed = e.aims && e.seeks;
        g.leads = e.leads;
        g.paused = e.manual;
        generators_.push_back(std::move(g));
    }
}
int Particles::find(std::uint32_t id) const {
    for (std::size_t i = 0; id && i < generators_.size(); ++i)
        if (generators_[i].emitter->id == id) return int(i);
    return -1;
}
int Particles::copy(int generator) {
    Generator g{};
    g.emitter = generators_[std::size_t(generator)].emitter;
    g.velocity = generators_[std::size_t(generator)].velocity;
    g.aimed = generators_[std::size_t(generator)].aimed;
    g.leads = generators_[std::size_t(generator)].leads;
    g.paused = g.emitter->manual;
    g.placed = true;
    generators_.push_back(std::move(g));
    return int(generators_.size()) - 1;
}
void Particles::startAmbient() {
    for (std::size_t i = 0; i < generators_.size(); ++i)
        // Copies that the original's editor had saved have a name in brackets.
        if (generators_[i].emitter->ambient && !generators_[i].placed && !generators_[i].emitter->name.starts_with("<")) on(int(i));
}
void Particles::on(int i) {
    Generator& g = generators_[std::size_t(i)];
    g.on = true;
    g.ending = false;
    g.pulse = 0;
}
void Particles::burst(int i) {
    Generator& g = generators_[std::size_t(i)];
    g.on = true;
    g.ending = false;
    g.left = g.emitter->burst;
}
void Particles::off(int i) {
    Generator& g = generators_[std::size_t(i)];
    if (g.emitter->finishes && !g.particles.empty()) { g.ending = true; return; }
    g.on = g.ending = g.pulseOn = false;
    g.left = 0;
    g.particles.clear();
}
void Particles::suspend(int i, bool pause) { generators_[std::size_t(i)].paused = pause; }
void Particles::place(int i, Vec3 at) {
    generators_[std::size_t(i)].placed = true;
    generators_[std::size_t(i)].position = at;
}
void Particles::clear() {
    for (Generator& g : generators_) {
        g.on = g.ending = g.pulseOn = false;
        g.left = 0;
        g.owed = 0;
        g.particles.clear();
    }
}
bool Particles::blowing(int i) const {
    const Generator& g = generators_[std::size_t(i)];
    return g.on && !g.ending && !g.paused && (!g.emitter->pulsing || g.pulseOn);
}
float Particles::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) / float(1 << 24);
}

// Orig: EvilTwin.exe 0x00439FD0
Vec3 Particles::aimedSpeed(const Generator& g) const {
    const SceneEmitter& e = *g.emitter;
    if (!g.aimed || !hero_) return g.velocity;
    const float speed = length(g.velocity);
    Vec3 to = *hero_ + e.aimOffset;
    if (g.leads && speed > 0) to += heroSpeed_ * (length(*hero_ - g.position) / speed);
    to -= g.position;
    if (!e.lobs) return normalize(to) * speed;
    // The speed over the ground stays as it is; upwards what it takes to come down on him.
    const float ground = std::hypot(g.velocity.x, g.velocity.y), far = std::hypot(to.x, to.y);
    if (ground <= 0 || far <= 0) return g.velocity;
    return Vec3{to.x / far * ground, to.y / far * ground, to.z / far * ground - 0.5f * e.acceleration.z * far / ground};
}
// Orig: EvilTwin.exe 0x0043C970
std::optional<Vec3> Particles::comesDown(const original::Scene& scene, const CollisionWorld* world, const Generator& g) const {
    const SceneEmitter& e = *g.emitter;
    if (!world) return std::nullopt;
    Vec3 v = e.aims ? aimedSpeed(g) : g.velocity, at = g.position;
    if (!e.aims && e.speedTurns && e.node >= 0) v = transformVector(v, frameOf(scene, e.node));
    constexpr float kStep = 0.1f, kOff = 20;
    for (float t = 0; t < e.lifetime; t += kStep) {
        const Vec3 way = (v + e.acceleration * (kStep / 2)) * kStep;
        v += e.acceleration * kStep;
        const float far = length(way);
        if (far <= 0) break;
        if (hero_)  // he stands in the way
            for (int i = 0; i <= 8; ++i) {
                const Vec3 p = at + way * (float(i) / 8);
                Vec3 near = p - *hero_;
                near.z -= std::clamp(near.z, 0.0f, kHeroHeight);
                if (length(near) < kHeroRadius) return p;
            }
        const MeshHit h = world->castMesh(at * kMetres, way * (1 / far), far * kMetres, 0);
        if (h.hit) return at + way * (h.distance / (far * kMetres)) + h.normal * kOff;
        at += way;
    }
    return std::nullopt;
}
void Particles::birth(const original::Scene& scene, Generator& g) {
    const SceneEmitter& e = *g.emitter;
    const auto rnd = [&] { return random(); };
    const Mat4 frame = e.node >= 0 ? frameOf(scene, e.node) : Mat4::identity();
    Generator::Particle p{};
    p.position = g.position;
    if (e.placeSpread) {
        Vec3 off = spread(*e.placeSpread, rnd);
        if (e.placeTurns && e.placeSpread->shape == SceneEmitter::Spread::Shape::Box) off = transformVector(off, frame);
        p.position += off;
    }
    const Vec3 velocity = e.aims ? aimedSpeed(g) : e.speedTurns ? transformVector(g.velocity, frame) : g.velocity;
    p.velocity = velocity;
    if (e.speedSpread) {
        const bool plain = e.speedSpread->shape == SceneEmitter::Spread::Shape::Ring || e.speedSpread->shape == SceneEmitter::Spread::Shape::Ball;
        p.velocity = (plain && !e.aims ? g.velocity : velocity) + spread(*e.speedSpread, rnd);
    }
    p.acceleration = e.acceleration;
    for (int a = 0; a < 3; ++a) p.acceleration[a] += e.accelerationSpread[a] * (2 * random() - 1);
    p.pivot = e.pivot;
    if (e.pivotShifts) p.position += e.pivot;
    p.size = e.randomSize ? lerp(e.sizes[0].x, e.sizes[0].y, random()) : 1;
    for (int a = 0; a < 3; ++a) {
        if (!e.spins[std::size_t(a)]) continue;
        p.spin[a] = e.spin3[a];
        if (!e.randomSpin) continue;
        p.spin[a] += e.spinSpread3[a] * (random() - 0.5f);
        p.angle[a] = random() * 2 * kPi;
    }
    p.previous = p.position;
    p.number = born_++;
    g.particles.push_back(p);
}
// Orig: EvilTwin.exe 0x0043CF00, 0x00435110, 0x00435160
bool Particles::strike(const CollisionWorld* world, const Vec3* hero, Generator& g, Generator::Particle& p) {
    const SceneEmitter& e = *g.emitter;
    const Vec3 way = p.position - p.previous;
    const float far = length(way);
    if (far <= 0) return false;
    Vec3 normal;
    bool hit = false;
    if (world) {
        int mover = -1;
        const MeshHit h = world->castMesh(p.previous * kMetres, way * (1 / far), far * kMetres, e.radius * kMetres, &mover, true);
        if (h.hit) {
            hit = true;
            normal = h.normal;
            p.position = p.previous + way * (h.distance / (far * kMetres));
            if (mover >= 0) g.struckNodes.push_back(world->movers[std::size_t(mover)].node);
        }
    }
    if (hero) {
        Vec3 near = p.position - *hero;
        near.z -= std::clamp(near.z, 0.0f, kHeroHeight);
        if (length(near) < kHeroRadius + e.radius) {
            hit = g.struckHero = true;
            normal = normalize(near);
        }
    }
    if (!hit) return false;
    g.struck = true;
    g.struckAt = p.position;
    if (e.passes) return false;
    ++p.bounces;
    if (e.endsOnImpact || (e.bounces > 0 && p.bounces >= e.bounces)) return true;
    p.velocity -= normal * (2 * e.damping * dot(p.velocity, normal));
    return false;
}
void Particles::step(const original::Scene& scene, const CollisionWorld* world, const Vec3* hero, float dt) {
    // Somewhere else all at once is no speed.
    heroSpeed_ = hero && hero_ && dt > 0 && length(*hero - *hero_) < 100 ? (*hero - *hero_) * (1 / dt) : Vec3{};
    hero_ = hero ? std::optional(*hero) : std::nullopt;
    for (Generator& g : generators_) {
        g.struck = g.struckHero = false;
        g.struckNodes.clear();
        g.mark.reset();
        if (!g.on) continue;
        const SceneEmitter& e = *g.emitter;
        if (!g.placed && e.node >= 0) {
            const Mat4 m = frameOf(scene, e.node);
            g.position = {m.m[3][0], m.m[3][1], m.m[3][2]};
        }
        if (e.mark >= 0) g.mark = comesDown(scene, world, g);
        for (Generator::Particle& p : g.particles) {
            p.previous = p.position;
            p.age += dt;
            if (p.age > e.lifetime || (e.freezeAge > 0 && p.age >= e.freezeAge)) continue;
            Vec3 more = p.acceleration * dt;
            if (const float v = length(p.velocity); v > 0) more -= p.velocity * std::min(e.friction * kFrames * dt / v, 1.0f);
            if (e.attracts) {
                const Vec3 to = e.attractor - p.position;
                more += to * (e.attraction * kFrames * dt / std::max(dot(to, to), 1.0f));
            }
            p.position += (p.velocity + more * 0.5f) * dt;
            p.velocity += more;
            for (int a = 0; a < 3; ++a) {
                p.angle[a] += p.spin[a] * dt;
                if (!e.orbits[std::size_t(a)]) continue;
                const Vec3 before = p.pivot;
                p.pivot = turnAxis(p.pivot, a, e.orbit[a] * dt);
                p.position += e.pivotShifts ? p.pivot - before : p.pivot * (kFrames * dt);
            }
            if (e.collides && p.number % std::uint32_t(e.collideEvery) == 0 && strike(world, hero, g, p)) p.age = e.lifetime + 1;
        }
        std::erase_if(g.particles, [&](const Generator::Particle& p) { return p.age > e.lifetime; });

        if (e.pulsing) {
            g.pulse += dt;
            if (g.pulse > (g.pulseOn ? e.pulseOn : e.pulseOff)) { g.pulseOn = !g.pulseOn; g.pulse = 0; }
        }
        if (!e.once && !g.ending && !g.paused && (!e.pulsing || g.pulseOn)) {
            g.owed += e.rate * dt;
            const float whole = std::floor(g.owed);
            g.owed -= whole;
            g.left = int(whole);
        }
        if (!g.ending)
            for (; g.left > 0 && int(g.particles.size()) < e.maxParticles; --g.left) birth(scene, g);
        if (g.particles.empty() && (g.ending || (e.once && g.left <= 0))) {
            g.on = g.ending = g.pulseOn = false;
            g.left = 0;
        }
    }
}
void Particles::sprites(float alpha, Vec3 eye, float reach, std::vector<Sprite>& out) const {
    for (const Generator& g : generators_) {
        if (!g.on || g.particles.empty()) continue;
        const SceneEmitter& e = *g.emitter;
        for (const Generator::Particle& p : g.particles) {
            const Vec3 at = lerp(p.previous, p.position, alpha) * kMetres;
            if (length(at - eye) > reach) continue;
            const float t = p.age / e.lifetime;
            const Vec3 size = (e.randomSize ? Vec3{p.size, p.size, 1} : e.sizeAt(t)) * kMetres;
            out.push_back({&e, at, size.x, size.y, p.angle.z, e.alphaAt(t), {p.angle.x, p.angle.y, 0}});
        }
    }
}
}  // namespace et
