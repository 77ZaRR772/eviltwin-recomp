#include "game/hero_effects.h"

#include <algorithm>
#include <string>

namespace et {
namespace {
// 300 hundredths of a second after the last touch. Orig: EvilTwin.exe 0x004A3C6D (set), 0x004AC41D (over)
constexpr float kBurns = 3;
constexpr const char* kFire[] = {"FX.Fire", "FX.Smoke", "FX.FireBut"};
constexpr const char* kOthers[] = {"FX.Glagla1", "FX.Glagla2", "FX.RondsRiv", "FX.Ble", "FX.Fleurs"};
}  // namespace

HeroEffects::HeroEffects(const original::Scene& hero) : scene_(&hero), particles_(hero) {}

int HeroEffects::find(std::string_view name) const {
    const original::SceneEmitter* e = scene_ ? scene_->findEmitter(name) : nullptr;
    return e && e->node >= 0 ? particles_.find(e->id) : -1;
}
void HeroEffects::show(std::string_view name, bool on) {
    const int g = find(name);
    if (g < 0) return;
    if (!on) {
        if (particles_[g].on && !particles_[g].ending) particles_.off(g);
        return;
    }
    if (!particles_[g].on || particles_[g].ending) particles_.on(g);
    particles_.suspend(g, false);
}
void HeroEffects::burst(std::string_view name) {
    if (const int g = find(name); g >= 0) particles_.burst(g), particles_.suspend(g, false);
}
void HeroEffects::act(int action, bool super) {
    const std::string who = super ? "SCyp." : "PCyp.";
    // What stops, stops for both of him.
    const auto stop = [&](const char* name) { for (const char* w : {"PCyp.", "SCyp."}) show(std::string(w) + name, false); };
    switch (action) {
        case 5: case 6: case 30:  // a shock. Orig: EvilTwin.exe 0x004A4760; over with the time that nothing hurts him, 0x004AA001
            shocked_ = true;
            show(who + "FX.TraceNoir", true);
            show(who + "FX.Etincelle", true);
            break;
        case 31: shocked_ = false; stop("FX.TraceNoir"); stop("FX.Etincelle"); break;
        case 32: show(who + "FX.Glagla1", true); show(who + "FX.Glagla2", true); break;
        case 33: stop("FX.Glagla1"); stop("FX.Glagla2"); break;
        case 34: show(who + "FX.Fire", true); show(who + "FX.Smoke", true); fire_ = kBurns; break;
        case 35: show(who + "FX.FireBut", true); fire_ = kBurns; break;
        case 36: burst(who + "FX.GouttdsVin"); burst(who + "FX.RondsVin"); break;
        case 37: show(who + "FX.RondsRiv", true); break;
        case 38: stop("FX.RondsRiv"); break;
        case 39: if (!super) show("PCyp.FX.Ble", true); break;
        case 40: stop("FX.Ble"); break;
        case 41: if (!super) show("PCyp.FX.Fleurs", true); break;
        case 42: stop("FX.Fleurs"); break;
        default: break;
    }
}
// Orig: Cyprien.Sco, "PCyp.Ani.StopG.Imp -> Gen.Frein", "SCyp.Val.Fast -> Fast1 | Fast2 | Snd", "SCyp.Ani.Flap.Up -> SCyp.Gen.Vol",
// "SCyp.Comp.Atk1 -> PhotonG | D", "SCyp.Ani.Atk2.Grd.Imp.Frm9 -> FB.Fire | FB.Prep", "SCyp.Ani.Atk2.Grd.Imp ! -> SCyp.FB.Grow"
void HeroEffects::follow(const Doing& d, float dt) {
    constexpr float kPrepared = 9 / 30.0f;  // frame 9
    winding_ = d.super && d.winding ? winding_ + dt : 0;
    show("PCyp.Frein", d.braking && !d.super);
    show("SCyp.Frein", d.braking && d.super);
    for (const char* n : {"SCyp.Fast1", "SCyp.Fast2"}) show(n, d.super && d.charging);
    for (const char* n : {"SCyp.Vol", "SCyp.Shadow"}) show(n, d.super && d.floating);
    for (const char* n : {"SCyp.PhotonG", "SCyp.PhotonD"}) show(n, d.super && d.ray);
    for (const char* n : {"SCyp.FB.Fire", "SCyp.FB.Prep"}) show(n, winding_ >= kPrepared);
    show("SCyp.FB.Grow", d.super && d.winding && d.wound);
}
void HeroEffects::quiet() {
    fire_ = 0;
    act(31, false);
    follow({}, 0);
    for (const std::string who : {"PCyp.", "SCyp."}) {
        for (const char* n : kFire) show(who + n, false);
        for (const char* n : kOthers) show(who + n, false);
    }
}
void HeroEffects::clear() {
    fire_ = 0;
    shocked_ = false;
    winding_ = 0;
    particles_.clear();
}
void HeroEffects::step(const Mat4& place, float dt) {
    if (!scene_) return;
    if (fire_ > 0 && (fire_ -= dt) <= 0) {
        fire_ = 0;
        for (const std::string who : {"PCyp.", "SCyp."})
            for (const char* n : kFire) show(who + n, false);
    }
    particles_.setBase(place);
    particles_.step(*scene_, nullptr, nullptr, dt);
}
}  // namespace et
