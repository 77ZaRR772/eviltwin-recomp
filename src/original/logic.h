#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/math.h"
#include "original/chunk.h"
#include "original/face.h"
#include "original/film.h"
#include "original/sound.h"

namespace et::original {
// The game logic of a level: objects with properties, events and actions, tied
// together by rules ("when he steps on X and Y is off, start Z"). The entity
// types, and the names of their properties and actions, are in docs/ENTITIES.md.
struct LogicObject {
    enum Type : int {
        Trigger = 0, TrigCam = 1, TrigPhys = 2, Hero = 3, Character = 4, Animation = 6, BiState = 7, Platform = 8,
        Net = 9, Generator = 10, Mesh = 11, Camera = 14, Lamp = 15, Lightning = 16, Bonus = 17, NState = 19, Conveyor = 20, Bool = 21,
        SceneTrigger = 22, Spawner = 23, Cinematic = 24, Control = 28, MessageBox = 43, SaveScreen = 48, Rope = 49, Sound = 52, Timer = 59, Seesaw = 60, Game = 61, Int = 67,
        CheckPoint = 74, CameraShake = 77, Trail = 65, LookAt = 35, Teleport = 82, SoundGroup = 83,
        BossDave = 37, BossJoce = 38, BossVince = 39, BossStephos = 40, BossArchiboldo = 41, GiantEvilCyp = 75,
        ThroneEvilCyp = 78, MasterEvilCyp = 79,
        WineCellar = 84, Helm = 85, Propellers = 86, HelpBook = 88, Text = 90,
    };
    std::uint32_t uid = 0;  // unique in the whole game
    std::uint32_t id = 0;   // in this file, for references
    std::string name;
    int type = -1;
    bool external = false;  // defined in another file; only name and type are known
    struct Reference { std::uint32_t tag, id; };
    std::vector<Reference> references;     // in file order
    std::map<std::uint32_t, Bytes> data;   // the other chunks

    std::uint32_t reference(std::uint32_t tag) const;  // 0 if none
    // Values of a chunk; missing ones read as 0.
    std::uint32_t u32(std::uint32_t tag, std::size_t index) const;
    float f32(std::uint32_t tag, std::size_t index) const;
};

// A template of the file ("XSY\xD3") filled in with the objects of one use ("ASY\xD3").
// Indices are in LogicData::objects.
struct LogicRule {
    struct Property { int object, index, op; std::uint32_t value; };
    enum Phase { Touching = 0, NotTouching = 1, Started = 2, Stopped = 3 };
    struct Detection { int detector, event, target, phase; };
    struct Action { int object, index, source, property; };  // source -1: no value
    std::string name;
    std::vector<Property> properties;
    std::vector<Detection> detections;
    std::vector<Action> actions;
};
struct LogicData {
    std::vector<Film> films;
    std::vector<Face> faces;
    // By uid (unique in the whole game): the id that this file uses for an object of any kind.
    std::map<std::uint32_t, std::uint32_t> ids;
    const Film* film(std::uint32_t uid) const;  // null if absent
    std::vector<LogicObject> objects;
    // Things that objects refer to, by tag and id: detectors ("CDE\xD4"), movers ("CMV\xD4"),
    // paths ("CVL\xC3") and their points ("CSO\xCD"), generators ("CGE\xCE").
    std::map<std::pair<std::uint32_t, std::uint32_t>, LogicObject> parts;
    std::map<std::uint32_t, CharacterSounds> characterSounds;  // by id of the "CBH\xD3"
    std::vector<LogicRule> rules;
    std::vector<std::string> warnings;
    int find(std::uint32_t uid) const;  // -1 if absent
    int find(std::string_view name) const;
};
LogicData parseLogic(const Chunk& root);

// Compares a property with a constant; both are the raw 32 bits.
// Orig: EvilTwin.exe 0x00410840 (table of operators), 0x004B8D80 (use)
bool compareProperty(int op, std::uint32_t value, std::uint32_t constant);
}  // namespace et::original
