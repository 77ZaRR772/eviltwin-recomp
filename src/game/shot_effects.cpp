#include "game/shot_effects.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "game/level.h"

namespace et {
namespace {
// The original cycles through 15 trail generators ("agg2" of PCyp.Tir.Trail) whose
// sparks live 0.4 s. Assumption: one burst per frame of its 30 Hz era.
constexpr float kTrailInterval = 1 / 30.0f;
}  // namespace

ShotEffects::ShotEffects(const original::Scene& hero) : scene_(&hero) {
    constexpr const char* names[6][3] = {{"PCyp.Tir", "PCyp.Tir.Trail", "PCyp.PBLP.Imp"},
                                         {"PCyp.Tir.Vin", "PCyp.Tir.Vinc.Trail", "PCyp.PBLP.Imp"},
                                         {"PCyp.Tir.Joc", "PCyp.Tir.Joce.Trail", "PCyp.PBLP.Imp"},
                                         {"PCyp.Tir", "PCyp.Tir.Trail", "FXSTepo.Imp"},  // no shot of his own in the file
                                         {"PCyp.Tir.Dav", "PCyp.Tir.Dave.Trail", "PCyp.PBLP.Imp"},
                                         {"SCyp.FB.Lnch", "", "SCyp.FB.Lnch.Impact2"}};
    for (std::size_t i = 0; i < looks_.size(); ++i)
        looks_[i] = {hero.findEmitter(names[i][0]), hero.findEmitter(names[i][1]), hero.findEmitter(names[i][2]),
                     i == 5 ? hero.findEmitter("SCyp.FB.Lnch.Impact1") : nullptr, i == 5 ? 2 : 1000};
    flames_ = Particles(hero);
    // Held 4, 15, 29 and 14: his two shots get that picture, blended by its opacity instead
    // of added. Orig: EvilTwin.exe 0x004A5A30
    constexpr std::pair<int, std::uint32_t> things[] = {{4, 0x00B37FD6}, {15, 0x00B37FD5}, {29, 0x00B37FD4}, {14, 0x056B2A48}};
    if (looks_[0].shot)
        for (const auto& [thing, uid] : things)
            if (const auto t = hero.scenaricTextures.find(uid); t != hero.scenaricTextures.end()) {
                original::SceneEmitter e = *looks_[0].shot;
                e.texture = t->second;
                e.srcBlend = 5, e.dstBlend = 6;
                things_.emplace_back(thing, std::move(e));
            }
    for (int i = 1; i <= 27; i += i == 1 || i == 2 ? 1 : 2) {
        const std::string name = std::string("SCyp.Fx.FB.Launch") + (i < 10 ? "0" : "") + std::to_string(i);
        if (const auto* e = hero.findEmitter(name)) flame_.push_back(flames_.find(e->id));
    }
}
void ShotEffects::burst(std::string_view emitter, Vec3 at, int most) {
    if (scene_) burst(scene_->findEmitter(emitter), at, most);
}

float ShotEffects::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) / float(1 << 24);
}
// Orig: EvilTwin.exe 0x0043D170 "Emettre"
void ShotEffects::burst(const original::SceneEmitter* e, Vec3 at, int most) {
    if (!e) return;
    for (int i = 0; i < std::min({e->burst, e->maxParticles, most}); ++i) {
        const float spin = e->randomSpin ? e->spin + e->spinSpread * (random() - 0.5f) : e->spin;
        const float a = random() * 2 * kPi, b = random() * 2 * kPi;
        const Vec3 direction{-std::sin(b) * std::cos(a), std::cos(b) * std::cos(a), std::sin(a)};
        const Vec3 velocity = direction * lerp(e->scatterMin, e->scatterMax, random()) * kMetresPerUnit;
        particles_.push_back({e, at, at, velocity, 0, e->randomSpin ? random() * 2 * kPi : 0, spin});
    }
}
void ShotEffects::step(Slingshot& sling, float dt) {
    for (Particle& p : particles_) {  // Orig: EvilTwin.exe 0x0043D4E0
        const Vec3 a = p.emitter->acceleration * kMetresPerUnit;
        p.previous = p.position;
        p.position += (p.velocity + a * (0.5f * dt)) * dt;
        p.velocity += a * dt;
        p.age += dt;
        p.angle += p.spin * dt;
    }
    std::erase_if(particles_, [](const Particle& p) { return p.age > p.emitter->lifetime; });
    trailTime_ += dt;
    if (trailTime_ >= kTrailInterval) {
        trailTime_ = std::fmod(trailTime_, kTrailInterval);
        for (const Projectile& p : sling.shots)
            if (p.kind != ShotKind::Steph) burst(looks_[std::size_t(p.kind)].trail, p.position);  // the view is from the plane
    }
    std::size_t next = 0;
    for (const Projectile& p : sling.shots) {
        if (p.kind != ShotKind::Fireball) continue;
        for (std::size_t k = 0; k < kFlames && next < flame_.size(); ++k, ++next) {
            flames_.place(flame_[next], p.position * (1 / kMetresPerUnit));
            if (!flames_[flame_[next]].on || flames_[flame_[next]].ending) flames_.on(flame_[next]);
        }
    }
    for (; next < flame_.size(); ++next)
        if (flames_[flame_[next]].on && !flames_[flame_[next]].ending) flames_.off(flame_[next]);
    if (scene_) flames_.step(*scene_, nullptr, nullptr, dt);
    for (const Slingshot::Impact& i : sling.impacts) {
        const Look& l = looks_[std::size_t(i.kind)];
        burst(l.impact, i.position, l.most);
        burst(l.flash, i.position, 1);
    }
    sling.impacts.clear();
}
std::vector<Sprite> ShotEffects::sprites(const Slingshot& sling, float alpha) const {
    std::vector<Sprite> out;
    const auto add = [&](const original::SceneEmitter* e, Vec3 at, float age, float angle) {
        const float t = age / e->lifetime;
        const Vec3 size = e->sizeAt(t) * kMetresPerUnit;
        out.push_back({e, at, size.x, size.y, angle, e->alphaAt(t), {}});
    };
    for (const Particle& p : particles_) add(p.emitter, lerp(p.previous, p.position, alpha), p.age, p.angle);
    for (const Projectile& p : sling.shots)
    {
        const auto* e = p.kind == ShotKind::Steph ? nullptr : looks_[std::size_t(p.kind)].shot;
        for (const auto& [thing, own] : things_)
            if (p.kind == ShotKind::Plain && p.thing == thing) e = &own;
        if (e) add(e, lerp(p.previous, p.position, alpha), std::min(p.age, e->lifetime), e->spin * p.age);
    }
    flames_.sprites(alpha, {}, 1e9f, out);
    return out;
}
}  // namespace et
