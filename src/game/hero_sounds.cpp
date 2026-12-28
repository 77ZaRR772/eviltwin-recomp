#include <string>
#include "game/hero_sounds.h"

#include "game/inventory.h"

namespace et {
void HeroSounds::hold(bool& now, bool on, const char* name) {
    if (now == on) return;
    now = on;
    if (on) sounds_.play(name);
    else sounds_.stop(name);
}
void HeroSounds::update(const Input& in, const std::vector<HeroAnimator::Event>& events) {
    using Event = HeroAnimator::Event;
    const bool ground = in.state == Player::State::Ground;
    for (const Event& e : events) {
        if (e.kind == Event::Left || e.kind == Event::Right) {
            const char* side = e.kind == Event::Left ? "G" : "D";  // gauche, droite
            const std::string foot = std::string(in.super ? "SCyp" : "PCyp") + ".Pied." + side;
            sounds_.play(foot + (in.super || e.clip == "run" ? ".Walk/Run" : e.clip == "trot" ? ".Mid" : ".Lent"));
            continue;
        }
        if (e.kind == Event::Landed) {
            // SuperCyp has no sound of his own for it.
            if (!in.super) sounds_.play("PCyp.Pied.GD.So.Rcp");
            continue;
        }
        if (e.clip == "AtkTir" && in.aimed) {  // the other clip that he fires with, seen through his eyes
            sounds_.play("PCyp.LP#2.Tir");
            continue;
        }
        if (in.super && e.clip.starts_with("- Atk1")) continue;  // here those arms throw a fireball, see below
        for (const auto& c : sounds_.bank().clipCues)
            if (c.clip == e.clip && c.atEnd == (e.kind == Event::Ended)) c.stop ? sounds_.stop(c.sound) : sounds_.play(c.sound);
    }
    if (in.jumps != last_.jumps) sounds_.play(in.super ? "SCyp.So.Cri" : "PCyp.So.Cri");
    if (in.flap) sounds_.play("SCyp.Flap");
    if (in.stomp && !in.super) sounds_.play("PCyp.Rodeo.Impact");
    hold(ray_, in.super && in.ray, "SCyp.LN.Tir");
    if (last_.state == Player::State::Climbing && last_.state != in.state) sounds_.play("PCyp.Tete.Acc.Rcp");
    if (in.charging && !charge_) sounds_.play("SCyp.Torse.Charg.Imp");
    hold(charge_, in.super && in.charging && ground, "SCyp.Torse.Charge.Bcl");
    hold(grow_, in.super && in.winding, "SCyp.FB.Grow");
    if (in.super && in.shot) sounds_.play("SCyp.FB.Tir");
    // Orig: Cyprien.Sco, "PCyp.Snd.LP#2.Bnd" and "PCyp.Snd.Snipe"
    hold(string_, in.drawn && in.aimed && !in.super, "PCyp.LP#2.Bnd");
    hold(zoom_, in.zooming && !in.super, "PCyp.Snipe");
    // Orig: Cyprien.Sco, "PCyp/SCyp.Snd.Fire" and "PCyp.Snd.Hit.Fire"
    hold(burn_, in.burning, "PCyp./SCyp.Feu");
    hold(scorch_, in.burning && !in.super, "PCyp.Hit.Fire");
    aimed_ = in.aimed;
    last_ = in;
}
void HeroSounds::impact(const Slingshot::Impact& i) {
    sounds_.playAt(i.kind == ShotKind::Fireball ? "SCyp.FB.Impact" : i.kind == ShotKind::Steph ? "PCyp.ACStef.Impact" : aimed_ ? "PCyp.LP#2.Impact" : "PCyp.LP#1.Impact", i.position);
}
void HeroSounds::struck(Vec3 at, bool dead) { sounds_.playAt(dead ? "SCyp.FB.Impact" : "PCyp.ACStef.Impact", at); }
void HeroSounds::collected(int type) {
    switch (type) {
        case Item::LightHeal: case Item::HeavyHeal: sounds_.play("PCyp.bonus.soinlege_multi"); break;
        case Item::SuperEnergy: sounds_.play("PCyp.bonus.scyp_multi"); break;
        case Item::Life: sounds_.play("PCyp.bonus.up_multi"); break;
        case Item::Vince: sounds_.play("PCyp.bonus.vince_multi"); break;
        case Item::Joce: sounds_.play("PCyp.bonusjoce_multi"); break;
        case Item::Steph: sounds_.play("PCyp.bonussteph_multi"); break;
        case Item::Dave: sounds_.play("PCyp.bonus.dave_multi"); break;
        case Item::Bear: sounds_.play("PCyp.bonus.gene_multi"); break;
        case Item::Save: sounds_.play("PCyp.bonus.save"); break;
        default: sounds_.play("PCyp.jingle.item"); break;
    }
}
void HeroSounds::hurt(bool super, HeroAnimator::Input::Hit hit) {
    // Orig: Cyprien.Sco, "PCyp.Snd.Hit.Gen" and the like
    constexpr const char* kSounds[] = {"PCyp.Hit.Gen", "PCyp.Hit.Elec", "PCyp.Hit.Tete", "PCyp.Hit.Corps"};
    sounds_.play(super ? hit == HeroAnimator::Input::Hit::Shock ? "SCyp.Hit.Elec" : "SCyp.Hit.Gen" : kSounds[int(hit)]);
}
// Orig: Cyprien.Sco, "PCyp.Snd.Dave00" and the like
void HeroSounds::balls(unsigned bits) {
    for (int i = 0; i < 5; ++i) hold(ball_[i], (bits >> i) & 1, ("PCyp.BBDave0" + std::to_string(i) + ".Loop").c_str());
}
void HeroSounds::transform(bool toSuper) { sounds_.play(toSuper ? "PCyp.2SCyp" : "SCyp.2Cyp"); }
void HeroSounds::quiet() {
    hold(charge_, false, "SCyp.Torse.Charge.Bcl");
    hold(grow_, false, "SCyp.FB.Grow");
    hold(ray_, false, "SCyp.LN.Tir");
    hold(string_, false, "PCyp.LP#2.Bnd");
    hold(zoom_, false, "PCyp.Snipe");
    hold(burn_, false, "PCyp./SCyp.Feu");
    hold(scorch_, false, "PCyp.Hit.Fire");
    balls(0);
}
}  // namespace et
