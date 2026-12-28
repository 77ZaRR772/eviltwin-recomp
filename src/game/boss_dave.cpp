#include <algorithm>
#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// Dave in his walking machine. The rules of the level count its phases: with each he
// gets one weapon more, until in the fifth he can be hit himself.
// Orig: EvilTwin.exe 0x00473BB0 (step), 0x004746D0 (change of state), 0x00472B60 (load)
class Dave final : public Boss {
public:
    using Boss::Boss;
    enum { Off, Falling, Rising, Search, Shock, Gatling, Rockets, Walk, TurnRight, TurnLeft, GatlingRight, GatlingLeft, Dies, Choose, None = 15 };
    enum { Near, Middle, Far };

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("adav");
        Body b;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        if (!p.body(0, b) || clips.size() < 13) return false;
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 13; ++i) clips_[i] = q->find(clips[i]);
        bodies_.push_back(b);
        puppets_.push_back(std::move(*q));
        const auto f = [&](std::size_t i) { return p.object.f32(a, i); };
        stride_ = f(23);
        centre_ = {f(47), f(48), f(49)};
        radius_ = f(51);
        above_ = f(52);
        for (std::size_t i = 0; i < 6; ++i) frames_[i] = f(53 + i);
        fullHits_ = int(p.object.u32(a, 59));
        lift_ = p.object.f32(fourcc("ada2"), 0);
        for (const std::uint32_t id : p.ids(fourcc("CDE\xD4")))
            if (const auto* d = p.part(fourcc("CDE\xD4"), id)) sights_.emplace_back(*d);
        const auto all = p.ids(fourcc("CGE\xCE"));
        constexpr std::size_t kCount[] = {3, 2, 1, 1};
        for (std::size_t l = 0, n = 0; l < 4; ++l)
            for (std::size_t i = 0; i < kCount[l] && n < all.size(); ++i, ++n)
                for (const int g : p.generators({all[n]})) lists_[l].push_back(g);
        for (const std::uint32_t id : p.ids(fourcc("CFX\xCC")))
            if (const int n = p.bolts.find(id); n >= 0) bolts_.push_back(n);
        return sights_.size() == 3;
    }

