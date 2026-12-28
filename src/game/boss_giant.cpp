#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// The giant Evil Cyprien with four tentacles. He throws a meteor from either hand; with one
// tentacle hit he changes, and lets lightning creep after Cyprien or spits fire. Two hits
// finish a tentacle, all four finish him. He waits far outside the level: the film before
// the fight puts him in his place, and the one after it takes him away.
// Orig: EvilTwin.exe 0x004667B0 (step), 0x00467900 (states), 0x00468050 (change of state),
// 0x00467DC0 (tentacles), 0x004671A0 (meteor), 0x00465740 (load)
class Giant final : public Boss {
public:
    using Boss::Boss;
    enum { Ready, Furious, ThrowRight, ThrowLeft, Lightning, Fire, Changes, Struck, None = 9 };
    enum { Fine, Hurt, Hit, Finished, Off = 5 };  // a tentacle
    enum { Held, Flying, Bursting };              // the meteor
    enum { MeteorFire, MeteorBurst, Bolts2, Bolts3, Ground, Breath, Hands, Lists = 8 };

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("aec1");
        Body b, m;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        if (!p.body(0, b) || !p.body(1, m) || clips.size() < 24) return false;
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 8; ++i) clips_[i] = q->find(clips[i]);
        bodies_ = {b, m};
        puppets_.push_back(std::move(*q));
        for (std::size_t t = 0; t < 4; ++t) {
            auto k = p.puppet(clips[8 + t]);
            if (!k) return false;
            for (std::size_t s = 0; s < 4; ++s) tentacleClips_[t][s] = k->find(clips[8 + 4 * s + t]);
            puppets_.push_back(std::move(*k));
            const std::string letter(1, char('A' + t));  // by name, as in the original
            for (std::size_t i = 0; i < p.scene.nodes.size(); ++i) {
                if (p.scene.nodes[i].name == "FakeTent" + letter) targets_[t] = int(i);
                if (p.scene.nodes[i].name == "Tent" + letter + "Final") ends_[t] = int(i);
            }
            if (targets_[t] >= 0) own_.push_back(targets_[t]);
        }
        const auto generators = p.ids(fourcc("CGE\xCE")), bolts = p.ids(fourcc("CFX\xCC"));
        for (std::size_t l = 0, g = 0, f = 0; l < Lists; ++l) {
            for (std::uint32_t n = p.object.u32(a, 8 + 4 * l); n > 0 && g < generators.size(); --n, ++g)
                for (const int k : p.generators({generators[g]})) lists_[l].push_back(k);
            for (std::uint32_t n = p.object.u32(a, 9 + 4 * l); n > 0 && f < bolts.size(); --n, ++f)
                if (const int k = p.bolts.find(bolts[f]); k >= 0) bolts_[l].push_back(k);
            from_[l] = p.object.f32(a, 10 + 4 * l);
            to_[l] = p.object.f32(a, 11 + 4 * l);
        }
        cosine_ = p.object.f32(a, 40);
        turnBase_ = p.object.f32(a, 41);
        turnMore_ = (p.object.f32(a, 42) - turnBase_) / 2;
        creep_ = p.object.f32(a, 43);
        speed_ = p.object.f32(a, 45);
        throwFrame_ = p.object.f32(a, 48);
        for (std::size_t i = 0; i < 3; ++i) damage_[i] = p.object.u32(a, 49 + i);
        reach2_ = p.object.f32(a, 52);
        perTentacle_ = int(p.object.u32(fourcc("aec4"), 16));
        untilChange_ = int(p.object.u32(fourcc("aec4"), 17));
        const auto hands = p.ids(fourcc("CMS\xC8"));
        for (std::size_t i = 0; i < 2 && i < hands.size(); ++i) hands_[i] = p.scene.findAttached(hands[i]);
        return true;
    }
    void filmed(const Vec3* at, const Vec3* direction) override {
        Body& b = bodies_[0];
        b.put(at ? *at : b.position, direction && length(Vec3{direction->x, direction->y, 0}) > 0.1f ? normalize(Vec3{direction->x, direction->y, 0}) : b.direction);
    }

