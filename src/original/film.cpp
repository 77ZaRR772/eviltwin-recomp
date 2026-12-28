#include "original/film.h"

#include <algorithm>
#include <map>

namespace et::original {
namespace {
bool is(const Chunk& c, const char (&tag)[5]) { return c.tag == fourcc(tag); }
bool starts(const Chunk& c, const char* tag) { return std::memcmp(&c.tag, tag, 3) == 0; }
std::uint32_t word(const Chunk* c, std::size_t i) {
    std::uint32_t v = 0;
    if (c && !c->list && i * 4 + 4 <= c->data.size()) std::memcpy(&v, c->data.data() + i * 4, 4);
    return v;
}
float number(const Chunk* c, std::size_t i) {
    const std::uint32_t v = word(c, i);
    float f;
    std::memcpy(&f, &v, 4);
    return std::isfinite(f) ? f : 0;
}
Vec3 vector(const Chunk* c, std::size_t i) { return {number(c, i), number(c, i + 1), number(c, i + 2)}; }
std::string text(const Chunk* c) {  // length, characters up to a zero
    std::string s;
    if (!c || c->list) return s;
    for (std::size_t i = 4; i < c->data.size() && c->data[i]; ++i) s += char(c->data[i]);
    return s;
}
// The uid of an object: the last word of its name.
std::uint32_t uidOf(const Chunk& c) {
    const Chunk* n = c.find(fourcc("xnam"));
    if (!n || n->list || n->data.size() < 8) return 0;
    std::uint32_t v;
    std::memcpy(&v, n->data.data() + n->data.size() - 4, 4);
    return v;
}

struct FilmParser {
    std::map<std::uint32_t, const Chunk*> defined;
    std::vector<const Chunk*> found;
    std::vector<Film> films;

