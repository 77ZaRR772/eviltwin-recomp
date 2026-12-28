#include "game/character.h"

#include <algorithm>
#include <cctype>

#include "game/combat.h"

namespace et {
using original::fourcc;
using original::LogicObject;
namespace {
constexpr float kMetres = 0.01f;
constexpr Capsule kBody{0.3f, 1.0f};  // own values, for walls and floors
constexpr float kFadeTime = 0.15f;    // own value: between two animations
constexpr float kArrive = 245;        // of a random goal, as the original

// Bits of the first word of "ape5".
enum : std::uint32_t {
    kProbe = 0x8, kHome = 0x4, kStands = 0x200, kWanders = 0x800, kFlees = 0x1000, kReturns = 0x2000,
    kFleesWhenWeak = 0x4000, kAlert = 0x8000, kShoots = 0x10000, kMelee = 0x20000, kCountsAttacks = 0x20000000,
};
// Bits of the last word of "ape6".
enum : std::uint32_t {
    kSlowTurn = 0x8, kOnPath = 0x20, kFewRespawns = 0x400, kSleeps = 0x4000, kFree = 0x10000, kNoJoce = 0x80000, kNoVince = 0x100000,
    kNoShock = 0x200000, kNoTouch = 0x400000, kNoFire = 0x800000, kNoShot = 0x1000000, kFlies = 0x2000000,
    kPathEnds = 0x4000000,
};
Vec3 flat(Vec3 v) { return {v.x, v.y, 0}; }
float yawOf(Vec3 d) { return std::atan2(-d.x, d.y); }
}  // namespace

Sight::Sight(const LogicObject& p) {
    constexpr std::uint32_t d = fourcc("cdet");
    cosMin = p.f32(d, 0);
    cosMax = p.f32(d, 1);
    nearest = p.f32(d, 2);
    farthest = p.f32(d, 3);
    sight = p.u32(d, 5) != 0;
    angle = p.u32(d, 6) != 0;
    distance = p.u32(d, 7) != 0;
    front = p.u32(d, 9) != 0;
    eyes = p.f32(d, 10);
    target = p.f32(d, 11);
    rise = p.u32(fourcc("cde0"), 0) != 0;
    maxRise = p.f32(fourcc("cde1"), 0);
}
// Orig: EvilTwin.exe 0x0041DD80
bool Sight::sees(Vec3 position, Vec3 direction, Vec3 hero, const CollisionWorld* world) const {
    const Vec3 from = position + Vec3{0, 0, eyes}, v = hero + Vec3{0, 0, target} - from;
    const float away = length(v);
    if (distance) {
        if (rise && std::fabs(v.z) > maxRise) return false;
        if (away * away < nearest || away * away > farthest) return false;
    }
    if (angle) {
        const float c = dot(v, direction) / std::max(away, 1.0f) * (front ? 1.0f : -1.0f);
        if (c < cosMin || c > cosMax) return false;
    }
    return !sight || !world || away <= 1 || !world->cast(from * kMetres, v * (1 / away), away * kMetres, 0).hit;
}
int moverNode(const LogicObject& mover, const original::Scene& scene) {
    for (const auto tag : {fourcc("PRUN"), fourcc("MESK"), fourcc("MESH"), fourcc("NODE")})
        if (const std::uint32_t id = mover.u32(tag, 0))
            for (std::size_t i = 0; i < scene.nodes.size(); ++i)
                if (scene.nodes[i].id == id) return int(i);
    return -1;
}
// Orig: EvilTwin.exe 0x00498670 (the same values, written out), 0x0041D4B0 (detectors)
std::optional<Character> Character::create(const original::LogicData& data, int object,
                                           const std::vector<original::AnimationSet>& sets, const original::Scene& scene) {
    const LogicObject& o = data.objects[std::size_t(object)];
    constexpr std::uint32_t a5 = fourcc("ape5"), a6 = fourcc("ape6");
    const auto part = [&](std::uint32_t tag, std::uint32_t id) -> const LogicObject* {
        const auto i = data.parts.find({tag, id});
        return i == data.parts.end() ? nullptr : &i->second;
    };
    const LogicObject* mover = part(fourcc("CMV\xD4"), o.reference(fourcc("CMV\xD4")));
    if (o.external || !mover || o.u32(a5, 1) != StateCount) return std::nullopt;
    Character c;
    c.object_ = object;
    c.seed_ = o.uid | 1;
    c.root_ = moverNode(*mover, scene);
    if (c.root_ < 0) return std::nullopt;

    const auto vec = [](const LogicObject& q, std::uint32_t tag, std::size_t i) { return Vec3{q.f32(tag, i), q.f32(tag, i + 1), q.f32(tag, i + 2)}; };
    const auto state = [](std::uint32_t v) { return v < StateCount ? State(v) : Chase; };
    c.flags_ = o.u32(a5, 0);
    c.acceleration_ = o.f32(a5, 2);
    c.wanderScale_ = o.f32(a5, 3);
    c.wanderCentre_ = vec(o, a5, 4);
    c.turnBase_ = o.f32(a5, 8);
    c.turnMore_ = o.f32(a5, 9);
    c.fullLife_ = std::max(1, int(o.u32(a5, 10)));
    c.touchDamage_ = int(o.u32(a5, 11));
    c.standTime_ = o.f32(a5, 12);
    c.wanderTime_ = o.f32(a5, 13);
    c.fleeTime_ = o.f32(a5, 14);
    c.pauseTime_ = o.f32(a5, 15);
    c.shootTime_ = o.f32(a5, 16);
    c.respawnTime_ = o.f32(a5, 17);
    c.canRespawn_ = o.u32(a5, 18) != 0;
    // How often it may come back; 5 if the file does not say. Orig: EvilTwin.exe 0x0049B044, 0x0049B5A0
    if (o.data.contains(fourcc("ap10"))) c.maxRespawns_ = int(o.u32(fourcc("ap10"), 0));
    c.wanderMode_ = int(o.u32(a5, 19));
    c.onSight_ = state(o.u32(a5, 20));
    c.afterHit_ = state(o.u32(a5, 21));
    for (std::size_t s = 0; s < StateCount; ++s) {
        c.speed_[s] = o.f32(a5, 25 + 4 * s);
        if (o.u32(a5, 27 + 4 * s)) c.speedAnimated_ |= 1u << s;
        c.fps_[s] = o.f32(a5, 28 + 4 * s);
    }
    c.shotFirst_ = o.f32(a5, 109);
    c.shotLength_ = o.f32(a5, 110);
    c.attackDamage_ = int(o.u32(a5, 111));
    c.fleeLife_ = int(o.u32(a5, 112));
    c.home_ = vec(o, a5, 113);
    c.homeReach_ = std::sqrt(std::max(o.f32(a5, 117), 0.0f));
    c.probe_ = o.f32(a5, 120);
    c.joceTime_ = o.f32(a5, 123);
    c.vinceTime_ = o.f32(a5, 124);
    c.loseTime_ = o.f32(a5, 135);
    c.start_ = vec(o, a5, 137);
    c.attacks_ = int(o.u32(a6, 0));
    c.attackPause_ = o.f32(a6, 2);
    c.flags2_ = o.u32(a6, 5);
    c.strikeFirst_ = o.f32(fourcc("ape8"), 0);
    c.strikeLength_ = o.f32(fourcc("ape8"), 1);
    c.immune_ = o.f32(fourcc("ap10"), 1);
    c.sleepDistance_ = std::sqrt(std::max(o.f32(fourcc("ap12"), 0), 0.0f));
    if (const auto t = o.data.find(fourcc("ap14")); t != o.data.end() && t->second.size() >= 8)
        c.tooClose_ = std::sqrt(std::max(o.f32(fourcc("ap14"), t->second.size() / 4 - 1), 0.0f));
    c.flies_ = (c.flags2_ & kFlies) != 0;
    c.floats_ = (c.flags2_ & (kFlies | kFree)) != 0;
    c.shoots_ = o.u32(fourcc("ape7"), 2) != 0;
    c.breath_ = o.f32(a5, 127);

    constexpr std::uint32_t m = fourcc("cmvt");
    c.startDirection_ = normalize(Vec3{mover->f32(fourcc("cmv8"), 0), mover->f32(fourcc("cmv8"), 1), 0});
    if (length(c.startDirection_) < 0.5f) c.startDirection_ = {0, 1, 0};
    c.handRadius_ = mover->f32(m, 20);
    c.hand_ = vec(*mover, m, 33);
    if (const std::uint32_t id = mover->reference(fourcc("CNO\xC4"))) c.handNode_ = scene.findAttached(id);
    if (c.handNode_ < 0) c.handNode_ = c.root_;

    if (const std::uint32_t id = o.reference(fourcc("CVL\xC3")))
        if (const LogicObject* list = part(fourcc("CVL\xC3"), id))
            for (const auto& r : list->references)
                if (const LogicObject* p = r.tag == fourcc("CSO\xCD") ? part(r.tag, r.id) : nullptr)
                    c.path_.push_back({vec(*p, fourcc("csom"), 2), std::sqrt(std::max(p->f32(fourcc("csom"), 0), 0.0f)), int(p->u32(fourcc("csom"), 1))});
    if (c.path_.empty() && c.wanderMode_ == 2) c.flags_ &= ~kWanders;
    if (c.path_.empty()) c.flags2_ &= ~kOnPath;
    // Where it begins. Orig: EvilTwin.exe 0x0049B360
    if (o.u32(a5, 18) == 1) {
        if (c.wanderMode_ != 2) c.start_ = c.wanderCentre_;
        else
            for (const Milestone& p : c.path_)
                if (p.index == int(o.u32(a5, 141))) c.start_ = p.position;
    }

    // Some have no place at all in the file, only a path (own choice: they begin there).
    if (length(c.start_) < 1 && !c.path_.empty()) c.start_ = c.path_.front().position;

    // What it shoots is the first of its generators: with that speed, fall, life and size.
    if (const std::uint32_t id = o.reference(fourcc("CGE\xCE")))
        for (std::size_t i = 0; i < scene.emitters.size(); ++i)
            if (const original::SceneEmitter& e = scene.emitters[i]; e.id == id && length(flat(e.velocity)) > 100)
                c.shot_ = {int(i), length(flat(e.velocity)), std::max(-e.acceleration.z, 0.0f), e.lifetime, e.radius, std::max(e.maxParticles, 1)}, c.blows_ = !e.once;  // no single shots but a stream. Orig: EvilTwin.exe 0x004A0F6E

    // Detectors: to strike, to shoot, to see him.
    std::size_t next = 0;
    const std::size_t strikes = o.u32(a5, 22), shoots = o.u32(a5, 23);
    for (const auto& r : o.references) {
        if (r.tag != fourcc("CDE\xD4")) continue;
        std::vector<Sight>& to = next < strikes ? c.melee_ : next < strikes + shoots ? c.shoot_ : c.see_;
        ++next;
        const LogicObject* p = part(r.tag, r.id);
        if (!p) continue;
        to.emplace_back(*p);
    }

    // Animations: for every state one or more to choose from.
    std::vector<std::uint32_t> ids;
    for (const auto& r : o.references)
        if (r.tag == fourcc("CAN\xC9") || r.tag == fourcc("CBG\xD0")) ids.push_back(r.id);
    const original::AnimationSet* set = nullptr;
    const auto find = [&](std::uint32_t id, const original::AnimationSet& s) {
        Clip k{{-1, -1}, {}};
        const auto clip = [&](std::uint32_t q) {
            for (std::size_t i = 0; i < s.clips.size(); ++i)
                if (s.clips[i].id == q) return int(i);
            return -1;
        };
        k.clips[0] = clip(id);
        for (const auto& b : s.blends)
            if (b.id == id) k = {{clip(b.clips[0]), clip(b.clips[1])}, {}};
        if (k.clips[0] < 0) k = {{k.clips[1], -1}, {}};
        return k;
    };
    for (const original::AnimationSet& s : sets)
        for (const std::uint32_t id : ids)
            if (!set && find(id, s).clips[0] >= 0) set = &s;
    if (!set) return std::nullopt;
    std::size_t at = 0;
    const auto heard = data.characterSounds.find(o.reference(fourcc("CBH\xD3")));
    for (std::size_t s = 0; s < StateCount; ++s)
        for (std::uint32_t n = std::min(o.u32(a5, 26 + 4 * s), 16u); n > 0; --n, ++at)
            if (at < ids.size())
                if (Clip k = find(ids[at], *set); k.clips[0] >= 0) {
                    if (heard != data.characterSounds.end() && s < heard->second.states.size())
                        for (const auto& cue : heard->second.states[s])
                            if (cue.clip == ids[at]) k.cues.push_back(cue);
                    c.clips_[s].push_back(std::move(k));
                }
    c.set_ = *set;
    c.binding_.emplace(c.set_, scene);

    // How much room it takes: from the shape of its meshes while standing.
    original::Scene copy = scene;
    if (!c.clips_[Stand].empty()) {
        original::Pose p;
        c.sample(c.clips_[Stand][0], 0, p);
        c.binding_->apply(p, copy);
    }
    copy.nodes[std::size_t(c.root_)].local = copy.nodes[std::size_t(c.root_)].user = Mat4::identity();
    copy.updateWorld();
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const original::SceneMesh& mesh : copy.meshes) {
        if (!copy.isBelow(mesh.node, c.root_) || copy.nodes[std::size_t(mesh.node)].name.starts_with("B.")) continue;
        std::vector<Vec3> v, n;
        copy.pose(mesh, v, n);
        for (const Vec3& q : v)
            for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], q[k]); hi[k] = std::max(hi[k], q[k]); }
    }
    if (lo.x < hi.x) {
        c.low_ = std::max(lo.z, -300.0f);
        c.high_ = std::clamp(hi.z, c.low_ + 40, 500.0f);
        c.radius_ = std::clamp(std::min(hi.x - lo.x, hi.y - lo.y) * 0.45f, 30.0f, 150.0f);
    }
    return c;
}

