#include <algorithm>
#include <cmath>
#include <optional>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// The last Evil Cyprien, on a field of six by six platforms. He and Cyprien take turns to
// throw; what is hit burns for good. He jumps on when his platform burns, and is beaten
// when no platform next to him is left; the same goes for Cyprien.
// Orig: EvilTwin.exe 0x00461280 (step), 0x00461920 (states), 0x00462200 (change of state),
// 0x004624C0, 0x004629E0 (which platform), 0x004633D0 (it burns), 0x004604A0 (load)
class Master final : public Boss {
public:
    using Boss::Boss;
    enum { Stand, Jump, Throw, None = 6 };
    static constexpr int kSide = 6, kCells = kSide * kSide;

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("aec3");
        Body b;
        const auto clips = p.ids(fourcc("CAN\xC9"));
        const auto generators = p.ids(fourcc("CGE\xCE")), cells = p.ids(fourcc("CMS\xC8"));
        if (!p.body(0, b) || clips.size() < 3 || cells.size() < std::size_t(kCells) || generators.size() < std::size_t(3 + kCells)) return false;
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 3; ++i) clips_[i] = q->find(clips[i]);
        bodies_.push_back(b);
        puppets_.push_back(std::move(*q));
        ready_ = p.generators({generators[0], generators[1]});
        shot_ = p.generators({generators[2]});
        for (int i = 0; i < kCells; ++i) {
            Cell& c = cells_[i];
            c.node = p.scene.findAttached(cells[std::size_t(i)]);
            if (c.node < 0) return false;
            c.fire = p.generators({generators[std::size_t(3 + i)]});
            int child = 0;  // the light of its fire is always the second below it
            for (std::size_t n = 0; n < p.scene.nodes.size(); ++n)
                if (p.scene.nodes[n].parent == c.node && child++ == 1)
                    for (std::size_t k = 0; k < p.scene.lamps.size(); ++k)
                        if (p.scene.lamps[k].node == int(n)) c.lamp = int(k);
            touched_.push_back(c.node);
        }
        for (std::size_t i = 0; i < 2; ++i) { readyAt_[i] = p.object.f32(a, 12 + i); throwAt_[i] = p.object.f32(a, 16 + i); jumpAt_[i] = p.object.f32(a, 98 + i); }
        turnBase_ = p.object.f32(a, 18);
        turnMore_ = p.object.f32(a, 19) / 2;
        pause_ = p.object.f32(a, 24);
        turnTime_ = p.object.f32(a, 25);
        above_ = p.object.f32(a, 100);
        const auto* mover = p.part(fourcc("CMV\xD4"), p.object.reference(fourcc("CMV\xD4")));
        gravity_ = mover->f32(fourcc("cmvt"), 11);
        return true;
    }
    void filmed(const Vec3* at, const Vec3* direction) override {  // he drops in from above
        const Vec3 d = direction ? normalize(Vec3{direction->x, direction->y, 0}) : bodies_[0].direction;
        bodies_[0].put(at ? *at : bodies_[0].position, length(d) > 0.5f ? d : bodies_[0].direction);
        fall_ = 0;
        stands_ = false;
    }
    // Orig: EvilTwin.exe 0x00463680
    void heroRestarted(World& w) override {
        if (state_ == None || !active_) return;
        int best = -1, most = 0;
        for (int i = 0; i < kCells; ++i) {
            if (cells_[i].burnt || i == ownCell_) continue;
            int sum = 0;
            around(i, [&](int k) { if (!cells_[k].burnt) sum += weight(k); });
            if (sum > most) { most = sum; best = i; }
        }
        if (best < 0) {  // everything burns: his own platform goes out
            best = std::max(heroCell_, 0);
            burn(w, best, false);
        }
        w.placeHero = surface(w, best) + Vec3{0, 0, 5};
        heroCell_ = best;
        onFire_ = turn_ = false;
        time_ = 0;
    }

