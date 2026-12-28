#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/math.h"

namespace et::original {
// "game/Default.sce": the levels per mission with the places where he can enter,
// and the properties that keep their value when he leaves a level.
struct Scenario {
    struct Entry { std::string name; Vec3 position, direction; };  // cm
    struct Level {
        int mission = 0, index = 0;
        std::string name, path;  // path as in the Vfs: lower case, forward slashes
        std::vector<Entry> entries;
    };
    struct Variable {
        std::uint32_t uid = 0;   // of the object
        int property = 0;
        std::uint32_t initial = 0;
        bool perMission = false;  // forgotten when another mission starts
    };
    std::vector<Level> levels;
    std::vector<Variable> variables;

    const Level* find(int mission, int index) const;
    const Level* find(std::string_view path) const;
    const Variable* variable(std::uint32_t uid, int property) const;
};
// Orig: EvilTwin.exe 0x0048DE40 (use of the entries), 0x004CB110 (variables)
Scenario parseScenario(std::string_view text);
}  // namespace et::original