void Character::borrowHand(const Character& other, const original::Scene& scene) {
    const int offset = other.handNode_ - other.root_, node = root_ + offset;
    if (handNode_ != root_ || offset <= 0 || node >= int(scene.nodes.size()) || !scene.isBelow(node, root_)) return;
    // Copies of one character have the same nodes in the same order; names may differ in their number.
    const auto letters = [](std::string s) { while (!s.empty() && (std::isdigit(static_cast<unsigned char>(s.back())) || s.back() == ' ')) s.pop_back(); return s; };
    if (letters(scene.nodes[std::size_t(node)].name) == letters(scene.nodes[std::size_t(other.handNode_)].name)) handNode_ = node;
}

float Character::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) / float(1 << 24);
}

// Orig: EvilTwin.exe 0x0049F9C0 (the script; counts its returns anew), 0x0049B360
void Character::activate() {
    respawns_ = 0;
    revive();
}
void Character::revive() {
    active_ = true;
    asleep_ = waiting_ = paused_ = false;
    life_ = fullLife_;
    attacksDone_ = 0;
    onPath_ = -1;
    position_ = previous_ = start_;
    direction_ = previousDirection_ = wanted_ = startDirection_;
    currentSpeed_ = fall_ = 0;
    shots_.clear();
    clip_ = nullptr;
    joceDone_ = false;
    hittable_ = true;
    time_ = 0;
    state_ = Stand;
    change(Stand);
}
void Character::deactivate() {
    active_ = false;
    awake_ = striking_ = shotHit_ = blowing_ = false;
    shots_.clear();
}
void Character::returnHome() {
    if (!active_ || waiting_ || life_ <= 0) return;
    const int life = life_;
    revive();
    life_ = life;
}

