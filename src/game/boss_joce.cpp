#include <algorithm>
#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// Joce, who eats cakes. He can only be hit while he eats, and eats once his guards are
// dead; afterwards he belches. Orig: EvilTwin.exe 0x00471C90 (step), 0x00472280 (change
// of state), 0x00470E40 (load)
class Joce final : public Boss {
public:
    using Boss::Boss;
    enum { Stand, Recover, Turn, Eat, Belch, Struck, Dead, None = 8 };

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("ajoc");
        Body b;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        if (!p.body(0, b) || clips.size() < 7) return false;
        bodies_.push_back(b);
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        puppets_.push_back(std::move(*q));
        for (std::size_t i = 0; i < 7; ++i) clips_[i] = puppets_[0].find(clips[i]);
        fullLife_ = std::max(1, int(p.object.u32(a, 0)));
        turn_ = p.object.f32(a, 17) * kPi / 180;
        cosine_ = p.object.f32(a, 18);
        belchFrom_ = p.object.f32(a, 21);
        belchTo_ = p.object.f32(a, 22);
        damage_ = p.object.u32(a, 23);
        guards_ = p.ids(fourcc("APE\xD2"));
        generators_ = p.generators(p.ids(fourcc("CGE\xCE")));
        return true;
    }

private:
    // Orig: EvilTwin.exe 0x004718A0
    void onReset(World& w) override {
        state_ = None;
        life_ = fullLife_;
        dead_ = eating_ = attacking_ = eaten_ = false;
        alpha_ = -1;
        w.fade(root(), 1);
        quiet(w, generators_);
        bodies_[0].put(bodies_[0].start, bodies_[0].startDirection);
        puppets_[0].hold(clips_[Stand], false);
    }
    bool vulnerable(int a) const override { return a == 2 && attacking_ && state_ == Eat; }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 2: if (attacking_ && state_ == Eat) change(Struck, w); break;  // 0x00471830
            case 4: attacking_ = true; break;                                   // 0x00471870
            case 5: if (alpha_ < 0) alpha_ = 0; break;
            case 6: reset(w); break;
            default: break;
        }
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return damage_;
            case 2: return dead_;
            case 3: return eating_;
            case 4: return attacking_;
            default: return 0;
        }
    }
    // Orig: EvilTwin.exe 0x004728A0
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        else if (p == 2 && v) { dead_ = true; active_ = false; show(w, false); }
    }
    void change(int s, World& w) {
        if (state_ == s) return;
        const bool first = state_ == None;
        state_ = s;
        switch (s) {
            case Turn: from_ = bodies_[0].direction; break;
            case Eat: eating_ = true; break;
            case Struck: eating_ = false; --life_; quiet(w, generators_); break;
            case Dead: dead_ = true; return;
            default: break;
        }
        puppets_[0].play(clips_[std::size_t(s)], !first);
    }
    bool sees(const World& w) const { return facing(bodies_[0], w.hero) > std::max(cosine_, 0.0f); }  // 0x00471980
    bool alone(const World& w) const {
        return std::none_of(guards_.begin(), guards_.end(), [&](std::uint32_t id) { return w.life && w.life(id) > 0; });
    }
    void onStep(World& w) override {
        Body& b = bodies_[0];
        const Puppet& p = puppets_[0];
        if (alpha_ >= 0) {  // 0x00472570: gone after the film of his death
            alpha_ += w.dt / 10;
            w.fade(root(), std::max(0.0f, 1 - alpha_));
            if (alpha_ > 1) show(w, false);
        }
        switch (state_) {
            case Stand:
                if (!p.done()) break;
                if (!sees(w)) change(Turn, w);
                else if (attacking_ && alone(w)) change(Eat, w);
                break;
            case Recover: if (p.done()) change(sees(w) ? Stand : Turn, w); break;
            case Turn:
                if (p.done()) from_ = b.direction;
                else if (sees(w)) change(attacking_ && alone(w) ? (eaten_ ? Belch : Eat) : Stand, w);
                else if (p.fade >= 1) {
                    const float angle = turn_ * p.progress() * (side(b, w.hero) > 0 ? -1.0f : 1.0f);
                    b.direction = normalize(transformVector(from_, Mat4::rotationZ(angle)));
                }
                break;
            case Eat:
                if (p.done()) { eating_ = false; change(Turn, w); eaten_ = true; }
                break;
            case Belch:
                if (p.fade >= 1 && p.at > belchFrom_ && p.at < belchTo_) blow(w, generators_);
                else quiet(w, generators_);
                if (p.done()) { change(Recover, w); eaten_ = false; }
                break;
            case Struck: if (p.done()) change(life_ < 1 ? Dead : sees(w) ? Eat : Recover, w); break;
            case None: change(Stand, w); break;
            default: break;
        }
        if (hit(w, generators_)) happen(0);  // 0x00472440
    }

    int clips_[7] = {}, fullLife_ = 1, life_ = 1;
    float turn_ = 0, cosine_ = 1, belchFrom_ = 0, belchTo_ = 0, alpha_ = -1;
    std::uint32_t damage_ = 0;
    std::vector<std::uint32_t> guards_;
    std::vector<int> generators_;
    bool dead_ = false, eating_ = false, attacking_ = false, eaten_ = false;
    Vec3 from_;
};
}  // namespace

std::unique_ptr<Boss> createJoce(const BossParts& p, int object) {
    auto b = std::make_unique<Joce>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
