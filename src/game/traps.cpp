#include "game/traps.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "game/level.h"
#include "game/shot_effects.h"

namespace et {
void Traps::plant(ShotKind kind, Vec3 at) {
    if (kind != ShotKind::Vince && kind != ShotKind::Dave) return;
    auto& all = kind == ShotKind::Vince ? roots_ : balls_;
    int& next = kind == ShotKind::Vince ? root_ : ball_;
    all[std::size_t(next)] = One{at};
    next = (next + 1) % kMost;
}
void Traps::step(float dt) {
    for (auto& r : roots_)
        if (r && (r->age += dt) > kRootLasts) r.reset();
    for (auto& b : balls_)
        if (b && (b->age += dt) > kBallLasts) b.reset();
}
bool Traps::grips(Vec3 who) const {
    return std::any_of(roots_.begin(), roots_.end(), [&](const auto& r) {
        if (!r) return false;
        const Vec3 d = who - r->at;
        // It grows: in hundredths of a second, three times as far squared, for three seconds.
        return dot(d, d) < 3 * std::min(r->age * 100, 300.0f);
    });
}
bool Traps::shelters(Vec3 feet) const {
    const Vec3 middle = feet + Vec3{0, 0, kHeroMiddle};
    return std::any_of(balls_.begin(), balls_.end(), [&](const auto& b) {
        return b && dot(middle - b->at, middle - b->at) < kBallReach * kBallReach;
    });
}

TrapLooks::TrapLooks(const original::Scene& hero) : scene_(&hero), particles_(hero) {
    const auto where = [&](int node) {
        const Mat4& m = hero.nodes[std::size_t(node)].world;
        return Vec3{m.m[3][0], m.m[3][1], m.m[3][2]};
    };
    for (int i = 0; i < Traps::kMost; ++i) {
        const std::string ball = "PCyp.FXdavBB0" + std::to_string(i);
        int under = -1;
        for (std::size_t n = 0; n < hero.nodes.size(); ++n)
            if (hero.nodes[n].name == ball) under = int(n);
        for (int k = 0; k < 3; ++k) {
            const int number = i * 3 + k;
            const auto* e = hero.findEmitter(std::string("FXCYPdav") + (number < 10 ? "0" : "") + std::to_string(number));
            if (!e || e->node < 0 || under < 0) continue;
            lights_[std::size_t(i)][std::size_t(k)] = {particles_.find(e->id), where(e->node) - where(under)};
        }
    }
}
// Orig: EvilTwin.exe 0x004ABAE7: the ball hangs 140 cm below where the shot landed.
void TrapLooks::step(const Traps& traps, ShotEffects& shots, float dt) {
    balls_ = 0;
    for (std::size_t i = 0; i < lights_.size(); ++i) {
        const auto& ball = traps.balls()[i];
        if (ball) balls_ |= 1u << i;
        for (const Light& l : lights_[i]) {
            if (l.generator < 0) continue;
            const auto& g = particles_[l.generator];
            if (ball) {
                particles_.place(l.generator, ball->at - Vec3{0, 0, 140} + l.offset);
                if (!g.on || g.ending) particles_.on(l.generator), particles_.suspend(l.generator, false);
            } else if (g.on && !g.ending) {
                particles_.off(l.generator);
            }
        }
        // Own choice: the light of the shot stays where the root is; it lives four seconds.
        const auto& root = traps.roots()[i];
        if (!root) glow_[i] = 0;
        else if ((glow_[i] -= dt) <= 0 || root->age <= dt) {
            glow_[i] = 4;
            shots.burst("PCyp.Tir.Vin", root->at * kMetresPerUnit, 1);
        }
    }
    if (scene_) particles_.step(*scene_, nullptr, nullptr, dt);
}
void TrapLooks::clear() {
    balls_ = 0;
    glow_.fill(0);
    particles_.clear();
}
}  // namespace et
