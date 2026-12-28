#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace et {
// How long an MP3 file lasts; 0 if it holds no sound.
float mp3Seconds(const std::vector<std::uint8_t>& file);

// Adds up any number of voices to stereo. Knows nothing about devices: a sound
// card, or a test, asks for samples with mix(). Safe to use from two threads.
class Mixer {
public:
    explicit Mixer(int rate = 48000);
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    struct Pcm { int rate = 48000, channels = 1; const std::int16_t* samples = nullptr; std::size_t count = 0; };
    struct Source {  // one of the two
        std::shared_ptr<const void> owner;  // keeps `pcm` alive
        Pcm pcm;
        std::shared_ptr<const std::vector<std::uint8_t>> mp3;
    };
    struct Gain { float left = 1, right = 1; };
    int play(Source source, bool loop, int kind, Gain gain, float pitch = 1);  // the voice, or 0
    void set(int voice, Gain gain);
    void pause(int voice, bool on);
    void stop(int voice);
    bool playing(int voice) const;
    void setVolumes(float master, std::array<float, 3> kinds);  // effects, speech, music
    void mix(float* stereo, std::size_t frames);
    int rate() const { return rate_; }
    void setRate(int rate) { rate_ = rate; }  // before the first sound

private:
    struct Voice;
    int rate_;
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<Voice>> voices_;
    std::array<float, 4> volumes_{1, 1, 1, 1};
    int next_ = 1;
};
}  // namespace et
