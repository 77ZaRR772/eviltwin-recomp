#include "game/sounds.h"

#include <algorithm>

namespace et {
using original::MultiSound;
using original::Sound;

SoundSet::SoundSet(original::SoundBank bank, Mixer& mixer, Loader load)
    : bank_(std::move(bank)), mixer_(mixer), load_(std::move(load)), states_(bank_.sounds.size()), sequences_(bank_.multis.size()) {}
SoundSet::~SoundSet() {
    for (const State& s : states_) mixer_.stop(s.voice);
}
std::uint32_t SoundSet::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    return seed_ ^= seed_ << 5;
}

void SoundSet::start() {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (bank_.sounds[i].automatic) begin(i, 1, std::nullopt);
}
// Orig: EvilTwin.exe 0x00427AE0, 0x00427FF0 (an emitter makes one sound at a time)
void SoundSet::begin(std::size_t i, float multi, std::optional<Vec3> fixed) {
    const Sound& s = bank_.sounds[i];
    State& q = states_[i];
    if (mixer_.playing(q.voice) && !s.interrupts) return;
    if (s.spatial && s.emitter) {
        if (const auto k = speaking_.find(s.emitter); k != speaking_.end() && k->second != i) {
            if (mixer_.playing(states_[k->second].voice) && !bank_.sounds[k->second].interrupts) return;
            end(k->second);
        }
        speaking_[s.emitter] = i;
    }
    end(i);
    if (!s.file.empty() && !q.looked) {
        q.looked = true;
        if (load_) q.file = load_(s.file);
        if (!q.file) missing_.push_back(s.file);
        else if ((q.wave = original::parseWav(*q.file))) q.file.reset();
    }
    Mixer::Source source;
    if (q.file) source.mp3 = q.file;
    else if (const auto& w = q.wave ? q.wave : s.wave) {
        source.owner = w;
        source.pcm = {w->rate, w->channels, w->samples.data(), w->samples.size()};
    } else return;
    q.multi = multi;
    q.fixed = fixed;
    if (s.spatial && !fixed && place_ && s.emitter)
        if (const auto p = place_(s.emitter)) q.last = p;
    q.voice = mixer_.play(std::move(source), s.loop, s.kind, gain(i), s.pitch);
    if (paused_ && s.kind != Sound::Music) mixer_.pause(q.voice, true);
}
void SoundSet::end(std::size_t i) {
    mixer_.stop(states_[i].voice);
    states_[i].voice = 0;
}
void SoundSet::next(std::size_t index, std::optional<Vec3> fixed) {
    const MultiSound& m = bank_.multis[index];
    Sequence& q = sequences_[index];
    const int n = int(m.sounds.size());
    if (n == 0) return;
    if (m.mode == MultiSound::Random) {
        int k = int(random() % std::uint32_t(n));
        if (k == q.last && n > 1) k = (k + 1 + int(random() % std::uint32_t(n - 1))) % n;
        q.now = k;
    }
    q.now %= n;
    q.last = q.now;
    q.busy = true;
    begin(std::size_t(m.sounds[std::size_t(q.now)]), m.volume, fixed);
    if (m.mode == MultiSound::OneByOne) q.now = (q.now + 1) % n;
}
void SoundSet::play(std::uint32_t id) {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (id && bank_.sounds[i].id == id) return begin(i, 1, std::nullopt);
    for (std::size_t i = 0; i < sequences_.size(); ++i)
        if (id && bank_.multis[i].id == id) {
            if (bank_.multis[i].mode == MultiSound::InOrder) sequences_[i].now = 0;
            return next(i, std::nullopt);
        }
}
void SoundSet::playAt(std::uint32_t id, Vec3 place) {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (id && bank_.sounds[i].id == id) return begin(i, 1, place);
    for (std::size_t i = 0; i < sequences_.size(); ++i)
        if (id && bank_.multis[i].id == id) return next(i, place);
}
void SoundSet::stop(std::uint32_t id) {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (id && bank_.sounds[i].id == id) return end(i);
    for (std::size_t i = 0; i < sequences_.size(); ++i)
        if (id && bank_.multis[i].id == id) {
            for (const int s : bank_.multis[i].sounds) end(std::size_t(s));
            sequences_[i] = {};
        }
}
void SoundSet::fade(std::uint32_t id, float share) {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (id && bank_.sounds[i].id == id) {
            states_[i].share = share;
            mixer_.set(states_[i].voice, gain(i));
        }
}
bool SoundSet::playing(std::uint32_t id) const {
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (id && bank_.sounds[i].id == id) return mixer_.playing(states_[i].voice);
    for (std::size_t i = 0; i < sequences_.size(); ++i)
        if (id && bank_.multis[i].id == id)
            return std::any_of(bank_.multis[i].sounds.begin(), bank_.multis[i].sounds.end(),
                               [&](int s) { return mixer_.playing(states_[std::size_t(s)].voice); });
    return false;
}
void SoundSet::pause(bool on) {
    if (on == paused_) return;
    paused_ = on;
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (bank_.sounds[i].kind != Sound::Music) mixer_.pause(states_[i].voice, on);
}
// Orig: fnx_sound_ds7.dll 0x10001E2E. The pitch does not follow the speed of the
// listener (Doppler), which that code does do: this camera turns and moves much faster.
Mixer::Gain SoundSet::gain(std::size_t i) const {
    const Sound& s = bank_.sounds[i];
    const State& q = states_[i];
    float v = s.volume * q.multi * q.share;
    if (const auto g = groups_.find(s.group); g != groups_.end()) v *= g->second;
    const std::optional<Vec3>& at = q.fixed ? q.fixed : q.last;
    if (!s.spatial || (!s.emitter && !q.fixed)) return {v * std::min(1.0f, 1 - s.pan), v * std::min(1.0f, 1 + s.pan)};
    if (!at) return {0, 0};
    const Vec3 away = *at - listener_.position;
    const float d = length(away);
    v *= s.gainAt(d * 100);
    const float side = d > 1e-3f ? std::clamp(dot(away, listener_.right) / d, -1.0f, 1.0f) : 0.0f;
    return {v * std::min(1.0f, 1 - side), v * std::min(1.0f, 1 + side)};
}
void SoundSet::update(const Listener& listener, const Place& place) {
    listener_ = listener;
    place_ = place;
    for (std::size_t i = 0; i < sequences_.size(); ++i) {
        Sequence& q = sequences_[i];
        const MultiSound& m = bank_.multis[i];
        if (!q.busy || paused_ || playing(m.id)) continue;
        q.busy = false;
        const bool last = q.now + 1 >= int(m.sounds.size());
        if (m.mode == MultiSound::InOrder && !last) ++q.now;
        else if (m.repeat) { if (m.mode == MultiSound::InOrder) q.now = 0; }
        else continue;
        next(i, std::nullopt);
    }
    for (std::size_t i = 0; i < states_.size(); ++i) {
        State& q = states_[i];
        if (!q.voice) continue;
        const Sound& s = bank_.sounds[i];
        if (!mixer_.playing(q.voice)) { q.voice = 0; continue; }
        if (s.spatial && !q.fixed && place_ && s.emitter)
            if (const auto p = place_(s.emitter)) q.last = p;
        mixer_.set(q.voice, gain(i));
    }
}
std::string standIn(std::string_view music) {
    constexpr std::string_view kOthers[][2] = {{"LA GRANDE PEUR (8 db).mp3", "LA GRANDE PEUR.mp3"},
                                               {"LA TOUR 2.mp3", "LA TOUR 1.mp3"},
                                               {"JINGLE.mp3", "JINGLE (11db).mp3"},
                                               {"EN PLEIN CIEL.mp3", "THEME DES VOLANTS (6 db).mp3"}};
    for (const auto& o : kOthers)
        if (o[0] == music) return std::string(o[1]);
    return {};
}
}  // namespace et