bool Character::sees(const std::vector<Sight>& all, const Target& hero, const CollisionWorld& w) {
    return looking_ && hero.alive && std::any_of(all.begin(), all.end(), [&](const Sight& d) { return d.sees(position_, direction_, hero.feet, &w); });
}

// Orig: EvilTwin.exe 0x004A0230
void Character::change(State s) {
    if (!active_) return;
    if (state_ == HeldByJoce && s != HeldByJoce) joceDone_ = true;
    if (s != HeldByJoce) driven_ = false;
    for (int guard = 0; guard < 4; ++guard) {
        if (s == Stand && !(flags_ & kStands) && (flags_ & kWanders)) s = Wander;
        else if (s == Wander && !(flags_ & kWanders)) s = Stand;
        else if (s == Flee && !(flags_ & kFlees)) s = flags2_ & kFree ? Chase : Return;
        else if (s == Return && (!(flags_ & kReturns) || path_.empty())) s = flags_ & kStands ? Stand : Wander;
        else break;
    }
    switch (s) {
        case Chase:
            if (state_ != Melee && state_ != Shoot) attacksDone_ = 0, pause_ = 0;
            lost_ = 0;
            break;
        case Wander:
            if (wanderMode_ != 2) newGoal();
            else if (onPath_ < 0) onPath_ = nearestMilestone(position_);
            break;
        case Shoot: case Melee:
            ++attacksDone_;
            shotDone_ = false;
            break;
        case Return: onPath_ = nearestMilestone(position_); break;
        case HeldByJoce: joceDone_ = false; break;
        case Thrown: fall_ = 300; break;  // own value: a hop
        case ShotDown: fall_ = 0; break;
        default: break;
    }
    const auto& choice = clips_[std::size_t(s)];
    if (!choice.empty()) {
        const Clip* next = &choice[std::min(std::size_t(random() * float(choice.size())), choice.size() - 1)];
        if (clip_) sample(*clip_, clipTime_, from_);
        fade_ = clip_ ? 0.0f : 1.0f;
        clip_ = next;
        clipTime_ = clipBefore_ = 0;
    } else if (clip_ && s != Chase && s != Stand && s != Wander) {
        clipTime_ = 1e6f;  // nothing to show: over at once
    }
    halted_ = false;
    awake_ = s == Alert || s == Chase || s == Shoot || s == Melee;
    state_ = s;
    time_ = 0;
}
bool Character::finished() const {
    if (clips_[std::size_t(state_)].empty() || !clip_) return true;
    return clipTime_ >= set_.clips[std::size_t(clip_->clips[0])].length;
}

