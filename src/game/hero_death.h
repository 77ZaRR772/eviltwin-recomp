#pragma once
#include "game/iris.h"

namespace et {
// What happens between his death and his return: he lies down, sinks or falls, then the iris closes.
// Orig: EvilTwin.exe 0x004A7AF0 (Ground), 0x004A7C20 (Water), 0x004A7E50 (Fall), 0x004A9080 (when it
// is over), and the rules "Cyp / EvilTwin / Fades" in Objects/Cyprien.Sco.
class HeroDeath {
public:
    enum class Way { None, Ground, Water, Fall };
    // `seconds`: of the animation that is shown first. Whoever falls is lost at once.
    void start(Way way, float seconds) { *this = {}; way_ = way; wait_ = way == Way::Fall ? 0 : seconds; }
    void stop() { *this = {}; }
    // True when all is black: he comes back, or the game is over.
    bool step(float dt) {
        if (way_ == Way::None) return false;
        time_ += dt;
        return time_ >= wait_ + Iris::kClosing;
    }
    bool active() const { return way_ != Way::None; }
    Way way() const { return way_; }
    bool shown() const { return active() && time_ >= wait_; }  // the animation has ended
    float closed() const { return shown() ? Iris::closing(time_ - wait_) : 0; }

private:
    Way way_ = Way::None;
    float time_ = 0, wait_ = 0;
};
}  // namespace et