private:
    // Orig: EvilTwin.exe 0x00475F20
    void onReset(World& w) override {
        state_ = None;
        phase_ = 1;
        standing_ = dead_ = raised_ = false;
        free_ = first_ = true;
        hits_ = fullHits_;
        gridX_ = gridY_ = heading_ = 0;
        look(false);
        cease(w);
        for (const int l : {2, 3})
            for (const int g : lists_[l]) { w.particles.setVelocity(g, w.particles[g].emitter->velocity); w.particles.aim(g, true); }
        bodies_[0].put(bodies_[0].start, bodies_[0].startDirection);
        puppets_[0].hold(clips_[Off], false);
    }
    void onActivate(World& w) override { change(Off, w); }
    void onDeactivate(World& w) override { cease(w); }
    void heroRestarted(World&) override {}
    // Orig: EvilTwin.exe 0x00475CA0
    void cease(World& w) {
        for (const auto& l : lists_) quiet(w, l);
        for (const int b : bolts_) w.bolts.off(b);
    }
    void look(bool on) {
        for (int i = 0; i < 3; ++i) {
            looking_[i] = on && (i == 0 || phase_ > i);
            if (!looking_[i]) seen_[i] = false;
        }
    }
    bool vulnerable(int a) const override { return a == 7 ? phase_ == 5 && hits_ > 0 : a == 3 && standing_ && phase_ != 5; }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 2: if (!standing_) change(Rising, w); break;
            case 3: if (standing_ && phase_ != 5) change(Falling, w); break;
            case 4: free_ = true; break;
            case 5: free_ = false; break;
            case 6: phase_ = std::min(phase_ + 1, 5); break;
            case 7:
                if (phase_ != 5 || hits_ <= 0 || --hits_ > 0) break;
                dead_ = true;
                change(Dies, w);
                break;
            case 9: reset(w); break;
            case 10: case 11: {
                const bool up = action == 10;
                if (raised_ == up) break;
                raised_ = up;
                for (const int l : {2, 3})
                    for (const int g : lists_[l]) w.particles.setVelocity(g, w.particles[g].velocity + Vec3{0, 0, up ? lift_ : -lift_});
                break;
            }
            default: break;
        }
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return std::uint32_t(phase_);
            case 1: return active_;
            case 2: return standing_;
            case 3: return free_;
            case 4: case 5: case 6: return std::uint32_t(p - 3);
            case 7: return dead_;
            default: return 0;
        }
    }
    // Orig: EvilTwin.exe 0x00476510
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 1) v ? activate(w) : deactivate(w);
        if (p != 7 || bool(v) == dead_) return;
        dead_ = v;
        standing_ = false;
        deactivate(w);
        state_ = Dies;
        puppets_[0].hold(clips_[Dies], true);
    }
    bool aheadOf(const World& w) const { return facing(bodies_[0], w.hero) > 0.707107f; }
    // Orig: EvilTwin.exe 0x00475A60
    bool mayStep() const {
        const Body& b = bodies_[0];
        return length(b.position + b.direction * stride_ - centre_) < radius_ || facing(b, centre_) > 0;
    }
    int decide(const World& w) const {
        const float s = side(bodies_[0], w.hero);
        if (phase_ > 3) return Choose;
        if (seen_[Near]) return Shock;
        if (phase_ > 1 && seen_[Middle]) return s < 0 ? GatlingLeft : s > 0 ? GatlingRight : Gatling;
        if (phase_ > 2 && aheadOf(w) && seen_[Far]) return Rockets;
        if (phase_ == 1 && aheadOf(w) && mayStep()) return Walk;
        if (s < 0 && !aheadOf(w)) return TurnLeft;
        if (s > 0 && !aheadOf(w)) return TurnRight;
        return Search;
    }
    void change(int s, World& w) {
        const int from = state_;
        state_ = s;
        look(s == Search);
        if (s != Walk && s != TurnRight && s != TurnLeft) cease(w);
        Body& b = bodies_[0];
        from_ = b.position;
        aim_ = b.direction;
        switch (s) {
            case Off: return;
            case Rising:
                if (!first_) break;
                first_ = false;  // the first time the film has done it
                standing_ = true;
                return change(Search, w);
            case Search:
                if (from != Rising)
                    if (const int n = decide(w); n != Search) return change(n, w);
                break;
            case Shock:
                fired_ = false;
                for (const int f : bolts_) w.bolts.aimAt(f, w.hero);
                for (const int g : lists_[0]) w.particles.place(g, w.hero + Vec3{0, 0, above_});
                break;
            case Rockets: rocket_[0] = rocket_[1] = false; break;
            case Walk:
                if (!mayStep()) return change(Search, w);
                (heading_ % 2 ? gridY_ : gridX_) += heading_ < 2 ? 1 : -1;
                break;
            case TurnRight: heading_ = (heading_ + 3) % 4; break;
            case TurnLeft: heading_ = (heading_ + 1) % 4; break;
            case Choose: return choose(w);
            default: break;
        }
        if (s < 13) puppets_[0].play(clips_[s], from != None);
    }
    void choose(World& w) {
        if (phase_ > 4) free_ = false;
        constexpr int kGun[] = {Gatling, GatlingLeft, GatlingRight};
        const bool ahead = facing(bodies_[0], w.hero) >= 0.2f;
        const int r = int(random() * 32768) % (ahead ? 7 : 3);
        change(r < 3 ? kGun[r] : Rockets, w);
    }
    void turn(float angle) {  // 0x00475890
        const float t = puppets_[0].progress();
        const Vec3 aside = angle > 0 ? Vec3{-aim_.y, aim_.x, 0} : Vec3{aim_.y, -aim_.x, 0};
        bodies_[0].direction = normalize(aim_ * (1 - t) + aside * t);
    }
    // One quarter of a turn or a step is over: exactly where it should be.
    void finish() {
        Body& b = bodies_[0];
        if (state_ == Walk) b.position = from_ + aim_ * stride_;
        if (state_ == TurnRight || state_ == GatlingRight) b.direction = {aim_.y, -aim_.x, aim_.z};
        if (state_ == TurnLeft || state_ == GatlingLeft) b.direction = {-aim_.y, aim_.x, aim_.z};
    }
    // Back to the middle, once he no longer walks. By the way he stands: turn or walk.
    int homeward() const {
        const int want = gridX_ > 0 ? 2 : gridX_ < 0 ? 0 : gridY_ > 0 ? 3 : 1;
        const int off = (want - heading_ + 4) % 4;
        return off == 0 ? Walk : off == 1 ? TurnLeft : TurnRight;
    }
    void onStep(World& w) override {
        const Puppet& p = puppets_[0];
        const bool ended = p.done();
        const auto within = [&](float a, float b) { return p.fade >= 1 && p.at > a && p.at < b; };
        const auto next = [&] { finish(); change(phase_ < 4 ? Search : Choose, w); };
        if (phase_ > 1 && (gridX_ || gridY_) && standing_ && ended && state_ != Falling && state_ != Dies) {  // 0x00473BB0
            finish();
            return change(homeward(), w);
        }
        switch (state_) {
            case Falling: if (ended) { change(Off, w); standing_ = false; } break;
            case Rising: if (ended) { standing_ = true; change(Search, w); } break;
            case Search: if (const int n = decide(w); n != Search) change(n, w); break;
            case Shock:
                if (ended) { next(); break; }
                if (within(frames_[0], frames_[1])) {
                    if (!fired_) blow(w, lists_[0]);
                    fired_ = true;
                    for (const int b : bolts_) w.bolts.on(b);
                } else {
                    cease(w);
                }
                break;
            case Gatling: case GatlingRight: case GatlingLeft:
                if (ended) { next(); break; }
                if (state_ != Gatling) turn(state_ == GatlingLeft ? 1.0f : -1.0f);
                if (within(frames_[2], frames_[3])) blow(w, lists_[1]);
                else quiet(w, lists_[1]);
                break;
            case Rockets:
                if (ended) { next(); break; }
                for (int i = 0; i < 2; ++i)
                    if (!rocket_[i] && p.fade >= 1 && p.at > frames_[4 + i]) { rocket_[i] = true; blow(w, lists_[2 + i]); }
                break;
            case Walk:
                if (ended) { finish(); change(Search, w); break; }
                bodies_[0].position = from_ + aim_ * (stride_ * p.progress());
                break;
            case TurnRight: case TurnLeft:
                if (ended) { finish(); change(Search, w); break; }
                turn(state_ == TurnLeft ? 1.0f : -1.0f);
                break;
            case Dies: if (ended) deactivate(w); break;
            default: break;
        }
        for (std::size_t i = 0; i < 3; ++i)
            seen_[i] = looking_[i] && w.alive && sights_[i].sees(bodies_[0].position, bodies_[0].direction, w.hero, w.collision);
    }

    int clips_[13] = {}, phase_ = 1, fullHits_ = 1, hits_ = 1, gridX_ = 0, gridY_ = 0, heading_ = 0;
    float stride_ = 0, radius_ = 0, above_ = 0, frames_[6] = {}, lift_ = 0;
    Vec3 centre_, from_, aim_;
    std::vector<Sight> sights_;
    std::vector<int> lists_[4], bolts_;
    bool looking_[3] = {}, seen_[3] = {}, rocket_[2] = {};
    bool standing_ = false, free_ = true, dead_ = false, first_ = true, fired_ = false, raised_ = false;
};
}  // namespace

std::unique_ptr<Boss> createDave(const BossParts& p, int object) {
    auto b = std::make_unique<Dave>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