// Orig: EvilTwin.exe 0x0049FB80
bool Character::checkDeath() {
    if (life_ > 0 || state_ == Die || state_ == DieFire || state_ == DieShock || state_ == ShotDown) return false;
    if (flies_ && !clips_[ShotDown].empty()) change(ShotDown);
    else if (state_ == HitFire) change(DieFire);
    else if (state_ == HitShock || state_ == Shocked) change(DieShock);
    else change(Die);
    return true;
}
// Orig: EvilTwin.exe 0x0049FC20
void Character::hit(State kind, int points) {
    if (!alive()) return;
    if ((kind == Hit && flags2_ & kNoShot) || (kind == HitFire && flags2_ & kNoFire) || (kind == HitShock && flags2_ & kNoShock) ||
        (kind == HitVince && (flags2_ & kNoVince || state_ == HitVince)) || (kind == Thrown && (flags2_ & kNoTouch || flies_)))
        return;
    if (!hittable_) return;
    if (state_ == HitVince || state_ == HeldByJoce) {
        life_ = 0;  // stunned: any hit is the last
        joceDone_ = true;
    } else if (kind != HitShock) {
        if (kind != HitVince && kind != Thrown) hittable_ = false, sinceHit_ = 0;
        life_ -= points;
    }
    change(kind);
    checkDeath();
}
void Character::holdByJoce() {
    if (alive() && !(flags2_ & kNoJoce) && state_ != HeldByJoce) change(HeldByJoce);
}
void Character::drive(Vec3 way) {
    if (state_ != HeldByJoce) return;
    if (!driven_) fall_ = 200, grounded_ = false;
    driven_ = true;
    drive_ = way;
    if (length(way) > 0.1f) direction_ = wanted_ = normalize(way);
}
void Character::releaseByJoce() { if (!(flags2_ & kNoJoce)) joceDone_ = true; }
void Character::shock(int points) {
    if (!alive() || flags2_ & kNoShock) return;
    if (state_ != Shocked) { change(Shocked); return; }
    life_ -= points;
    checkDeath();
}
void Character::endShock() {
    if (!alive() || flags2_ & kNoShock) return;
    if (!checkDeath()) change(afterHit_);
}
void Character::loseLife(int points) {
    if (!alive()) return;
    life_ -= points;
    checkDeath();
}
void Character::die() {
    if (!active_ || waiting_ || life_ <= 0) return;
    life_ = 0;
    checkDeath();
}
void Character::win() {
    if (alive()) change(Victory);
}

