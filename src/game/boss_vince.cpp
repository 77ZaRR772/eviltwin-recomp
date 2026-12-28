#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// The great black root of Vince. First its two tentacles, then its teeth, then its two
// roots; losing an eye makes it aim worse on that side. "Right" and "left" are those of
// the names in the file. Orig: EvilTwin.exe 0x0046FD00 (step), 0x004706C0 (change of
// state), 0x0046DFD0 (load)
class Vince final : public Boss {
public:
    using Boss::Boss;
    enum { Tentacles, RightTentacleDies, LeftTentacleDies, Mouth, MouthWaits, MouthDies, Roots, RightRootDies, LeftRootDies, ToMouth, ToRoots, Dies, None = 13 };
    enum { TentacleRight, TentacleLeft, MouthShots, RootRight, RootLeft, EyeRight, EyeLeft, Lists };

    std::uint32_t announces() const override { return 0x1fff; }  // 0x0046EBA0

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("avin");
        Body b;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        const auto generators = p.ids(fourcc("CGE\xCE"));
        if (!p.body(0, b) || clips.size() < 12) return false;
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 12; ++i) clips_[i] = q->find(clips[i]);
        b.hands[0].node = b.hands[1].node = -1;
        bodies_.push_back(b);
        puppets_.assign(5, *q);
        constexpr const char* parts[] = {"brasD", "brasG", "raciD", "raciG"};  // what dies apart from the rest
        for (std::size_t i = 0; i < 4; ++i) {
            puppets_[i + 1].restrictTo(p.scene, parts[i]);
            puppets_[i + 1].cues.clear();
        }
        // Per part of it: its life and how many generators it has.
        std::size_t next = 0;
        const auto list = [&](int l, std::uint32_t n) {
            std::vector<std::uint32_t> own;
            for (; n > 0 && next < generators.size(); --n) own.push_back(generators[next++]);
            lists_[l] = p.generators(own);
        };
        for (int l = 0; l < Lists; ++l) {
            if (l < 4) full_[l] = int(p.object.u32(a, 29 + 2 * std::size_t(l)));  // tentacles, teeth, roots, eyes
            list(l, p.object.u32(a, 30 + 2 * std::size_t(l)));
        }
        for (std::size_t i = 0; i < 4; ++i) tentacleFrames_[i] = p.object.f32(a, 43 + i);
        for (std::size_t i = 0; i < 3; ++i) rootFrames_[i] = p.object.f32(a, 47 + i);
        mouthFrame_ = p.object.f32(a, 50);
        const auto teeth = p.ids(fourcc("CNO\xC4"));
        for (std::size_t i = 0; i < 2 && i < teeth.size(); ++i) teeth_[i] = p.scene.findAttached(teeth[i]);
        if (const auto* d = p.part(fourcc("CDE\xD4"), p.object.reference(fourcc("CDE\xD4")))) sight_.emplace(*d);
        return true;
    }

