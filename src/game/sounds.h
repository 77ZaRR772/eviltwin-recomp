#pragma once
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/math.h"
#include "core/mixer.h"
#include "original/sound.h"

namespace et {
// Plays the sounds of one file of the original. Sounds and multi-sounds go by
// the same kind of id. Positions in metres.
class SoundSet {
public:
    using File = std::shared_ptr<const std::vector<std::uint8_t>>;
    using Loader = std::function<File(const std::string& name)>;  // null if absent
    // Where an emitter is now; nothing if it is not in the scene.
    using Place = std::function<std::optional<Vec3>(std::uint32_t emitter)>;
    struct Listener { Vec3 position; Vec3 right{1, 0, 0}; };

    SoundSet(original::SoundBank bank, Mixer& mixer, Loader load);
    ~SoundSet();
    SoundSet(const SoundSet&) = delete;
    SoundSet& operator=(const SoundSet&) = delete;

    void start();  // those that sound from the beginning
    void play(std::uint32_t id);
    void playAt(std::uint32_t id, Vec3 place);  // there instead of at its emitter
    void play(std::string_view name) { play(bank_.find(name)); }
    void playAt(std::string_view name, Vec3 place) { playAt(bank_.find(name), place); }
    void stop(std::uint32_t id);
    void stop(std::string_view name) { stop(bank_.find(name)); }
    void fade(std::uint32_t id, float share);  // on top of its own volume
    void groupVolume(std::uint32_t group, float volume) { groups_[group] = volume; }
    bool playing(std::uint32_t id) const;
    void pause(bool on);  // everything but music
    // Every frame: moves the sounds and goes on with sequences.
    void update(const Listener& listener, const Place& place);

    const original::SoundBank& bank() const { return bank_; }
    const std::vector<std::string>& missing() const { return missing_; }  // files that were asked for

private:
    struct State {
        int voice = 0;
        float share = 1, multi = 1;
        std::optional<Vec3> fixed, last;
        File file;
        std::shared_ptr<const original::Wave> wave;
        bool looked = false;
    };
    struct Sequence { bool busy = false; int now = 0, last = -1; };
    void begin(std::size_t sound, float multi, std::optional<Vec3> fixed);
    void end(std::size_t sound);
    void next(std::size_t multi, std::optional<Vec3> fixed);
    Mixer::Gain gain(std::size_t sound) const;
    std::uint32_t random();

    original::SoundBank bank_;
    Mixer& mixer_;
    Loader load_;
    std::vector<State> states_;
    std::vector<Sequence> sequences_;
    std::map<std::uint32_t, float> groups_;
    std::map<std::uint32_t, std::size_t> speaking_;  // emitter: what it plays
    std::vector<std::string> missing_;
    Listener listener_;
    Place place_;
    bool paused_ = false;
    std::uint32_t seed_ = 2463534242u;
};
// Ten levels name music that was never on the discs, and were silent. Another piece for it, or nothing.
// Own choice; the first three are other takes of the same piece.
std::string standIn(std::string_view music);
}  // namespace et