// ---- Where to go ----
// Orig: EvilTwin.exe 0x0049CB10
void Character::newGoal() {
    if (wanderMode_ == 0) {
        const float a = random() * 2 * kPi, r = random() * 32767 * wanderScale_;
        goal_ = wanderCentre_ + Vec3{std::cos(a) * r, std::sin(a) * r, 0};
    } else {
        goal_ = wanderCentre_ + Vec3{random() - 0.5f, random() - 0.5f, 0} * (32767 * wanderScale_);
    }
}
int Character::nearestMilestone(Vec3 p) const {
    int best = -1;
    for (std::size_t i = 0; i < path_.size(); ++i)
        if (best < 0 || length(path_[i].position - p) < length(path_[std::size_t(best)].position - p)) best = int(i);
    return best;
}
int Character::neighbour(int m, bool forward) const {
    const int n = int(path_.size()), next = m + (forward ? 1 : -1);
    if (flags2_ & kPathEnds) return next < 0 || next >= n ? m : next;
    return (next + n) % n;
}
// At a point of the path: on to the neighbour that brings it closer to him (or
// away), or stay. Orig: EvilTwin.exe 0x0049DD10
void Character::chooseOnPath(Vec3 target, bool away) {
    const auto far = [&](int m) { return length(path_[std::size_t(m)].position - target) * (away ? -1.0f : 1.0f); };
    const int next = neighbour(onPath_, true), before = neighbour(onPath_, false);
    const int best = far(next) < far(before) ? next : before;
    if (far(best) < far(onPath_)) {
        forward_ = best == next;
        onPath_ = best;
        halted_ = false;
    } else {
        halted_ = true;
    }
}
// Orig: EvilTwin.exe 0x0049E760
void Character::steer(const Target& hero) {
    const Vec3 toHero = hero.feet + Vec3{0, 0, flies_ ? 100.0f : 0.0f} - position_;
    const auto toMilestone = [&](int m) { return path_[std::size_t(m)].position - position_; };
    const auto reached = [&](int m) {
        const Vec3 d = floats_ ? toMilestone(m) : flat(toMilestone(m));
        return length(d) <= std::max(path_[std::size_t(m)].reach, 20.0f);
    };
    switch (state_) {
        case Chase: case Flee:
            if (flags2_ & kOnPath && !path_.empty()) {
                if (onPath_ < 0) onPath_ = nearestMilestone(position_);
                if (reached(onPath_)) {
                    milestone_ = path_[std::size_t(onPath_)].index;
                    chooseOnPath(hero.feet, state_ == Flee);
                }
                wanted_ = halted_ ? toHero : toMilestone(onPath_);
            } else {
                wanted_ = state_ == Flee ? -toHero : toHero;
                if (state_ == Chase) halted_ = halted_ || length(floats_ ? toHero : flat(toHero)) < tooClose_;
            }
            break;
        case Wander:
            if (wanderMode_ == 2 && !path_.empty()) {
                if (onPath_ < 0) onPath_ = nearestMilestone(position_);
                if (reached(onPath_)) {
                    milestone_ = path_[std::size_t(onPath_)].index;
                    const int next = neighbour(onPath_, forward_);
                    if (next == onPath_) forward_ = !forward_;
                    onPath_ = neighbour(onPath_, forward_);
                }
                wanted_ = toMilestone(onPath_);
            } else {
                if (length(flat(goal_ - position_)) < kArrive || blocked_) newGoal();
                wanted_ = flat(goal_ - position_);
            }
            break;
        case Shoot: case Melee: case Alert: wanted_ = toHero; break;
        case Return: if (onPath_ >= 0) wanted_ = toMilestone(onPath_); break;
        default: wanted_ = direction_; break;
    }
    if (!floats_) wanted_.z = 0;
    const float l = length(wanted_);
    wanted_ = l > 1e-3f ? wanted_ * (1 / l) : direction_;
}
// Orig: EvilTwin.exe 0x0049C7D0
void Character::turn(float dt) {
    const float rate = ((1 - dot(direction_, wanted_)) * turnMore_ + turnBase_) * dt;
    Vec3 d = direction_ + wanted_ * rate;
    if (dot(direction_, wanted_) < -0.98f) d += Vec3{-direction_.y, direction_.x, 0} * std::max(rate, 0.01f);  // own: which way round
    if (length(d) > 1e-3f) direction_ = normalize(d);
}

