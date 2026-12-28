#include <algorithm>
#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// Archiboldo, the giant of vegetables. Pulled out of the earth he leaves the scarecrow
// on his skull within reach; four hits on that end him.
// Orig: EvilTwin.exe 0x0046AB40 (step), 0x0046A970 (change of state), 0x00468DC0 (load)
class Archiboldo final : public Boss {
public:
    using Boss::Boss;
    enum { Buried, PulledOut, Loose, BackIn, StrikeA, StrikeB, StrikeC, Throw, Wait, None = 11 };
    enum { Still, Clips = 5 };

    bool load(const BossParts& p) {
        Body b, s;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        if (!p.body(0, b) || !p.body(1, s) || clips.size() < 15) return false;
        auto q = p.puppet(clips[0]), r = p.puppet(clips[10]);
        if (!q || !r) return false;
        constexpr int kStates[] = {1, 2, 3, 8, 4, 5, 6, 7, 10, 0};  // in the order of the file
        std::fill(std::begin(clips_), std::end(clips_), -1);
        for (std::size_t i = 0; i < 10; ++i) clips_[kStates[i]] = q->find(clips[i]);
        for (std::size_t i = 0; i < Clips; ++i) own_clips_[i] = r->find(clips[10 + i]);
        const auto pos = [&](std::size_t i) { return Vec3{p.object.f32(fourcc("aa10"), i), p.object.f32(fourcc("aa10"), i + 1), p.object.f32(fourcc("aa10"), i + 2)}; };
        s.start = pos(0);
        s.startDirection = normalize(pos(4));
        s.hands[0].node = s.hands[1].node = -1;
        bodies_ = {b, s};
        puppets_ = {std::move(*q), std::move(*r)};
        for (const std::uint32_t id : p.ids(fourcc("CDE\xD4")))
            if (const auto* d = p.part(fourcc("CDE\xD4"), id)) sights_.emplace_back(*d);
        const auto parts = p.ids(fourcc("CMS\xC8"));
        for (std::size_t i = 0; i < 3 && i < parts.size(); ++i) {
            limbs_[i] = p.scene.findAttached(parts[i]);
            hitFrames_[i] = p.object.f32(fourcc("aar8"), i);
        }
        if (const auto skull = p.ids(fourcc("CNO\xC4")); !skull.empty()) skull_ = p.scene.findAttached(skull[0]);
        for (std::size_t i = 0; i < 3; ++i) above_[int(i)] = p.object.f32(fourcc("aar8"), 9 + i);
        looseTime_ = p.object.f32(fourcc("aar8"), 14);
        wait_ = p.object.f32(fourcc("aar5"), 0) / 100;  // hundredths of a second
        damage_[0] = p.object.u32(fourcc("aar6"), 0);
        damage_[1] = p.object.u32(fourcc("aar6"), 1);
        throwFrom_ = p.object.f32(fourcc("aar9"), 0);
        throwTo_ = p.object.f32(fourcc("aar9"), 1);
        generators_ = p.generators(p.ids(fourcc("CGE\xCE")));
        return true;
    }

private:
    // Orig: EvilTwin.exe 0x0046B430
    void onReset(World& w) override {
        state_ = None;
        loose_ = struck_ = born_ = fired_ = false;
        alive_ = true;
        hits_ = 0;
        timer_ = looseFor_ = 0;
        seen_.assign(sights_.size(), false);
        quiet(w, generators_);
        for (Body& b : bodies_) {
            b.put(b.start, b.startDirection);
            w.restore(b.root);
        }
        puppets_[0].hold(clips_[Buried], false);
        puppets_[1].hold(own_clips_[Still], false);
    }
    void onActivate(World&) override { timer_ = 0; change(Buried); }
    void onDeactivate(World&) override { seen_.assign(sights_.size(), false); hands(false); }
    void hands(bool on) { for (auto& h : bodies_[0].hands) h.on = on; }
    bool vulnerable(int a) const override { return a == 4 ? born_ && !loose_ : a == 12 && loose_ && !struck_ && hits_ < 4; }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 2: change(9); break;
            case 3: change(10); break;
            case 4: if (!loose_) change(PulledOut); break;
            case 5: if (loose_) change(BackIn); break;
            case 6: case 7: case 8: case 9: fired_ = false; change(action - 2); break;
            case 11: if (!born_) { born_ = true; change(Wait); } break;
            case 12:
                if (struck_ || hits_ >= 4) break;
                puppets_[1].play(own_clips_[1 + hits_]);
                struck_ = true;
                ++hits_;
                break;
            case 14: reset(w); break;
            default: break;
        }
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return loose_;
            case 2: case 3: return damage_[p - 2];
            case 4: return alive_;
            case 5: return struck_;
            default: return 0;
        }
    }
    // Orig: EvilTwin.exe 0x0046B680
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        if (p != 4 || bool(v) == alive_) return;
        alive_ = v;
        deactivate(w);
        for (const Body& b : bodies_) w.show(b.root, false);
    }
    void change(int s) {
        const bool first = state_ == None;
        state_ = s;
        hands(s >= StrikeA && s <= StrikeC);
        if (s == Loose) looseFor_ = 0;
        if (s == BackIn) loose_ = false;
        if (s == Wait) {
            struck_ = false;
            if (puppets_[1].clip != own_clips_[Still]) puppets_[1].play(own_clips_[Still]);
        }
        if (s < 11 && clips_[s] >= 0) puppets_[0].play(clips_[s], !first);
    }
    // Orig: EvilTwin.exe 0x0046AED0
    void scarecrow(World& w) {
        Puppet& p = puppets_[1];
        for (int i = 0; i < 3; ++i) {  // it loses an arm, the other, and its head
            if (hits_ <= i || p.clip != own_clips_[2 + i] || p.fade < 1 || p.at <= hitFrames_[i] || limbs_[i] < 0) continue;
            w.show(limbs_[i], false);
            if (i < 2) continue;
            alive_ = false;
            deactivate(w);
            return;
        }
        if (struck_ && hits_ != 4 && p.clip != own_clips_[Still] && p.done()) {
            change(PulledOut);
            p.play(own_clips_[Still]);
        }
    }
    void onStep(World& w) override {
        Body& b = bodies_[0];
        const Puppet& p = puppets_[0];
        const auto turn = [&](Vec3 to) { turnTo(b, to, 2, 1.5f, w.dt); };
        heroSpeed_ = heroAt_ && w.dt > 0 && length(w.hero - *heroAt_) < 100 ? (w.hero - *heroAt_) * (1 / w.dt) : Vec3{};
        heroAt_ = w.hero;
        switch (state_) {
            case PulledOut: if (p.done()) { loose_ = true; change(Loose); } break;
            case Loose:
                timer_ = 0;
                turn(w.hero);
                looseFor_ += w.dt;
                if (looseFor_ > looseTime_) change(BackIn);
                break;
            case BackIn: if (p.done()) change(Wait); break;
            case StrikeA: case StrikeB: case StrikeC:
                for (int h = 0; h < 2; ++h)
                    if (handsTouch(b, w, h)) happen(1 + h);
                if (p.done()) change(Wait);
                break;
            case Throw:
                timer_ = 0;
                turn(w.hero + heroSpeed_ * w.dt);
                if (!fired_ && p.fade >= 1 && p.at > throwFrom_ && p.at < throwTo_) { fired_ = true; blow(w, generators_); }
                if (p.done()) change(Wait);
                break;
            case Wait:
                turn(w.hero);
                if (seen(0)) change(StrikeA);
                else if (seen(1)) change(StrikeB);
                else if (seen(2)) change(StrikeC);
                else if (seen(3)) {
                    timer_ += w.dt;
                    if (timer_ >= wait_) { fired_ = false; change(Throw); }
                }
                break;
            default: break;
        }
        if (hit(w, generators_)) happen(3);
        for (std::size_t i = 0; i < sights_.size(); ++i)
            seen_[i] = w.alive && sights_[i].sees(b.position, b.direction, w.hero, w.collision);
        scarecrow(w);
    }
    bool seen(std::size_t i) const { return i < seen_.size() && seen_[i]; }
    void onPose(original::Scene& scene, float) const override {
        if (!born_ || skull_ < 0) return;
        Mat4 m = worldOf(scene, skull_);  // it stands on his skull
        const Vec3 at = transformPoint(above_, m);
        for (int a = 0; a < 3; ++a) m.m[3][a] = at[a];
        put(scene, bodies_[1].root, m);
    }

    int clips_[11] = {}, own_clips_[Clips] = {}, limbs_[3] = {-1, -1, -1}, skull_ = -1, hits_ = 0;
    float hitFrames_[3] = {}, looseTime_ = 0, wait_ = 0, throwFrom_ = 0, throwTo_ = 0, timer_ = 0, looseFor_ = 0;
    Vec3 above_, heroSpeed_;
    std::optional<Vec3> heroAt_;
    std::uint32_t damage_[2] = {};
    std::vector<Sight> sights_;
    std::vector<bool> seen_;
    std::vector<int> generators_;
    bool loose_ = false, struck_ = false, born_ = false, fired_ = false, alive_ = true;
};
}  // namespace

std::unique_ptr<Boss> createArchiboldo(const BossParts& p, int object) {
    auto b = std::make_unique<Archiboldo>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
