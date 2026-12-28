#include "original/animation.h"

#include <algorithm>
#include <map>

namespace et::original {
namespace {
constexpr std::uint32_t kSet = fourcc("CMN\xC9"), kClip = fourcc("CAN\xC9");
constexpr std::uint32_t kLinear = fourcc("LIN\x04"), kLinearRotation = fourcc("LIND");
constexpr std::uint32_t kTcb = fourcc("TCB\x04"), kTcbRotation = fourcc("TCBD"), kBezier = fourcc("BEZ\x04");
using Index = std::map<std::uint32_t, const Chunk*>;

void indexObjects(const Chunk& c, Index& out) {
    for (const Chunk& k : c.children)
        if (k.list) {
            if (const std::uint32_t id = k.id()) out.emplace(id, &k);
            indexObjects(k, out);
        }
}
void read(Reader& r, Vec3& v) { v.x = r.f32(); v.y = r.f32(); v.z = r.f32(); }
void read(Reader& r, Quat& q) { q.x = r.f32(); q.y = r.f32(); q.z = r.f32(); q.w = r.f32(); }

Vec3 mix(Vec3 a, Vec3 b, float t) { return lerp(a, b, t); }
Quat mix(Quat a, Quat b, float t) { return slerp(a, b, t); }

template <class T> T evaluate(const Track<T>& track, float time, T fallback) {
    const auto& k = track.keys;
    if (k.empty()) return fallback;
    const auto next = std::upper_bound(k.begin(), k.end(), time, [](float t, const auto& key) { return t < key.time; });
    if (next == k.begin()) return k.front().value;
    if (next == k.end()) return k.back().value;
    const auto& a = *(next - 1);
    const float t = (time - a.time) / (next->time - a.time);
    if constexpr (std::is_same_v<T, Vec3>)
        if (track.spline) {  // Hermite with stored tangents
            const float t2 = t * t, t3 = t2 * t;
            return a.value * (2 * t3 - 3 * t2 + 1) + next->value * (3 * t2 - 2 * t3) + a.out * (t3 - 2 * t2 + t) +
                   next->in * (t3 - t2);
        }
    return mix(a.value, next->value, t);
}

// One "posn"/"rotn"/"scal" list: per target a constant ("cach", an index into the
// shared value table) or a keyframe track.
template <class T>
std::vector<Track<T>> tracks(const Chunk& list, const std::vector<std::array<float, 4>>& constants, const Index& index) {
    std::vector<Track<T>> out;
    for (const Chunk& c : list.children) {
        if (c.tag == fourcc("def~") || c.tag == fourcc("def!")) continue;
        Track<T> t;
        if (c.tag == fourcc("cach")) {
            const std::uint32_t i = c.reference();
            if (i < constants.size()) {
                Reader r({reinterpret_cast<const std::uint8_t*>(constants[i].data()), 16});
                typename Track<T>::Key k{};
                read(r, k.value);
                t.keys.push_back(k);
            }
        } else {
            const Chunk* track = &c;
            if (!c.list) {
                const auto i = index.find(c.reference());
                track = i == index.end() ? nullptr : i->second;
            }
            const Chunk* data = track ? track->find(fourcc("keys")) : nullptr;
            const bool linear = track && (track->tag == kLinear || track->tag == kLinearRotation);
            const bool tcb = track && (track->tag == kTcb || track->tag == kTcbRotation);
            const bool bezier = std::is_same_v<T, Vec3> && track && track->tag == kBezier;
            if (data && (linear || tcb || bezier)) {
                t.spline = tcb || bezier;
                const std::size_t size = tcb ? 60 : bezier ? 52 : 4 + sizeof(T);
                for (Reader r(data->data); r.left() >= size;) {
                    Reader k(r.take(size));
                    typename Track<T>::Key key{};
                    key.time = k.f32();
                    if (tcb) {  // time, 2 unused, incoming tangent, outgoing tangent, value (4 floats each)
                        k.skip(8);
                        for (T* v : {&key.in, &key.out, &key.value}) { Reader q(k.take(16)); read(q, *v); }
                    } else if (bezier) {  // time, control points before and after, value. Orig: fnx_core.dll 0x10026A40
                        for (T* v : {&key.in, &key.out, &key.value}) { Reader q(k.take(16)); read(q, *v); }
                        if constexpr (std::is_same_v<T, Vec3>) {  // as tangents
                            key.in = (key.value - key.in) * 3;
                            key.out = (key.out - key.value) * 3;
                        }
                    } else {
                        read(k, key.value);
                    }
                    if (t.keys.empty() || key.time > t.keys.back().time) t.keys.push_back(key);
                }
            }
        }
        out.push_back(std::move(t));
    }
    return out;
}
std::vector<std::array<float, 4>> table(const Chunk& c, std::uint32_t tag) {
    std::vector<std::array<float, 4>> v;
    if (const Chunk* d = c.find(tag)) {
        v.resize(d->data.size() / 16);
        if (!v.empty()) std::memcpy(v.data(), d->data.data(), v.size() * 16);
    }
    return v;
}
std::string text(const Chunk& c) {  // 32-bit length, characters including the final zero
    if (c.data.size() < 4) return {};
    const std::size_t n = std::min<std::size_t>(Reader(c.data).u32(), c.data.size() - 4);
    const auto first = c.data.begin() + 4, last = first + std::ptrdiff_t(n);
    return {first, std::find(first, last, 0)};
}
void collectClips(const Chunk& c, std::vector<Clip>& out) {
    for (const Chunk& k : c.children) {
        if (!k.list) continue;
        if (k.tag == kClip) {
            const Chunk *name = k.find(fourcc("cnam")), *data = k.find(fourcc("cani"));
            if (!name || !data || data->data.size() < 20) continue;
            Reader r(data->data);
            Clip clip;
            clip.name = text(*name);
            clip.animation = r.get<std::int32_t>();
            clip.loop = r.u32() != 0;
            clip.start = r.f32();
            clip.length = r.f32();
            clip.fps = r.f32();
            clip.id = k.id();
            const auto word = [&](std::uint32_t tag, std::uint32_t fallback) {
                const Chunk* c = k.find(tag);
                return c && !c->list && c->data.size() >= 4 ? Reader(c->data).u32() : fallback;
            };
            clip.backwards = word(fourcc("can6"), 0) != 0;
            clip.segments.push_back({clip.start, clip.length, clip.fps, clip.loop, word(fourcc("can7"), 1) != 0,
                                     word(fourcc("can5"), 1) != 0});
            if (const Chunk* c = k.find(fourcc("can2")); c && !c->list && c->data.size() >= 8) {
                Reader s(c->data);
                s.skip(8);  // count, current
                while (s.left() >= 24) {
                    Clip::Segment g;
                    g.start = s.f32();
                    g.length = s.f32();
                    g.fps = s.f32();
                    g.loop = s.u32() != 0;
                    g.stop = s.u32() != 0;
                    g.reset = s.u32() != 0;
                    clip.segments.push_back(g);
                }
            }
            for (const Chunk& c : k.children)
                if (c.tag == kClip) clip.parts.push_back(c.list ? c.id() : c.reference());
            out.push_back(std::move(clip));
        } else if (k.tag != kSet) {
            collectClips(k, out);
        }
    }
}
void collectBlends(const Chunk& c, std::vector<AnimationSet::Blend>& out) {
    for (const Chunk& k : c.children) {
        if (!k.list || k.tag == kSet) continue;
        if (k.tag == fourcc("CBG\xD0")) {
            std::vector<std::uint32_t> parts;
            for (const Chunk& p : k.children)
                if (p.tag == kClip) parts.push_back(p.list ? p.id() : p.reference());
            if (!parts.empty()) out.push_back({k.id(), {parts.front(), parts.back()}});
        }
        collectBlends(k, out);
    }
}
void collectSets(const Chunk& c, const Index& index, std::vector<AnimationSet>& out) {
    for (const Chunk& k : c.children) {
        if (!k.list) continue;
        if (const Chunk* mani = k.tag == kSet ? k.find(fourcc("MANI")) : nullptr; mani && mani->list) {
            AnimationSet s;
            const auto vectors = table(*mani, fourcc("valv")), rotations = table(*mani, fourcc("valq"));
            for (const Chunk& t : mani->children) {
                if (t.tag == fourcc("anim") && t.list) {
                    AnimationSet::Tracks a;
                    if (const Chunk* l = t.find(fourcc("posn"))) a.position = tracks<Vec3>(*l, vectors, index);
                    if (const Chunk* l = t.find(fourcc("rotn"))) a.rotation = tracks<Quat>(*l, rotations, index);
                    if (const Chunk* l = t.find(fourcc("scal"))) a.scale = tracks<Vec3>(*l, vectors, index);
                    s.animations.push_back(std::move(a));
                } else if (t.tag != fourcc("def~") && t.tag != fourcc("def!") && t.tag != fourcc("valv") &&
                           t.tag != fourcc("valq")) {
                    s.targets.push_back(t.list ? t.id() : t.reference());
                }
            }
            collectClips(k, s.clips);
            collectBlends(k, s.blends);
            for (const Clip& q : s.clips)
                if (q.animation < 0) s.groups.push_back(q);
            std::erase_if(s.clips, [&](const Clip& q) { return q.animation < 0 || q.animation >= int(s.animations.size()); });
            out.push_back(std::move(s));
        }
        collectSets(k, index, out);
    }
}
}  // namespace

Quat slerp(Quat a, Quat b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) { b = {-b.x, -b.y, -b.z, -b.w}; d = -d; }
    float p = 1 - t, q = t;
    if (d < 0.9995f) {
        const float angle = std::acos(d), s = std::sin(angle);
        p = std::sin(p * angle) / s;
        q = std::sin(q * angle) / s;
    }
    Quat r{a.x * p + b.x * q, a.y * p + b.y * q, a.z * p + b.z * q, a.w * p + b.w * q};
    const float n = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    return n > 1e-8f ? Quat{r.x / n, r.y / n, r.z / n, r.w / n} : Quat{};
}
Mat4 rotationMatrix(Quat q) {
    Mat4 r = Mat4::identity();
    const float n = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (n < 1e-12f) return r;
    const float s = 2 / n;
    r.m[0][0] = 1 - s * (q.y * q.y + q.z * q.z);
    r.m[0][1] = s * (q.x * q.y + q.z * q.w);
    r.m[0][2] = s * (q.x * q.z - q.y * q.w);
    r.m[1][0] = s * (q.x * q.y - q.z * q.w);
    r.m[1][1] = 1 - s * (q.x * q.x + q.z * q.z);
    r.m[1][2] = s * (q.y * q.z + q.x * q.w);
    r.m[2][0] = s * (q.x * q.z + q.y * q.w);
    r.m[2][1] = s * (q.y * q.z - q.x * q.w);
    r.m[2][2] = 1 - s * (q.x * q.x + q.y * q.y);
    return r;
}
void blend(Pose& into, const Pose& other, float w) {
    for (std::size_t i = 0; i < std::min(into.size(), other.size()); ++i) {
        into[i].position = lerp(into[i].position, other[i].position, w);
        into[i].scale = lerp(into[i].scale, other[i].scale, w);
        into[i].rotation = slerp(into[i].rotation, other[i].rotation, w);
    }
}

