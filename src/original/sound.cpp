#include "original/sound.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace et::original {
namespace {
constexpr std::uint32_t kSound2d = fourcc("CS2\xC4"), kSound3d = fourcc("CS3\xC4"), kMulti = fourcc("CMS\xC4");
constexpr std::uint32_t kEmitter = fourcc("CES\xC4"), kGroup = fourcc("CGS\xC4"), kVoice = fourcc("VOIC"), kWave = fourcc("WAVE");
constexpr std::uint32_t kClip = fourcc("CAN\xC9"), kBlend = fourcc("CBG\xD0"), kBehaviour = fourcc("CBH\xD3");

bool isSound(std::uint32_t tag) { return tag == kSound2d || tag == kSound3d || tag == kMulti; }
template <class T> T value(const Chunk& c, std::uint32_t tag, T fallback, std::size_t index = 0) {
    const Chunk* k = c.find(tag);
    if (!k || k->list || k->data.size() < (index + 1) * sizeof(T)) return fallback;
    T v;
    std::memcpy(&v, k->data.data() + index * sizeof(T), sizeof(T));
    return v;
}
std::uint32_t target(const Chunk& c) { return c.list ? c.id() : c.reference(); }
std::uint32_t target(const Chunk& c, std::uint32_t tag) {
    const Chunk* k = c.find(tag);
    return k ? target(*k) : 0;
}
std::string latin1(const std::uint8_t* p, std::size_t n) {
    std::string s;
    for (std::size_t i = 0; i < n && p[i]; ++i) {
        if (p[i] < 0x80) s += char(p[i]);
        else { s += char(0xC0 | p[i] >> 6); s += char(0x80 | (p[i] & 0x3F)); }
    }
    return s;
}
std::string className(const Chunk& c) {  // length, characters
    const Chunk* k = c.find(fourcc("cnam"));
    return !k || k->list || k->data.size() < 4 ? std::string() : latin1(k->data.data() + 4, k->data.size() - 4);
}
template <class F> void walk(const Chunk& c, F&& f) {
    for (const Chunk& k : c.children)
        if (k.list) {
            f(k);
            walk(k, f);
        }
}

std::shared_ptr<const Wave> wave(const Chunk& c) {
    const Chunk *f = c.find(fourcc("fmt ")), *d = c.find(fourcc("data"));
    if (!f || !d || f->data.size() < 16 || d->data.empty()) return nullptr;
    Reader r(f->data);
    const int format = r.u16(), channels = r.u16();
    const auto rate = r.u32();
    r.skip(6);
    const int size = r.u16();
    if (format != 1 || (channels != 1 && channels != 2) || rate < 1000 || rate > 200000 || (size != 8 && size != 16)) return nullptr;
    auto w = std::make_shared<Wave>();
    w->name = c.name();
    w->rate = int(rate);
    w->channels = channels;
    if (size == 16) {
        w->samples.resize(d->data.size() / 2);
        if (!w->samples.empty()) std::memcpy(w->samples.data(), d->data.data(), w->samples.size() * 2);
    } else {
        for (const std::uint8_t b : d->data) w->samples.push_back(std::int16_t((int(b) - 128) * 256));
    }
    w->samples.resize(w->samples.size() / std::size_t(channels) * std::size_t(channels));
    return w->samples.empty() ? nullptr : w;
}
bool sameText(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}
}  // namespace

std::shared_ptr<const Wave> parseWav(std::span<const std::uint8_t> file) {
    const auto tag = [&](std::size_t at, const char* t) { return at + 4 <= file.size() && std::memcmp(file.data() + at, t, 4) == 0; };
    if (!tag(0, "RIFF") || !tag(8, "WAVE")) return nullptr;
    Chunk c;
    for (std::size_t at = 12; at + 8 <= file.size();) {
        std::uint32_t size = 0;
        std::memcpy(&size, file.data() + at + 4, 4);
        const auto body = file.subspan(at + 8, std::min<std::size_t>(size, file.size() - at - 8));
        Chunk k;
        std::memcpy(&k.tag, file.data() + at, 4);
        k.data.assign(body.begin(), body.end());
        c.children.push_back(std::move(k));
        at += 8 + body.size() + (size & 1);
    }
    return wave(c);
}

const Sound* SoundBank::sound(std::uint32_t id) const {
    for (const Sound& s : sounds)
        if (s.id == id && id) return &s;
    return nullptr;
}
const MultiSound* SoundBank::multi(std::uint32_t id) const {
    for (const MultiSound& s : multis)
        if (s.id == id && id) return &s;
    return nullptr;
}
std::uint32_t SoundBank::find(std::string_view name) const {
    for (const MultiSound& s : multis)
        if (sameText(s.name, name)) return s.id;
    for (const Sound& s : sounds)
        if (sameText(s.name, name)) return s.id;
    return 0;
}

std::map<std::uint32_t, CharacterSounds> parseCharacterSounds(const Chunk& root) {
    std::map<std::uint32_t, CharacterSounds> out;
    walk(root, [&](const Chunk& c) {
        const Chunk* table = c.tag == kBehaviour ? c.find(fourcc("CBHS")) : nullptr;
        if (!table || table->list || !c.id()) return;
        std::vector<std::uint32_t> ids;  // clips, each followed by its sounds
        for (const Chunk& k : c.children)
            if (isSound(k.tag) || k.tag == kClip || k.tag == kBlend) ids.push_back(target(k));
        std::size_t next = 0;
        const auto take = [&] { return next < ids.size() ? ids[next++] : 0u; };
        CharacterSounds s;
        try {
            Reader r(table->data);
            s.states.resize(r.count(8));
            for (auto& state : s.states) {
                r.skip(r.u32());  // name of the state
                const std::uint32_t clips = r.count(4);
                for (std::uint32_t i = 0; i < clips; ++i) {
                    const std::uint32_t clip = take(), sounds = r.count(12);
                    for (std::uint32_t k = 0; k < sounds; ++k) {
                        CharacterSounds::Cue q{clip, r.f32(), 0, 0, 0};
                        q.from = r.f32();
                        q.width = r.f32();
                        q.sound = take();
                        if (q.sound && clip) state.push_back(q);
                    }
                }
            }
        } catch (const std::exception&) {  // keep what was read
        }
        out.emplace(c.id(), std::move(s));
    });
    return out;
}

