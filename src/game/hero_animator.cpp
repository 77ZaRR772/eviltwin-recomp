#include "game/hero_animator.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace et {
using original::AnimationSet;
namespace {
const AnimationSet& setWith(const std::vector<AnimationSet>& sets, std::string_view clip) {
    for (const AnimationSet& s : sets)
        if (s.findClip(clip) >= 0) return s;
    throw std::runtime_error("animation not found: " + std::string(clip));
}
// Ground speed at which the feet do not slide, measured from the foot that is
// on the floor, in m/s.
constexpr float kWalkSpeed = 1.2f, kTrotSpeed = 3.1f, kRunSpeed = 5.0f;
}  // namespace

HeroAnimator::HeroAnimator(const std::vector<AnimationSet>& sets, const original::Scene& scene, bool super)
    : body_(setWith(sets, super ? "ZzGrd.run" : "ZzGrdRun")), sling_(setWith(sets, "AtkBnd")),
      bodyBinding_(body_, scene), slingBinding_(sling_, scene), super_(super) {
    const auto need = [](const AnimationSet& s, std::string_view name) {
        const int i = s.findClip(name);
        if (i < 0) throw std::runtime_error("animation not found: " + std::string(name));
        return i;
    };
    const auto b = [&](std::string_view n) { return need(body_, n); };
    idle_ = b(super ? "ZzGrd.std1" : "ZzGrdStd.Max.Norm");
    // The five of each of his shapes, as his object lists them in Cyprien.Sco.
    const char* const still[2][5] = {{"- Cyp.Std.Shoot -", "- Cyp.Std.Siffle -", "- Cyp.Std.Left -", "- Cyp.Std.LeftRight -", "- Cyp.Std.Right -"},
                                     {"- Std.Super -", "- Std.Left -", "- Std.Right -", "- Std.Tape -", "- Std.LeftRight -"}};
    for (const char* name : still[super])
        if (const int i = body_.findClip(name); i >= 0) fidgets_.push_back(i);
    walk_ = b(super ? "ZzGrd.tro" : "ZzGrdWlk.Max.Norm");
    trot_ = b(super ? "ZzGrd.tro" : "ZzGrdTro");
    run_ = b(super ? "ZzGrd.run" : "ZzGrdRun");
    fall_ = b(super ? "- Chute.Bcl -" : "- CypCht.Min.Bcl -");
    // SuperCyp does not hang from edges.
    hangStart_ = super ? idle_ : b("- CypAccImp -");
    hang_ = super ? idle_ : b("- CypAccStd -");
    climb_ = super ? idle_ : b("- CypAccUp -");
    climbEnd_ = super ? idle_ : b("- CypAccRcp -");
    if (super) {
        charge_ = b("- Chrg.Bcl -");
        dive_ = b("- Rodeo.Bcl -");
        dived_ = b("- Rodeo.Rcp -");
        flap_ = b("- FlapFlap.Up -");
        flapEnd_ = b("- FlapFlap.Rcp -");
        const char* names[3] = {"- Atk1.Imp -", "- Atk1.Bcl -", "- Atk1.Rcp -"};
        for (int i = 0; i < 3; ++i) ray_[i] = b(names[i]);
        special_ = {dive_, dived_, flap_, flapEnd_, ray_[0], ray_[1], ray_[2]};
    } else {
        stomp_[0] = b("- CypRodA -");
        stomp_[1] = b("- CypRodA.Bcl -");
        bounce_[0] = b("- CypRodR -");
        bounce_[1] = b("- CypRodR.Bcl -");
        recoverStomp_ = b("- CypRodS -");
        const char* names[2][5] = {{"- CypEscStdD.Bcl -", "- CypEscUpD2G.Bcl -", "- CypEscDwnD2G.Bcl -", "- CypVarDD.Bcl -", "- CypvarDG.Bcl -"},
                                   {"- CypEscStdG.Bcl -", "- CypEscUpG2D.Bcl -", "- CypEscDwnG2D.Bcl -", "- CypVarGD.Bcl -", "- CypVarGG.Bcl -"}};
        for (int h = 0; h < 2; ++h)
            for (int i = 0; i < 5; ++i) special_.push_back(wall_[h][i] = b(names[h][i]));
        for (const int i : {stomp_[0], stomp_[1], bounce_[0], bounce_[1], recoverStomp_}) special_.push_back(i);
    }
    // Orig: Objects/Cyprien.Sco; from behind SuperCyp has no recovery of his own.
    hurt_[0][0] = b(super ? "- HitGen.Frt.Imp -" : "- CypHitGenFrt.Imp -");
    hurt_[0][1] = b(super ? "- HitGen.Bck.Imp -" : "- CypHitGenBck.Imp -");
    const auto may = [&](std::string_view name, int instead) { const int i = body_.findClip(name); return i < 0 ? instead : i; };
    hurt_[1][0] = may(super ? "- HitElec.Frt.Imp -" : "- CypHitElecFrt.Imp -", hurt_[0][0]);
    hurt_[1][1] = may(super ? "- HitElec.Bck.Imp -" : "- CypHitElecBck.Imp -", hurt_[0][1]);
    stagger_[0] = super ? -1 : body_.findClip("- CypHitHeadUp.Min -");
    stagger_[1] = super ? -1 : body_.findClip("- CypHitBodyFrt.Min -");
    const char* const wounds[3] = {"Max", "Med", "Low"};
    for (int i = 0; i < 3; ++i) {
        const std::string tail = std::string(".") + wounds[i] + ".Norm";
        stands_[i] = super ? idle_ : may("ZzGrdStd" + tail, idle_);
        walks_[i] = super ? walk_ : may("ZzGrdWlk" + tail, walk_);
        runs_[i] = super ? run_ : may("ZzGrdRun" + tail, run_);
    }
    run_ = runs_[0];
    die_[0] = body_.findClip(super ? "- Die -" : "- CypDie -");
    die_[1] = super ? die_[0] : body_.findClip("- CypWat.Die.Imp -");
    die_[2] = body_.findClip(super ? "- Cht.Inf.Bcl -" : "- CypCht.Inf.Bcl -");
    if (!super) drown_ = body_.findClip("- CypWat.Die.Bcl -");
    if (super) {
        skid_ = body_.findClip("- Chute.Rcp -");
    } else {
        plunge_ = body_.findClip("- CypCht.Max.Bcl -");
        heavy_ = body_.findClip("- CypCht.Max.Rcp -");
        if (heavy_ >= 0) body_.clips[std::size_t(heavy_)].loop = false;  // once is all that is shown of it
    }
    brake_[0] = b(super ? "- StopG.Imp -" : "- CypStopG.Imp -");
    brake_[1] = b(super ? "- StopG.Bcl -" : "- CypStopG.Bcl -");
    brake_[2] = b(super ? "- StopG.Rcp -" : "- CypStopG.Rcp -");
    recover_[0][0] = b(super ? "- HitGen.Rcp -" : "- CypHitGenFrt.Rcp -");
    recover_[0][1] = b(super ? "- HitGen.Rcp -" : "- CypHitGenBck.Rcp -");
    recover_[1][0] = recover_[1][1] = may(super ? "- HitElec.Rcp -" : "- CypHitElecFrt.Rcp -", recover_[0][0]);
    const char* kinds[3] = {super ? "Zzsost." : "ZzSoStd", super ? "ZzsocG." : "ZzSoRunG", super ? "ZzsocD." : "ZzSoRunD"};
    for (int i = 0; i < 3; ++i) {
        const std::string k = kinds[i];
        crouch_[i] = b(k + "Imp");
        up_[i] = b(k + "Up");
        hold_[i] = b(k + "Bcl");
        land_[i] = b(k + "Rcp");
    }
    const char* aimNames[4] = {"Bnd", "Bcl", "Tir", "Rng"};
    const char* throwNames[4] = {"Imp", "Bcl", "Rcp", "Rcp"};
    for (int i = 0; i < 4; ++i) {
        aimBody_[i] = super ? b(std::string("- Atk1.") + throwNames[i] + " -") : b(std::string("- CypAtk1.") + aimNames[i] + " -");
        aimSling_[i] = need(sling_, std::string("Atk") + aimNames[i]);
    }
    const int chest = scene.findNode(super ? "<VENTRE>" : "PCyp.<VENTRE>");
    for (const std::uint32_t id : body_.targets) {
        int node = -1;
        for (std::size_t i = 0; i < scene.nodes.size(); ++i)
            if (scene.nodes[i].id == id) node = int(i);
        upperBody_.push_back(chest >= 0 && node >= 0 && scene.isBelow(node, chest));
    }
    current_ = idle_;
    update({}, 0);
}

