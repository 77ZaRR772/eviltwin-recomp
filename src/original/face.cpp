#include "original/face.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace et::original {
namespace {
bool starts(const Chunk& c, const char* tag) { return std::memcmp(&c.tag, tag, 3) == 0; }
struct Words {
    const Bytes* d = nullptr;
    std::size_t at = 0;
    explicit Words(const Chunk* c) : d(c && !c->list ? &c->data : nullptr) {}
    explicit operator bool() const { return d && at + 4 <= d->size(); }
    template <class T> T take() {
        T v{};
        if (d && at + sizeof(T) <= d->size()) std::memcpy(&v, d->data() + at, sizeof(T));
        at += sizeof(T);
        return v;
    }
    int i() { return take<std::int32_t>(); }
    std::uint32_t u() { return take<std::uint32_t>(); }
    float f() { const float v = take<float>(); return std::isfinite(v) ? v : 0; }
};

struct FaceParser {
    std::map<std::uint32_t, const Chunk*> defined;
    std::vector<const Chunk*> found;

    void index(const Chunk& c) {
        for (const Chunk& k : c.children) {
            if (!k.list) continue;
            if (const std::uint32_t id = k.id()) defined.emplace(id, &k);
            if (starts(k, "CMX")) found.push_back(&k);
            index(k);
        }
    }
    const Chunk* resolve(const Chunk& c) const {
        if (c.list) return &c;
        const auto i = defined.find(c.reference());
        return i == defined.end() ? nullptr : i->second;
    }
    // What `c` holds or refers to of this kind, in order.
    std::vector<const Chunk*> all(const Chunk& c, const char* tag) const {
        std::vector<const Chunk*> out;
        for (const Chunk& k : c.children)
            if (starts(k, tag) && (k.list || k.data.size() == 4))
                if (const Chunk* q = resolve(k)) out.push_back(q);
        return out;
    }
    template <class T> static int find(const std::vector<T>& v, std::uint32_t id) {
        for (std::size_t i = 0; i < v.size(); ++i)
            if (v[i].id == id) return int(i);
        return -1;
    }

    Face face(const Chunk& c) const {
        Face f;
        f.uid = Words(c.find(fourcc("cent"))).u();
        for (const Chunk& k : c.children)
            if (starts(k, "CMS")) { f.state = k.list ? k.id() : k.reference(); break; }
        const auto shape = [&](const Chunk& s) {
            if (const int known = find(f.shapes, s.id()); known >= 0) return known;
            Face::Shape out;
            out.id = s.id();
            Words w(s.find(fourcc("cemt")));
            for (int n = w.i(); n > 0 && w; --n) {
                Face::Point p;
                p.index = w.u();
                p.position.x = w.f(); p.position.y = w.f(); p.position.z = w.f();
                out.points.push_back(p);
            }
            f.shapes.push_back(std::move(out));
            return int(f.shapes.size()) - 1;
        };
        for (const Chunk* q : all(c, "CEO")) {
            Words w(q->find(fourcc("ceob")));
            if (!w) continue;
            Face::Region r;
            r.id = q->id();
            r.width = w.i(); r.height = w.i(); r.textureWidth = w.i(); r.textureHeight = w.i();
            r.column = w.i(); r.row = w.i();
            r.stepU = w.f(); r.stepV = w.f();
            r.talks = w.i() != 0;
            for (int n = w.i(); n > 0 && w; --n) r.points.push_back(w.u());
            std::vector<int> sounds;
            for (int n = w.i(); n > 0 && w; --n) sounds.push_back(w.i());
            const std::uint32_t mask = w.u();  // which sounds have a shape
            const auto shapes = all(*q, "CEM");
            for (std::size_t i = 0, next = 0; i < sounds.size() && i < 32; ++i)
                if (mask >> i & 1 && next < shapes.size() && sounds[i] >= 0 && sounds[i] < 256) {
                    if (int(r.shapes.size()) <= sounds[i]) r.shapes.resize(std::size_t(sounds[i]) + 1, -1);
                    r.shapes[std::size_t(sounds[i])] = shape(*shapes[next++]);
                }
            r.blinks = Words(q->find(fourcc("ceo1"))).i() != 0;
            f.regions.push_back(std::move(r));
        }
        Words w(c.find(fourcc("cmxp")));
        const bool usual = w.i() != 0;
        for (int n = w.i(); n > 0 && w; --n) {
            const char letter = w.take<char>();
            f.sounds.emplace_back(letter, w.i());
        }
        Words b(c.find(fourcc("cmx1")));
        const std::uint32_t flags = b.u();
        f.canBlink = flags & 1;
        f.blinks = flags & 2;
        if (f.canBlink) {
            f.blinkColumn = b.i(); f.blinkRow = b.i();
            f.blinkEvery = b.f(); f.blinkSpread = b.f(); f.blinkFor = b.f();
        }
        const auto moods = all(c, "CEX");
        for (std::size_t i = usual ? 1 : 0; i < moods.size(); ++i) {
            Face::Mood m;
            m.id = moods[i]->id();
            if (const Chunk* n = moods[i]->find(fourcc("cnam")); n && !n->list)
                for (std::size_t k = 4; k < n->data.size() && n->data[k]; ++k) m.name += char(n->data[k]);
            for (const Chunk* p : all(*moods[i], "CEO")) {
                Words at(p->find(fourcc("ceoc")));
                if (!at) continue;
                const int column = at.i(), row = at.i();
                for (const Chunk* r : all(*p, "CEO"))
                    if (const int k = find(f.regions, r->id()); k >= 0) m.pictures.push_back({k, column, row});
            }
            Words frames(moods[i]->find(fourcc("cexp")));
            for (const Chunk* s : all(*moods[i], "CEM")) m.shapes.emplace_back(shape(*s), std::max(frames.i(), 1));
            f.moods.push_back(std::move(m));
        }
        if (usual && !moods.empty()) f.usual = find(f.moods, moods[0]->id());
        return f;
    }
};
}  // namespace

int Face::soundOf(char c) const {
    for (std::size_t i = 0; i < sounds.size(); ++i)
        if (sounds[i].first == c) return int(i);
    return -1;
}
std::vector<Face> parseFaces(const Chunk& root) {
    FaceParser p;
    p.index(root);
    std::vector<Face> out;
    for (const Chunk* c : p.found) out.push_back(p.face(*c));
    return out;
}
}  // namespace et::original