SoundBank parseSounds(const Chunk& root) {
    SoundBank bank;
    std::map<std::uint32_t, const Chunk*> voices, waves;
    std::vector<const Chunk*> sounds, multis, links;
    std::map<std::uint32_t, std::string> clips;       // by "cent"
    std::map<std::uint32_t, std::uint32_t> soundIds;  // "cent" to id
    walk(root, [&](const Chunk& c) {
        const std::uint32_t id = c.id();
        if (c.tag == kVoice && id) voices.emplace(id, &c);
        else if (c.tag == kWave && id) waves.emplace(id, &c);
        else if (c.tag == kSound2d || c.tag == kSound3d) sounds.push_back(&c);
        else if (c.tag == kMulti) multis.push_back(&c);
        else if (c.tag == fourcc("KLC\xC2") || c.tag == fourcc("KML\xC2")) links.push_back(&c);
        if (const std::uint32_t e = value(c, fourcc("cent"), 0u)) {
            if (c.tag == kClip) clips.emplace(e, className(c));
            else if (isSound(c.tag)) soundIds.emplace(e, id);
        }
    });
    std::map<std::uint32_t, std::shared_ptr<const Wave>> decoded;
    std::map<std::uint32_t, int> index;
    for (const Chunk* c : sounds) {
        Sound s;
        s.id = c->id();
        s.name = className(*c);
        s.spatial = c->tag == kSound3d;
        s.volume = value(*c, fourcc("cvo2"), 1.0f);
        s.kind = Sound::Kind(std::min(value(*c, fourcc("cvo4"), 0u), 2u));
        const std::uint32_t flags = value(*c, fourcc("cvo6"), 12u);
        s.automatic = flags & 1;
        s.interrupts = flags & 4;
        s.emitter = target(*c, kEmitter);
        s.group = target(*c, kGroup);
        const Chunk* v = c->find(kVoice);
        if (v && !v->list) {
            const auto i = voices.find(v->reference());
            v = i == voices.end() ? nullptr : i->second;
        }
        if (v) {
            const std::uint32_t f = value(*v, fourcc("!sfl"), 0u);
            s.loop = f & 1;
            s.automatic |= (f >> 31) != 0;
            s.pan = std::clamp(value(*v, fourcc("Aspa"), 0.0f), -1.0f, 1.0f);
            s.pitch = std::clamp(value(*v, fourcc("Aspi"), 1.0f), 0.1f, 4.0f);
            s.nearest = std::max(value(*v, fourcc("Afas"), s.nearest), 1.0f);
            s.farthest = value(*v, fourcc("Afae"), s.farthest);
            s.rolloff = value(*v, fourcc("Adas"), s.rolloff);
            if (const Chunk* w = v->find(kWave)) {
                const std::uint32_t id = target(*w);
                if (!w->list)
                    if (const auto i = waves.find(id); i != waves.end()) w = i->second;
                if (w->list) {
                    const auto [i, fresh] = decoded.emplace(id, nullptr);
                    if (fresh || !id) i->second = wave(*w);
                    s.wave = i->second;
                }
            }
            if (f & 0x100) {  // streamed
                s.file = v->name();
                if (const auto slash = s.file.find_last_of("\\/"); slash != std::string::npos) s.file.erase(0, slash + 1);
            }
        }
        if (s.id) index.emplace(s.id, int(bank.sounds.size()));
        bank.sounds.push_back(std::move(s));
    }
    for (const Chunk* c : multis) {
        MultiSound m;
        m.id = c->id();
        m.name = className(*c);
        m.mode = MultiSound::Mode(std::min(value(*c, fourcc("cmsd"), 0u), 2u));
        m.volume = value(*c, fourcc("cmsd"), 1.0f, 1);
        m.repeat = value(*c, fourcc("cms0"), 0u) != 0;
        for (const Chunk& k : c->children)
            if (k.tag == kSound2d || k.tag == kSound3d)
                if (const auto i = index.find(target(k)); i != index.end()) m.sounds.push_back(i->second);
        bank.multis.push_back(std::move(m));
    }
    bank.characters = parseCharacterSounds(root);
    // "When this clip starts or ends, start or stop that sound": one source, some targets.
    for (const Chunk* c : links) {
        const Chunk* d = c->find(fourcc("cct3"));
        if (!d || d->list) continue;
        std::vector<std::uint32_t> w(d->data.size() / 4);
        if (w.size() < 6) continue;
        std::memcpy(w.data(), d->data.data(), w.size() * 4);
        const auto clip = clips.find(w[3]);
        const std::uint32_t event = w[4] & 0xFFFF;
        if (w[0] != 1 || w[2] != kClip || clip == clips.end() || (event != 2 && event != 7)) continue;
        for (std::size_t i = 6; i + 4 < w.size(); i += 5)
            if (const auto s = soundIds.find(w[i + 3]); isSound(w[i + 2]) && s != soundIds.end())
                bank.clipCues.push_back({clip->second, event == 7, s->second, (w[i + 4] & 0xFFFF) == 1});
    }
    return bank;
}
}  // namespace et::original
