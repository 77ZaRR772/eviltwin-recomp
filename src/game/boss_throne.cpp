#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
namespace {
// Evil Cyprien on his throne. He faces one of the four statues in turn; the one he faces
// can be thrown at him. With the fourth he is beaten.
// Orig: EvilTwin.exe 0x00464840 (step), 0x004648E0 (states), 0x00465180 (change of state),
// 0x00464DD0 (what he fires), 0x00463E50 (load)
class Throne final : public Boss {
public:
    using Boss::Boss;
    enum { None = 13 };  // 0..3 turns away from a statue, 4..7 faces it, 8..11 is hit by it

    bool load(const BossParts& p) {
        constexpr std::uint32_t a = fourcc("aec2");
        const auto clips = p.ids(fourcc("CAN\xC9"));
        const int node = p.scene.findAttached(p.object.reference(fourcc("CNO\xC4")));
        if (node < 0 || clips.size() < 12) return false;
        auto q = p.puppet(clips[0]);
        if (!q) return false;
        for (std::size_t i = 0; i < 12; ++i) clips_[i] = q->find(clips[i]);
        puppets_.push_back(std::move(*q));
        own_.push_back(node);
        const auto generators = p.ids(fourcc("CGE\xCE"));
        for (std::size_t l = 0, g = 0; l < 4; ++l) {
            for (std::uint32_t n = p.object.u32(a, 12 + 4 * l); n > 0 && g < generators.size(); --n, ++g)
                for (const int k : p.generators({generators[g]})) lists_[l].push_back(k);
            from_[l] = p.object.f32(a, 14 + 4 * l);
            to_[l] = p.object.f32(a, 15 + 4 * l);
        }
        damage_[0] = p.object.u32(a, 32);
        damage_[1] = p.object.u32(a, 33);
        patience_ = p.object.f32(a, 34);
        return true;
    }

private:
    // Orig: EvilTwin.exe 0x00465470
    void onReset(World& w) override {
        state_ = None;
        alive_ = true;
        fallen_ = 0;
        time_ = 0;
        for (bool& f : faces_) f = false;
        cease(w);
        puppets_[0].hold(clips_[0], false);
    }
    void onDeactivate(World& w) override { cease(w); }
    void cease(World& w) {
        for (int l = 0; l < 4; ++l) {
            quiet(w, lists_[l]);
            fires_[l] = false;
        }
    }
    bool vulnerable(int a) const override { return a >= 3 && a <= 6 && faces_[a - 3]; }
    void onAct(int action, std::uint32_t, World& w) override {
        if (action == 2) reset(w);
        else if (action >= 3 && action <= 6 && faces_[action - 3]) change(action + 5, w);
        else if (action == 7) change(0, w);
    }
    std::uint32_t get(int p) const override {
        switch (p) {
            case 0: return active_;
            case 1: return alive_;
            case 2: case 3: return damage_[p - 2];
            case 4: case 5: case 6: case 7: return faces_[p - 4];
            case 8: return fires_[1];
            case 9: return fires_[3];
            case 10: return fires_[0];
            case 11: return fires_[2];
            default: return 0;
        }
    }
    void onSet(int p, std::uint32_t v, World& w) override {
        if (p == 0) v ? activate(w) : deactivate(w);
        if (p == 1) alive_ = v;
    }
    void change(int s, World& w) {
        const bool first = state_ == None;
        state_ = s;
        if (s < 4) {
            faces_[s] = false;
        } else {
            time_ = 0;
            if (s < 8) faces_[s - 4] = true;
            else { ++fallen_; cease(w); }
        }
        puppets_[0].play(clips_[s], !first);
    }
    void onStep(World& w) override {
        const bool ended = puppets_[0].done();
        if (hit(w, lists_[1])) happen(0);  // 0x00464BA0
        if (hit(w, lists_[3])) happen(1);
        if (state_ < 4) {
            if (ended) change(4 + (state_ + 1) % 4, w);
        } else if (state_ < 8) {
            for (int l = 0; l < 4; ++l) {
                time_ += w.dt;  // for every list, so it runs four times as fast; as in the original
                if (!fires_[l] && time_ > from_[l] && time_ < to_[l]) {
                    fires_[l] = true;
                    blow(w, lists_[l]);
                } else if (time_ < from_[l] || time_ > to_[l]) {
                    fires_[l] = false;
                    quiet(w, lists_[l]);
                }
            }
            if (time_ > patience_) change(state_ - 4, w);
        } else if (state_ < 12 && ended) {
            if (fallen_ < 4) return change(state_ - 8, w);
            alive_ = false;
            deactivate(w);
        }
    }

    int clips_[12] = {}, fallen_ = 0;
    std::uint32_t damage_[2] = {};
    float from_[4] = {}, to_[4] = {}, patience_ = 60, time_ = 0;
    std::vector<int> lists_[4];
    bool fires_[4] = {}, faces_[4] = {}, alive_ = true;
};
}  // namespace

std::unique_ptr<Boss> createThrone(const BossParts& p, int object) {
    auto b = std::make_unique<Throne>(object);
    return b->load(p) ? std::move(b) : nullptr;
}
}  // namespace et
