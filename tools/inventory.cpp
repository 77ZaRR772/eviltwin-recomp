// Which parts of the level scripts the whole game uses, to hold the port against.
//   inventory <game folder> docs/ENTITIES.md > inventory.md
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "assets/vfs.h"
#include "game/level.h"
#include "original/logic.h"
#include "original/scenario.h"

using namespace et;

namespace {
struct Type { std::string name; std::vector<std::string> properties, actions, events; };
std::vector<std::string> list(const std::string& cell) {
    std::vector<std::string> out;
    for (std::size_t a = 0; a < cell.size();) {
        std::size_t b = cell.find(", ", a);
        if (b == std::string::npos) b = cell.size();
        out.push_back(cell.substr(a, b - a));
        a = b + 2;
    }
    return out;
}
std::map<int, Type> types(const char* path) {
    std::map<int, Type> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> c;
        std::stringstream s(line);
        for (std::string part; std::getline(s, part, '|');) {
            const auto a = part.find_first_not_of(' '), b = part.find_last_not_of(' ');
            c.push_back(a == std::string::npos ? "" : part.substr(a, b - a + 1));
        }
        if (c.size() > 6 && !c[1].empty() && std::isdigit(static_cast<unsigned char>(c[1][0]))) out[std::stoi(c[1])] = {c[3], list(c[4]), list(c[5]), list(c[6])};
    }
    return out;
}
struct Use { int count = 0; std::set<std::string> levels; };
using Table = std::map<std::pair<int, int>, Use>;
}

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: inventory <game folder> <ENTITIES.md>\n"), 2;
    Vfs vfs;
    vfs.mount(argv[1]);
    const auto names = types(argv[2]);
    std::string file;
    vfs.forEach([&](const std::string& name, const std::filesystem::path&) {
        if (name == "default.sce" || name.ends_with("/default.sce")) file = name;
    });
    const auto text = vfs.read(file);
    if (!text) return std::fprintf(stderr, "no default.sce\n"), 1;
    const auto scenario = original::parseScenario({reinterpret_cast<const char*>(text->data()), text->size()});
    Table actions, conditions, sources, events;
    std::map<std::pair<int, int>, std::set<std::string>> tests;  // what a value is compared with
    std::map<int, Use> present;
    std::vector<std::string> troubles;
    for (const auto& l : scenario.levels) {
        original::LogicData data;
        try {
            loadModel(vfs, l.path, "", &data);
        } catch (const std::exception& e) {
            troubles.push_back(l.path + ": " + e.what());
            continue;
        }
        for (const auto& w : data.warnings) troubles.push_back(l.path + ": " + w);
        const auto note = [&](Use& u) { ++u.count; u.levels.insert(l.name); };
        const auto type = [&](int object) { return object >= 0 && object < int(data.objects.size()) ? data.objects[std::size_t(object)].type : -1; };
        for (const auto& o : data.objects) note(present[o.type]);
        for (const auto& r : data.rules) {
            for (const auto& a : r.actions) {
                note(actions[{type(a.object), a.index}]);
                if (a.source >= 0) note(sources[{type(a.source), a.property}]);
            }
            for (const auto& p : r.properties) {
                note(conditions[{type(p.object), p.index}]);
                tests[{type(p.object), p.index}].insert(std::to_string(p.op) + ":" + std::to_string(std::int32_t(p.value)));
            }
            for (const auto& d : r.detections) note(events[{type(d.detector) * 1000 + type(d.target), d.event}]);
        }
    }
    const auto typeName = [&](int t) { const auto k = names.find(t); return k == names.end() ? "type " + std::to_string(t) : k->second.name; };
    const auto item = [](const std::vector<std::string>& v, int i) { return i >= 0 && i < int(v.size()) ? v[std::size_t(i)] : "?"; };
    const auto where = [](const Use& u) {
        std::string s = std::to_string(u.levels.size()) + " levels: ";
        int n = 0;
        for (const auto& l : u.levels) { if (n++ == 3) { s += "..."; break; } s += l + " "; }
        return s;
    };
    std::printf("%zu levels\n\n## Actions\n", scenario.levels.size());
    for (const auto& [k, u] : actions) {
        const auto t = names.find(k.first);
        std::printf("%d %s | %d %s | %d x | %s\n", k.first, typeName(k.first).c_str(), k.second, t == names.end() ? "?" : item(t->second.actions, k.second).c_str(), u.count, where(u).c_str());
    }
    for (const auto& [title, table] : {std::pair{"Values tested", &conditions}, std::pair{"Values passed to actions", &sources}}) {
        std::printf("\n## %s\n", title);
        for (const auto& [k, u] : *table) {
            const auto t = names.find(k.first);
            std::string with;
            if (table == &conditions)
                for (const auto& v : tests[k]) { if (with.size() > 80) { with += "..."; break; } with += v + " "; }
            std::printf("%d %s | %d %s | %d x | %s | %s\n", k.first, typeName(k.first).c_str(), k.second, t == names.end() ? "?" : item(t->second.properties, k.second).c_str(), u.count, with.c_str(), where(u).c_str());
        }
    }
    std::printf("\n## Events\n");
    for (const auto& [k, u] : events)
        std::printf("%s -> %s | event %d | %d x | %s\n", typeName(k.first / 1000).c_str(), typeName(k.first % 1000).c_str(), k.second, u.count, where(u).c_str());
    std::printf("\n## Objects\n");
    for (const auto& [t, u] : present) std::printf("%d %s | %d | %s\n", t, typeName(t).c_str(), u.count, where(u).c_str());
    std::printf("\n## Troubles (%zu)\n", troubles.size());
    for (const auto& s : troubles) std::printf("%s\n", s.c_str());
}
