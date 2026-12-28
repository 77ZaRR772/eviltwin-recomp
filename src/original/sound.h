#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "original/chunk.h"

namespace et::original {
struct Wave {  // "WAVE"
    std::string name;
    int rate = 22050, channels = 1;
    std::vector<std::int16_t> samples;  // interleaved
};

// "CS2\xC4" (everywhere equally loud) and "CS3\xC4" (at a place in the level) with their voice ("VOIC").
// Orig: EvilTwin.exe 0x00426F00 (load), 0x00427700 (volume)
struct Sound {
    enum Kind { Effect = 0, Speech = 1, Music = 2 };
    std::uint32_t id = 0;
    std::string name;
    Kind kind = Effect;
    float volume = 1;
    float pan = 0, pitch = 1;  // -1 left to 1 right, for those without a place
    bool loop = false, spatial = false;
    bool automatic = false;   // plays from the start of the level
    bool interrupts = true;   // playing it again starts it over; else that is ignored
    // Orig: fnx_sound_ds7.dll 0x10001E2E. Distances in cm; beyond the farthest it is silent.
    float nearest = 100, farthest = 1000, rolloff = 1;
    float gainAt(float distance) const {
        if (distance > farthest) return 0;
        return distance > nearest ? nearest / (nearest + (distance - nearest) * rolloff) : 1.0f;
    }
    std::shared_ptr<const Wave> wave;
    std::string file;           // streamed from a file instead: its name without directories
    std::uint32_t emitter = 0;  // "CES\xC4", for Scene::findAttached
    std::uint32_t group = 0;    // "CGS\xC4"
};
// One of several sounds ("CMS\xC4"). Orig: EvilTwin.exe 0x00426600 (load), 0x00426AC0 (play), 0x00426A40 (update)
struct MultiSound {
    enum Mode { InOrder = 0, OneByOne = 1, Random = 2 };  // in order: one after the other by itself
    std::uint32_t id = 0;
    std::string name;
    Mode mode = Random;
    float volume = 1;
    bool repeat = false;
    std::vector<int> sounds;  // in SoundBank::sounds
};
// What an enemy sounds like ("CBH\xD3"), per state. Orig: EvilTwin.exe 0x004BF0E0
struct CharacterSounds {
    struct Cue {
        std::uint32_t clip;   // a clip or a blend of two
        float moment;         // frame, or percentage of the cycle for a blend
        float from, width;    // for a blend: at what mix (0..100) it sounds
        std::uint32_t sound;
    };
    std::vector<std::vector<Cue>> states;
};
struct SoundBank {
    std::vector<Sound> sounds;
    std::vector<MultiSound> multis;
    std::map<std::uint32_t, CharacterSounds> characters;
    // Cyprien: sounds that go with an animation clip.
    struct ClipCue { std::string clip; bool atEnd; std::uint32_t sound; bool stop; };
    std::vector<ClipCue> clipCues;

    const Sound* sound(std::uint32_t id) const;
    const MultiSound* multi(std::uint32_t id) const;
    std::uint32_t find(std::string_view name) const;  // id, 0 if absent; ignores case
};
SoundBank parseSounds(const Chunk& root);
std::shared_ptr<const Wave> parseWav(std::span<const std::uint8_t> file);  // null if it is not a plain one
std::map<std::uint32_t, CharacterSounds> parseCharacterSounds(const Chunk& root);
}  // namespace et::original