private:
    struct Cell { int node = -1, lamp = -1; std::vector<int> fire; bool burnt = false; };

    // Orig: EvilTwin.exe 0x00463AC0
    void onReset(World& w) override {
        state_ = None;
        turn_ = alive_ = true;
        burned_ = onFire_ = false;
        heroCell_ = ownCell_ = target_ = -1;
        time_ = fall_ = 0;
        quiet(w, ready_);
        quiet(w, shot_);
        for (int i = 0; i < kCells; ++i) burn(w, i, false);
        bodies_[0].put(bodies_[0].start, bodies_[0].startDirection);
        puppets_[0].hold(clips_[Stand], false);
    }
    void onDeactivate(World& w) override { quiet(w, ready_); quiet(w, shot_); }
    int target() const override { return alive_ && !turn_ && ownCell_ >= 0 ? cells_[ownCell_].node : -1; }
    void onAct(int action, std::uint32_t, World& w) override {
        if (action == 2) reset(w);
        if (action != 5) return;  // 0x00463BC0
        heroCell_ = cellOf(w, w.hero, w.standingOn);
        ownCell_ = cellOf(w, bodies_[0].position, -1);
        time_ = 0;
        change(Throw, w);
        wasReset_ = true;  // the rules hear whose turn it is, though that did not change
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return alive_;
            case 2: return turn_;
            case 3: return onFire_;
            case 4: return std::uint32_t(state_);
            case 5: return burned_;
            default: return 0;
        }
    }
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        if (p == 1) alive_ = v;
    }

    // Orig: EvilTwin.exe 0x004DE1D4 (table), 0x00463360: the middle is worth most
    static int weight(int cell) {
        constexpr int k[3][3] = {{11, 16, 19}, {16, 23, 27}, {19, 27, 32}};
        const auto fold = [](int i) { return std::min(i, kSide - 1 - i); };
        return k[fold(cell / kSide)][fold(cell % kSide)];
    }
    template <class F> static void around(int cell, F f) {  // itself and its neighbours
        for (int y = -1; y < 2; ++y)
            for (int x = -1; x < 2; ++x) {
                const int r = cell / kSide + y, c = cell % kSide + x;
                if (r >= 0 && r < kSide && c >= 0 && c < kSide) f(r * kSide + c);
            }
    }
    static Vec3 place(const World& w, int node) {
        const auto& m = w.scene.nodes[std::size_t(node)].world.m;
        return {m[3][0], m[3][1], m[3][2]};
    }
    // Orig: EvilTwin.exe 0x00462CB0
    int cellOf(const World& w, Vec3 at, int standingOn) const {
        int best = 0;
        float least = 1e30f;
        for (int i = 0; i < kCells; ++i) {
            if (standingOn >= 0 && w.scene.isBelow(standingOn, cells_[i].node)) return i;
            const Vec3 off = at - place(w, cells_[i].node);
            if (const float d = dot(off, off); d < least) { least = d; best = i; }
        }
        return best;
    }
    // What of a platform, or of any (-1), is below a point; within 40 m.
    std::optional<Vec3> below(const World& w, Vec3 from, int cell) const {
        constexpr float kFar = 4000;
        float least = kFar;
        if (w.collision)
            for (const auto& m : w.collision->movers) {
                const auto of = [&](const Cell& c) { return w.scene.isBelow(m.node, c.node); };
                if (cell >= 0 ? !of(cells_[cell]) : std::none_of(cells_, cells_ + kCells, of)) continue;
                if (const MeshHit h = m.mesh->cast(from * 0.01f - m.offset, {0, 0, -1}, least * 0.01f, 0); h.hit) least = h.distance * 100;
            }
        if (least >= kFar) return std::nullopt;
        return from - Vec3{0, 0, least};
    }
    // The top of a platform, seen from above.
    Vec3 surface(const World& w, int cell) const {
        const Vec3 at = place(w, cells_[cell].node);
        return below(w, at + Vec3{0, 0, 2500}, cell).value_or(at + Vec3{0, 0, 1500});
    }
    void burn(World& w, int cell, bool on) {
        Cell& c = cells_[cell];
        c.burnt = on;
        on ? blow(w, c.fire) : quiet(w, c.fire);
        if (c.lamp < 0) return;
        original::SceneLight& l = w.scene.lamps[std::size_t(c.lamp)];
        l.on = on;
        w.show(l.node, on);
    }
    // Orig: EvilTwin.exe 0x004633D0
    void strike(World& w, int cell) {
        if (cells_[cell].burnt) return;
        ownCell_ = cellOf(w, bodies_[0].position, -1);
        burn(w, cell, true);
        burned_ = true;
        if (cell == ownCell_) change(Jump, w);
    }
    void strikeAt(World& w, const std::vector<int>& nodes) {
        for (const int n : nodes)
            for (int i = 0; i < kCells; ++i)
                if (w.scene.isBelow(n, cells_[i].node)) strike(w, i);
    }
    void change(int s, World& w) {
        const bool first = state_ == None;
        const bool jumping = puppets_[0].clip == clips_[Jump] && puppets_[0].playing && !puppets_[0].done();
        state_ = s;
        prepared_ = thrown_ = false;
        if (jumping) return;
        ended_ = false;
        if (s == Jump) {
            int best = -1, most = 0;
            around(ownCell_, [&](int k) {
                if (k != ownCell_ && k != heroCell_ && k != target_ && !cells_[k].burnt && weight(k) > most) { most = weight(k); best = k; }
            });
            if (best < 0) {
                alive_ = false;
                return deactivate(w);
            }
            landed_ = false;
            from_ = bodies_[0].position;
            to_ = surface(w, best) + Vec3{0, 0, above_};
        } else if (s == Throw) {
            heroCell_ = cellOf(w, w.hero, w.standingOn);
            int best = -1, most = 0;
            around(heroCell_, [&](int k) {
                if (k != target_ && !cells_[k].burnt && weight(k) > most) { most = weight(k); best = k; }
            });
            // Without one left the original aims at the origin of the level, so at the nearest platform to it.
            target_ = best >= 0 ? best : cellOf(w, {}, -1);
            aim_ = surface(w, target_);
        }
        puppets_[0].play(clips_[s], !first);
    }
    // Orig: EvilTwin.exe 0x004613D0: so fast, and so steep that it comes down on the target
    void lob(World& w) {
        for (const int g : shot_) {
            const auto& e = *w.particles[g].emitter;
            const Mat4 frame = e.node >= 0 ? w.scene.nodes[std::size_t(e.node)].world : Mat4::identity();
            const Vec3 to = aim_ - Vec3{frame.m[3][0], frame.m[3][1], frame.m[3][2]};
            const float speed = std::hypot(e.velocity.x, e.velocity.y), far = std::hypot(to.x, to.y);
            if (speed <= 0 || far <= 0) continue;
            const Vec3 v{to.x / far * speed, to.y / far * speed, to.z / far * speed - far / speed * e.acceleration.z * 0.5f};
            w.particles.setVelocity(g, e.speedTurns ? transformVector(v, affineInverse(frame)) : v);
        }
    }
    void onStep(World& w) override {
        if (state_ == None) return;
        const Puppet& p = puppets_[0];
        const bool ended = p.done();
        ended_ = ended_ || ended;
        time_ += w.dt;  // 0x00461EF0
        if (ended_) {
            if (turn_ ? time_ > turnTime_ : time_ > pause_) {
                turn_ = !turn_;
                time_ = 0;
                if (state_ != Jump) change(turn_ ? Throw : Stand, w);
            }
        }
        const auto within = [&](const float (&f)[2]) { return p.fade >= 1 && p.at > f[0] && p.at < f[1]; };
        if (state_ == Throw) {
            if (!within(readyAt_)) quiet(w, ready_);
            else if (!std::exchange(prepared_, true)) blow(w, ready_);
            if (!within(throwAt_)) quiet(w, shot_);
            else if (!std::exchange(thrown_, true)) { lob(w); blow(w, shot_); }
        } else {
            quiet(w, ready_);
            quiet(w, shot_);
        }
        if (ended && p.done()) {  // 0x00461920
            if (state_ == Jump) {
                ownCell_ = cellOf(w, bodies_[0].position, -1);
                change(cells_[ownCell_].burnt ? Jump : turn_ ? Throw : Stand, w);
            } else if (state_ == Throw) {
                change(time_ < turnTime_ - 2 ? Throw : Stand, w);
            }
        }
        if (!active_) return;
        move(w);
        for (const int g : shot_) {  // 0x00461FB0
            strikeAt(w, w.particles[g].struckNodes);
            if (w.particles[g].struckHero && w.alive) {
                happen(0);
                strike(w, heroCell_);
            }
        }
        strikeAt(w, w.struck);
    }
    // Orig: EvilTwin.exe 0x00461A50
    void move(World& w) {
        Body& b = bodies_[0];
        Vec3 towards = aim_;
        bool flies = false;
        if (state_ == Jump) {
            towards = to_;
            if (puppets_[0].clip == clips_[Jump] && puppets_[0].fade >= 1 && puppets_[0].at >= jumpAt_[0] && !landed_) {
                flies = true;
                stands_ = false;
                fall_ = 0;
                const float t = std::min((puppets_[0].at - jumpAt_[0]) / jumpAt_[1], 1.0f);
                const Vec3 way = to_ - from_;
                b.position = from_ + way * t + Vec3{0, 0, length(way) * 0.3f * std::sin(kPi * t)};
                landed_ = t >= 1;
            }
        }
        if (!flies)
            if (const auto floor = below(w, b.position + Vec3{0, 0, 150}, -1)) {
                fall_ += gravity_ * w.dt;
                b.position.z += fall_ * w.dt;
                // The platforms float up and down: once he stands he goes along.
                if (b.position.z <= floor->z || (stands_ && b.position.z < floor->z + 30)) { b.position.z = floor->z; fall_ = 0; stands_ = true; }
                else stands_ = false;
            }
        turnTo(b, towards, turnBase_, turnMore_, w.dt);
        if (w.standingOn < 0) return;
        heroCell_ = cellOf(w, w.hero, w.standingOn);
        if (cells_[heroCell_].burnt) onFire_ = true;
    }

    int clips_[3] = {}, heroCell_ = -1, ownCell_ = -1, target_ = -1;
    Cell cells_[kCells];
    std::vector<int> ready_, shot_;
    float readyAt_[2] = {}, throwAt_[2] = {}, jumpAt_[2] = {}, turnBase_ = 0, turnMore_ = 0, pause_ = 15, turnTime_ = 5, above_ = 0, time_ = 0, gravity_ = 0, fall_ = 0;
    bool turn_ = true, alive_ = true, burned_ = false, onFire_ = false, prepared_ = false, thrown_ = false, ended_ = false, landed_ = false, stands_ = false;
    Vec3 from_, to_, aim_;
};
}  // namespace

std::unique_ptr<Boss> createMaster(const BossParts& p, int object) {
    auto b = std::make_unique<Master>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
