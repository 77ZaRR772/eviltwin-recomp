#include "core/mixer.h"

#include <algorithm>
#include <cmath>
#include <utility>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wextra"
#endif
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace et {
namespace {
std::size_t firstSound(const std::vector<std::uint8_t>& f) {  // song titles and pictures come before the music
    if (f.size() <= 10 || f[0] != 'I' || f[1] != 'D' || f[2] != '3') return 0;
    return 10 + (std::size_t(f[6] & 127) << 21 | std::size_t(f[7] & 127) << 14 | std::size_t(f[8] & 127) << 7 | std::size_t(f[9] & 127));
}
}  // namespace

float mp3Seconds(const std::vector<std::uint8_t>& file) {
    mp3dec_t decoder;
    mp3dec_init(&decoder);
    double seconds = 0;
    for (std::size_t at = firstSound(file); at < file.size();) {
        mp3dec_frame_info_t info{};
        const int n = mp3dec_decode_frame(&decoder, file.data() + at, int(std::min<std::size_t>(file.size() - at, 1 << 16)), nullptr, &info);
        if (info.frame_bytes <= 0) break;
        at += std::size_t(info.frame_bytes);
        if (n > 0 && info.hz > 0) seconds += double(n) / info.hz;
    }
    return float(seconds);
}

struct Mixer::Voice {
    int id = 0, kind = 0;
    Source source;
    bool loop = false, paused = false, stopping = false, finished = false, ended = false;
    Gain wanted, now;
    std::size_t at = 0;  // in the samples or in the file
    int rate = 0;
    float pitch = 1;
    std::vector<float> ready;  // decoded stereo; the first frame repeats the past
    double position = 1;
    mp3dec_t decoder{};

    // More decoded sound, or false at the end.
    bool more() {
        if (ended) return false;
        for (int pass = 0; pass < 2; ++pass) {
            if (source.mp3) {
                const auto& file = *source.mp3;
                std::int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
                while (at < file.size()) {
                    mp3dec_frame_info_t info{};
                    const int left = int(std::min<std::size_t>(file.size() - at, 1 << 16));
                    const int n = mp3dec_decode_frame(&decoder, file.data() + at, left, pcm, &info);
                    if (info.frame_bytes <= 0) break;
                    at += std::size_t(info.frame_bytes);
                    if (n <= 0) continue;
                    rate = info.hz;
                    append(pcm, std::size_t(n), info.channels);
                    return true;
                }
            } else if (source.pcm.samples && source.pcm.channels > 0) {
                const std::size_t c = std::size_t(source.pcm.channels), frames = source.pcm.count / c;
                rate = source.pcm.rate;
                if (at < frames) {
                    const std::size_t n = std::min<std::size_t>(frames - at, 1024);
                    append(source.pcm.samples + at * c, n, int(c));
                    at += n;
                    return true;
                }
            }
            if (!loop) return false;
            begin();
        }
        return false;
    }
    void begin() {
        at = 0;
        if (!source.mp3) return;
        mp3dec_init(&decoder);
        at = firstSound(*source.mp3);
    }
    void append(const std::int16_t* s, std::size_t frames, int channels) {
        for (std::size_t i = 0; i < frames; ++i) {
            const float l = float(s[i * std::size_t(channels)]) / 32768.0f;
            ready.push_back(l);
            ready.push_back(channels > 1 ? float(s[i * std::size_t(channels) + 1]) / 32768.0f : l);
        }
    }
    // Makes sure four frames around the position are there.
    bool fill() {
        while (std::size_t(position) + 3 > ready.size() / 2) {
            const std::size_t used = std::min(std::size_t(position) - 1, ready.size() / 2);
            ready.erase(ready.begin(), ready.begin() + std::ptrdiff_t(used * 2));
            position -= double(used);
            if (more()) continue;
            if (std::exchange(ended, true)) return false;
            ready.insert(ready.end(), 6, 0.0f);  // a little silence, to read past the end
        }
        return true;
    }
};

Mixer::Mixer(int rate) : rate_(rate) {}
Mixer::~Mixer() = default;

int Mixer::play(Source source, bool loop, int kind, Gain gain, float pitch) {
    if (!source.mp3 && (!source.pcm.samples || source.pcm.count == 0)) return 0;
    auto v = std::make_unique<Voice>();
    v->source = std::move(source);
    v->loop = loop;
    v->pitch = pitch;
    v->kind = std::clamp(kind, 0, 2);
    v->wanted = v->now = gain;
    v->ready.assign(2, 0.0f);
    v->begin();
    if (!v->more()) return 0;  // nothing in it that can be played
    const std::lock_guard lock(mutex_);
    v->id = next_;
    next_ = next_ == 0x7FFFFFFF ? 1 : next_ + 1;
    voices_.push_back(std::move(v));
    return voices_.back()->id;
}
void Mixer::set(int voice, Gain gain) {
    const std::lock_guard lock(mutex_);
    for (auto& v : voices_)
        if (v->id == voice) v->wanted = gain;
}
void Mixer::pause(int voice, bool on) {
    const std::lock_guard lock(mutex_);
    for (auto& v : voices_)
        if (v->id == voice) v->paused = on;
}
void Mixer::stop(int voice) {
    const std::lock_guard lock(mutex_);
    for (auto& v : voices_)
        if (v->id == voice) v->stopping = true;
}
bool Mixer::playing(int voice) const {
    const std::lock_guard lock(mutex_);
    return voice && std::any_of(voices_.begin(), voices_.end(), [&](const auto& v) { return v->id == voice && !v->stopping; });
}
void Mixer::setVolumes(float master, std::array<float, 3> kinds) {
    const std::lock_guard lock(mutex_);
    volumes_ = {kinds[0], kinds[1], kinds[2], master};
}
void Mixer::mix(float* out, std::size_t frames) {
    std::fill(out, out + frames * 2, 0.0f);
    const std::lock_guard lock(mutex_);
    const float glide = 1 - std::exp(-1.0f / (0.008f * float(rate_)));  // no clicks when the volume changes
    for (auto& p : voices_) {
        Voice& v = *p;
        const float volume = volumes_[std::size_t(v.kind)] * volumes_[3];
        const bool fading = v.paused || v.stopping;
        const Gain goal = fading ? Gain{0, 0} : v.wanted;
        if (v.loop && !fading && goal.left <= 0 && goal.right <= 0 && v.now.left < 1e-4f && v.now.right < 1e-4f) continue;  // far away
        for (std::size_t i = 0; i < frames; ++i) {
            if (fading && v.now.left < 1e-4f && v.now.right < 1e-4f) {  // silent now
                v.finished = v.stopping;
                break;
            }
            if (!v.fill()) { v.finished = true; break; }
            v.now.left += (goal.left - v.now.left) * glide;
            v.now.right += (goal.right - v.now.right) * glide;
            const std::size_t k = std::size_t(v.position);
            const float t = float(v.position - double(k));
            const float* s = v.ready.data() + (k - 1) * 2;
            const auto sample = [&](int c) {  // a cubic through four samples
                const float a = s[c], b = s[2 + c], d = s[4 + c], e = s[6 + c];
                return b + 0.5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
            };
            out[2 * i] += sample(0) * v.now.left * volume;
            out[2 * i + 1] += sample(1) * v.now.right * volume;
            v.position += double(v.rate) * v.pitch / double(rate_);
        }
    }
    std::erase_if(voices_, [](const auto& v) { return v->finished; });
    for (std::size_t i = 0; i < frames * 2; ++i) {  // rounds off what is too loud
        const float a = std::fabs(out[i]);
        if (a > 0.8f) out[i] = std::copysign(0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f), out[i]);
    }
}
}  // namespace et
