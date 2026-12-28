#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// Stephos, the teacher. Where he looks burns; that spot creeps after the hero over the
// floor. He is put to sleep, and then caught in his own desk.
// Orig: EvilTwin.exe 0x0046D9D0 (step), 0x0046CF80 (change of state), 0x0046BAF0 (load)
class Stephos final : public Boss {
public:
    using Boss::Boss;
    enum { Watch, Scream, Strike, FallAsleep, Asleep, Trapped, Dead, None = 8 };

    std::uint32_t announces() const override { return 0x3d; }  // 0x0046C520

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("aste");
        Body b;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        if (!p.body(0, b) || clips.size() < 7) return false;
        bodies_.push_back(b);
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 7; ++i) clips_[i] = q->find(clips[i]);
        puppets_.assign(2, *q);
        puppets_[1].restrictTo(p.scene, "", clips_[Trapped]);  // over what he does himself
        fullRate_ = p.object.f32(a, 19);
        cosine_ = p.object.f32(a, 20);
        looks_ = p.generators(p.ids(fourcc("CGE\xCE")));
        const auto pen = p.ids(fourcc("CNO\xC4"));
        if (!pen.empty()) pen_ = p.scene.findAttached(pen[0]);
        if (!looks_.empty()) mark_ = p.particles[looks_[0]].emitter->mark;
        if (mark_ >= 0) markAt_ = markBefore_ = translationOf(p.scene.nodes[std::size_t(mark_)].world);
        return true;
    }

private:
    static Vec3 translationOf(const Mat4& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }
    // Orig: EvilTwin.exe 0x0046C970
    void onReset(World& w) override {
        state_ = None;
        screaming_ = asleep_ = finished_ = penTaken_ = fast_ = false;
        alive_ = true;
        rate_ = fullRate_;
        for (const int g : looks_) w.particles.setVelocity(g, {0, -3000, -1000});
        puppets_[0].hold(clips_[Watch], false);
        puppets_[1].clip = -1;
        if (pen_ >= 0) w.restore(pen_);
    }
    bool vulnerable(int a) const override { return a == 4 && !asleep_ && state_ != FallAsleep; }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 3: if (!asleep_) change(Strike); break;
            case 4: if (!asleep_) change(FallAsleep); break;
            case 5: if (!finished_) { change(Trapped); finished_ = true; } break;
            case 8: if (!fast_) { fast_ = true; rate_ *= 4; } break;     // 0x0046C900
            case 9: if (fast_) { fast_ = false; rate_ *= 0.25f; } break;  // 0x0046C930
            case 10: change(Scream); break;
            case 11: reset(w); activate(w); break;
            case 12: takePen(w); break;
            case 13: change(Dead); break;
            case 14: lie(); break;
            default: break;
        }
    }
    void takePen(World& w) {
        penTaken_ = true;
        if (pen_ >= 0) w.show(pen_, false);
    }
    // Orig: EvilTwin.exe 0x0046CA80
    void lie() {
        if (!alive_) return;
        alive_ = false;
        puppets_[0].hold(clips_[Dead], true);
        puppets_[1].hold(clips_[Trapped], true);
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return screaming_;
            case 2: return alive_;
            case 3: return asleep_;
            case 4: return finished_;
            case 5: return penTaken_;
            case 6: return 1;
            default: return 0;
        }
    }
    // Orig: EvilTwin.exe 0x0046D6D0
    void onSet(int p, std::uint32_t v, World& w) override {
        switch (p) {
            case 0: v ? activate(w) : deactivate(w); break;
            case 2:
                if (!alive_ || v) break;
                lie();
                state_ = Trapped;
                finished_ = true;
                break;
            case 3:
                if (asleep_ == bool(v) || !alive_) break;
                asleep_ = true;
                change(Asleep);
                break;
            case 4:
                if (finished_ == bool(v) || !alive_) break;
                change(Trapped);
                finished_ = true;
                break;
            case 5: if (v) takePen(w); break;
            default: break;
        }
    }
    void change(int s) {
        if (state_ == s) return;
        const bool first = state_ == None;
        state_ = s;
        switch (s) {
            case Scream: screaming_ = true; up_ = false; break;
            case FallAsleep: asleep_ = true; break;
            case Dead: alive_ = false; break;
            default: break;
        }
        if (s == Trapped) puppets_[1].playOver(puppets_[0], clips_[s]);
        else puppets_[0].play(clips_[s], !first);
    }
    // Turns his look towards the hero. Orig: EvilTwin.exe 0x0046CCF0
    void look(World& w) {
        if (looks_.empty()) return;
        const Vec3 eye = w.particles[looks_[0]].position;
        const Vec3 way = normalize(normalize(w.hero + Vec3{0, 0, 50} - eye) - normalize(markAt_ - eye)) * (w.dt * rate_ * 0.001f);
        for (const int g : looks_) {
            const Vec3 v = w.particles[g].velocity;
            const float speed = length(v);
            if (speed > 0) w.particles.setVelocity(g, (v * (1 / speed) + way) * speed);
        }
    }
    void onStep(World& w) override {
        const Puppet& p = puppets_[0];
        if (mark_ >= 0) {  // where he looks
            const auto& at = w.particles[looks_[0]].mark;
            w.show(mark_, at.has_value());
            w.solid(mark_, false);
            markBefore_ = markAt_;
            if (at) markAt_ = *at;
        }
        switch (state_) {
            case Watch: if (facing(bodies_[0], w.hero) > cosine_) look(w); break;
            case Scream: {
                // Orig: EvilTwin.exe 0x0046D330; the original jerks once per picture.
                jerk_ += w.dt;
                if (jerk_ >= 1.0f / 30) { jerk_ = 0; up_ = !up_; }
                const float t = p.progress();
                w.shake = (up_ ? -50.0f : 50.0f) * (t > 0.5f ? 1 - t : t);
                if (p.fade >= 1 && p.progress() > 0.7f) screaming_ = false;
                if (p.done()) { screaming_ = false; change(Watch); }
                break;
            }
            case Strike:
                bodies_[0].hands[0].on = bodies_[0].hands[1].on = true;
                if (handsTouch(bodies_[0], w, 0) || handsTouch(bodies_[0], w, 1)) happen(1);
                bodies_[0].hands[0].on = bodies_[0].hands[1].on = false;
                if (p.done()) change(Watch);
                break;
            case FallAsleep: if (p.done()) change(Asleep); break;
            case None: change(Watch); break;
            default: break;
        }
    }
    void onPose(original::Scene& scene, float alpha) const override {
        if (mark_ < 0) return;
        Mat4 m = scene.nodes[std::size_t(mark_)].world;  // as it lay
        const Vec3 at = lerp(markBefore_, markAt_, alpha);
        for (int a = 0; a < 3; ++a) m.m[3][a] = at[a];
        put(scene, mark_, m);
    }

    int clips_[7] = {}, pen_ = -1, mark_ = -1;
    float fullRate_ = 0, rate_ = 0, cosine_ = 0, jerk_ = 0;
    Vec3 markAt_, markBefore_;
    std::vector<int> looks_;
    bool screaming_ = false, asleep_ = false, finished_ = false, penTaken_ = false, fast_ = false, alive_ = true, up_ = false;
};
}  // namespace

std::unique_ptr<Boss> createStephos(const BossParts& p, int object) {
    auto b = std::make_unique<Stephos>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
