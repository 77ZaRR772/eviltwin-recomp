#include "original/logic.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace et::original {
namespace {
constexpr std::uint32_t kName = fourcc("xnam"), kObject = fourcc("aobj");
constexpr std::uint32_t kProperty = fourcc("XPR\xD0"), kTemplate = fourcc("XSY\xD3"), kInstance = fourcc("ASY\xD3");

using Words = std::vector<std::uint32_t>;
Words words(const Chunk& c, std::uint32_t tag) {
    Words w;
    if (const Chunk* k = c.find(tag); k && !k->list) {
        w.resize(k->data.size() / 4);
        if (!w.empty()) std::memcpy(w.data(), k->data.data(), w.size() * 4);
    }
    return w;
}
std::uint32_t uidOf(const Chunk& c) {
    const Chunk* n = c.find(kName);
    if (!n || n->list || n->data.size() < 8) return 0;
    std::uint32_t v;
    std::memcpy(&v, n->data.data() + n->data.size() - 4, 4);
    return v;
}
std::string nameOf(const Chunk& c) {  // length, characters with a final zero, uid
    const Chunk* n = c.find(kName);
    if (!n || n->list || n->data.size() < 8) return {};
    const auto first = n->data.begin() + 4, last = n->data.end() - 4;
    std::string s;
    for (auto i = first; i != last && *i; ++i) {  // Windows-1252, Latin part
        if (*i < 0x80) s += char(*i);
        else { s += char(0xC0 | *i >> 6); s += char(0x80 | (*i & 0x3F)); }
    }
    return s;
}
std::uint32_t at(const Words& w, std::size_t i) { return i < w.size() ? w[i] : 0; }

struct Template {
    struct Parameter { std::uint32_t uid; std::string name; int type; };
    struct Detector { std::uint32_t target, event; int phase; };
    using Pairs = std::vector<std::array<std::uint32_t, 2>>;
    struct Context { Pairs properties, detections; };
    std::vector<Parameter> parameters;
    std::map<std::uint32_t, Detector> detectors;
    std::map<std::uint32_t, Context> contexts;
    std::map<std::uint32_t, std::vector<std::array<std::uint32_t, 4>>> behaviours;
    std::vector<std::array<std::uint32_t, 2>> rules;  // context, behaviour
    std::string name;

    explicit Template(const Chunk& c) : name(nameOf(c)) {
        for (const Chunk& k : c.children) {
            if (!k.list) continue;
            const std::uint32_t id = uidOf(k);
            if (k.tag == fourcc("XOB\xCA")) {
                parameters.push_back({id, nameOf(k), int(at(words(k, fourcc("xobj")), 0))});
            } else if (k.tag == fourcc("XDE\xD4")) {
                const Words w = words(k, fourcc("xdet"));
                const Chunk* p = k.find(fourcc("xde2"));
                detectors[id] = {at(w, 1), at(w, 2), p && !p->data.empty() ? p->data[0] : 0};
            } else if (k.tag == fourcc("XCT\xD8")) {
                Context q;
                const Words a = words(k, fourcc("xctx")), b = words(k, fourcc("xct2"));
                for (std::size_t i = 0; i < at(a, 1) && 3 + 2 * i < a.size(); ++i) q.properties.push_back({a[2 + 2 * i], a[3 + 2 * i]});
                for (std::size_t i = 0; i < at(b, 0) && 2 + 2 * i < b.size(); ++i) q.detections.push_back({b[1 + 2 * i], b[2 + 2 * i]});
                contexts[id] = std::move(q);
            } else if (k.tag == fourcc("XBH\xD6")) {
                const Words w = words(k, fourcc("xbh1"));
                auto& out = behaviours[id];
                for (std::size_t i = 0; i < at(w, 1) && 5 + 4 * i < w.size(); ++i)
                    out.push_back({w[2 + 4 * i], w[3 + 4 * i], w[4 + 4 * i], w[5 + 4 * i]});
            } else if (k.tag == fourcc("XCH\xC7")) {
                const Words w = words(k, fourcc("xchg"));
                rules.push_back({at(w, 1), at(w, 2)});
            }
        }
    }
};

void collectIds(const Chunk& c, std::map<std::uint32_t, std::uint32_t>& ids) {
    for (const Chunk& k : c.children) {
        if (!k.list) continue;
        const Chunk* n = k.find(fourcc("cent"));
        if (n && !n->list && n->data.size() >= 4 && k.id()) ids.emplace(Reader(n->data).u32(), k.id());
        collectIds(k, ids);
    }
}

struct Collector {
    LogicData& out;
    std::map<std::uint32_t, int> byUid;
    std::map<std::uint32_t, std::array<std::uint32_t, 4>> properties;
    std::map<std::uint32_t, Template> templates;
    std::vector<const Chunk*> instances;

