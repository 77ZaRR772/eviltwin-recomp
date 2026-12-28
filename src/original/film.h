#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/math.h"
#include "original/chunk.h"

namespace et::original {
// A film that the engine plays with the figures of the level ("MMN\xC7"). Its players
// have tools (clips, voices, cameras, paths); a list of events is worked off in order:
// when all conditions of an event hold, its actions are done and the next one waits.
// See "Films" in docs/FORMATS.md.
struct Film {
    enum class Kind { Clip, Camera, Speech, Timer, Movement, Body, Effect, Light, Sound, Pipe, Face, Other };
    struct Link { std::uint32_t tag = 0, uid = 0; };  // to an object of this file or another; see LogicData::ids
    struct Milestone { Vec3 position; float reach = 0, speed = 0; bool known = false; };  // cm, cm/s
    struct Tool {
        Kind kind = Kind::Other;
        std::string name;
        int player = -1;
        Link target;                        // clip, camera, generator, lamp or face
        std::vector<std::string> voices;    // keys: twelve digits
        std::vector<std::uint32_t> faces;   // per voice: uid of the face that says it
        std::vector<std::uint32_t> sounds;  // ids
        std::vector<Milestone> path;        // by number
        std::vector<Vec3> directions;
        float turnBase = 0, turnMore = 0;
        float lookSpeed = 5, lookLimit = 0.173648f;  // of a head: per second, and the cosine of how far from straight ahead
        int follow = 0;                     // of a camera: 1 looks where it goes, 2 along `offset`, 3 at `watched`
        Vec3 offset;
        Link watched;
    };
    struct Player {
        std::string name;
        Link object;
        int idle = -1;  // tool: the clip that follows on the others
        std::vector<int> tools;
    };
    struct Signal {     // a condition or an action
        int tool = -1;  // -1: the film itself
        int op = 0, type = 0;
        std::uint32_t value = 0;
        float number[2] = {0, 0};  // the values as real numbers
        Link object;
    };
    struct Event {
        std::string name;
        bool last = false, enabled = true;
        std::vector<Signal> conditions, actions;
    };
    std::uint32_t uid = 0;
    std::string name;
    std::vector<Player> players;
    std::vector<Tool> tools;
    std::vector<Event> events;
    int cut = -1;  // the event for who skips the film; not part of the normal order
};
std::vector<Film> parseFilms(const Chunk& root);
}  // namespace et::original