void Character::move(const CollisionWorld& w, float dt) {
    // Orig: EvilTwin.exe 0x0049C5E0 (speed)
    const float full = speed_[std::size_t(state_)];
    if (state_ == Shoot || state_ == Melee || state_ == HitVince || state_ == HeldByJoce) currentSpeed_ = full;
    else if ((state_ == Chase || state_ == Flee) && halted_) currentSpeed_ = 0;
    else {
        const float share = flags2_ & kSlowTurn ? (dot(direction_, wanted_) + 1) * 0.5f : 1.0f;
        currentSpeed_ += ((blocked_ ? 0 : full * share) - currentSpeed_) * std::min(1.0f, acceleration_ * dt);
        if (acceleration_ <= 0) currentSpeed_ = 0;
    }
    blocked_ = false;
    Vec3 step = direction_ * (currentSpeed_ * dt);
    if (driven_) step = drive_ * (600 * dt);
    if (length(shove_) > 5) {  // not in the original: thrown back by a hit, but not off his floor
        const Vec3 there = position_ + normalize(shove_) * 60 + Vec3{0, 0, 40};
        if (!floats_ && !w.cast(there * kMetres, {0, 0, -1}, 1.4f, 0).hit) shove_ = {};
        step += shove_ * dt;
        shove_ = shove_ * std::exp(-7 * dt);
    } else {
        shove_ = {};
    }
    const bool falls = !floats_ || state_ == ShotDown || state_ == Thrown;
    if (falls) {
        fall_ = std::max(fall_ - (state_ == ShotDown ? 500.0f : 2000.0f) * dt, -2000.0f);
        step.z = 0;
    } else {
        fall_ = 0;
        step.z = flies_ || flags2_ & kFree ? step.z : 0;
    }
    if (length(step) < 1e-4f && (grounded_ || !falls) && mover_ < 0) {  // rests
        if (falls) fall_ = 0;
        return;
    }
    // Do not walk off an edge (own rule: the levels keep them on their floor by other means).
    if (falls && grounded_ && !driven_ && length(flat(step)) > 0) {
        const Vec3 ahead = position_ + direction_ * 35 + Vec3{0, 0, 40};
        if (!w.cast(ahead * kMetres, {0, 0, -1}, 1.4f, 0).hit) { step = {}; blocked_ = true; currentSpeed_ = 0; }
    }
    Vec3 feet = (position_ + Vec3{0, 0, floats_ ? low_ : 0}) * kMetres;
    const Vec3 before = feet;
    feet += Vec3{step.x, step.y, step.z} * kMetres;
    const bool wasGrounded = grounded_;
    grounded_ = false;
    mover_ = -1;
    if (falls) {
        const float drop = std::max(-fall_ * dt * kMetres, 0.0f) + (wasGrounded && fall_ <= 0 ? 0.25f : 0.0f);
        if (fall_ > 0) feet.z += fall_ * dt * kMetres;
        else {
            constexpr float kLift = 0.45f;
            int under = -1;
            const MeshHit floor = w.castMesh(feet + Vec3{0, 0, kLift}, {0, 0, -1}, kLift + drop, 0, &under);
            if (floor.hit && floor.normal.z >= TriangleMesh::kFloor) {
                feet.z += kLift - floor.distance;
                fall_ = 0;
                grounded_ = true;
                mover_ = under;
            } else {
                feet.z -= std::max(-fall_ * dt * kMetres, 0.0f);
            }
        }
    }
    const Vec3 wantedFeet = feet;
    if (length(step) > 0) {
        Vec3 raised = feet + Vec3{0, 0, 0.35f};  // steps and slopes are left to the ray above
        const CapsuleContacts contacts = w.resolve(raised, {kBody.radius, std::max(kBody.height - 0.35f, 2 * kBody.radius)});
        feet.x = raised.x;
        feet.y = raised.y;
        if (contacts.wall) {
            const Vec3 made = flat(feet - before), asked = flat(wantedFeet - before);
            if (length(asked) > 1e-6f && dot(made, asked) < 0.3f * dot(asked, asked)) blocked_ = true;
        }
    }
    position_ = feet * (1 / kMetres) - Vec3{0, 0, floats_ ? low_ : 0};
}

