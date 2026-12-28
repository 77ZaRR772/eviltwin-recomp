#include "game/boss.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "game/boss_kinds.h"

namespace et {
using original::fourcc;
using original::LogicObject;
namespace {
constexpr float kFadeTime = 0.15f;  // own value: between two animations, as for the characters
constexpr float kHeroRadius = 28;
float yawOf(Vec3 d) { return std::atan2(-d.x, d.y); }
}  // namespace

// ---- Data ----
std::vector<std::uint32_t> BossParts::ids(std::uint32_t tag) const {
    std::vector<std::uint32_t> out;
    for (const auto& r : object.references)
        if (r.tag == tag) out.push_back(r.id);
    return out;
}
const LogicObject* BossParts::part(std::uint32_t tag, std::uint32_t id) const {
    const auto i = data.parts.find({tag, id});
    return i == data.parts.end() ? nullptr : &i->second;
}
std::vector<int> BossParts::generators(const std::vector<std::uint32_t>& all) const {
    std::vector<int> out;
    for (const std::uint32_t id : all)
        if (const int g = particles.find(id); g >= 0) out.push_back(g);
    return out;
}
bool BossParts::body(std::size_t index, Boss::Body& b) const {
    const auto movers = ids(fourcc("CMV\xD4"));
    const LogicObject* m = index < movers.size() ? part(fourcc("CMV\xD4"), movers[index]) : nullptr;
    if (!m || (b.root = moverNode(*m, scene)) < 0) return false;
    constexpr std::uint32_t t = fourcc("cmvt");
    const auto& w = scene.nodes[std::size_t(b.root)].world.m;
    b.start = {w[3][0], w[3][1], w[3][2]};
    b.startDirection = normalize(Vec3{m->f32(fourcc("cmv8"), 0), m->f32(fourcc("cmv8"), 1), 0});
    if (length(b.startDirection) < 0.5f) b.startDirection = {0, -1, 0};
    b.handRadius = m->f32(t, 20);
    std::size_t hand = 0;
    for (const auto& r : m->references)
        if (r.tag == fourcc("CNO\xC4") && hand < 2) {
            b.hands[hand].node = scene.findAttached(r.id);
            b.hands[hand].offset = {m->f32(t, 33), m->f32(t, 34), m->f32(t, 35)};
            ++hand;
        }
    b.put(b.start, b.startDirection);
    return true;
}
std::optional<Boss::Puppet> BossParts::puppet(std::uint32_t clip) const {
    for (const original::AnimationSet& s : sets)
        for (const original::Clip& c : s.clips)
            if (c.id == clip) {
                Boss::Puppet p{s, original::AnimationBinding(s, scene), {}, -1, 0, 0, false, false, {}, 1, {}, {}, 0};
                p.segment.assign(s.clips.size(), 0);
                if (const auto h = data.characterSounds.find(object.reference(fourcc("CBH\xD3"))); h != data.characterSounds.end())
                    for (const auto& state : h->second.states)
                        for (const auto& cue : state)
                            if (std::none_of(p.cues.begin(), p.cues.end(), [&](const auto& q) { return q.clip == cue.clip && q.moment == cue.moment && q.sound == cue.sound; }))
                                p.cues.push_back(cue);
                return p;
            }
    return std::nullopt;
}

// ---- Animations. Orig: EvilTwin.exe 0x00425F40 ----
int Boss::Puppet::find(std::uint32_t id) const {
    for (std::size_t i = 0; i < set.clips.size(); ++i)
        if (set.clips[i].id == id) return int(i);
    return -1;
}
void Boss::Puppet::play(int next, bool blend) {
    if (next < 0) return;
    if (blend && clip >= 0) {
        original::Pose now;
        set.sample(set.clips[std::size_t(clip)].animation, at, now);
        from = std::move(now);
        fade = 0;
    } else {
        fade = 1;
    }
    clip = next;
    part = int(segment[std::size_t(clip)]);
    at = before = now().start;
    ended = false;
    playing = true;
}
void Boss::Puppet::hold(int which, bool atEnd) {
    if (which < 0) return;
    clip = which;
    part = 0;
    segment[std::size_t(clip)] = 0;
    const original::Clip::Segment& g = now();
    at = before = g.start + (atEnd ? g.length : 0);
    fade = 1;
    playing = ended = false;
}
void Boss::Puppet::step(float dt, std::vector<std::uint32_t>& sounds) {
    before = at;
    if (fade < 1) {  // the new one waits until it has taken over
        fade = std::min(1.0f, fade + dt / kFadeTime);
        return;
    }
    if (clip < 0 || !playing) return;
    ended = false;
    const original::Clip& c = set.clips[std::size_t(clip)];
    const original::Clip::Segment g = now();
    at += g.fps * dt;
    for (const auto& q : cues)
        if (q.clip == c.id && q.moment >= before && q.moment < at) sounds.push_back(q.sound);
    if (at < g.start + g.length) return;
    ended = true;
    if (g.loop) {
        at = before = g.length > 0 ? at - g.length : g.start;
        return;
    }
    const std::size_t next = (std::size_t(part) + 1) % c.segments.size();
    segment[std::size_t(clip)] = next;
    if (g.stop || c.segments.size() == 1) {
        at = g.start + g.length;
        playing = false;
    } else {
        part = int(next);
        at = before = now().start;
    }
}
float Boss::Puppet::progress() const {
    if (clip < 0) return 0;
    const original::Clip::Segment& g = now();
    return g.length > 0 ? std::clamp((at - g.start) / g.length, 0.0f, 1.0f) : 1.0f;
}
void Boss::Puppet::pose(original::Scene& scene, float alpha) const {
    if (clip < 0) return;
    original::Pose p;
    set.sample(set.clips[std::size_t(clip)].animation, lerp(before, at, alpha), p);
    if (fade < 1 && from.size() == p.size()) {
        original::Pose q = from;
        blend(q, p, fade);
        p = std::move(q);
    }
    if (others.empty()) return binding.apply(p, scene);
    std::vector<Mat4> kept;
    for (const int n : others) kept.push_back(scene.nodes[std::size_t(n)].local);
    binding.apply(p, scene);
    for (std::size_t i = 0; i < others.size(); ++i) scene.nodes[std::size_t(others[i])].local = kept[i];
}
void Boss::Puppet::restrictTo(const original::Scene& scene, std::string_view name, int which) {
    others.clear();
    for (std::size_t i = 0; i < binding.nodes().size(); ++i) {
        const int n = binding.nodes()[i];
        if (n < 0) continue;
        bool own = scene.nodes[std::size_t(n)].name.find(name) != std::string::npos;
        if (which >= 0) {
            const auto& t = set.animations[std::size_t(set.clips[std::size_t(which)].animation)];
            own = (i < t.position.size() && t.position[i].keys.size() > 1) || (i < t.rotation.size() && t.rotation[i].keys.size() > 1);
        }
        if (!own) others.push_back(n);
    }
}
void Boss::Puppet::playOver(const Puppet& base, int next) {
    if (next < 0) return;
    if (clip < 0 && base.clip >= 0) {
        clip = base.clip;
        at = base.at;
    }
    play(next);
}

// ---- Places ----
void Boss::Body::pose(original::Scene& scene, float alpha) const {
    if (root < 0) return;
    original::SceneNode& n = scene.nodes[std::size_t(root)];
    n.user = Mat4::rotationZ(yawOf(lerp(before, direction, alpha)) + kPi) * Mat4::scaleTranslate({1, 1, 1}, lerp(previous, position, alpha));  // they look along -Y
    if (n.parent >= 0) n.user = n.user * affineInverse(scene.nodes[std::size_t(n.parent)].world);
    n.local = Mat4::identity();
    n.hasUser = true;
    n.animated = true;
}
Mat4 Boss::worldOf(const original::Scene& scene, int node) {
    Mat4 m = Mat4::identity();
    for (int n = node; n >= 0; n = scene.nodes[std::size_t(n)].parent) m = m * scene.nodes[std::size_t(n)].user * scene.nodes[std::size_t(n)].local;
    return m;
}
void Boss::put(original::Scene& scene, int node, const Mat4& world) {
    original::SceneNode& n = scene.nodes[std::size_t(node)];
    n.local = Mat4::identity();
    n.hasUser = true;
    n.user = n.parent < 0 ? world : world * affineInverse(worldOf(scene, n.parent));
    n.animated = true;
}
float Boss::facing(const Body& b, Vec3 target) {
    const Vec3 to = normalize(target - b.position);
    return to.x * b.direction.x + to.y * b.direction.y;
}
float Boss::side(const Body& b, Vec3 target) {
    const Vec3 to = target - b.position;
    return b.direction.y * to.x - b.direction.x * to.y;
}
void Boss::turnTo(Body& b, Vec3 target, float base, float more, float dt) {
    const Vec3 to = target - b.position, flat = normalize(Vec3{to.x, to.y, 0});
    if (length(flat) < 0.5f) return;
    const Vec3 next = b.direction + flat * (((1 - dot(flat, b.direction)) * more + base) * dt);
    if (length(next) > 1e-3f) b.direction = normalize(next);
}
bool Boss::handsTouch(const Body& b, const World& w, int hand) const {
    const Body::Hand& h = b.hands[hand];
    if (!h.on || h.node < 0 || !w.alive) return false;
    const Vec3 at = transformPoint(h.offset, w.scene.nodes[std::size_t(h.node)].world);
    const Vec3 nearest{w.hero.x, w.hero.y, std::clamp(at.z, w.hero.z + 28, w.hero.z + 82)};
    return length(at - nearest) < b.handRadius + kHeroRadius;
}

// ---- Generators ----
void Boss::blow(World& w, const std::vector<int>& all) {
    for (const int g : all) w.particles[g].emitter->once ? w.particles.burst(g) : w.particles.on(g);
}
void Boss::quiet(World& w, const std::vector<int>& all) {
    for (const int g : all)
        if (w.particles[g].on) w.particles.off(g);
}
bool Boss::hit(const World& w, const std::vector<int>& all) {
    return w.alive && std::any_of(all.begin(), all.end(), [&](int g) { return w.particles[g].struckHero; });
}

// ---- What all have in common ----
float Boss::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) / float(1 << 24);
}
std::vector<int> Boss::moves() const {
    std::vector<int> out;
    for (const Body& b : bodies_) out.push_back(b.root);
    out.insert(out.end(), own_.begin(), own_.end());
    out.insert(out.end(), touched_.begin(), touched_.end());
    for (const Puppet& p : puppets_)
        for (const int n : p.binding.nodes())
            if (n >= 0) out.push_back(n);
    return out;
}
bool Boss::owns(const original::Scene& scene, int node) const {
    if (std::any_of(own_.begin(), own_.end(), [&](int n) { return scene.isBelow(node, n); })) return true;
    return std::any_of(bodies_.begin(), bodies_.end(), [&](const Body& b) { return scene.isBelow(node, b.root); });
}
void Boss::show(World& w, bool on) {
    if (shown_ == on || root() < 0) return;
    shown_ = on;
    on ? w.restore(root()) : w.show(root(), false);
}
void Boss::reset(World& w) {
    active_ = false;
    wasReset_ = true;
    events_ = 0;
    show(w, true);
    onReset(w);
}
void Boss::activate(World& w) {
    if (active_) return;
    active_ = true;
    onActivate(w);
}
void Boss::deactivate(World& w) {
    if (!active_) return;
    active_ = false;
    events_ = 0;
    onDeactivate(w);
}
void Boss::act(int action, std::uint32_t value, World& w) {
    if (action == 0) activate(w);
    else if (action == 1) deactivate(w);
    else onAct(action, value, w);
}
std::uint32_t Boss::property(int index) const { return get(index); }
void Boss::setProperty(int index, std::uint32_t value, World& w) { onSet(index, value, w); }
void Boss::step(World& w) {
    events_ = 0;
    sounds.clear();
    for (Body& b : bodies_) { b.previous = b.position; b.before = b.direction; }
    for (Puppet& p : puppets_) p.step(active_ || p.fade < 1 ? w.dt : 0, sounds);
    if (active_) onStep(w);
}
void Boss::pose(original::Scene& scene, float alpha) const {
    for (const Puppet& p : puppets_) p.pose(scene, alpha);
    for (const Body& b : bodies_) b.pose(scene, alpha);
    onPose(scene, alpha);
}

std::unique_ptr<Boss> Boss::create(const original::LogicData& data, int object, const std::vector<original::AnimationSet>& sets,
                                   const original::Scene& scene, const Particles& particles, const Bolts& bolts) {
    const BossParts parts{data, data.objects[std::size_t(object)], sets, scene, particles, bolts};
    if (parts.object.external) return nullptr;
    using Type = LogicObject::Type;
    switch (parts.object.type) {
        case Type::BossJoce: return createJoce(parts, object);
        case Type::BossVince: return createVince(parts, object);
        case Type::BossStephos: return createStephos(parts, object);
        case Type::BossArchiboldo: return createArchiboldo(parts, object);
        case Type::BossDave: return createDave(parts, object);
        case Type::GiantEvilCyp: return createGiant(parts, object);
        case Type::ThroneEvilCyp: return createThrone(parts, object);
        case Type::MasterEvilCyp: return createMaster(parts, object);
        default: return nullptr;
    }
}
}  // namespace et
