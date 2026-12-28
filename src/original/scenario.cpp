#include "original/scenario.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "original/bracket_config.h"

namespace et::original {
Scenario parseScenario(std::string_view text) {
    const auto config = parseBracketConfig(text);
    const auto value = [&](const std::string& key) {
        const auto i = config.find(key);
        return i == config.end() ? std::string() : i->second;
    };
    const auto number = [&](const std::string& key) { return std::clamp(std::atoi(value(key).c_str()), 0, 100000); };
    const auto pad = [](int n) { char b[16]; std::snprintf(b, sizeof b, "%03d", n); return std::string(b); };
    Scenario s;
    for (int m = 0; m < number("NbMis"); ++m) {
        const std::string mission = "Mis" + pad(m) + " - ";
        for (int l = 0; l < number(mission + "NbLvl"); ++l) {
            Scenario::Level level;
            level.mission = m;
            level.index = l;
            level.name = value(mission + "LvlName" + pad(l));
            // "<Aucun>" (none) stands for a file with the name of the level.
            std::string file = value(mission + "LvlFile" + pad(l));
            if (file.empty() || file[0] == '<') file = level.name + ".scn";
            if (!level.name.empty())
                for (const char c : value(mission + "Path") + value(mission + "LvlPath" + pad(l)) + file)
                    level.path += c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
            const std::string prefix = mission + "Lvl" + pad(l) + " - ";
            for (int p = 0; p < number(prefix + "NbRpt"); ++p) {
                const std::string at = prefix + "Rpt" + pad(p) + " - ";
                Scenario::Entry e;
                e.name = value(at + "Name");
                for (int a = 0; a < 3; ++a) {
                    e.position[a] = float(std::atof(value(at + "Position" + pad(a + 1)).c_str()));
                    e.direction[a] = float(std::atof(value(at + "Direction" + pad(a + 1)).c_str()));
                }
                level.entries.push_back(std::move(e));
            }
            s.levels.push_back(std::move(level));
        }
    }
    const auto truth = [](const std::string& v) { return v == "VRAI" ? 1 : std::atoi(v.c_str()); };
    for (int i = 0; i < number("NbScv"); ++i) {
        // The width of the number is not the same everywhere.
        std::string at;
        for (const char* format : {"Scv %03d - ", "Scv %04d - ", "Scv %d - "}) {
            char b[32];
            std::snprintf(b, sizeof b, format, i);
            if (config.contains(std::string(b) + "ObjUID")) { at = b; break; }
        }
        if (at.empty()) continue;
        Scenario::Variable v;
        v.uid = std::uint32_t(std::strtoul(value(at + "ObjUID").c_str(), nullptr, 10));
        v.property = std::atoi(value(at + "IdxPrp").c_str());
        v.initial = std::uint32_t(truth(value(at + "InitVal")));
        v.perMission = truth(value(at + "MissionReset")) != 0;
        s.variables.push_back(v);
    }
    // The flags of the story live in an object file of their own that is there in every level ("PtsSck",
    // "game/objects/PtsSck.Sco": counters of films already seen, "I have the prism" and the like). All
    // start at nothing and hold for the whole game.
    for (int i = 0; i < number("NbSco"); ++i) {
        char b[32];
        std::snprintf(b, sizeof b, "Sco %03d - ", i);
        const std::string at = b;
        if (value(at + "Name") != "PtsSck") continue;
        for (int u = 0; u < number(at + "NbUID"); ++u) {
            const auto uid = std::uint32_t(std::strtoul(value(at + "UID " + pad(u)).c_str(), nullptr, 10));
            if (std::none_of(s.variables.begin(), s.variables.end(), [&](const auto& v) { return v.uid == uid && v.property == 1; }))
                s.variables.push_back({uid, 1, 0, false});
        }
    }
    std::sort(s.variables.begin(), s.variables.end(), [](const auto& a, const auto& b) { return a.uid < b.uid; });
    return s;
}
const Scenario::Level* Scenario::find(int mission, int index) const {
    for (const Level& l : levels)
        if (l.mission == mission && l.index == index) return &l;
    return nullptr;
}
const Scenario::Level* Scenario::find(std::string_view path) const {
    for (const Level& l : levels)
        if (!l.path.empty() && l.path == path) return &l;
    return nullptr;
}
const Scenario::Variable* Scenario::variable(std::uint32_t uid, int property) const {
    auto i = std::lower_bound(variables.begin(), variables.end(), uid, [](const Variable& v, std::uint32_t u) { return v.uid < u; });
    for (; i != variables.end() && i->uid == uid; ++i)
        if (i->property == property) return &*i;
    return nullptr;
}
}  // namespace et::original