// ---- Animation ----
void Character::sample(const Clip& c, float time, original::Pose& out) const {
    const auto frame = [&](const original::Clip& k) {
        if (k.length <= 0) return k.start;
        const float t = k.loop ? std::fmod(time, k.length) : std::min(time, k.length);
        return k.backwards ? k.start + k.length - t : k.start + t;
    };
    const original::Clip& a = set_.clips[std::size_t(c.clips[0])];
    set_.sample(a.animation, frame(a), out);
    if (c.clips[1] < 0 || mix_ <= 0) return;
    original::Pose other;
    const original::Clip& b = set_.clips[std::size_t(c.clips[1])];
    set_.sample(b.animation, frame(b), other);
    blend(out, other, std::min(mix_, 1.0f));
}
void Character::animate(float dt) {
    clipBefore_ = clipTime_;
    if (!clip_) return;
    fade_ = std::min(1.0f, fade_ + dt / kFadeTime);
    const std::size_t s = std::size_t(state_);
    const float share = speed_[s] > 0 ? std::clamp(currentSpeed_ / speed_[s], 0.0f, 1.0f) : 0.0f;
    float rate = fps_[s] > 0 ? fps_[s] : 30.0f;
    if (clip_->clips[1] >= 0) mix_ = speedAnimated_ >> s & 1 ? share : 1.0f;
    else if (speedAnimated_ >> s & 1 && speed_[s] > 0) rate *= share;
    clipTime_ += rate * dt;
    hear();
}
void Character::hear() {
    const bool blend = clip_->clips[1] >= 0;
    const original::Clip& k = set_.clips[std::size_t(clip_->clips[blend ? 1 : 0])];
    if (k.length <= 0) return;
    for (const auto& q : clip_->cues) {
        if (blend && (mix_ * 100 < q.from || mix_ * 100 > q.from + q.width)) continue;
        float at = blend ? q.moment / 100 * k.length : k.backwards ? k.start + k.length - q.moment : q.moment - k.start;
        at = std::clamp(at, 0.0f, k.length * 0.999f);
        if (k.loop) at += std::ceil((clipBefore_ - at) / k.length) * k.length;  // the next time it comes by
        if (at >= clipBefore_ && at < clipTime_) sounds_.push_back(q.sound);
    }
}
void Character::pose(original::Scene& scene, float alpha) const {
    if (!shown() || !clip_) return;
    original::Pose p;
    sample(*clip_, lerp(clipBefore_, clipTime_, alpha), p);
    if (fade_ < 1 && from_.size() == p.size()) {
        original::Pose q = from_;
        blend(q, p, fade_);
        p = std::move(q);
    }
    binding_->apply(p, scene);
    original::SceneNode& n = scene.nodes[std::size_t(root_)];
    const Vec3 at = lerp(previous_, position_, alpha), way = lerp(previousDirection_, direction_, alpha);
    n.user = Mat4::rotationZ(yawOf(way) + kPi) * Mat4::scaleTranslate({1, 1, 1}, at);  // they look along -Y
    if (n.parent >= 0) n.user = n.user * affineInverse(scene.nodes[std::size_t(n.parent)].world);
    n.local = Mat4::identity();
    n.hasUser = true;
    n.animated = true;
}
void Character::strike(const original::Scene& scene, const Target& hero) {
    striking_ = false;
    if (!alive() || state_ != Melee || !hero.alive) return;
    if (clipTime_ < strikeFirst_ || clipTime_ >= strikeFirst_ + strikeLength_) return;
    const Vec3 at = transformPoint(hand_, scene.nodes[std::size_t(handNode_)].world);
    const Vec3 nearest{hero.feet.x, hero.feet.y, std::clamp(at.z, hero.feet.z + 28, hero.feet.z + 82)};
    striking_ = length(at - nearest) < handRadius_ + 28;
}
void Character::fire(const Target& hero) {
    if (int(shots_.size()) >= shot_.most) return;
    const Vec3 from = position_ + Vec3{0, 0, floats_ ? (low_ + high_) / 2 : std::min(high_ * 0.7f, 90.0f)} + flat(direction_) * std::min(radius_, 60.0f);
    shots_.push_back({from, from, ballisticDirection(from, hero.feet + Vec3{0, 0, 60}, shot_.speed, shot_.fall) * shot_.speed});
}