void HeroAnimator::play(int clip, float fade, float startTime) {
    from_ = pose_;
    fade_ = fadeLength_ = fade;
    current_ = clip;
    time_ = startTime;
    ended_ = false;
    events_.push_back({Event::Started, body_.clips[std::size_t(clip)].name});
}
bool HeroAnimator::finished() const { return time_ >= body_.clips[std::size_t(current_)].duration(); }

// Right in the first half of the cycle, left in the second.
// Orig: Objects/Cyprien.Sco, the "KML" objects that lead to PCyp.Pied.D.* and PCyp.Pied.G.*
void HeroAnimator::steps(float before) {
    const float half = body_.clips[std::size_t(current_)].duration() / 2;
    if (half <= 0 || gait_ == 0) return;
    const float a = std::floor(before / half), b = std::floor(time_ / half);
    if (a == b) return;
    const char* const gaits[4] = {"", "walk", "trot", "run"};
    events_.push_back({int(std::max(a, b)) & 1 ? Event::Left : Event::Right, gaits[gait_]});
}

float HeroAnimator::deathTime(HeroDeath::Way way) const {
    const int clip = way == HeroDeath::Way::None ? -1 : die_[int(way) - 1];
    return clip < 0 ? 0 : body_.clips[std::size_t(clip)].duration();
}