private:
    // Orig: EvilTwin.exe 0x004688C0
    void onReset(World& w) override {
        state_ = None;
        second_ = changing_ = thrown_ = false;
        alive_ = true;
        meteor_ = Held;
        for (int t = 0; t < 4; ++t) {
            hits_[t] = 0;
            tentacle_[t] = Off;
            finished_[t] = false;
            puppets_[std::size_t(t) + 1].hold(tentacleClips_[t][Fine], false);
        }
        cease(w);
        hide(w);
        puppets_[0].hold(clips_[Ready], false);
    }
    // Orig: EvilTwin.exe 0x00468290
    void onActivate(World& w) override {
        change(Ready, w);
        for (int t = 0; t < 4; ++t) changeTentacle(t, Fine);
    }
    void onDeactivate(World& w) override { cease(w); hide(w); }
    void cease(World& w) {
        for (int l = 0; l < Lists; ++l) {
            quiet(w, lists_[l]);
            for (const int b : bolts_[l]) w.bolts.off(b);
            fired_[l] = false;
        }
    }
    void hide(World& w) { w.show(bodies_[1].root, false); }
    bool vulnerable(int a) const override { return a >= 6 && a <= 9 && state_ != Changes && state_ != Struck && hits_[a - 6] < perTentacle_; }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 2: reset(w); break;
            case 3: meteor_ = Bursting; break;
            case 4: changeForm(w); break;
            case 6: case 7: case 8: case 9: {  // 0x00468B10 and following
                const int t = action - 6;
                if (state_ == Changes || state_ == Struck || hits_[t] >= perTentacle_) break;
                ++hits_[t];
                changeTentacle(t, Hit);
                change(Struck, w);
                break;
            }
            default: break;
        }
    }
    // Orig: EvilTwin.exe 0x00468A10
    void changeForm(World& w) {
        if (second_ || !active_) return;
        second_ = true;
        change(Changes, w);
        for (int t = 0; t < 4; ++t)
            if (hits_[t] < perTentacle_) changeTentacle(t, Hurt);
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return alive_;
            case 2: return second_;
            case 3: case 4: case 5: return damage_[p - 3];
            case 6: return changing_;
            default: return 0;
        }
    }
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        if (p == 1) alive_ = v;
        if (p == 2) second_ = v;
    }
    void change(int s, World& w) {
        const bool first = state_ == None;
        state_ = s;
        for (bool& f : fired_) f = false;
        if (s == ThrowRight || s == ThrowLeft) {
            hand_ = s - ThrowRight;
            if (hands_[hand_] >= 0) w.show(hands_[hand_], true);
        }
        if (s == Lightning) point_ = w.hero;
        if (s == Changes) changing_ = true;
        if (s < 8) puppets_[0].play(clips_[s], !first);
    }
    void changeTentacle(int t, int s) {
        tentacle_[t] = s;
        if (s < 4) puppets_[std::size_t(t) + 1].play(tentacleClips_[t][s]);
    }
    // Orig: EvilTwin.exe 0x00466AF0
    void effects(World& w, int l) {
        const Puppet& p = puppets_[0];
        if (p.fade < 1 || p.at <= from_[l] || p.at >= to_[l]) {
            quiet(w, lists_[l]);
            for (const int b : bolts_[l]) w.bolts.off(b);
            return;
        }
        if (l == Bolts2) {  // the point that he strikes creeps after him
            const Vec3 way = w.hero - point_;
            if (const float far = length(way); far > 1) point_ += way * (creep_ * w.dt / far);
            for (const int b : bolts_[l]) w.bolts.aimAt(b, point_);
            for (const int g : lists_[Ground]) w.particles.place(g, point_);
        }
        if (!fired_[l]) blow(w, lists_[l]);
        fired_[l] = true;
        for (const int b : bolts_[l]) w.bolts.on(b);
    }
    void burst(World& w) {
        quiet(w, lists_[MeteorFire]);
        blow(w, lists_[MeteorBurst]);
        hide(w);
        thrown_ = false;
        meteor_ = Held;
    }
    void moveMeteor(World& w) {
        Body& m = bodies_[1];
        if (meteor_ == Held && thrown_) {
            const int hand = hands_[hand_];
            if (hand < 0) return;
            w.show(hand, false);
            const auto& at = w.scene.nodes[std::size_t(hand)].world.m;
            const Vec3 from{at[3][0], at[3][1], at[3][2]};
            flight_ = normalize(w.hero + Vec3{0, 0, 50} - from);
            m.put(from, flight_);
            w.restore(m.root);
            w.show(m.root, true);
            w.solid(m.root, false);
            blow(w, lists_[MeteorFire]);
            quiet(w, lists_[MeteorBurst]);
            meteor_ = Flying;
        } else if (meteor_ == Flying) {
            const float far = speed_ * w.dt;
            if (w.alive) {  // his body against that of the meteor
                Vec3 off = m.position - w.hero;
                off.z -= clampf(off.z, 28, 82);
                if (length(off) < kMeteor + 28) {
                    happen(0);
                    return burst(w);
                }
            }
            if (m.position.z < bodies_[0].position.z - 500 || blocked(w, m.position, far)) return burst(w);
            m.position += flight_ * far;
        } else if (meteor_ == Bursting) {
            burst(w);
        }
    }
    static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
    // Does it meet the level? Not what is part of him.
    bool blocked(const World& w, Vec3 at, float far) const {
        if (!w.collision) return false;
        constexpr float k = 0.01f;
        if (w.collision->mesh && w.collision->mesh->cast(at * k, flight_, far * k, kMeteor / 2 * k).hit) return true;
        for (const auto& m : w.collision->movers)
            if (m.enabled && !owns(w.scene, m.node) && m.mesh->cast(at * k - m.offset, flight_, far * k, kMeteor / 2 * k).hit) return true;
        return false;
    }
    void onStep(World& w) override {
        if (!second_ || state_ == Changes) moveMeteor(w);
        const Puppet& p = puppets_[0];
        const bool ended = p.done();
        switch (state_) {
            case Ready:
                cease2(w);
                if (meteor_ == Held && facing(bodies_[0], w.hero) > cosine_) change(random() < 0.5f ? ThrowRight : ThrowLeft, w);
                break;
            case Furious:
                cease2(w);
                if (ended) change(random() < 0.5f ? Lightning : Fire, w);
                break;
            case ThrowRight: case ThrowLeft:
                if (!thrown_ && p.fade >= 1 && p.at > throwFrame_ && p.at < throwFrame_ + 15) thrown_ = true;
                if (ended) change(Ready, w);
                break;
            case Lightning:
                for (const int l : {Bolts2, Bolts3, Ground}) effects(w, l);
                if (ended) change(Furious, w);
                break;
            case Fire:
                for (const int l : {Breath, Hands}) effects(w, l);
                if (ended) change(Furious, w);
                break;
            case Changes:
                if (!ended) break;
                quiet(w, lists_[MeteorFire]);
                quiet(w, lists_[MeteorBurst]);
                hide(w);
                changing_ = false;
                change(Furious, w);
                break;
            case Struck: if (ended) change(second_ ? Furious : Ready, w); break;
            default: break;
        }
        // Orig: EvilTwin.exe 0x00467670
        if (w.alive && fired_[Ground]) {
            const Vec3 off = w.hero - point_;
            if (dot(off, off) < reach2_) happen(1);
        }
        if (fired_[Breath] && hit(w, lists_[Breath])) happen(2);
        if (state_ == Ready || state_ > ThrowLeft) turnTo(bodies_[0], w.hero, turnBase_, turnMore_, w.dt);
        tentacles(w);
    }
    // All that he does himself; the meteor flies on. Orig: EvilTwin.exe 0x00466AF0, 9
    void cease2(World& w) {
        for (int l = Bolts2; l < Lists; ++l) {
            quiet(w, lists_[l]);
            for (const int b : bolts_[l]) w.bolts.off(b);
        }
    }
    void tentacles(World& w) {
        int all = 0;
        for (const int h : hits_) all += h;
        for (int t = 0; t < 4; ++t) {
            if (!puppets_[std::size_t(t) + 1].done()) continue;
            if (tentacle_[t] == Hit) {
                changeTentacle(t, hits_[t] >= perTentacle_ ? Finished : all < untilChange_ ? Fine : Hurt);
                if (!second_ && all == untilChange_) changeForm(w);
            } else if (tentacle_[t] == Finished && !finished_[t]) {
                finished_[t] = true;
                if (finished_[0] && finished_[1] && finished_[2] && finished_[3]) {
                    alive_ = false;
                    return deactivate(w);
                }
            }
        }
    }
    // What the shots are aimed at sits at the ends of the tentacles.
    void onPose(original::Scene& scene, float) const override {
        for (int t = 0; t < 4; ++t)
            if (targets_[t] >= 0 && ends_[t] >= 0 && !finished_[t]) {
                Mat4 m = Mat4::identity();
                const Mat4 end = worldOf(scene, ends_[t]);
                for (int k = 0; k < 3; ++k) m.m[3][k] = end.m[3][k];
                put(scene, targets_[t], m);
            }
    }

    static constexpr float kMeteor = 100;  // its size in the file, cm
    int clips_[8] = {}, tentacleClips_[4][4] = {}, targets_[4] = {-1, -1, -1, -1}, ends_[4] = {-1, -1, -1, -1}, hands_[2] = {-1, -1};
    int hits_[4] = {}, tentacle_[4] = {}, perTentacle_ = 2, untilChange_ = 1, hand_ = 0, meteor_ = Held;
    std::uint32_t damage_[3] = {};
    float from_[Lists] = {}, to_[Lists] = {}, cosine_ = 0.9f, turnBase_ = 0, turnMore_ = 0, creep_ = 0, speed_ = 0, throwFrame_ = 0, reach2_ = 0;
    std::vector<int> lists_[Lists], bolts_[Lists];
    bool fired_[Lists] = {}, finished_[4] = {}, second_ = false, changing_ = false, thrown_ = false, alive_ = true;
    Vec3 point_, flight_;
};
}  // namespace

std::unique_ptr<Boss> createGiant(const BossParts& p, int object) {
    auto b = std::make_unique<Giant>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