    void walk(const Chunk& c) {
        for (const Chunk& k : c.children) {
            if (!k.list) continue;
            if (k.tag == kProperty) {
                const Words w = words(k, fourcc("xprp"));
                properties[uidOf(k)] = {at(w, 0), at(w, 1), at(w, 2), at(w, 3)};
            } else if (k.tag == kTemplate) {
                templates.emplace(uidOf(k), Template(k));
            } else if (k.tag == kInstance) {
                instances.push_back(&k);
            } else {
                if (const Words type = words(k, kObject); !type.empty()) object(k, int(type[0]));
                else if (isPart(k.tag) && k.id()) fill(out.parts[{k.tag, k.id()}], k);
                walk(k);
            }
        }
    }
    static bool isPart(std::uint32_t tag) {
        return tag == fourcc("CDE\xD4") || tag == fourcc("CMV\xD4") || tag == fourcc("CVL\xC3") || tag == fourcc("CSO\xCD") ||
               tag == fourcc("CGE\xCE") || tag == fourcc("CFX\xCC") ||
               tag == fourcc("CLA\xD4");  // a head that watches
    }
    void object(const Chunk& c, int type) {
        LogicObject o;
        fill(o, c);
        o.uid = uidOf(c);
        o.id = c.id();
        o.name = nameOf(c);
        o.type = type;
        if (byUid.emplace(o.uid, int(out.objects.size())).second) out.objects.push_back(std::move(o));
    }
    static void fill(LogicObject& o, const Chunk& c) {
        for (const Chunk& k : c.children) {
            if (k.list) { if (k.id()) o.references.push_back({k.tag, k.id()}); continue; }
            // Class tags end in a character outside ASCII; those chunks refer to an object.
            if (k.data.size() == 4 && (k.tag >> 24) >= 0x80) o.references.push_back({k.tag, k.reference()});
            else o.data[k.tag] = k.data;
        }
    }
    void instance(const Chunk& c) {
        const Words w = words(c, fourcc("asys"));
        const auto t = templates.find(at(w, 0));
        if (t == templates.end()) {
            out.warnings.push_back(nameOf(c) + ": unknown rule template");
            return;
        }
        const Template& s = t->second;
        std::map<std::uint32_t, int> actual;  // parameter to object
        for (std::size_t i = 0; i < s.parameters.size() && i + 1 < w.size(); ++i) {
            const auto& p = s.parameters[i];
            if (w[i + 1] == 0) continue;
            const auto [k, fresh] = byUid.emplace(w[i + 1], int(out.objects.size()));
            if (fresh) {
                LogicObject o;
                o.uid = w[i + 1];
                o.name = p.name;
                o.type = p.type;
                o.external = true;
                out.objects.push_back(std::move(o));
            }
            actual[p.uid] = k->second;
        }
        const auto object = [&](std::uint32_t parameter) {
            const auto i = actual.find(parameter);
            return i == actual.end() ? -1 : i->second;
        };
        for (const auto& [context, behaviour] : s.rules) {
            const auto q = s.contexts.find(context);
            const auto b = s.behaviours.find(behaviour);
            if (q == s.contexts.end() || b == s.behaviours.end()) continue;
            LogicRule r;
            r.name = nameOf(c);
            bool complete = true;  // a condition on an object that was left out can never be true
            for (const auto& [property, parameter] : q->second.properties) {
                const auto p = properties.find(property);
                const int o = object(parameter);
                if (p == properties.end() || o < 0) { complete = false; break; }
                r.properties.push_back({o, int(p->second[0]), int(p->second[1]), p->second[2]});
            }
            for (const auto& [detector, parameter] : q->second.detections) {
                const auto d = s.detectors.find(detector);
                const int o = object(parameter), target = d == s.detectors.end() ? -1 : object(d->second.target);
                if (o < 0 || target < 0) { complete = false; break; }
                r.detections.push_back({o, int(d->second.event), target, d->second.phase});
            }
            for (const auto& [action, parameter, source, property] : b->second)
                if (const int o = object(parameter); o >= 0)
                    r.actions.push_back({o, int(action), source ? object(source) : -1, int(property)});
            if (complete && !r.actions.empty()) out.rules.push_back(std::move(r));
        }
    }
};
}  // namespace

std::uint32_t LogicObject::reference(std::uint32_t tag) const {
    for (const Reference& r : references)
        if (r.tag == tag) return r.id;
    return 0;
}
std::uint32_t LogicObject::u32(std::uint32_t tag, std::size_t index) const {
    const auto i = data.find(tag);
    std::uint32_t v = 0;
    if (i != data.end() && index * 4 + 4 <= i->second.size()) std::memcpy(&v, i->second.data() + index * 4, 4);
    return v;
}
float LogicObject::f32(std::uint32_t tag, std::size_t index) const { return std::bit_cast<float>(u32(tag, index)); }

int LogicData::find(std::uint32_t uid) const {
    for (std::size_t i = 0; i < objects.size(); ++i)
        if (objects[i].uid == uid) return int(i);
    return -1;
}
int LogicData::find(std::string_view name) const {
    for (std::size_t i = 0; i < objects.size(); ++i)
        if (objects[i].name == name) return int(i);
    return -1;
}

const Film* LogicData::film(std::uint32_t uid) const {
    for (const Film& f : films)
        if (f.uid == uid) return &f;
    return nullptr;
}
LogicData parseLogic(const Chunk& root) {
    LogicData d;
    Collector c{d, {}, {}, {}, {}};
    c.walk(root);
    collectIds(root, d.ids);
    d.films = parseFilms(root);
    d.faces = parseFaces(root);
    for (const Chunk* i : c.instances) c.instance(*i);
    d.characterSounds = parseCharacterSounds(root);
    return d;
}

bool compareProperty(int op, std::uint32_t v, std::uint32_t c) {
    const auto a = std::int32_t(v), b = std::int32_t(c);
    const float x = std::bit_cast<float>(v), y = std::bit_cast<float>(c);
    switch (op) {
        case 1: return (v != 0) == (c != 0);
        case 3: return x > y;
        case 4: return x >= y;
        case 5: return x < y;
        case 6: return x <= y;
        case 7: return x == y;
        case 8: return x != y;
        case 10: return a > b;
        case 11: return a >= b;
        case 12: return a < b;
        case 13: return a <= b;
        case 14: return a == b;
        case 15: return a != b;
        default: return false;  // 9 and 16..42 are not used by any level
    }
}
}  // namespace et::original