// How he stands and goes tells how he is. Orig: EvilTwin.exe 0x004A8BD0
void HeroAnimator::wounded(int health) {
    const int wounds = health >= 6 ? 0 : health >= 3 ? 1 : 2;
    if (super_ || wounds == wounds_) return;
    const auto change = [&](int& clip, const int (&all)[3]) {
        if (current_ == clip && clip != all[wounds]) {
            const float phase = time_ / std::max(body_.clips[std::size_t(clip)].duration(), 0.01f);
            play(all[wounds], 0.3f, phase * body_.clips[std::size_t(all[wounds])].duration());
        }
        clip = all[wounds];
    };
    change(idle_, stands_);
    change(walk_, walks_);
    change(run_, runs_);
    wounds_ = wounds;
}

int HeroAnimator::locomotion(float speed) {
    constexpr float limits[3] = {0.25f, 2.0f, 4.0f};
    constexpr float margin[3] = {0.05f, 0.2f, 0.25f};  // no flicker between two gaits
    while (gait_ < 3 && speed > limits[gait_] + margin[gait_]) ++gait_;
    while (gait_ > 0 && speed < limits[gait_ - 1] - margin[gait_ - 1]) --gait_;
    const int clips[4] = {idle_, walk_, trot_, run_};
    return clips[gait_];
}

// Every step is played to its end; then the other hand is up, unless he went sideways.
void HeroAnimator::climbs(const Input& in) {
    int step = -1;
    for (int i = 0; i < 5; ++i)
        if (current_ == wall_[hand_][i]) step = i;
    if (step > 0 && !finished()) return;
    if (step == 1 || step == 2) hand_ ^= 1;
    const Vec3 c = in.climbing;
    const int next = c.z == 0 && c.x == 0 ? 0 : std::fabs(c.z) >= std::fabs(c.x) ? (c.z > 0 ? 1 : 2) : (c.x > 0 ? 3 : 4);
    if (step < 0 || next != 0 || step != 0) play(wall_[hand_][next], step < 0 ? 0.12f : 0.06f);
}

