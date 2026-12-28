#include "assets/find_game.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#endif

namespace et {
namespace fs = std::filesystem;
namespace {
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
std::vector<fs::path> entries(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code e;
    fs::directory_iterator i(dir, fs::directory_options::skip_permission_denied, e), end;
    for (; !e && i != end; i.increment(e)) out.push_back(i->path());
    std::sort(out.begin(), out.end());
    return out;
}
bool named(const fs::path& p, const char* name) { return lower(p.filename().generic_string()) == name; }
fs::path search(const fs::path& dir, int depth) {
    if (isGameFolder(dir)) return dir;
    if (depth == 0) return {};
    for (const fs::path& p : entries(dir)) {
        std::error_code e;
        if (!fs::is_directory(p, e) || e || lower(p.extension().string()) == ".partial") continue;  // half unpacked
        if (fs::path found = search(p, depth - 1); !found.empty()) return found;
    }
    return {};
}
}  // namespace

bool isGameFolder(const fs::path& dir) {
    bool story = false, levels = false;
    for (const fs::path& p : entries(dir)) try {
            story |= named(p, "default.sce");
            levels |= named(p, "niveauxiles");
        } catch (const std::exception&) {}  // a name that has no form in the code page of the system
    return story && levels;
}
fs::path findGame(const std::vector<fs::path>& places) {
    for (const fs::path& p : places)
        if (!p.empty())
            if (fs::path found = search(p, 2); !found.empty()) return found;
    return {};
}
std::vector<fs::path> likelyPlaces(const fs::path& exeDir) {
    std::vector<fs::path> out;
    // The program itself often lies next to the game. Not as far up as a whole drive.
    fs::path up = exeDir.lexically_normal();
    if (!up.has_filename()) up = up.parent_path();
    for (int i = 0; i < 4 && up.has_relative_path(); ++i, up = up.parent_path()) out.push_back(up);
#ifdef _WIN32
    for (const char* drive : {"C:", "D:", "E:"})
        for (const char* dir : {"/EvilTwin", "/Evil Twin", "/Games/Evil Twin", "/Program Files (x86)/Evil Twin", "/Program Files (x86)/Ubi Soft/Evil Twin",
                                "/Program Files/Evil Twin", "/GOG Games/Evil Twin"})
            out.emplace_back(std::string(drive) + dir);
#endif
    return out;
}
fs::path findVoices(const fs::path& gameDir, const fs::path& exeDir) {
    const auto within = [](const fs::path& dir) -> fs::path {  // is it a disc, or a copy of one?
        for (const fs::path& p : entries(dir)) try {
                if (!named(p, "cines")) continue;
                for (const fs::path& v : entries(p))
                    if (lower(v.filename().generic_string()).starts_with("voices_")) return p;
            } catch (const std::exception&) {}
        return {};
    };
    std::vector<fs::path> places;
    for (fs::path dir : {fs::absolute(gameDir), fs::absolute(exeDir)}) {
        dir = dir.lexically_normal();
        if (!dir.has_filename()) dir = dir.parent_path();
        places.push_back(dir);
        if (dir.parent_path().has_relative_path()) places.push_back(dir.parent_path());  // not all of a drive
    }
    for (const fs::path& p : places) {
        if (fs::path found = within(p); !found.empty()) return found;
        for (const fs::path& below : entries(p)) {
            std::error_code e;
            if (!fs::is_directory(below, e) || e) continue;
            if (fs::path found = within(below); !found.empty()) return found;
        }
    }
#ifdef _WIN32
    const UINT before = SetErrorMode(SEM_FAILCRITICALERRORS);  // no question about an empty drive
    fs::path disc;
    for (char letter = 'D'; letter <= 'Z' && disc.empty(); ++letter) {
        const std::string root = std::string(1, letter) + ":\\";
        if (GetDriveTypeA(root.c_str()) == DRIVE_CDROM) disc = within(root);
    }
    SetErrorMode(before);
    return disc;
#else
    return {};
#endif
}
}  // namespace et