int AnimationSet::findClip(std::string_view name) const {
    for (std::size_t i = 0; i < clips.size(); ++i)
        if (clips[i].name == name) return int(i);
    return -1;
}
// A loop with "st" (stand) in its name, else a one-off stand animation.
int AnimationSet::idle() const {
    for (std::size_t i = 0; i < clips.size(); ++i)
        if (clips[i].loop && clips[i].name.find("st") != std::string::npos) return int(i);
    for (std::size_t i = 0; i < clips.size(); ++i)
        if (clips[i].name.find("std") != std::string::npos) return int(i);
    return -1;
}
void AnimationSet::sample(int animation, float frame, Pose& out) const {
    out.assign(targets.size(), {});
    const Tracks& t = animations[std::size_t(animation)];
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (i < t.position.size()) out[i].position = evaluate(t.position[i], frame, Vec3{});
        if (i < t.rotation.size()) out[i].rotation = evaluate(t.rotation[i], frame, Quat{});
        if (i < t.scale.size()) out[i].scale = evaluate(t.scale[i], frame, Vec3{1, 1, 1});
    }
}
void AnimationSet::sampleClip(const Clip& c, float seconds, Pose& out) const {
    float f = std::max(seconds * c.fps, 0.0f);
    f = c.length <= 0 ? 0 : c.loop ? std::fmod(f, c.length) : std::min(f, c.length);
    sample(c.animation, c.start + f, out);
}
std::vector<AnimationSet> parseAnimations(const Chunk& root) {
    Index index;
    indexObjects(root, index);
    std::vector<AnimationSet> out;
    collectSets(root, index, out);
    return out;
}

AnimationBinding::AnimationBinding(const AnimationSet& set, const Scene& scene) {
    for (const std::uint32_t id : set.targets) {
        int found = -1;
        for (std::size_t i = 0; id != 0 && i < scene.nodes.size(); ++i)
            if (scene.nodes[i].id == id) { found = int(i); ++count_; break; }
        nodes_.push_back(found);
    }
}
void AnimationBinding::apply(const Pose& pose, Scene& scene) const {
    for (std::size_t i = 0; i < std::min(pose.size(), nodes_.size()); ++i) {
        if (nodes_[i] < 0) continue;
        const NodePose& p = pose[i];
        SceneNode& n = scene.nodes[std::size_t(nodes_[i])];
        n.animated = true;
        n.local =
            Mat4::scaleTranslate(p.scale, {}) * rotationMatrix(p.rotation) * Mat4::scaleTranslate({1, 1, 1}, p.position);
    }
}
}  // namespace et::original