void HeroAnimator::update(const Input& in, float dt) {
    using Move = HeroMoves::Move;
    using State = Player::State;
    const float speed = std::hypot(in.velocity.x, in.velocity.y);
    const bool jump = in.jumps != lastJumps_;
    lastJumps_ = in.jumps;
    float rate = 1;
    events_.clear();

    const bool struck = in.hits != lastHits_, holding = in.state == State::Hanging || in.state == State::Climbing || in.state == State::OnWall;
    lastHits_ = in.hits;
    const auto isHurt = [&](const int (&clips)[2][2]) { return current_ == clips[0][0] || current_ == clips[0][1] || current_ == clips[1][0] || current_ == clips[1][1]; };
    wounded(in.health);
    const auto pose = [&](const int (&clips)[2]) {  // a clip and what it ends in
        if (current_ != clips[0] && current_ != clips[1]) play(clips[0], 0.05f);
        else if (current_ == clips[0] && finished()) play(clips[1], 0.05f);
    };
    const auto once = [&](int clip, float fade) { if (current_ != clip) play(clip, fade); };
    if (in.death != HeroDeath::Way::None) {
        const int clip = die_[int(in.death) - 1];
        if (clip >= 0 && current_ != clip && (current_ != drown_ || in.death != HeroDeath::Way::Water)) play(clip, 0.1f);
        else if (in.death == HeroDeath::Way::Water && drown_ >= 0 && current_ == clip && finished()) play(drown_, 0);
        dying_ = true;
    } else if (std::exchange(dying_, false)) {  // back again
        play(idle_, 0);
        jumped_ = false;
        airTime_ = 0;
    } else if (in.state == State::OnWall && !super_) {
        climbs(in);
    } else if (in.move != Move::None) {
        switch (in.move) {
            case Move::Stomp: pose(stomp_); break;
            case Move::Bounce: pose(bounce_); break;
            case Move::Recover: once(recoverStomp_, 0.05f); break;
            case Move::Wait: case Move::Dive: once(dive_, 0.1f); break;
            case Move::Landed: once(dived_, 0.03f); break;
            case Move::Flap: once(flap_, 0.06f); break;
            case Move::FlapEnd: once(flapEnd_, 0.04f); break;
            default: break;
        }
        jumped_ = false;
        airTime_ = 1;
    } else if (in.ray) {
        if (current_ != ray_[0] && current_ != ray_[1]) play(ray_[0], 0.1f);
        else if (finished()) play(ray_[1], 0);
    } else if (in.stunned && !struck && !isHurt(hurt_) && heavy_ >= 0) {
        once(heavy_, 0.05f);
        jumped_ = false;
        airTime_ = 0;
    } else if (struck && !holding) {
        const int part = in.hit == Input::Hit::Head ? 0 : in.hit == Input::Hit::Body ? 1 : -1;
        play(part >= 0 && stagger_[part] >= 0 ? stagger_[part] : hurt_[in.hit == Input::Hit::Shock][in.hitBehind], 0.05f);
    } else if (!holding && !jump && isHurt(hurt_)) {
        const bool shock = current_ == hurt_[1][0] || current_ == hurt_[1][1];
        if (finished()) play(recover_[shock][current_ == hurt_[shock][1]], 0.05f);
    } else if (in.state == State::Ground && !jump && isHurt(recover_) && !finished() && speed < 0.25f) {
        // gets up again, unless he walks away
    } else if (in.state == State::Ground && !jump && current_ >= 0 && (current_ == stagger_[0] || current_ == stagger_[1]) && !finished() && speed < 0.25f) {
        // holds his head or his belly
    } else if (in.state == State::Hanging) {
        if (last_ != State::Hanging) play(hangStart_, 0.08f);
        else if (current_ == hangStart_ && finished()) play(hang_, 0.15f);
    } else if (in.state == State::Climbing) {
        if (last_ != State::Climbing) play(climb_, 0.05f);
    } else if (in.state == State::Air) {
        airTime_ += dt;
        if (jump) {
            jumped_ = true;
            airTime_ = 0;
            if (current_ != crouch_[jumpKind_]) jumpKind_ = speed < 0.3f ? 0 : 1 + (foot_ ^= 1);
            play(up_[jumpKind_], 0.05f);
        } else if (in.plunging && plunge_ >= 0) {
            once(plunge_, 0.15f);
        } else if (special()) {
            play(fall_, 0.15f);
        } else if (jumped_) {
            if (current_ == up_[jumpKind_] && finished()) play(hold_[jumpKind_], 0.1f);
            if (current_ == hold_[jumpKind_] && in.velocity.z < 0 && airTime_ > 1.0f) play(fall_, 0.25f);
        } else if (last_ != State::Climbing && airTime_ > 0.12f && current_ != fall_) {
            play(fall_, 0.2f);
        }
    } else if (in.crouching) {
        if (current_ != crouch_[jumpKind_]) {
            jumpKind_ = speed < 0.3f ? 0 : 1 + (foot_ ^= 1);
            play(crouch_[jumpKind_], 0.03f);
        }
    } else if (in.braking && !(super_ && in.charging)) {
        if (current_ != brake_[0] && current_ != brake_[1]) play(brake_[0], 0.05f);
        else if (current_ == brake_[0] && finished()) play(brake_[1], 0.03f);
    } else if (current_ == brake_[0] || current_ == brake_[1]) {
        play(brake_[2], 0.05f);
    } else if (current_ == brake_[2] && !finished() && speed < 0.01f) {
        // stands up straight again
    } else {
        const bool landed = last_ != State::Ground;
        if (landed && last_ == State::Air && (jumped_ || airTime_ > 0.25f)) events_.push_back({Event::Landed, {}});
        const int want = super_ && in.charging ? charge_ : locomotion(speed);
        const auto isGait = [&](int c) { return c == walk_ || c == trot_ || c == run_ || (super_ && c == charge_); };
        if (landed && last_ == State::Air && (jumped_ || airTime_ > 0.25f) && speed < 1.5f) play(skid_ >= 0 && current_ == fall_ ? skid_ : land_[0], 0.04f);
        else if (landed && current_ == climb_) play(climbEnd_, 0.06f);
        const bool landing = current_ == land_[0] || current_ == climbEnd_ || (fidget_ >= 0 && current_ == fidget_) || current_ == heavy_ || current_ == skid_;
        if (isGait(want)) {
            idleTime_ = 0;
            if (current_ != want) {  // keep the feet in step between two gaits
                const float phase = isGait(current_) ? time_ / body_.clips[std::size_t(current_)].duration() : 0;
                play(want, landed ? 0.08f : 0.15f, phase * body_.clips[std::size_t(want)].duration());
            }
            const float natural = want == walk_ ? kWalkSpeed : want == trot_ ? kTrotSpeed : kRunSpeed;
            rate = std::clamp(speed / natural, 0.5f, 1.8f);
            const Vec3 ahead = directionFrom(in.facing, 0);
            if (dot(ahead, in.velocity) < -0.3f * speed) rate = -rate;  // walking backwards while aiming
        } else if (landing ? finished() : current_ != idle_) {
            play(idle_, 0.18f);
            idleTime_ = 0;
        } else if (current_ == idle_ && !fidgets_.empty() && !in.aiming && (idleTime_ += dt) > 9) {
            dice_ = dice_ * 1664525u + 1013904223u;  // which one, and after how long, are own choices
            fidget_ = fidgets_[(dice_ >> 16) % fidgets_.size()];
            play(fidget_, 0.2f);
            idleTime_ = 0;
        }
        jumped_ = false;
        airTime_ = 0;
    }
    last_ = in.state;

    const original::Clip& clip = body_.clips[std::size_t(current_)];
    const float before = time_;
    time_ += dt * rate;
    if (last_ == State::Ground && (current_ == walk_ || current_ == trot_ || current_ == run_ || (super_ && current_ == charge_))) steps(before);
    if (!clip.loop && !ended_ && finished()) {
        ended_ = true;
        events_.push_back({Event::Ended, clip.name});
    }
    if (clip.loop && clip.duration() > 0) time_ -= std::floor(time_ / clip.duration()) * clip.duration();
    body_.sampleClip(clip, time_, pose_);
    if (fade_ > 0) {
        fade_ = std::max(0.0f, fade_ - dt);
        const float t = fade_ / fadeLength_;
        blend(pose_, from_, t * t * (3 - 2 * t));
    }
    if (in.wheel >= 0) {  // Orig: EvilTwin.exe 0x0045E720 mixes these two for property 63
        const original::Clip& run = body_.clips[std::size_t(run_)];
        wheelTime_ = std::fmod(wheelTime_ + dt, std::max(run.duration(), 0.01f));
        original::Pose moving;
        body_.sampleClip(body_.clips[std::size_t(idle_)], std::fmod(time_, std::max(body_.clips[std::size_t(idle_)].duration(), 0.01f)), pose_);
        body_.sampleClip(run, wheelTime_, moving);
        blend(pose_, moving, std::clamp(in.wheel, 0.0f, 1.0f));
    }
    out_ = pose_;

    // Slingshot: arms and torso only, so he can walk while aiming.
    if (in.aiming && aim_ == 0) { aimPhase_ = 0; aimTime_ = 0; }
    aim_ = std::clamp(aim_ + (in.aiming ? 8.0f : -5.0f) * dt, 0.0f, 1.0f);
    aimTime_ += dt;
    const auto phase = [&](int p) {
        aimPhase_ = p;
        aimTime_ = 0;
        events_.push_back({Event::Started, super_ ? body_.clips[std::size_t(aimBody_[p])].name : sling_.clips[std::size_t(aimSling_[p])].name});
    };
    if (in.shots != lastShots_) phase(2);
    else if (!in.aiming && aimPhase_ < 2) phase(3);
    else if (in.aiming && aimPhase_ == 3) phase(0);
    else if (aimTime_ >= body_.clips[std::size_t(aimBody_[aimPhase_])].duration()) {
        if (aimPhase_ == 0) phase(1);
        else if (aimPhase_ == 2) phase(in.aiming ? 0 : 3);
    }
    lastShots_ = in.shots;
    if (aim_ > 0) {
        original::Pose arms;
        body_.sampleClip(body_.clips[std::size_t(aimBody_[aimPhase_])], aimTime_, arms);
        for (std::size_t i = 0; i < out_.size(); ++i)
            if (!upperBody_[i]) arms[i] = out_[i];
        blend(out_, arms, aim_);
        sling_.sampleClip(sling_.clips[std::size_t(aimSling_[aimPhase_])], aimTime_, slingPose_);
    }
}

void HeroAnimator::apply(original::Scene& scene) const {
    bodyBinding_.apply(out_, scene);
    if (!super_ && !slingPose_.empty()) slingBinding_.apply(slingPose_, scene);
    scene.updateWorld();
}
}  // namespace et