    explicit FilmParser(const Chunk& root) {
        index(root);
        for (const Chunk* c : found) film(*c);
    }
    void index(const Chunk& c) {
        for (const Chunk& k : c.children) {
            if (!k.list) continue;
            if (const std::uint32_t id = k.id()) defined.emplace(id, &k);
            if (is(k, "MMN\xC7")) found.push_back(&k);
            index(k);
        }
    }
    const Chunk* resolve(const Chunk& c) const {
        if (c.list) return &c;
        const auto i = defined.find(c.reference());
        return i == defined.end() ? nullptr : i->second;
    }
    static Film::Kind kindOf(const Chunk& c) {
        using K = Film::Kind;
        if (is(c, "MAN\xC9")) return K::Clip;
        if (is(c, "MCA\xCD")) return K::Camera;
        if (is(c, "MSN\xC4")) return K::Speech;
        if (is(c, "MTI\xCD")) return K::Timer;
        if (is(c, "MMV\xD4")) return K::Movement;
        if (is(c, "MMS\xC8")) return K::Body;
        if (is(c, "MMS\xC3")) return K::Pipe;
        if (is(c, "MFX\xC7")) return K::Effect;
        if (is(c, "MLU\xCD")) return K::Light;
        if (is(c, "MPS\xC4")) return K::Sound;
        if (starts(c, "MMX")) return K::Face;
        return K::Other;
    }
    static Film::Link link(const Chunk* c) { return {word(c, 0), word(c, 1)}; }
    static Film::Signal signal(const Chunk& c, int tool) {
        const bool action = starts(c, "MAC");
        const Chunk* w = c.find(action ? fourcc("mact") : fourcc("mtag"));
        Film::Signal s;
        s.tool = tool;
        s.op = int(word(w, 0));
        s.type = int(word(w, 1));
        s.value = word(w, 2);
        s.number[0] = number(w, 2);
        s.number[1] = number(w, 3);
        if (s.type == 4) s.object = {s.value, word(c.find(action ? fourcc("mac1") : fourcc("mta1")), 0)};
        return s;
    }
    void path(const Chunk& c, Film::Tool& t, int depth = 0) const {
        if (const Chunk* w = c.find(fourcc("cpm1")))
            for (std::size_t i = 0, n = std::min<std::size_t>(word(w, 0), w->data.size() / 16); i < n; ++i) t.directions.push_back(vector(w, 1 + 4 * i));
        if (const Chunk* w = c.find(fourcc("csom"))) {
            if (const std::uint32_t n = word(w, 1); n < 1000) {
                if (t.path.size() <= n) t.path.resize(n + 1);
                t.path[n] = {vector(w, 2), std::sqrt(std::max(number(w, 0), 0.0f)), number(c.find(fourcc("cmst")), 0), true};
            }
        }
        if (depth > 6) return;
        for (const Chunk& k : c.children)
            if (starts(k, "CPM") || starts(k, "CPT") || starts(k, "CMS") || starts(k, "CSO"))
                if (const Chunk* q = resolve(k)) path(*q, t, depth + 1);
    }
    void film(const Chunk& c) {
        Film f;
        f.uid = uidOf(c);
        f.name = text(c.find(fourcc("xnam")));
        std::map<std::uint32_t, Film::Signal> signals;  // by id
        const auto collect = [&](const Chunk& owner, int tool) {
            for (const Chunk& k : owner.children)
                if (k.list && (starts(k, "MAC") || starts(k, "MTA"))) signals[k.id()] = signal(k, tool);
        };
        collect(c, -1);
        for (const Chunk& ref : c.children) {
            const Chunk* mob = starts(ref, "MOB") ? resolve(ref) : nullptr;
            if (!mob) continue;
            Film::Player p;
            p.name = text(mob->find(fourcc("xnam")));
            p.object = link(mob->find(fourcc("mob3")));
            for (const Chunk& k : mob->children) {
                if (!k.list || starts(k, "MAC") || starts(k, "MTA")) continue;
                Film::Tool t;
                t.kind = kindOf(k);
                t.name = text(k.find(fourcc("xnam")));
                t.player = int(f.players.size());
                switch (t.kind) {
                    case Film::Kind::Clip: t.target = link(k.find(fourcc("man1"))); break;
                    case Film::Kind::Camera: t.target = {fourcc("CCA\xCD"), word(k.find(fourcc("mca1")), 0)}; break;
                    case Film::Kind::Effect: t.target = link(k.find(fourcc("mfx2"))); break;
                    case Film::Kind::Body:
                        t.target = link(k.find(fourcc("mms1")));
                        if (const Chunk* n = k.find(fourcc("mms2")); n && n->data.size() >= 4) t.lookLimit = Reader(n->data).f32();
                        if (const Chunk* n = k.find(fourcc("mmsh")); n && n->data.size() >= 4) t.lookSpeed = Reader(n->data).f32();
                        break;
                    case Film::Kind::Light: t.target = link(k.find(fourcc("mlu1"))); break;
                    case Film::Kind::Face: t.target = {fourcc("CMX\xD0"), word(k.find(fourcc("mmx0")), 0)}; break;
                    case Film::Kind::Speech:
                        for (const Chunk& v : k.children)
                            if (starts(v, "CCS")) {
                                const Chunk* q = resolve(v);
                                const std::string s = q ? text(q->find(fourcc("cnam"))) : "";
                                t.voices.push_back(s.size() >= 12 && s.find_first_not_of("0123456789") >= 12 ? s.substr(0, 12) : "");
                                std::uint32_t face = 0;
                                if (q)
                                    for (const Chunk& l : q->children)
                                        if (starts(l, "CLI"))
                                            if (const Chunk* lips = resolve(l)) face = word(lips->find(fourcc("clip")), 0);
                                t.faces.push_back(face);
                            }
                        break;
                    case Film::Kind::Sound:
                        for (const Chunk& v : k.children)
                            if (starts(v, "CS2") || starts(v, "CS3")) t.sounds.push_back(v.list ? v.id() : v.reference());
                        break;
                    case Film::Kind::Movement:
                        path(k, t);
                        t.turnBase = number(k.find(fourcc("mmvt")), 0);
                        t.turnMore = number(k.find(fourcc("mmvt")), 1);
                        if (const Chunk* m = k.find(fourcc("mmv0"))) {
                            t.follow = int(word(m, 0));
                            if (t.follow == 2) t.offset = vector(m, 1);
                        }
                        t.watched = link(k.find(fourcc("mmv5")));
                        break;
                    default: break;
                }
                collect(k, int(f.tools.size()));
                p.tools.push_back(int(f.tools.size()));
                f.tools.push_back(std::move(t));
            }
            if (const std::uint32_t i = word(mob->find(fourcc("mob2")), 0); i < p.tools.size() && f.tools[std::size_t(p.tools[i])].kind == Film::Kind::Clip)
                p.idle = p.tools[i];
            f.players.push_back(std::move(p));
        }
        const auto add = [&](Film::Event& e, const Chunk& k) {
            const bool action = starts(k, "MAC");
            if (!action && !starts(k, "MTA")) return;
            auto& to = action ? e.actions : e.conditions;
            if (k.list) { signals.emplace(k.id(), signal(k, -1)); }
            if (const auto s = signals.find(k.list ? k.id() : k.reference()); s != signals.end()) to.push_back(s->second);
        };
        // What one event defines another may use, so all definitions come first.
        for (const Chunk& e : c.children)
            if (e.list && starts(e, "MEV")) collect(e, -1);
        for (const Chunk& ref : c.children) {
            const Chunk* k = starts(ref, "MEV") ? resolve(ref) : nullptr;
            if (!k) continue;
            Film::Event e;
            e.name = text(k->find(fourcc("xnam")));
            e.last = word(k->find(fourcc("mevt")), 0) != 0;
            e.enabled = !k->find(fourcc("mev1")) || word(k->find(fourcc("mev1")), 0) != 0;
            for (const Chunk& s : k->children) add(e, s);
            if (e.name.starts_with("<CUT>")) f.cut = int(f.events.size());
            f.events.push_back(std::move(e));
        }
        films.push_back(std::move(f));
    }
};
}  // namespace

std::vector<Film> parseFilms(const Chunk& root) { return FilmParser(root).films; }
}  // namespace et::original