private:
    Puppet& main() { return puppets_[0]; }
    // Orig: EvilTwin.exe 0x0046F520
    void onReset(World& w) override {
        state_ = None;
        looking_ = seen_ = fired_ = shooting_ = fighting_ = teethOpen_ = false;
        toMouth_ = toRoots_ = dying_ = false;
        toRoots_ = true;  // prop 14, as in the original
        alive_ = true;
        damage_[0] = 1;
        damage_[1] = 3;
        damage_[2] = 4;
        for (bool& t : tentacle_) t = false;
        for (bool& t : eye_) t = false;
        for (bool& t : root_) t = false;
        tentacleLife_[0] = tentacleLife_[1] = full_[0];
        teethLife_ = full_[1];
        rootLife_[0] = rootLife_[1] = full_[2];
        eyeLife_[0] = eyeLife_[1] = full_[3];
        silence(w);
        for (int l = 0; l < 5; ++l)
            for (const int g : lists_[l]) { w.particles.aim(g, true); w.particles.lead(g, w.particles[g].emitter->leads); }
        for (Puppet& p : puppets_) { p.clip = -1; p.fade = 1; }
        for (const int t : teeth_)
            if (t >= 0) w.restore(t);
        w.solid(root(), true);
        main().hold(clips_[Tentacles], false);
    }
    void onDeactivate(World& w) override { silence(w); }
    void silence(World& w) {
        for (const auto& l : lists_) quiet(w, l);
    }
    // Orig: EvilTwin.exe 0x0046EF20 and following
    bool vulnerable(int a) const override {
        const bool tentacles = tentacleLife_[0] > 0 || tentacleLife_[1] > 0;
        if (!fighting_) return false;
        if (a == 2 || a == 3) return tentacleLife_[a - 2] > 0;
        if (a == 4) return !tentacles && teethLife_ > 0;
        if (a == 5 || a == 6) return !tentacles && teethLife_ <= 0 && rootLife_[a - 5] > 0;
        return (a == 7 || a == 8) && eyeLife_[a - 7] > 0;
    }
    void onAct(int action, std::uint32_t, World& w) override {
        switch (action) {
            case 2: case 3: {
                const int s = action - 2;
                if (tentacleLife_[s] <= 0 || --tentacleLife_[s] > 0) break;
                tentacle_[s] = false;
                change(s == 0 ? RightTentacleDies : LeftTentacleDies, w);
                if (tentacleLife_[1 - s] <= 0) toMouth_ = teethOpen_ = true;
                break;
            }
            case 4:
                if (teethLife_ <= 0 || tentacleLife_[0] > 0 || tentacleLife_[1] > 0 || --teethLife_ > 0) break;
                teethOpen_ = false;
                change(MouthDies, w);
                break;
            case 5: case 6: {
                const int s = action - 5;
                if (rootLife_[s] <= 0 || teethLife_ > 0 || --rootLife_[s] > 0) break;
                root_[s] = false;
                change(s == 0 ? RightRootDies : LeftRootDies, w);
                if (rootLife_[1 - s] <= 0) dying_ = true;
                break;
            }
            case 7: case 8: {
                const int s = action - 7;
                if (eyeLife_[s] <= 0 || --eyeLife_[s] > 0) break;
                eye_[s] = false;
                quiet(w, lists_[EyeRight + s]);
                // It no longer foresees where he goes.
                for (const int g : lists_[TentacleRight + s]) w.particles.lead(g, false);
                for (const int g : lists_[RootRight + s]) w.particles.lead(g, false);
                if (eyeLife_[1 - s] <= 0)
                    for (const int g : lists_[MouthShots]) w.particles.lead(g, false);
                break;
            }
            case 10: fighting_ = true; break;
            case 11: fighting_ = false; break;
            case 12: reset(w); activate(w); break;
            default: break;
        }
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: case 2: case 3: return std::uint32_t(damage_[p - 1]);
            case 4: return fighting_;
            case 5: return alive_;
            case 6: case 7: return tentacle_[p - 6];
            case 8: case 9: return eye_[p - 8];
            case 10: return teethOpen_;
            case 11: case 12: return root_[p - 11];
            case 13: return toMouth_;
            case 14: return toRoots_;
            case 15: return dying_;
            case 16: return shooting_;
            default: return 0;
        }
    }
    // Orig: EvilTwin.exe 0x00470BD0
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        if (p != 5 || v == std::uint32_t(alive_)) return;
        deactivate(w);
        alive_ = false;
        main().hold(clips_[Dies], true);
        w.solid(root(), false);
    }
    void change(int s, World& w) {
        const bool first = state_ == None;
        state_ = s;
        int over = -1;
        switch (s) {
            case Tentacles: tentacle_[0] = tentacle_[1] = eye_[0] = eye_[1] = true; break;
            case RightTentacleDies: case LeftTentacleDies: ++damage_[0]; over = s - RightTentacleDies; break;
            case RightRootDies: case LeftRootDies: ++damage_[2]; over = 2 + s - RightRootDies; break;
            case MouthWaits: looking_ = true; break;
            case MouthDies: looking_ = seen_ = false; toMouth_ = true; break;
            case Dies: silence(w); break;
            default: break;
        }
        if (over >= 0) puppets_[std::size_t(over) + 1].playOver(main(), clips_[s]);
        else main().play(clips_[s], !first);
    }
    // Where he is: in front, or else to one side (above 0) or behind it.
    struct Place { bool front; float side; bool beside; float ahead; };
    Place where(const World& w) const {
        const Body& b = bodies_[0];
        const float d = facing(b, w.hero), c = side(b, w.hero);
        return {d > 0 && d * d > 0.5f, c, d * d < 0.5f && c != 0, d};
    }
    bool overlaysDone(int first) const {
        for (int i = first; i < first + 2; ++i)
            if (puppets_[std::size_t(i)].clip >= 0 && !(puppets_[std::size_t(i)].fade >= 1 && puppets_[std::size_t(i)].ended)) return false;
        return true;
    }
    void clearOverlays() {
        for (std::size_t i = 1; i < puppets_.size(); ++i) puppets_[i].clip = -1;
    }
    void onStep(World& w) override {
        const Puppet& p = main();
        const bool ended = p.done();
        if (sight_) seen_ = looking_ && w.alive && sight_->sees(bodies_[0].position, bodies_[0].direction, w.hero, w.collision);
        if (teethLife_ < 1 && state_ != MouthDies)
            for (const int t : teeth_)
                if (t >= 0) w.show(t, false);
        const bool may = fighting_ && w.alive;
        const auto shoot = [&](bool one, int first, bool other, int second) {
            if (one) blow(w, lists_[first]);
            if (other) blow(w, lists_[second]);
            fired_ = shooting_ = true;
        };
        const Place at = where(w);
        switch (state_) {
            case Tentacles: case RightTentacleDies: case LeftTentacleDies: {
                const float frame = tentacleFrames_[at.front ? 0 : !at.beside ? 3 : at.ahead > 0 ? 1 : 2];
                if (may && !fired_ && p.fade >= 1 && frame > 0 && p.at > frame)
                    shoot(tentacleLife_[0] > 0 && at.side > 0, TentacleRight, tentacleLife_[1] > 0 && at.side < 0, TentacleLeft);
                if (ended) {
                    state_ = Tentacles;
                    fired_ = shooting_ = false;
                }
                if (tentacleLife_[0] < 1 && tentacleLife_[1] < 1 && ended && overlaysDone(1)) change(ToMouth, w);
                break;
            }
            case Mouth:
                if (ended) {
                    fired_ = shooting_ = false;
                    change(may && seen_ ? Mouth : MouthWaits, w);
                } else if (may && !fired_ && p.fade >= 1 && p.at > mouthFrame_) {
                    shoot(true, MouthShots, false, 0);
                }
                break;
            case MouthWaits: if (may && seen_) { fired_ = false; change(Mouth, w); } break;
            case MouthDies: if (ended) change(ToRoots, w); break;
            case Roots: case RightRootDies: case LeftRootDies: {
                const float frame = rootFrames_[at.beside ? 1 : at.front ? 0 : 2];
                if (may && !fired_ && p.fade >= 1 && frame > 0 && p.at > frame)
                    shoot(rootLife_[0] > 0 && !(at.beside && at.side < 0), RootRight, rootLife_[1] > 0 && !(at.beside && at.side > 0), RootLeft);
                if (ended) {
                    state_ = Roots;
                    fired_ = shooting_ = false;
                }
                if (rootLife_[0] < 1 && rootLife_[1] < 1 && ended && overlaysDone(3)) change(Dies, w);
                break;
            }
            case ToMouth: if (ended) { toMouth_ = false; clearOverlays(); change(MouthWaits, w); } break;
            case ToRoots:
                if (ended) {
                    toRoots_ = false;
                    root_[0] = root_[1] = true;
                    fired_ = false;
                    change(Roots, w);
                }
                break;
            case Dies:
                if (ended) {
                    dying_ = alive_ = false;
                    w.solid(root(), false);
                    deactivate(w);
                }
                break;
            case None: change(Tentacles, w); break;
            default: break;
        }
        for (int l = 0; l < 5; ++l)
            if (hit(w, lists_[l])) happen(0);  // 0x00470A90
    }

    int clips_[12] = {}, full_[4] = {1, 1, 1, 1}, damage_[3] = {}, teeth_[2] = {-1, -1};
    int tentacleLife_[2] = {}, teethLife_ = 0, rootLife_[2] = {}, eyeLife_[2] = {};
    float tentacleFrames_[4] = {}, rootFrames_[3] = {}, mouthFrame_ = 0;
    std::vector<int> lists_[Lists];
    std::optional<Sight> sight_;
    bool looking_ = false, seen_ = false, fired_ = false, shooting_ = false, fighting_ = false, teethOpen_ = false;
    bool toMouth_ = false, toRoots_ = false, dying_ = false, alive_ = true;
    bool tentacle_[2] = {}, eye_[2] = {}, root_[2] = {};
};
}  // namespace

std::unique_ptr<Boss> createVince(const BossParts& p, int object) {
    auto b = std::make_unique<Vince>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