// Orig: EvilTwin.exe 0x004A08A0
void Character::step(const Target& hero, const CollisionWorld& w, float dt) {
    previous_ = position_;
    previousDirection_ = direction_;
    shotHit_ = blowing_ = false;
    sounds_.clear();
    flat_ = normalize(flat(direction_));
    for (Ball& s : shots_) {
        s.previous = s.position;
        s.age += dt;
        s.velocity.z -= shot_.fall * dt;
        const float far = length(s.velocity) * dt;
        const Vec3 way = normalize(s.velocity);
        const RayHit wall = w.cast(s.position * kMetres, way, far * kMetres, 0);
        s.position += way * far;
        const Vec3 nearest{hero.feet.x, hero.feet.y, std::clamp(s.position.z, hero.feet.z + 28, hero.feet.z + 82)};
        if (hero.alive && length(s.position - nearest) < 28 + shot_.radius) { shotHit_ = true; s.age = 1e9f; }
        else if (wall.hit) s.age = 1e9f;
    }
    std::erase_if(shots_, [&](const Ball& s) { return s.age > shot_.life; });
    if (!active_) return;
    const float away = length(hero.feet - position_);
    if (flags2_ & kSleeps && !waiting_ && life_ > 0) {  // Orig: EvilTwin.exe 0x0049BA00
        if (!asleep_ && away > sleepDistance_) {
            const int life = life_;
            revive();
            life_ = life;
            asleep_ = true;
        } else if (asleep_ && std::min(away, length(hero.feet - start_)) <= sleepDistance_) {
            asleep_ = false;
            change(Stand);
        }
        if (asleep_) return;
    }
    if (paused_) { clipBefore_ = clipTime_; return; }
    time_ += dt;
    if (waiting_) {  // dead; comes back
        if (time_ > respawnTime_) {  // Orig: EvilTwin.exe 0x0049B5A0
            if (flags2_ & kFewRespawns && respawns_ >= maxRespawns_) deactivate();
            else ++respawns_, revive();
        }
        return;
    }
    // The original counts from the last change of state, which one that keeps striking never lets pass.
    if (!hittable_ && (sinceHit_ += dt) > immune_) hittable_ = true;

    const auto sees = [&] {
        if (alarm_) { alarm_ = false; return true; }
        return this->sees(see_, hero, w);
    };
    const auto noticed = [&] {
        afterHitPending_ = false;
        change(flags_ & kAlert ? Alert : onSight_);
    };
    switch (state_) {
        case Chase: {
            if (pause_ <= attackPause_) pause_ += dt;
            else { attacksDone_ = 0; pause_ = 0; }
            const bool far = flags_ & kHome && !(flags2_ & kFree) && length(position_ + direction_ * 200 - home_) > homeReach_;
            if (!(flags2_ & kOnPath)) halted_ = far;
            const bool may = !(flags_ & kCountsAttacks) || attacksDone_ < std::max(attacks_, 1);
            if (may && flags_ & kMelee && this->sees(melee_, hero, w)) { change(Melee); break; }
            if (may && flags_ & kShoots && shoots_ && this->sees(shoot_, hero, w)) { change(Shoot); break; }
            lost_ += dt;
            if (sees() && !far) lost_ = 0;
            else if (lost_ > loseTime_) { onPath_ = -1; change(Stand); }
            break;
        }
        case Stand:
            if (sees()) noticed();
            else if (flags_ & kWanders && time_ > standTime_) change(Wander);
            break;
        case Wander:
            if (sees() && (!(flags_ & kHome) || length(position_ - home_) <= homeReach_)) noticed();
            else if (flags_ & kStands && time_ > wanderTime_) change(Stand);
            break;
        case Flee:
            if (time_ > fleeTime_) { onPath_ = -1; change(Return); }
            break;
        case Shoot: {
            const bool window = clipTime_ >= shotFirst_ && clipTime_ < shotFirst_ + std::max(shotLength_, 2.0f);
            if (blows_) blowing_ = window && this->sees(shoot_, hero, w);
            else if (!window) shotDone_ = false;  // one each time the animation comes by. Orig: EvilTwin.exe 0x004A0E0D
            else if (!shotDone_ && time_ > 0.2f) { fire(hero); shotDone_ = true; }
            if (time_ > std::max(shootTime_, 0.1f) || !hero.alive) change(Chase);
            break;
        }
        case Melee: if (finished()) change(Chase); break;
        case Alert:
            if (finished()) change(afterHitPending_ ? afterHit_ : onSight_);
            break;
        case Die: case DieFire: case DieShock:
            if (!finished()) break;
            if (!canRespawn_ || !respawn_) deactivate();
            else waiting_ = true;  // the time counts from the death, not from the end of the fall. Orig: 0x004A18F3
            break;
        case Hit: case HitFire: case HitShock: case Shocked:
            if (!finished()) break;
            if (checkDeath()) break;
            change(flags_ & kFleesWhenWeak && life_ <= fleeLife_ ? Flee : afterHit_);
            break;
        case Return:
            if (onPath_ < 0) change(Stand);
            else if (length(flat(path_[std::size_t(onPath_)].position - position_)) <= std::max(path_[std::size_t(onPath_)].reach, 20.0f)) change(Pause);
            else if (time_ > 15) change(Stand);  // own safeguard
            break;
        case Pause: if (time_ > pauseTime_) change(Stand); break;
        case HitVince: if (time_ > vinceTime_) change(Stand); break;
        case HeldByJoce: if (time_ > joceTime_ || joceDone_) { joceDone_ = true; change(afterHit_); } break;
        case Victory: if (finished()) change(Stand); break;
        case Thrown: if (time_ > 0.1f && grounded_) { if (!checkDeath()) change(afterHit_); } else if (time_ > 5) change(Stand); break;
        case ShotDown: if (time_ > 0.1f && (grounded_ || time_ > 3)) change(Die); break;
        default: break;
    }
    if (!active_ || waiting_) return;
    if (position_.z < start_.z - 10000) {  // own safeguard: fell out of the level
        life_ = 0;
        if (state_ != Die) change(Die);
        clipTime_ = 1e6f;
    }
    if (life_ > 0) {
        steer(hero);
        turn(dt);
    }
    move(w, dt);
    animate(dt);
}
}  // namespace et
