#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <map>
#include <optional>
#include <utility>

#include "assets/disc_install.h"
#include "assets/find_game.h"
#include "assets/vfs.h"
#include "core/fixed_step.h"
#include "core/view_math.h"
#include "game/camera.h"
#include "game/combat.h"
#include "game/bolts.h"
#include "game/hero_animator.h"
#include "game/hero_moves.h"
#include "game/hero_effects.h"
#include "game/traps.h"
#include "game/hero_sounds.h"
#include "game/inventory.h"
#include "original/fourxm.h"
#include "game/hair.h"
#include "original/bfile.h"
#include "game/level.h"
#include "game/menu.h"
#include "game/player.h"
#include "game/shot_effects.h"
#include "game/sounds.h"
#include "platform/platform.h"
#include "render/gui.h"
#include "render/renderer.h"
#include "render/scene_view.h"

#ifdef _WIN32
// Ask laptops with two graphics chips for the fast one (NVIDIA, AMD).
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace {
using namespace et;

std::ofstream gLog;
void logLine(const std::string& s) {
    gLog << s << std::endl;
    std::fprintf(stderr, "%s\n", s.c_str());
}

// Sounds of main.Scn.
constexpr const char *kTitleMusic = "music", *kMenuMusic = "music2", *kMenuMove = "SXintrover02";
constexpr const char *kMenuAccept[] = {"SXintval01L", "SXintval01R"}, *kMenuBack[] = {"SXintannulL", "SXintannulR"};  // for the left and right ear
// 300 hundredths of a second after a blow. Orig: EvilTwin.exe 0x004A3C40 (set), 0x004A7AC7 (begins), 0x004A422E (asked)
constexpr float kUnhurt = 3;
constexpr float kSkyDistance = 10000;  // metres; far enough for every sky

struct Options {
    std::string gameDir, voicesDir, installTo, screenshot, level, record;
    std::string disc1, disc2;  // what a launcher was given: an image or a folder for each
    bool prepare = false;  // unpack the game if it has to be, say how far that is, and end
    float yaw = 0, pitch = 0;  // demo camera offset, degrees
    float turn = 0, distance = 0;  // demo: hero relative to the camera, camera distance
    std::optional<Vec3> at;            // demo: start here instead of at a starting point
    int demoFrames = 0;  // > 0: scripted run without user input, then exit
    std::string pose;  // demo: walk, run, jump, aim
    std::string menu;                  // demo: main, cheats, options
    std::string page;                        // demo: a text to show as a page
    std::string give;                        // demo: all, hurt, arrival, or a way to die
    int film = -1;                     // demo: starts this film of the level (from 0)
    bool logos = false;                // demo: the two logo films first; --demo N stops at picture N
    bool survey = false;
};
Options parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--game-dir") o.gameDir = next();
        else if (a == "--install-to") o.installTo = next();
        else if (a == "--prepare") o.prepare = true;
        else if (a == "--voices") o.voicesDir = next();  // the second disc, or a copy of it
        else if (a.starts_with("--voices=")) o.voicesDir = a.substr(9);
        else if (a.starts_with("--disc1=")) o.disc1 = a.substr(8);
        else if (a.starts_with("--disc2=")) o.disc2 = a.substr(8);
        else if (a == "--level") o.level = next();
        else if (a == "--look") { o.yaw = float(std::atof(next().c_str())); o.pitch = float(std::atof(next().c_str())); }
        else if (a == "--at") {
            Vec3 p;
            for (int k = 0; k < 3; ++k) p[k] = float(std::atof(next().c_str()));
            o.at = p;
        }
        else if (a == "--turn") o.turn = float(std::atof(next().c_str()));
        else if (a == "--distance") o.distance = float(std::atof(next().c_str()));
        else if (a == "--pose") o.pose = next();
        else if (a == "--menu") o.menu = next();
        else if (a == "--give") o.give = next();
        else if (a == "--page") o.page = next();
        else if (a == "--film") o.film = std::atoi(next().c_str());
        else if (a == "--logos") o.logos = true;
        else if (a == "--demo") o.demoFrames = std::atoi(next().c_str());
        else if (a == "--screenshot") o.screenshot = next();
        else if (a == "--record") o.record = next();  // demo: the sound, as WAV
        else if (a == "--survey") o.survey = true;
        else logLine("unknown option: " + a);
    }
    return o;
}

struct Config {
    Settings settings;
    CombatConfig combat;
};
Config loadConfig(const std::filesystem::path& dir) {
    Config c;
    const auto report = [](const char* file, const Ini& ini, bool found) {
        if (!found) logLine(std::string(file) + ": not found, using defaults");
        for (const auto& w : ini.warnings()) logLine(std::string(file) + ": " + w);
        for (const auto& k : ini.unusedKeys()) logLine(std::string(file) + ": unknown key " + k);
    };
    bool found = false;
    Ini a = Ini::load(dir / "eviltwin_modern.ini", &found);
    c.settings = readSettings(a);
    report("eviltwin_modern.ini", a, found);
    Ini b = Ini::load(dir / "config.ini", &found);
    c.combat = readCombat(b);
    report("config.ini", b, found);
    return c;
}

// One movement, for screenshots of the animations.
InputFrame poseInput(const std::string& pose, int frame) {
    InputFrame in;
    if (pose == "walk") in.moveY = 0.2f;
    if (pose == "run") in.moveY = 1;
    if (pose == "jump") { in.jumpHeld = frame >= 40; in.jumpPressed = frame == 40; }
    if (pose == "switch") in.changeLevel = frame % 20 == 19;
    if (pose == "shoot") {
        in.aimHeld = true;
        in.fireHeld = frame % 40 < 35;
    }
    if (pose.starts_with("super")) in.transformPressed = frame == 2;
    if (pose == "superrun" || pose == "supercharge") in.moveY = 1;
    if (pose == "supercharge") in.chargeHeld = true;
    if (pose == "superfly") { in.jumpHeld = frame >= 40; in.jumpPressed = frame == 40 || frame == 70; }
    if (pose == "superjump" || pose == "stomp") {
        in.jumpHeld = frame >= 40;
        in.jumpPressed = frame == 40;
        in.dropPressed = frame == 62;
    }
    if (pose == "superray") in.grabHeld = frame > 30;
    if (pose == "change") { in.jumpPressed = in.jumpHeld = frame == 42; in.dropPressed = frame == 40; }
    if (pose == "climb") {
        in.moveY = 1;
        in.jumpHeld = frame >= 15;
        in.jumpPressed = frame == 15;
    }
    if (pose == "superfire") { in.aimHeld = frame > 10; in.fireHeld = frame > 10 && frame % 60 < 50; }
    if (pose == "lock") { in.lockPressed = frame == 30; in.fireHeld = frame > 40 && frame % 40 < 32; }
    if (pose == "aim") in.aimHeld = in.fireHeld = true;
    if (pose == "notes") in.notebookPressed = frame == 30;
    return in;
}

// Inventory of a game directory: names, sizes and the first bytes of each file.
void writeSurvey(const Vfs& vfs, const std::filesystem::path& file) {
    std::ofstream out(file, std::ios::binary);
    for (const auto& [ext, n] : vfs.countByExtension()) out << ext << "\t" << n << "\n";
    out << "\npath\tsize\tfirst 32 bytes\n";
    vfs.forEach([&](const std::string& name, const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        unsigned char head[32];
        in.read(reinterpret_cast<char*>(head), sizeof head);
        std::error_code ec;
        out << name << '\t' << std::filesystem::file_size(path, ec) << '\t';
        char hex[4];
        for (int i = 0; i < in.gcount(); ++i) { std::snprintf(hex, sizeof hex, "%02X ", head[i]); out << hex; }
        out << '\n';
    });
}

// The original's display: face, lives, ammunition, energy of SuperCyp, bears.
// Top left, middle and right, as laid out in the scene "Scene" of Cyprien.Sco.
// The gauge is always there, the weapon and the frame only while he is Cyprien; the face with the lives and the
// bears are hidden in the file and in the running original, and come up for a
// while when something changes. Assumption: three seconds.
struct HudState {
    int health = -1, lives = -1, bears = -1;
    bool super = false;
    float face = 0, bear = 0;  // seconds left
    void update(const Inventory& inv, bool nowSuper, float dt) {
        constexpr float kShown = 3;
        face -= dt;
        bear -= dt;
        if (inv.health != health || inv.lives() != lives || nowSuper != super) face = kShown;
        if (inv.count(Item::Bear) != bears) bear = kShown;
        health = inv.health;
        lives = inv.lives();
        bears = inv.count(Item::Bear);
        super = nowSuper;
    }
};
// The sheet of icons is eight by eight: the lower half in colour, in the order of the hero's "Obj" properties.
void drawObject(Gui& g, const std::string& slot, int object, float time) {
    const auto at = g.corner(slot);
    const float u = float(object % 8) / 8 - std::round(at[0] * 8) / 8, v = float(8 - object / 8) / 8 - std::round(at[1] * 8) / 8;
    g.picture(slot, {1, 1, 1, 1}, u, v, time);
}
void drawHud(Gui& g, const Inventory& inv, const Cheats& cheats, const HudState& state, float time) {
    const bool super = state.super;
    const Color white{1, 1, 1, 1};
    const auto digits = [&](std::string_view at, int value, int places) {
        const Gui::Box b = g.box(at);
        char text[16];
        std::snprintf(text, sizeof text, "%0*d", places, value);
        g.text(text, (b.left + b.right) * 0.5f, (b.bottom + b.top) * 0.5f, b.top - b.bottom, white, 0.5f);
    };
    g.anchor(HudAnchor::Left);
    if (state.face <= 0) {
    } else if (super) {
        g.picture("I_TCyp", white, 0.75f, -0.25f);
    } else {
        g.picture("I_TCyp", white, 0.25f * float(inv.injury()));
        // Red rises over the face with every point lost; ten steps in the picture.
        // Assumption: read from the pictures, the code that picks them is not found yet.
        if (const int lost = Inventory::kMaxHealth - inv.health; lost > 0)
            g.picture("I_FCyp", white, float((lost - 1) % 8) / 8, lost > 8 ? -0.125f : 0.0f);
    }
    if (state.face > 0 && !super) digits("I_Nlife", inv.lives(), 2);

    g.anchor(HudAnchor::Center);
    constexpr const char* icons[5] = {"I_AtkGe", "I_AtkVi", "I_AtkJo", "I_AtkSt", "I_AtkDa"};
    if (!super) {
        g.picture(icons[inv.weapon], white, 0, 0, time);
        if (inv.weapon > 0) digits("I_NAtk", cheats.ammo ? 99 : std::min(inv.count(inv.weapon), 99), 2);
        g.picture("I_FSce");
        if (inv.held >= 0) drawObject(g, "I_OSce", inv.held, time);  // what he holds, in that frame
    }
    g.picture("I_FondState_SCyp");
    g.stretched("I_State_SCyp", cheats.energy ? 1.0f : inv.superEnergy / float(Inventory::kMaxSuperEnergy), {1, 1, 1, 0.65f});

    // The fireflies in his lantern, as long as there are any: the level's rules show and hide them by that
    // ("Ob. lanter. luc" > 0 shows, 0 hides).
    constexpr int kFireflies = 42;
    if (const int flies = inv.count(kFireflies); flies > 0) {
        const Gui::Box b = g.box("I_luciole");
        g.anchor(b.left + b.right > 0 ? HudAnchor::Right : HudAnchor::Left);
        g.picture("I_luciole", white, 0, 0, time);
        digits("I_Luciole_Nb", std::min(flies, 99), 2);
    }

    if (state.bear <= 0) return;
    g.anchor(HudAnchor::Right);
    g.picture("I_BGen", white, 0, 0, time);
    digits("I_NBGen", inv.count(Item::Bear), 3);
}

// A page of the game: a sign ("I_Help_Fond" and its ten rows). Lines end in '/',
// the first letters say which buttons it has.
std::vector<std::string> pageLines(std::string text) {
    if (text.size() > 2 && (text.starts_with("OK") || text.starts_with("YN"))) text.erase(0, text[2] == ' ' ? 3 : 2);
    if (text.starts_with("- ")) text.erase(0, 2);
    std::vector<std::string> out{""};
    for (const char c : text) {
        if (c == '/') out.emplace_back();
        else out.back() += c;
    }
    while (!out.empty() && out.back().find_first_not_of(' ') == std::string::npos) out.pop_back();
    return out;
}
constexpr std::size_t kPageRows = 10;
constexpr float kGlow = 0.18f;  // seconds that someone lights up when he is hit
// A page of his notebook.
void drawPage(Gui& g, const std::vector<std::string>& lines, std::size_t from) {
    g.centre("I_Help_Fond");
    g.picture("I_Help_Fond");
    const Gui::Box first = g.box("I_Help_Text"), next = g.box("I_Help_Text01");
    const float step = first.top - next.top, height = (first.top - first.bottom) * 0.8f;
    for (std::size_t i = from; i < std::min(lines.size(), from + kPageRows); ++i)
        g.text(lines[i], first.left, (first.top + first.bottom) * 0.5f - step * float(i - from), height, {1, 1, 1, 1});
}
// A sign as the original shows it: a sheet as high as its text in the middle of the picture,
// every line centred, and "OK" in front of a glow below them.
void drawSign(Gui& g, const std::vector<std::string>& lines, std::size_t from, float time) {
    g.anchor(HudAnchor::Center);
    const std::size_t to = std::min(lines.size(), from + kPageRows);
    const Gui::Box first = g.box("I_Help_Text"), next = g.box("I_Help_Text01");
    const float step = first.top - next.top, height = (first.top - first.bottom) * 0.8f;
    float widest = 0;
    for (std::size_t i = from; i < to; ++i) widest = std::max(widest, g.textWidth(lines[i], height));
    const float wide = std::clamp(widest * 1.4f, 30.0f, 58.0f), high = step * (float(to - from) + 2.5f);
    g.image("I_Valid_Fond.tga", 0, 0, wide, high, {1, 1, 1, 1});
    for (std::size_t i = from; i < to; ++i)
        g.text(lines[i], 0, high * 0.5f - step * (float(i - from) + 0.85f), height, {1, 1, 1, 1}, 0.5f);
    const float y = -high * 0.5f + step * 1.05f, beat = 0.85f + 0.15f * std::sin(time * 5);
    for (const float w : {24.0f, 14.0f}) g.image("mfxdavc2.tga", 0, y + 0.2f, w * beat, 2.6f, {1, 1, 1, 1}, true);
    g.text("OK", 0, y, height, {1, 1, 1, 1}, 0.5f);
}
// A note in his notebook: smaller letters than on a sign, in rows that always fit the sheet. The
// text is wrapped anew, since the rows of the file are made for the large letters. Own layout.
constexpr float kNoteWidth = 40;
float noteHeight(Gui& g) {
    const Gui::Box first = g.box("I_Help_Text");
    return (first.top - first.bottom) * 0.58f;
}
std::vector<std::string> noteRows(Gui& g, const std::vector<std::string>& lines) {
    std::vector<std::string> paragraphs{""};
    for (const std::string& l : lines) {
        const auto from = l.find_first_not_of(" \t"), to = l.find_last_not_of(" \t");
        const std::string s = from == std::string::npos ? std::string() : l.substr(from, to - from + 1);
        if (s.empty() || s.front() == '.') paragraphs.emplace_back();  // ". " is an item of a list
        if (s.empty()) continue;
        std::string& p = paragraphs.back();
        if (s.front() == '.') p = "-" + s.substr(1);
        else p += (p.empty() ? "" : " ") + s;
    }
    const float height = noteHeight(g);
    std::vector<std::string> out;
    for (const std::string& p : paragraphs) {
        std::string row;
        for (std::size_t at = 0; at < p.size();) {
            const std::size_t end = std::min(p.find(' ', at), p.size());
            const std::string word = p.substr(at, end - at);
            at = end + 1;
            if (word.empty()) continue;
            const std::string longer = row.empty() ? word : row + " " + word;
            if (!row.empty() && g.textWidth(longer, height) > kNoteWidth) out.push_back(row), row = word;
            else row = longer;
        }
        if (!row.empty()) out.push_back(row);
    }
    return out;
}
void drawNote(Gui& g, const std::vector<std::string>& lines, std::size_t from) {
    g.anchor(HudAnchor::Center);
    const std::size_t to = std::min(lines.size(), from + kPageRows);
    const float height = noteHeight(g), step = height * 1.3f;
    const float wide = kNoteWidth + 12, high = step * (float(kPageRows) + 5.5f);
    g.image("I_Valid_Fond.tga", 0, 0, wide, high, {1, 1, 1, 1});
    g.text("Notebook", 0, high * 0.5f - step * 1.6f, height * 1.25f, {1, 0.85f, 0.4f, 1}, 0.5f);
    for (std::size_t i = from; i < to; ++i)
        g.text(lines[i], -kNoteWidth * 0.5f, high * 0.5f - step * (float(i - from) + 3.2f), height, {1, 1, 1, 1});
    const std::size_t sheets = (lines.size() + kPageRows - 1) / kPageRows;
    const std::string foot = sheets > 1 ? "OK  " + std::to_string(from / kPageRows + 1) + " - " + std::to_string(sheets) : "OK";
    g.text(foot, 0, -high * 0.5f + step * 1.3f, height, {1, 1, 1, 1}, 0.5f);
}
constexpr float kSkipAsks = 4;  // seconds the question stands
constexpr const char* kSkipQuestion = "Skip this scene? Press again";  // in English whatever the language, as the player wants it
// What is said, at the bottom of the picture: at most 65 letters in a row, on a black bar.
// Orig: objects\cyprien.sco, "I_barres" (the bar) and "Typo01", "Typo02" (the rows).
void drawSubtitle(Gui& g, Renderer& r, float w, float h, const std::string& text) {
    constexpr std::size_t kLetters = 65;
    constexpr float kFirst = -19.36f, kPitch = 2.446f, kBar = 6.5f;
    std::vector<std::string> rows{""};
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t end = std::min(text.find(' ', i), text.size());
        const std::string word = text.substr(i, end - i);
        if (!rows.back().empty() && rows.back().size() + 1 + word.size() > kLetters) rows.emplace_back();
        rows.back() += (rows.back().empty() ? "" : " ") + word;
        i = end + 1;
    }
    const float more = float(std::max<std::size_t>(rows.size(), 2) - 2) * kPitch;  // the original has two rows
    const float bar = (kBar + more) * h / 48;
    r.hudRect({0, h - bar, w, bar}, {0, 0, 0, 1});
    r.flushHud();
    g.anchor(HudAnchor::Center);
    for (std::size_t i = 0; i < rows.size(); ++i) g.subtitleRow(rows[i], kFirst + more - kPitch * float(i), {1, 1, 1, 1});
}

// The inventory and the map: the layers "I_Inv_Lay00" and "I_Map_Lay00" of Cyprien.sco.
void writeAt(Gui& g, const std::string& node, const std::string& text, Color c = {1, 1, 1, 1}, float align = 0) {
    const Gui::Box b = g.box(node);
    g.text(text, align > 0 ? (b.left + b.right) * 0.5f : b.left, (b.bottom + b.top) * 0.5f, b.top - b.bottom, c, align);
}
std::string padded(int n, int digits) {
    std::string s = std::to_string(std::max(n, 0));
    return std::string(std::max(0, digits - int(s.size())), '0') + s;
}
// The things of the story he carries, in the order of the original, three in a row. Orig: EvilTwin.exe 0x00445700
std::vector<int> carried(const Inventory& inv) {
    std::vector<int> out;
    for (int n = 0; n < Item::Objects; ++n)
        if (inv.count(Item::ObjectFirst + n) > 0) out.push_back(n);
    return out;
}
struct Pick {  // the cursor in the inventory
    int place = 0, row = 0;  // one of the nine on show; rows scrolled past
    // False: it left the three columns, which turns to the other sheet.
    bool move(int across, int down, int things) {
        const int column = place % 3 + across;
        if (column < 0 || column > 2) return false;
        int line = place / 3 + down;
        const int rows = std::max(0, (things + 2) / 3 - 3);
        if (line < 0) row = std::max(row - 1, 0), line = 0;
        if (line > 2) row = std::min(row + 1, rows), line = 2;
        row = std::min(row, rows);
        place = line * 3 + column;
        return true;
    }
    // Takes what the cursor is on; on what he holds already, or on nothing, his hand is empty after.
    // Orig: EvilTwin.exe 0x00445A50, 0x004A4B90
    void take(Inventory& inv) const {
        const std::vector<int> things = carried(inv);
        const std::size_t at = std::size_t(row * 3 + place);
        const int thing = at < things.size() ? things[at] : -1;
        inv.held = thing == inv.held ? -1 : thing;
    }
};
void drawInventory(Gui& g, const Inventory& inv, const Pick& pick, float time) {
    g.centre("I_Inv_Lay00/Fond");
    for (const char* n : {"I_Inv_Lay00/Fond", "FCyp", "TCyp", "SCyp", "BGen", "TBASauve"}) g.picture(n, {1, 1, 1, 1}, 0, 0, time);
    const std::pair<const char*, int> shots[] = {{"AtkVi", Item::Vince}, {"AtkJo", Item::Joce}, {"AtkSt", Item::Steph}, {"AtkDa", Item::Dave}};
    const char* numbers[] = {"NAtkVi", "NAtkJo", "NAtkSt", "NAtkDa"};
    for (int i = 0; i < 4; ++i)
        if (inv.count(shots[i].second) > 0) {
            g.picture(shots[i].first, {1, 1, 1, 1}, 0, 0, time);
            writeAt(g, numbers[i], padded(inv.count(shots[i].second), 2));
        }
    for (int i = 0; i <= Item::UpgradeLast - Item::UpgradeFirst; ++i)
        if (inv.count(Item::UpgradeFirst + i) > 0) g.picture("UPgrade" + std::to_string(i + 1), {1, 1, 1, 1}, 0, 0, time);
    writeAt(g, "NCyp", padded(inv.lives(), 2));
    writeAt(g, "NSCyp", padded(int(inv.superEnergy), 3));
    writeAt(g, "NSauv", padded(inv.count(Item::Save), 2));
    writeAt(g, "NBGen", padded(inv.count(Item::Bear), 3));
    const std::vector<int> things = carried(inv);
    for (int place = 0; place < 9; ++place)
        if (const std::size_t at = std::size_t(pick.row * 3 + place); at < things.size())
            drawObject(g, "Inv0" + std::to_string(place + 1), things[at] + (place == pick.place ? 0 : Item::Objects), time);  // the one under the cursor in colour
    g.picture("InvOsSelect", {1, 1, 1, 1}, 0, 0, time);  // the frame beside the page for what he holds
    if (inv.held >= 0) drawObject(g, "InvSelect", inv.held, time);
}
void drawMap(Gui& g, const Inventory& inv, int mission, const std::string& island, float time) {
    g.centre("I_MapFond");
    for (const char* n : {"I_MapFond", "I_Map_Ile", "Fx_Map_Ile", "TCyp_Map_Ile", "BGen_Map_Ile"}) {
        // The picture of this island out of the sheet of eight. Orig: EvilTwin.exe 0x0047FA20, 0x00449AC0
        const int island = std::string_view(n) == "I_Map_Ile" ? std::clamp(mission, 0, 7) : 0;
        g.picture(n, {1, 1, 1, 1}, float(island % 4) * 0.25f, -float(island / 4) * 0.25f, time);
    }
    // The islands the story has not reached yet lie under a cover.
    constexpr const char* covers[] = {"Demis", "Vince", "Gens", "Joce", "Volants", "Stephos", "Dave", "LorenDarith"};
    for (int i = 0; i < int(std::size(covers)); ++i)
        if (i > mission) g.picture(std::string("I_Cache_Ile ") + covers[i], {1, 1, 1, 1}, 0, 0, time);
    writeAt(g, "NTCyp_Map_Ile1", padded(inv.lives(), 2));
    writeAt(g, "NBGen_Map_Ile1", padded(inv.count(Item::Bear), 3));
    writeAt(g, "Save_Map_Ile1", island);
}

// Where the rows of the menu are, in units; main.Scn holds a sample text for each.
struct RowPlace { float x, y, height; };
RowPlace menuRow(const Gui& g, const Menu& menu, int row) {
    if (menu.boxes()) {
        const std::string node = "Cheat0" + std::to_string(row - menu.firstVisible() + 1);
        const Gui::Box b = g.box(node);
        return {b.left, (b.bottom + b.top) * 0.5f, b.top - b.bottom};
    }
    constexpr const char* rows[] = {"Continuer long", "Commencer", "Album", "Options"};
    const int n = int(menu.rows().size());
    if (n > 4) {  // more than the picture was made for: closer together
        const Gui::Box top = g.box(rows[0]), low = g.box(rows[3]);
        const float height = (top.top - top.bottom) * (n > 7 ? 0.8f : 0.85f), more = (top.top - low.top) * (n > 7 ? 0.32f : 0.18f);
        const float y = (top.bottom + top.top) * 0.5f + more * 0.6f, end = (low.bottom + low.top) * 0.5f - more;
        return {(top.left + top.right) * 0.5f, y + (end - y) * float(row) / float(n - 1), height};
    }
    const Gui::Box b = g.box(rows[std::size_t(row) + (n < 4 ? 1 : 0)]);
    return {(b.left + b.right) * 0.5f, (b.bottom + b.top) * 0.5f, b.top - b.bottom};
}
// The line of explanation below a page of the menu, with a shadow so that it reads on any picture.
void drawHint(Gui& g, const std::string& text, float y) {
    if (text.empty()) return;
    float height = 2.4f;
    if (const float wide = g.textWidth(text, height); wide > 44) height *= 44 / wide;
    for (const float off : {0.14f, -0.14f})
        g.text(text, off, y - 0.14f, height, {0, 0, 0, 1}, 0.5f);
    g.text(text, 0, y, height, {1, 0.92f, 0.55f, 1}, 0.5f);
}
// The album of the original: the picture and the places are those of Cyprien.sco.
// Orig: EvilTwin.exe 0x0047D100 (titles), 0x0047DD50 (what is in each)
struct AlbumEntry { bool filled = false; int mission = 0, lives = 0, bears = 0; std::string when; };
constexpr const char* kAlbumPage = "I_Save_Lay00/Fond";
constexpr const char* kAlbumRows[] = {"Autosave", "Save01", "Save02", "Save03"};
Gui::Box albumRow(const Gui& g, int row) {
    if (row >= 4) return g.box("Save");
    const std::string name = kAlbumRows[row];
    const Gui::Box picture = g.box("Ile" + name), when = g.box("Lieu_" + name), label = g.box(name + "NEW");
    return {std::min(label.left, picture.left), std::min(label.bottom, picture.bottom), when.right, picture.top};
}
int albumRowAt(Gui& g, const Menu& menu, float px, float py) {
    g.centre(kAlbumPage);
    float x = 0, y = 0;
    g.toUnits(px, py, x, y);
    for (int i = 0; i < int(menu.rows().size()); ++i)
        if (const Gui::Box b = albumRow(g, i); x > b.left && x < b.right && y > b.bottom && y < b.top) return i;
    return -1;
}
void drawAlbum(Gui& g, const Menu& menu, const std::vector<AlbumEntry>& entries, float time, bool alone) {
    const Color normal{1, 1, 1, 1}, chosen{1, 0.45f, 0.1f, 1};
    const auto write = [&](const std::string& text, const std::string& node, Color c) {
        const Gui::Box b = g.box(node);
        g.text(text, b.left, (b.bottom + b.top) * 0.5f, b.top - b.bottom, c);
    };
    if (alone) g.backdrop(kAlbumPage);
    g.centre(kAlbumPage);
    g.picture(kAlbumPage);
    const bool saving = menu.screen() == Menu::Screen::Album;
    write(saving ? menu.text("Save", "Save") : menu.picking() ? std::string("New Game") : menu.text("Load", "Load"), "Load", normal);
    if (saving) write(menu.text("Quit", "Quit"), "Save", menu.cursor() == 4 ? chosen : normal);
    for (int i = 0; i < 4 && i < int(menu.rows().size()); ++i) {
        const std::string name = kAlbumRows[i];
        const int slot = menu.rows()[std::size_t(i)].slot;
        const AlbumEntry e = slot >= 0 && slot < int(entries.size()) ? entries[std::size_t(slot)] : AlbumEntry{};
        const bool here = i == menu.cursor();
        if (here) {
            const Gui::Box b = g.box("Ile" + name);
            const float size = (b.right - b.left) * (1.5f + 0.08f * std::sin(time * 5));
            g.image("mfxdavc2.tga", (b.left + b.right) * 0.5f, (b.bottom + b.top) * 0.5f, size, size, {1, 0.8f, 0.3f, 0.9f}, true);
        }
        if (e.filled) {
            const auto at = g.corner("Ile" + name);
            g.picture("Ile" + name, {1, 1, 1, 1}, float(e.mission % 4) * 0.25f - std::round(at[0] * 4) * 0.25f, 1 - float(e.mission / 4 % 2) * 0.25f - std::round(at[1] * 4) * 0.25f);
            g.picture(i ? "TCyp_" + name : std::string("TCyp_Autoave"));  // so called in the file
            g.picture("BGen_" + name);
            char number[16];
            std::snprintf(number, sizeof number, "%02d", e.lives);
            write(number, "NCyp_" + name, normal);
            std::snprintf(number, sizeof number, "%03d", e.bears);
            write(number, "NBGen_" + name, normal);
        }
        // Own layout: name and date side by side on the top line of the row, the counts below them.
        const Gui::Box picture = g.box("Ile" + name), when = g.box("Lieu_" + name);
        const float height = when.top - when.bottom, y = (when.bottom + when.top) * 0.5f;
        const float left = when.left - (when.left - picture.right) * 0.65f;
        const float right = when.left + g.textWidth("00/00/0000 - 00:00:00", height);
        const float middle = e.filled ? y : (picture.bottom + picture.top) * 0.5f;
        g.text(i ? menu.text("Save #" + std::to_string(i), "Save") : menu.text("AutoSave", "Free save"), left, middle, height, here ? chosen : normal);
        g.text(e.filled ? e.when : menu.text("EmptySlot", "Location empty"), right, middle, height * 0.75f, here ? chosen : normal, 1.0f);
    }
    drawHint(g, menu.hint(), -21.5f);
}
// Month first in English, day first elsewhere. Orig: EvilTwin.exe 0x0047E020
std::string dateText(std::int64_t time, bool english) {
    const std::time_t t = std::time_t(time);
    std::tm d{};
#ifdef _WIN32
    if (localtime_s(&d, &t)) return "";
#else
    if (!localtime_r(&t, &d)) return "";
#endif
    char b[64];
    std::snprintf(b, sizeof b, "%02d/%02d/%04d - %02d:%02d:%02d", english ? d.tm_mon + 1 : d.tm_mday, english ? d.tm_mday : d.tm_mon + 1, d.tm_year + 1900, d.tm_hour, d.tm_min, d.tm_sec);
    return b;
}
const char* menuPage(const Menu& menu) { return menu.boxes() ? "I_Cheat_Lay00/Fond" : "StartFond"; }
int menuRowAt(Gui& g, const Menu& menu, float px, float py) {
    g.centre(menuPage(menu));
    float x = 0, y = 0;
    g.toUnits(px, py, x, y);
    for (int i = menu.firstVisible(); i < int(menu.rows().size()); ++i) {
        if (menu.boxes() && i >= menu.firstVisible() + Menu::kVisibleCheats) break;
        const RowPlace p = menuRow(g, menu, i);
        if (std::fabs(y - p.y) < p.height * 0.6f && x > -12 && x < 23) return i;
    }
    return -1;
}
void drawMenu(Gui& g, const Menu& menu, const Cheats& cheats, const Settings& settings, bool alone) {
    const Color normal{0.85f, 0.82f, 0.75f, 1}, chosen{1, 0.8f, 0.2f, 1};
    if (alone) g.backdrop(menuPage(menu));
    g.centre(menuPage(menu));
    if (menu.boxes()) {
        // This part of main.Scn has two objects called "Fond"; the picture is found by its layer.
        g.picture("I_Cheat_Lay00/Fond");
        const Gui::Box title = g.box("CheatCodes long");
        const Gui::Box head = g.box("CheatCodes");
        g.text(std::string(menu.screen() == Menu::Screen::Options ? "Graphical Options" : "Cheats"), head.left, (head.bottom + head.top) * 0.5f, title.top - title.bottom, chosen);
    } else {
        g.picture("StartFond");
    }
    for (int i = menu.firstVisible(); i < int(menu.rows().size()); ++i) {
        const Menu::Row& row = menu.rows()[std::size_t(i)];
        const bool cheat = row.cheat >= 0 || row.option >= 0;  // a row of the cheat page
        const int place = i - menu.firstVisible();
        if (cheat && place >= Menu::kVisibleCheats) break;
        const RowPlace p = menuRow(g, menu, i);
        float height = cheat ? p.height * 0.85f : p.height;
        if (cheat) {  // the name stays in its own field, left of the tick and the cross
            const std::string box = "I_Cheat0" + std::to_string(place + 1);
            const float room = std::min(g.box(box + "AS").left, g.box(box + "ANS").left) - p.x - 1.2f;
            if (const float wide = g.textWidth(row.text, height); room > 0 && wide > room) height *= room / wide;
        }
        if (const float wide = g.textWidth(row.text, height); !cheat && wide > 17) height *= 17 / wide;
        g.text(row.text, p.x - (height < p.height && !cheat ? 1.5f : 0.0f), p.y, height, i == menu.cursor() ? chosen : normal, cheat ? 0.0f : 0.5f);
        if (!cheat || row.option == Menu::Resolution) continue;
        const std::string box = "I_Cheat0" + std::to_string(place + 1);
        const bool on = row.cheat >= 0              ? cheats.at(row.cheat)
                        : row.option == Menu::Msaa     ? settings.video.msaa > 1
                        : row.option == Menu::Smaa     ? settings.video.smaa
                        : row.option == Menu::Compass  ? settings.compass
                        : row.option == Menu::Autosave ? settings.autosave
                                                       : settings.video.fullscreen;
        g.picture(box + (on ? "AS" : "ANS"));  // tick or cross
    }
    drawHint(g, menu.hint(), -21.5f);
}

// Which way he looks, and where it goes on, made of the lights of the game: a thin beam with the quarters
// of the sky, a blue wisp for every way out of the level that is open, a pale one for
// the way back, and a red one for what a boss can be hit at. What lies behind him waits at the end of the
// beam with a tail of sparks that says which way to turn. Not from the original.
struct Way { Vec3 at; bool back; };  // metres; back to where he came from
void drawCompass(Gui& g, float yaw, Vec3 at, std::vector<Way> ways, const std::vector<Vec3>& aims, float time) {
    constexpr float kWide = 15, kY = -21.2f, kView = 1.5f;  // units to a side; radians
    constexpr Color blue{0.3f, 0.55f, 1, 1}, paper{0.82f, 0.88f, 1, 1};
    g.anchor(HudAnchor::Center);
    const auto faded = [](Color c, float a) { return Color{c.r, c.g, c.b, c.a * a}; };
    const auto glow = [&](const char* texture, float x, float y, float size, Color tint) { g.image(texture, x, y, size, size, tint, true); };
    const auto write = [&](const std::string& text, float x, float y, float size, float light) {
        g.text(text, x + 0.12f, y - 0.14f, size, {0, 0, 0, 0.8f * light}, 0.5f);
        g.text(text, x, y, size, faded(paper, light), 0.5f);
    };
    const auto place = [&](float direction, float& x) {
        const float off = -std::remainder(direction - yaw, 2 * kPi);  // to the right is positive
        x = std::clamp(off / kView, -1.0f, 1.0f) * kWide;
        return std::fabs(off) < kView ? 0 : off > 0 ? 1 : -1;
    };
    const auto ends = [&](float x) { return 1 - 0.8f * std::pow(std::fabs(x) / kWide, 3.0f); };
    constexpr int kPieces = 18;  // the beam, fading towards its ends
    for (int i = 0; i < kPieces; ++i) {
        const float x = (float(i) + 0.5f - kPieces * 0.5f) * (2 * kWide / kPieces);
        g.image("MFXPARec.tga", x, kY, 2 * kWide / kPieces, 1.3f, faded(blue, 0.3f * ends(x)), true);
    }
    float x = 0;
    for (int i = 0; i < 24; ++i)
        if (i % 6 != 0 && !place(float(i) * kPi / 12, x)) glow("MFXPARpa.tga", x, kY, i % 3 ? 0.8f : 1.2f, faded(blue, 0.6f * ends(x)));
    glow("MFXPARpa.tga", 0, kY - 1.2f, 1.3f, faded(paper, 0.8f));  // the way he looks
    const auto far = [&](Vec3 p) { return length(p - at); };
    std::sort(ways.begin(), ways.end(), [&](const Way& a, const Way& b) { return a.back != b.back ? b.back : far(a.at) < far(b.at); });
    std::vector<float> taken;
    const auto tail = [&](int side, float where, Color c) {
        for (int i = 1; i <= 3; ++i) {
            const float beat = 0.5f + 0.5f * std::sin(time * 6 - float(i) * 1.3f);  // running outwards
            glow("MFXPARpa.tga", where + float(side) * (0.9f + 0.75f * float(i)), kY, 1.7f - 0.3f * float(i), faded(c, 0.45f + 0.55f * beat));
        }
    };
    for (std::size_t n = 0; n < ways.size(); ++n) {
        const Way& w = ways[n];
        const int side = place(std::atan2(-(w.at.x - at.x), w.at.y - at.y), x);
        if (std::any_of(taken.begin(), taken.end(), [&](float t) { return std::fabs(t - x) < 2.6f; })) continue;  // the nearest will do
        taken.push_back(x);
        const float beat = 1 + 0.1f * std::sin(time * 3 + float(n) * 2);
        const Color tint = w.back ? Color{0.5f, 0.55f, 0.65f, 0.5f} : Color{0.25f, 0.5f, 1, 0.8f};
        glow("MFXPARpa.tga", x, kY, (w.back ? 2.6f : 3.6f) * beat, tint);
        glow("MFXPARpa.tga", x, kY, w.back ? 1.1f : 1.4f, faded(paper, w.back ? 0.35f : 0.65f));  // its bright heart
        if (side) tail(side, x, w.back ? tint : blue);
    }
    for (const Vec3 p : aims) {
        const int side = place(std::atan2(-(p.x - at.x), p.y - at.y), x);
        const float beat = 1 + 0.2f * std::sin(time * 6);
        glow("MFXVIseu.TGA", x, kY, 4.4f * beat, {1, 1, 1, 1});
        glow("MFXPARpa.tga", x, kY, 1.4f, {1, 0.75f, 0.6f, 1});
        taken.push_back(x);
        if (side) tail(side, x, {1, 0.3f, 0.2f, 1});
    }
    constexpr const char* names[] = {"N", "W", "S", "E"};
    for (int i = 0; i < 4; ++i)  // no letter in a wisp
        if (!place(float(i) * kPi / 2, x) && std::none_of(taken.begin(), taken.end(), [&](float t) { return std::fabs(t - x) < 1.9f; }))
            write(names[i], x, kY, 1.7f, ends(x));
}

std::string resolutionName(const VideoSettings& v) {
    return "Resolution: " + (v.width && v.height ? std::to_string(v.width) + " x " + std::to_string(v.height) : std::string("Desktop"));
}

// Unpacking with a window that shows how far it is, for who started the program by itself.
// The game out of the discs into `target`, with a window that shows how far it is.
InstallResult assembleShown(const Discs& discs, const std::filesystem::path& target) {
    SDL_Window* window = nullptr;
    SDL_Renderer* paint = nullptr;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) == 0)
        window = SDL_CreateWindow("Evil Twin Modern", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 480, 80, 0);
    if (window) paint = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    const char* shown = "";
    const InstallResult r = assembleGame(discs, target, [&](float done, const char* what) {
        if (!paint) return;
        if (std::strcmp(what, shown) != 0) SDL_SetWindowTitle(window, ("Evil Twin Modern - " + std::string(what) + "...").c_str()), shown = what;
        SDL_PumpEvents();
        SDL_SetRenderDrawColor(paint, 20, 16, 14, 255);
        SDL_RenderClear(paint);
        SDL_SetRenderDrawColor(paint, 200, 150, 70, 255);
        const SDL_Rect bar{20, 28, int(440 * done), 24};
        SDL_RenderFillRect(paint, &bar);
        SDL_RenderPresent(paint);
    });
    if (paint) SDL_DestroyRenderer(paint);
    if (window) SDL_DestroyWindow(window);
    return r;
}

// The game out of the discs under `chosen` into `target`, or `target` as it stands. Empty if that fails.
std::filesystem::path fromDiscs(const std::filesystem::path& chosen, const std::filesystem::path& target) {
    const bool there = isGameFolder(target);
    if (there && hasVoices(target)) return target;
    const Discs discs = findDiscs(chosen);
    if (there && discs.voices.empty()) return target;
    if (!there && discs.game.empty()) return {};
    logLine("discs: " + pathToUtf8(discs.game) + " | " + pathToUtf8(discs.voices));
    const InstallResult r = assembleShown(discs, target);
    for (const std::string& f : r.damaged) logLine("damaged on the disc, left out: " + f);
    if (!r.error.empty()) {
        logLine("unpacking failed: " + r.error);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Evil Twin Modern", ("Unpacking failed: " + r.error + ".").c_str(), nullptr);
        return {};
    }
    return target;
}

// The step a launcher runs before the first start; it reads what is printed. It opens no window,
// and a run without the discs is enough once the game stands in `target`.
int prepareGame(const Options& opt, const std::filesystem::path& target) {
    const auto say = [](const std::string& line) { std::printf("%s\n", line.c_str()); std::fflush(stdout); };
    const auto wrong = [&](const char* input, const std::string& why) { return say(std::string("wrong-input ") + input + " " + why), 1; };
    const bool built = isGameFolder(target);
    const std::string& first = opt.disc1.empty() ? opt.gameDir : opt.disc1;
    Discs discs;
    if (!(built && hasVoices(target))) {
        if (!first.empty()) discs = findDiscs(pathFromUtf8(first));
        if (!opt.disc2.empty()) {
            discs.voices = findDiscs(pathFromUtf8(opt.disc2)).voices;
            if (discs.voices.empty()) return wrong("disc2", "No spoken dialogue there. Choose disc 2, or leave this empty.");
        }
    }
    if (!built && discs.game.empty()) return wrong("disc1", "Disc 1 of Evil Twin is not there. Choose its image, a copy of it, or the installed game.");
    if (built && discs.voices.empty()) return say("progress 1 Already built"), 0;
    const InstallResult r = assembleGame(discs, target, [&](float done, const char* what) { say("progress " + std::to_string(done) + " " + what); });
    for (const std::string& f : r.damaged) say("damaged on the disc, left out: " + f);
    if (!r.error.empty()) return say("Building the game failed: " + r.error + "."), 1;
    return 0;
}

// The folder of the original: as set, as chosen before, as found, or else as the player points out.
std::filesystem::path gameFolder(const std::filesystem::path& exeDir, const std::filesystem::path& dataDir, const std::string& set, bool ask) {
    if (!set.empty() && !ask) return pathFromUtf8(set);
    if (!set.empty() && isGameFolder(pathFromUtf8(set))) return pathFromUtf8(set);
    const std::filesystem::path memory = dataDir / "eviltwin_gamefolder.txt";
    std::string line;
    if (std::ifstream in(memory, std::ios::binary); in) std::getline(in, line);
    else if (std::ifstream old(exeDir / "eviltwin_spelmap.txt", std::ios::binary); old) std::getline(old, line);  // its name in earlier versions
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty() && isGameFolder(pathFromUtf8(line))) return pathFromUtf8(line);
    // A new player is asked; a run without questions looks in the usual places.
    std::filesystem::path found = findGame(ask ? std::vector<std::filesystem::path>{exeDir} : likelyPlaces(exeDir));
    while (found.empty() && ask) {
        const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose folder"}};
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Evil Twin Modern",
                                     "Step 1 of 2: choose the folder with your Evil Twin discs.\n\nDisc images (.img, .iso, .bin), copied discs or the discs themselves will do,\nand so will a folder with the installed game.", 2, buttons, nullptr};
        int button = 0;
        if (SDL_ShowMessageBox(&box, &button) != 0 || button != 1) break;
        const std::filesystem::path chosen = askFolder(L"Step 1 of 2: the folder with your Evil Twin discs");
        if (chosen.empty()) continue;
        found = findGame({chosen});  // installed already: it is played where it stands
        if (!found.empty()) break;
        if (findDiscs(chosen).game.empty()) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Evil Twin Modern", "Disc 1 of the game is not in that folder.", nullptr);
            continue;
        }
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Evil Twin Modern",
                                 "Your discs were found.\n\nNow choose where the game is to be built. A folder \"Evil Twin\" is made in it;\nabout 2 GB must be free.", nullptr);
        const std::filesystem::path where = askFolder(L"Step 2 of 2: where the game is to be built");
        if (where.empty()) continue;
        found = fromDiscs(chosen, buildSpot(where));
    }
    if (!found.empty()) std::ofstream(memory, std::ios::binary) << pathToUtf8(found);
    return found;
}

int run(int argc, char** argv) {
    char* base = SDL_GetBasePath();
    const std::filesystem::path exeDir = pathFromUtf8(base ? base : "");
    SDL_free(base);
    // What the program writes stands next to it, or where a launcher wants it kept.
    std::filesystem::path dataDir = exeDir;
    if (const char* data = SDL_getenv("RECOMPLAUNCHER_DATA"); data && *data) dataDir = pathFromUtf8(data);
    if (std::error_code e; dataDir != exeDir) std::filesystem::create_directories(dataDir, e);
    std::error_code old;  // the run before this one stays readable
    std::filesystem::rename(dataDir / "eviltwin_modern.log", dataDir / "eviltwin_modern.previous.log", old);
    gLog.open(dataDir / "eviltwin_modern.log");
    // Under a launcher the settings live with the saves: an update replaces the files of the release.
    if (dataDir != exeDir)
        for (const char* name : {"eviltwin_modern.ini", "config.ini"})
            std::filesystem::copy_file(exeDir / name, dataDir / name, std::filesystem::copy_options::skip_existing, old);
    const Options opt = parseArgs(argc, argv);
    const bool demo = opt.demoFrames > 0;
    Config cfg = loadConfig(dataDir);
    if (!demo) readOptions(dataDir, cfg.settings);

    Vfs vfs;
    const std::filesystem::path target = opt.installTo.empty() ? exeDir / "game" : pathFromUtf8(opt.installTo);
    if (opt.prepare) try {
            return prepareGame(opt, target);
        } catch (const std::exception& e) {  // no message box in a run without a window
            std::printf("Building the game failed: %s\n", e.what());
            return 1;
        }
    std::filesystem::path dir = !opt.gameDir.empty() ? pathFromUtf8(opt.gameDir) : gameFolder(exeDir, dataDir, cfg.settings.gameDir, !demo);
    if (!opt.gameDir.empty() && !isGameFolder(dir))  // the folder with the discs was pointed out
        if (const auto unpacked = fromDiscs(dir, target); !unpacked.empty()) dir = unpacked;
    if (dir.empty()) {
        logLine("original game NOT found");
        if (demo) return 1;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Evil Twin Modern", "Cannot start without the original game.", nullptr);
        return 1;
    }
    if (!dir.empty()) vfs.mount(dir);
    logLine("game: " + pathToUtf8(dir));
    logLine("assets: " + std::to_string(vfs.fileCount()) + " files" +
            (vfs.exists("bin/fnx_core.dll") || vfs.exists("fnx_core.dll") ? ", original engine found"
                                                                          : ", original game NOT found (GameDir)"));
    if (opt.survey) {
        writeSurvey(vfs, dataDir / "eviltwin_survey.txt");
        logLine("wrote eviltwin_survey.txt");
        return 0;
    }

    if (demo) cfg.settings.video.fullscreen = false;
    Platform platform(cfg.settings.video, demo);
    Audio audio(cfg.settings, demo);
    if (!opt.record.empty()) audio.record();
    // The music lies in "musics"; the levels name the files only.
    // Tracks that are not in the game's folder may lie in "musics" next to the program.
    for (const std::filesystem::path& own : {exeDir / "musics", dataDir / "musics"}) {
        if (std::error_code ec; std::filesystem::is_directory(own, ec))
            logLine("extra music: " + std::to_string(vfs.add(own, "musics")) + " files");
        if (dataDir == exeDir) break;
    }
    std::map<std::string, std::string> soundFiles;
    vfs.forEach([&](const std::string& name, const std::filesystem::path&) {
        if (!name.ends_with(".mp3") && !name.ends_with(".wav")) return;
        const std::string file = name.substr(name.find_last_of('/') + 1);
        if (name.starts_with("musics/") || name.find("/musics/") != std::string::npos) soundFiles[file] = name;
        else soundFiles.emplace(file, name);
    });
    const auto loadSound = [&](const std::string& file) -> SoundSet::File {
        auto i = soundFiles.find(Vfs::normalize(file));
        if (i == soundFiles.end())
            if (const std::string other = standIn(file); !other.empty()) {
                i = soundFiles.find(Vfs::normalize(other));
                logLine("music not on the disc: " + file + "; " + other + " instead");
            }
        auto data = i == soundFiles.end() ? std::nullopt : vfs.read(i->second);
        if (!data) {
            logLine("sound file not found: " + file);
            return nullptr;
        }
        return std::make_shared<const std::vector<std::uint8_t>>(std::move(*data));
    };
    std::optional<SoundSet> heroSounds, menuSounds, levelSounds;
    std::optional<HeroSounds> voice;
    bool levelHeard = false;  // have the sounds of the level begun?
    Renderer renderer(platform.window(), cfg.settings.video);
    logLine("renderer: " + renderer.description());

    constexpr const char* kDefaultLevel = "niveauxiles/iledesdemis/alchimisteint/alchimisteint.scn";
    constexpr int kFallDamage = 5;  // Orig: EvilTwin.exe 0x004A9CA0
    constexpr int kGameOver = 1;  // of mission 8; 0 is the menu
    constexpr const char* kFirstLevel = "niveauxiles/iledesdemis/arrivee/arrivee.scn";
    const char* const startLevel = vfs.exists(kFirstLevel) ? kFirstLevel : kDefaultLevel;
    std::string levelPath = !opt.level.empty() ? opt.level : cfg.settings.level;
    if (levelPath.empty() && vfs.exists(startLevel)) levelPath = startLevel;
    // The story: which level leads where, and what outlives a level.
    original::Scenario scenario;
    std::string scenarioFile;
    vfs.forEach([&](const std::string& name, const std::filesystem::path&) {
        if (name == "default.sce" || name.ends_with("/default.sce")) scenarioFile = name;
    });
    if (const auto t = scenarioFile.empty() ? std::nullopt : vfs.read(scenarioFile))
        scenario = original::parseScenario({reinterpret_cast<const char*>(t->data()), t->size()});
    else logLine("Default.sce not found: levels are not connected");
    Persistent progress;
    std::optional<Model> hero;
    std::optional<HeroAnimator> heroAnimator;
    std::optional<SceneView> heroView;
    std::optional<HeroAnimator> superAnimator;
    Shadows heroShadows;
    int heroSkin = -1, heroSling = -1, superSkin = -1;
    Hair hair, superHair;
    HeroModel filmHero;  // for the films
    std::map<std::uint32_t, std::uint32_t> heroIds;
    std::vector<FacePlayer> heroFaces;
    if (vfs.exists("objects/cyprien.sco")) try {
            original::SoundBank bank;
            original::LogicData parts;
            hero = loadModel(vfs, "objects/cyprien.sco", "GUI", &parts, &bank);
            heroShadows = Shadows(parts, hero->scene);
            heroIds = std::move(parts.ids);
            for (const original::Face& f : parts.faces) heroFaces.emplace_back(f, hero->scene);
            filmHero = {&hero->scene, &hero->animations, &heroIds, &heroFaces};
            heroSounds.emplace(std::move(bank), audio.mixer(), loadSound);
            voice.emplace(*heroSounds);
            original::Scene& scene = hero->scene;
            heroSkin = scene.findNode("PCyp.mvt");
            heroSling = scene.findNode("PCYPlanceP");
            if (heroSkin < 0) throw std::runtime_error("model PCyp.mvt not found");
            superSkin = scene.findNode("cyp mvt");
            // The nodes above him keep the place he had in the editor; the game gives him his own.
            for (int skin : {heroSkin, superSkin})
                for (int n = skin; n >= 0; n = scene.nodes[std::size_t(n)].parent) scene.nodes[std::size_t(n)].user = Mat4::identity();
            scene.updateWorld();
            heroAnimator.emplace(hero->animations, scene);
            if (superSkin >= 0) try { superAnimator.emplace(hero->animations, scene, true); } catch (const std::exception& e) {
                logLine(std::string("SuperCyp: ") + e.what());
            }
            hair.load(scene, heroSkin, parts, "APCyp.Hair");
            superHair.load(scene, superSkin, parts, "ASCyp.Hair");
            logLine(std::string("hair: ") + (hair.loaded() ? "moves" : "stands still"));
            heroView.emplace(renderer, scene);
            for (int i = 0; i < int(scene.nodes.size()); ++i) heroView->setVisible(i, i == heroSkin);
        } catch (const std::exception& e) {
            logLine(std::string("hero: ") + e.what());
            heroView.reset();
        }
    ShotEffects effects;
    constexpr float kShadowReach = 80;  // metres; own value
    std::vector<Sprite> sprites;
    if (heroView) effects = ShotEffects(hero->scene);
    std::optional<Model> hudModel, menuModel;
    std::optional<Gui> hud, menuGui;
    const auto loadGui = [&](std::optional<Model>& model, std::optional<Gui>& gui, const char* file, const char* scene, const char* font, original::SoundBank* sounds) {
        if (vfs.exists(file)) try {
                model = loadModel(vfs, file, scene, nullptr, sounds);
                gui.emplace(renderer, model->scene, font);
            } catch (const std::exception& e) {
                logLine(std::string(file) + ": " + e.what());
            }
    };
    loadGui(hudModel, hud, "objects/cyprien.sco", "Sc\xC3\xA8ne", "I_TypoInterf.tga", nullptr);
    // The lights of the game, which the compass is made of, lie in another scene of the same file.
    std::optional<Model> lights;
    std::optional<SceneView> planeView;
    if (hud) try {
            lights = loadModel(vfs, "objects/cyprien.sco", "GUI");
            hud->borrow(lights->scene);
            planeView.emplace(renderer, lights->scene);  // and Steph's paper plane
        } catch (const std::exception& e) {
            logLine(std::string("the lights of the compass: ") + e.what());
        }
    const Iris iris = hudModel ? Iris(hudModel->scene, hudModel->animations) : Iris();
    original::SoundBank menuBank;
    loadGui(menuModel, menuGui, "main/main.scn", "Main", "I_TYPO_Bold.tga", &menuBank);
    menuSounds.emplace(std::move(menuBank), audio.mixer(), loadSound);
    const auto levelMark = renderer.mark();  // everything after this belongs to the level
    std::optional<Level> level;
    std::optional<Gui> levelScreen;  // what hangs in front of the screen in this level
    // What is said in the films, in the language of the menus. The voices stayed on the second CD.
    bool haveVoices = false;
    vfs.forEach([&](const std::string& name, const std::filesystem::path&) { haveVoices |= name.starts_with("cines/voices_"); });
    if (!haveVoices)
        if (const auto cines = opt.voicesDir.empty() ? findVoices(dir, exeDir) : findVoices(pathFromUtf8(opt.voicesDir), pathFromUtf8(opt.voicesDir));
            !cines.empty())
            logLine("voices found in " + pathToUtf8(cines) + ": " + std::to_string(vfs.add(cines, "cines")) + " files");
    std::optional<original::BFile> talks, lips;
    std::string voiceFolder;
    {
        const std::string& l = cfg.settings.language;
        std::string two = l == "Us" ? "en" : l;
        for (char& c : two) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (auto t = vfs.read("cines/texts_" + two + ".bf")) talks = original::BFile::parse(std::move(*t));
        voiceFolder = "cines/voices_" + two + "/";
        bool spoken = false, english = false;
        vfs.forEach([&](const std::string& name, const std::filesystem::path&) {
            spoken |= name.starts_with(voiceFolder);
            english |= name.starts_with("cines/voices_en/");
        });
        if (!spoken && english) voiceFolder = "cines/voices_en/";
        std::string mouths = "cines/lips_" + voiceFolder.substr(voiceFolder.size() - 3, 2) + ".bf";  // of the same language
        if (!vfs.exists(mouths)) mouths = "cines/lips_en.bf";
        if (auto t = vfs.read(mouths)) lips = original::BFile::parse(std::move(*t));
        logLine(spoken || english ? "voices: " + voiceFolder : "no voices found (cines/voices_*): the films show what is said");
    }
    std::map<int, int> filmVoices;  // by speech, in the mixer
    const auto hushFilm = [&](int speech) {
        for (const auto& [n, voice] : filmVoices)
            if (!speech || n == speech) audio.mixer().stop(voice);
        if (speech) filmVoices.erase(speech);
        else filmVoices.clear();
    };
    std::optional<SceneView> levelView, skyView;
    // The sheet of the island that is being loaded, shown while it is. Orig: EvilTwin.exe 0x0040DEF5
    const auto showLoading = [&](const std::string& path) {
        constexpr const char* islands[] = {"iledesdemis", "iledevince", "citedesgens", "iledejoce", "citedesvolants", "iledestephos", "ilededave", "lorendarith"};
        for (int i = 0; i < int(std::size(islands)); ++i) {
            if (!path.starts_with(std::string("niveauxiles/") + islands[i] + "/")) continue;
            const std::string file = "main/loading/loading-" + std::to_string(i) + ".4x3";
            if (!vfs.exists(file)) return;
            try {
                const Model m = loadModel(vfs, file, "Loading", nullptr, nullptr);
                const int camera = m.scene.findNode("<Front>");
                int w = 0, h = 0;
                platform.drawableSize(w, h);
                if (camera < 0 || w <= 0 || h <= 0) return;
                SceneView sheet(renderer, m.scene);
                const Mat4& c = m.scene.nodes[std::size_t(camera)].world;
                const auto row = [&](int r) { return Vec3{c.m[r][0], c.m[r][1], c.m[r][2]}; };
                FrameView view;
                view.eye = row(3);  // the sheet has a camera of its own, which looks along -Z
                view.view = Mat4::view(view.eye, normalize(row(0)), normalize(row(1)), -normalize(row(2)));
                view.projection = Mat4::perspectiveReversedZ(verticalFovFrom4x3(m.scene.nodes[std::size_t(camera)].fov), float(w) / float(h), 1, 1000);
                view.clear = {0, 0, 0};
                if (!renderer.begin(w, h, view)) return;
                for (const char* part : {"Plane01", "I_Ld(State)Fond", "I_Ld(State)100"})
                    sheet.drawNode(m.scene.findNode(part), Mat4::identity(), {1, 1, 1, 1}, 0, 0, 0);
                renderer.end(false);
            } catch (const std::exception& e) {
                logLine(file + ": " + e.what());
            }
            return;
        }
    };
    const auto loadLevel = [&](const std::string& path) {
        levelSounds.reset();
        hushFilm(0);
        levelHeard = false;
        skyView.reset();
        levelView.reset();
        levelScreen.reset();
        level.reset();
        renderer.release(levelMark);
        showLoading(path);
        renderer.release(levelMark);
        try {
            level = Level::load(vfs, path, &scenario, &progress, filmHero, !cfg.settings.invisibleWalls);
            for (const std::string& w : level->scene.warnings) logLine("level: " + w);
            if (isStory(path)) level->logic.useSceneCamera(level->scene);
            levelView.emplace(renderer, level->scene);
            for (const Level::Pickup& p : level->pickups) levelView->setScale(p.bonus.node, p.bonus.scaleFar);
            if (level->sky) {
                for (const std::string& w : level->sky->warnings) logLine("sky: " + w);
                skyView.emplace(renderer, *level->sky);
            }
            if (level->screen) try { levelScreen.emplace(renderer, *level->screen, ""); } catch (const std::exception& e) { logLine(std::string("GUI: ") + e.what()); }
            levelSounds.emplace(std::move(level->sounds), audio.mixer(), loadSound);
            level->logic.written = [&](const std::string& key) {
                std::vector<Logic::Line> out;
                if (!talks) return out;
                if (const auto r = original::readReplica(*talks, key))
                    for (const auto& [text, seconds] : subtitlePages(*r)) out.push_back({text, seconds});
                return out;
            };
            level->logic.lips = [&](const std::string& key) { return lips ? original::readLip(*lips, key) : std::nullopt; };
            level->logic.hush = hushFilm;
            level->logic.say = [&](const std::string& key, int speech) {
                auto file = key.empty() ? std::nullopt : vfs.read(voiceFolder + key + ".mp3");
                if (!file) return 0.0f;
                const float seconds = mp3Seconds(*file);
                Mixer::Source source;
                source.mp3 = std::make_shared<const std::vector<std::uint8_t>>(std::move(*file));
                if (seconds > 0) filmVoices[speech] = audio.mixer().play(std::move(source), false, 1, {});
                return seconds;
            };
            level->logic.soundPlaying = [&](std::uint32_t id) { return levelSounds && levelSounds->playing(id); };
            logLine("level: " + path + ", " + std::to_string(level->scene.meshes.size()) + " meshes, " +
                    std::to_string(level->collision.mesh->size()) + " collision triangles, " +
                    std::to_string(level->spawns.size()) + " starting points");
            return true;
        } catch (const std::exception& e) {
            logLine("level: " + path + ": " + e.what());
            skyView.reset();
            levelView.reset();
            levelScreen.reset();
            level.reset();
            return false;
        }
    };
    std::vector<std::string> levels;  // all levels of the game, for switching with a key
    vfs.forEach([&](const std::string& name, const std::filesystem::path&) {
        if (name.starts_with("niveauxiles/") && name.ends_with(".scn") && name.find("/loading/") == std::string::npos)
            levels.push_back(name);
    });
    levelPath = Vfs::normalize(levelPath);
    // Without a level there is nothing to play: the beginning of the game instead, or an end with a message.
    const auto mustLoad = [&](const std::string& path) {
        levelPath = path;
        if (loadLevel(path)) return;
        levelPath = startLevel;
        if (demo || !loadLevel(levelPath)) throw std::runtime_error("The level could not be loaded; see eviltwin_modern.log.");
    };
    mustLoad(levelPath);
    if (!heroView) throw std::runtime_error("The model of Cyprien could not be loaded; see eviltwin_modern.log.");

    std::vector<Enemy> enemies;
    Player player;
    OrbitCamera camera;
    Vec3 spawn;
    std::size_t spawnIndex = 0;
    int checkPoint = -1;       // the last one of the level
    bool entered = false;  // just now
    float spawnYaw = 0, arrived = 1;  // seconds in this level, for the fade
    // Place the player at an entry from Default.sce; after those come the other marks of the level.
    bool superOnly = false, mayShoot = true, mayAim = true;  // set by the rules of a level
    HeroDeath death;
    float stunned = 0;  // seconds he lies there after a long fall
    HeroEffects heroSparks = hero ? HeroEffects(hero->scene) : HeroEffects();
    TrapLooks trapLooks = hero ? TrapLooks(hero->scene) : TrapLooks();
    float fallSpeed = 0, sunk = 0;  // when he falls for ever; in water
    const auto enter = [&](std::size_t index) {
        death.stop();
        stunned = 0;
        heroSparks.clear();
        trapLooks.clear();
        SpawnPoint p{"", {0, 0, 0.5f}, 0};
        spawnIndex = 0;
        checkPoint = -1;
        superOnly = false;
        mayShoot = mayAim = true;
        if (level) {
            const original::Scenario::Level* known = scenario.find(levelPath);
            const std::size_t entries = known ? known->entries.size() : 0;
            spawnIndex = index % (entries + level->spawns.size());
            p = spawnIndex < entries ? level->enterAt(known->entries[spawnIndex]) : level->spawns[spawnIndex - entries];
            checkPoint = level->logic.checkPoint();
        }
        spawn = p.position + Vec3{0, 0, 0.02f};
        spawnYaw = p.yaw;
        arrived = demo && opt.give != "arrival" ? Iris::kOpening : 0;  // pictures of a level at once
        player.teleport(spawn);
        entered = true;
        camera.yaw = player.facing = p.yaw;
        camera.pitch = OrbitCamera{}.pitch;  // not where it was left, or was pushed to behind a film
        camera.distance = cfg.settings.camera.distance;
        enemies.clear();
    };
    if (opt.distance > 0) cfg.settings.camera.distance = opt.distance;
    enter(0);
    if (opt.at) player.teleport(*opt.at);
    camera.yaw += radians(opt.yaw);
    camera.pitch += radians(opt.pitch);
    player.facing = camera.yaw + radians(opt.turn);
    Slingshot sling;
    Inventory inventory;
    Pick pick;  // the cursor of the inventory; it stays where it was, as in the original
    Cheats cheats;
    SaveSlots slots;
    int slot = -1;  // the one he plays in; -1 for a level that was started by itself
    std::map<int, float> glowing;  // characters that were just hit: seconds left
    float hitMark = 0;             // the cross in the middle of the picture after a hit
    bool killMark = false;
    std::string notice;            // a word in the corner
    float noticeTime = 0;
    bool super = false, charging = false;
    HeroMoves moves;
    float ray = 0, rayHit = 0;  // seconds SuperCyprien has been holding the button of his death ray; until it hits things again
    float rayTick = 0;          // until it hurts characters again
    bool rayOn = false;
    Bolts heroBolts;
    int rayBolt = -1, handBolt = -1, shockBolt[2] = {-1, -1};  // of Cyprien, of SuperCyprien
    if (hero) {
        heroBolts = Bolts(hero->scene);
        for (std::size_t i = 0; i < heroBolts.all().size(); ++i) {
            if (heroBolts.all()[i].kind->name == "SCyp.LghtN.Tir") rayBolt = int(i);
            if (heroBolts.all()[i].kind->name == "SCyp.LghtN.Gen") handBolt = int(i);
            if (heroBolts.all()[i].kind->name == "PCyp.FX.Eclair") shockBolt[0] = int(i);
            if (heroBolts.all()[i].kind->name == "SCyp.FX.Eclair") shockBolt[1] = int(i);
        }
    }
    float unhurt = 0;  // seconds he cannot be hurt again
    LockOn lock;
    bool flicked = false;
    bool knocked = false;  // until he is on the ground again he cannot steer
    int hits = 0;
    bool hitBehind = false;
    HeroAnimator::Input::Hit hitKind = HeroAnimator::Input::Hit::Blow;
    const auto stricken = [&](Vec3 from, int by = 0) {
        using Hit = HeroAnimator::Input::Hit;
        ++hits;
        if (level) level->logic.leaveBall();
        sling.dropPlane();  // Orig: EvilTwin.exe 0x004A79C0
        hitKind = by == 5 || by == 6 ? Hit::Shock : by == 13 ? Hit::Head : by == 14 ? Hit::Body : Hit::Blow;
        hitBehind = dot(from - player.position, directionFrom(player.facing, 0)) < 0;
        if (by == 6 || by == 12) hitBehind = true;
        if (by == 5 || by == 11) hitBehind = false;
        if (hitKind == Hit::Head || hitKind == Hit::Body) return;  // he stays where he is
        // Orig: Cyprien.Sco, "PCyp.Ani.HitGen.Frt.Min -> Mov.VI" and the like
        if (player.held()) player.letGo();
        player.push(directionFrom(player.facing, 0) * (hitBehind ? 3.75f : -3.75f) + Vec3{0, 0, super ? 6.75f : hitKind == Hit::Shock ? 8.25f : 5.25f});
        knocked = true;
    };
    if (!demo) {
        std::vector<std::string> trouble;
        slots.load(dataDir, cheats, trouble);
        for (const std::string& w : trouble) logLine(w);
    }
    Menu menu;
    std::map<std::string, std::string> texts;
    if (const auto t = vfs.read("item_" + cfg.settings.language + ".txt"))
        texts = parseTexts({reinterpret_cast<const char*>(t->data()), t->size()});
    // The first note names a camera button of the console that is not there on this computer.
    if (cfg.settings.language == "Us" && texts.contains("00"))
        texts["00"] = "OK - How about taking down a few/notes, huh? Press N, or click/the right stick, to read/my notebook.";
    menu.setTexts(texts);
    menu.setResolution(resolutionName(cfg.settings.video));
    // The menu with what is in the slots, named after the islands.
    std::vector<AlbumEntry> album;
    bool saving = false;  // the album is open at the camera of Wilbur
    const auto readSlots = [&] {
        album.clear();
        std::vector<std::string> names;
        for (int i = 0; i < SaveSlots::kCount; ++i) {
            names.emplace_back();
            if (!slots[i].valid) continue;
            const original::Scenario::Level* at = scenario.find(slots[i].level);
            const std::string island = at ? "Mission #" + std::to_string(at->mission + 1) : "";
            names.back() = menu.text(island, "...") + (at && at->mission < 8 ? " " + std::to_string(at->index + 1) : "");
        }
        for (int i = 0; i < SaveSlots::kCount; ++i) {
            const SaveGame& g = slots[i];
            const original::Scenario::Level* at = g.valid ? scenario.find(g.level) : nullptr;
            album.push_back({g.valid, at && at->mission < 8 ? at->mission : 0, g.inventory.lives(), g.inventory.count(Item::Bear),
                             g.time > 0 ? dateText(g.time, cfg.settings.language == "Us") : names[std::size_t(i)]});
        }
        menu.setSlots(names, slots.latest());
    };
    const auto showMenu = [&](float w, float h, float time, bool alone) {  // alone: no game behind it
        Gui& g = menu.album() && hud ? *hud : *menuGui;
        g.begin(w, h, 1, 4.0f / 3.0f);
        if (menu.album() && hud) drawAlbum(g, menu, album, time, alone);
        else drawMenu(g, menu, cheats, cfg.settings, alone);
    };
    const auto openMenu = [&](bool playing) {
        readSlots();
        menu.setCurrent(slot);
        menu.open(playing);
    };
    // Saving works anywhere: the place is the last floor on which he stood firmly.
    struct Firm { Vec3 at; float yaw = 0, still = 0; bool now = false; } firm;
    bool saveDue = false, saveLater = false;  // for a new level or checkpoint; for a stretch of the way or the story
    float sinceSave = 0;
    std::string savedProgress;
    float progressLook = 0;
    const auto saveGame = [&](int to = -1) {  // -1: where he plays
        if (demo || !level || death.active()) return;
        if (slot < 0)
            for (int i = SaveSlots::kSlots - 1; i >= 0; --i)
                if (!slots[i].valid) slot = i;
        if (to < 0) to = slot;
        if (to == slot) saveDue = saveLater = false, sinceSave = 0;
        level->logic.store(scenario, progress);
        savedProgress = progress.text();
        const bool ok = to >= 0 && slots.store(to, {true, levelPath, firm.at, firm.yaw, inventory, savedProgress, true, spawn, spawnYaw, 0, std::int64_t(std::time(nullptr))}, cheats);
        if (!ok) logLine("the game could not be saved");
        notice = ok ? menu.text("Saving", "Saving") : to < 0 ? "3 / 3" : "Error";
        noticeTime = 1.8f;
    };
    // A page that is read while the game stands still.
    std::vector<std::string> page;
    bool pageIsSign = false, pageIsNote = false;  // or a text on the sheet of the game
    std::size_t pageAt = 0;
    const auto openPage = [&](const std::string& key) {
        const auto t = texts.find(key);
        pageIsSign = t != texts.end() && (t->second.starts_with("OK") || t->second.starts_with("YN"));
        page = t == texts.end() ? std::vector<std::string>{} : pageLines(t->second);
        pageAt = 0;
        if (!hud) page.clear();
        // Notes go by the island and their number: two figures.
        pageIsNote = hud && !page.empty() && key.size() == 2 && key.find_first_not_of("0123456789") == std::string::npos;
        if (pageIsNote) page = noteRows(*hud, page);
        if (!page.empty()) logLine("page " + key + " shown");
        return !page.empty();
    };
    // His notes on what to do: the one after the last that was made on this island.
    // Orig: EvilTwin.exe 0x00443860. Kept with the progress, as object 0.
    const auto noteKey = [&]() -> std::string {
        const original::Scenario::Level* here = scenario.find(levelPath);
        if (!here) return {};
        const unsigned notes = progress.get(0, here->mission).value_or(0);
        int n = 0;
        for (int i = 0; i < 10; ++i)
            if (notes >> i & 1) n = std::min(i + 1, 9);
        return std::to_string(here->mission) + std::to_string(n);
    };
    // The notebook: the newest note, and after it the older ones of this island.
    const auto openNotes = [&] {
        const std::string key = noteKey();
        if (key.empty() || !openPage(key) || key.back() == '0') return;
        std::vector<std::string> all = page;
        for (int n = key.back() - '1'; n >= 0; --n) {
            const std::string older = key.substr(0, key.size() - 1) + std::to_string(n);
            const auto t = texts.find(older);
            if (t == texts.end()) continue;
            const std::vector<std::string> lines = pageLines(t->second);
            if (std::all_of(lines.begin(), lines.end(), [](const std::string& l) { return l.find_first_not_of(" \t") == std::string::npos; })) continue;
            all.resize((all.size() + kPageRows - 1) / kPageRows * kPageRows);
            const std::vector<std::string> rows = noteRows(*hud, lines);
            all.insert(all.end(), rows.begin(), rows.end());
        }
        page = all;
    };
    std::string cameFrom;    // the level before this one
    // The two films with the logos, before the menu; any button skips one.
    const auto playLogos = [&] {
        const Vertex corners[4] = {{{-1, 1, 0}, {0, 0, 1}, 0, 0}, {{1, 1, 0}, {0, 0, 1}, 1, 0},
                                   {{1, -1, 0}, {0, 0, 1}, 1, 1}, {{-1, -1, 0}, {0, 0, 1}, 0, 1}};
        const int quad = renderer.createMesh({corners, corners + 4}, {0, 1, 2, 0, 2, 3});
        const auto mark = renderer.mark();
        for (const char* file : {"ubisoft.4xm", "inutero.4xm"}) {
            original::FourXm film;
            const auto path = dir / file;
            if (!film.open(path)) {
                logLine(std::string("logo film not read: ") + file);
                continue;
            }
            logLine(std::string(file) + ": " + std::to_string(film.width) + "x" + std::to_string(film.height) + ", " +
                    std::to_string(int(film.fps + 0.5)) + " per second");
            int voiceOfFilm = 0;
            if (film.channels && !film.audio.empty()) {
                auto samples = std::make_shared<const std::vector<std::int16_t>>(std::move(film.audio));
                const Mixer::Pcm pcm{film.rate, film.channels, samples->data(), samples->size() / std::size_t(film.channels)};
                voiceOfFilm = audio.mixer().play({samples, pcm, nullptr}, false, 0, {});
            }
            std::vector<std::uint32_t> pixels;
            const Uint64 start = SDL_GetPerformanceCounter();
            const double freqOf = double(SDL_GetPerformanceFrequency());
            int shown = -1;
            bool more = true, skip = false;
            double played = 0;
            for (int frame = 0; more && !skip; ++frame) {
                const InputFrame in = platform.poll(cfg.settings.camera, true);
                if (in.quit) return false;
                skip = in.jumpPressed || in.menuAccept || in.menuBack || in.menuPressed;
                const double t = demo ? (frame + 0.5) / film.fps : double(SDL_GetPerformanceCounter() - start) / freqOf;
                while (more && shown < int(t * film.fps)) {
                    more = film.next(pixels);
                    if (more) ++shown;
                }
                if (pixels.empty()) continue;
                audio.advance(t - played);
                played = t;
                int w = 0, h = 0;
                platform.drawableSize(w, h);
                FrameView view;
                view.clear = {0, 0, 0};
                view.view = view.projection = Mat4::identity();
                renderer.release(mark);
                const int picture = renderer.createTexture(film.width, film.height, pixels);
                if (renderer.begin(w, h, view)) {
                    renderer.overlay(Mat4::identity());
                    const float sx = std::min(1.0f, float(film.width) / float(film.height) * float(h) / float(std::max(w, 1)));
                    const float sy = std::min(1.0f, float(film.height) / float(film.width) * float(w) / float(std::max(h, 1)));
                    MaterialState s;
                    s.texture = picture;
                    s.mode = MaterialState::Mode::Opaque;
                    s.addressU = s.addressV = 3;
                    Mat4 world = Mat4::identity();
                    world.m[0][0] = sx;
                    world.m[1][1] = sy;
                    renderer.draw(quad, 0, 6, s, world);
                    renderer.end(cfg.settings.video.vsync);
                }
                if (demo && frame + 1 >= opt.demoFrames) return false;
                if (!demo && !cfg.settings.video.vsync) SDL_Delay(5);
            }
            if (voiceOfFilm) audio.mixer().stop(voiceOfFilm);
        }
        renderer.release(mark);
        return true;
    };
    bool logosOnly = false;
    if (opt.logos || (menuGui && !demo && opt.level.empty())) logosOnly = !playLogos() && demo;
    bool started = false;  // is there a game to go back to?
    if (menuGui && (demo ? !opt.menu.empty() && opt.menu != "inventory" && opt.menu != "map" : opt.level.empty())) openMenu(false);
    else started = true;
    if (opt.menu == "pause" || opt.menu == "slots" || opt.menu == "album") {  // for screenshots
        menu.setSlots({"Demi Island 3", "", "Loren Darith 2", "Vincent's Island 1"}, 0);
        album = {{true, 0, 5, 42, dateText(1009288800, true)}, {}, {true, 7, 12, 180, dateText(1012000000, true)}, {true, 1, 3, 7, dateText(1010000000, true)}};
        menu.open(opt.menu == "pause");
        if (opt.menu == "slots") menu.update({0, true}, cheats);
        if (opt.menu == "album") menu.openAlbum(1);
    }
    if (opt.menu == "options") menu.showOptions();
    if (opt.menu == "pause") started = true;
    if (opt.menu == "cheats") { menu.showCheats(); cheats.lives = cheats.ammo = true; }
    if (opt.give == "all") {
        for (int t = 1; t < Item::Count; ++t) inventory.add(t, t == Item::Life ? 3 : 7);
        inventory.add(Item::Bear, 33);
        inventory.add(Item::SuperEnergy, 200);
        inventory.weapon = Item::Dave;
    }
    if (opt.give == "hurt") inventory.health = 4;
    for (const auto& [name, weapon] : {std::pair{"vince", 1}, {"joey", 2}, {"steph", 3}, {"dave", 4}})  // demo: that shot
        if (opt.give == name) inventory.add(weapon, 20), inventory.weapon = weapon;
    if (opt.give == "all") inventory.held = 4, pick.place = 4;  // demo: something in the hand
    // As in the original: a column of light, rays and a glow over the ground. The
    // amounts are smaller, because the original spreads them over about a second.
    const auto transformEffect = [&] {
        const Vec3 at = player.position + Vec3{0, 0, 0.4f};
        effects.burst("PCyp.FX.Trans1", at, 8);
        effects.burst("PCyp.FX.Trans5", at, 14);
        effects.burst("PCyp.FX.Trans4", at, 1);
        heroSparks.quiet();
    };
    const auto dieNow = [&](HeroDeath::Way way) {
        if (death.active()) return;
        if (super && !superOnly) {
            super = false;
            transformEffect();
        }
        if (voice) voice->quiet();
        player.letGo();
        stunned = 0;
        fallSpeed = std::min(player.velocity.z, 0.0f);
        sunk = 0;
        inventory.die(cheats);
        const std::optional<HeroAnimator>& a = super ? superAnimator : heroAnimator;
        death.start(way, a ? a->deathTime(way) : 0);
    };
    // Back to where he entered or last saved. Orig: EvilTwin.exe 0x004AE880
    const auto comeBack = [&] {
        death.stop();
        stunned = 0;
        heroSparks.clear();
        trapLooks.clear();
        mayShoot = mayAim = true;
        if (superOnly) inventory.superEnergy = Inventory::kMaxSuperEnergy;
        inventory.revive();
        unhurt = Iris::kOpening;  // own choice: not while he cannot see
        if (level) level->restart();
        player.teleport(spawn);
        camera.yaw = player.facing = spawnYaw;
        arrived = 0;
    };
    FixedStep clock(cfg.settings.physics.simulationHz);

    int shotsHeard = 0;
    constexpr float kZoom = 0.35f;  // seconds; about what the camera takes
    float zoomed = 0;
    bool flapHeard = false, stompHeard = false;  // something new to hear
    bool fireWas = false;  // at the step before
    bool jumpLatch = false, dropLatch = false, useLatch = false, attackLatch = false, grabBefore = false, chargeBefore = false, fireBefore = false;  // survive frames without a sim step
    std::vector<Slingshot::Impact> struck;  // where shots ended in the last step
    int rayAt = -1;        // the character the death ray is on, for the rules of the next step
    bool rayBeat = false;
    std::optional<Logic::Transport> leaving;
    std::optional<Logic::FilmedHero> filmedHero;
    float cinemaIdle = 0;  // seconds in a scene of the story in which nothing is shown
    Pedals pedals;
    float skipAsked = 0;     // how long the question to skip a film still stands
    std::string noteDue;  // a page to open as soon as nobody speaks
    const auto clearShots = [&] {
        sling = Slingshot{};
        lock.release();
        effects.clear();
        struck.clear();
    };
    // To another level, with everything he carries. The story is told in scenes of their own, which
    // lie on the way like levels (mission 9) and say themselves where it goes on.
    const auto travel = [&](Logic::Transport to, bool newGame = false) {
        if (!newGame) level->logic.store(scenario, progress);
        const original::Scenario::Level* here = newGame ? nullptr : scenario.find(levelPath);
        int mission = here ? here->mission : -1;
        for (int tries = 0; tries < 20; ++tries, to = afterFilm(to.level)) {
            if (to.mission != mission) progress.newMission(scenario);  // Orig: EvilTwin.exe 0x0040B080, called by its number / 100
            mission = to.mission;
            if (to.mission == 8 && to.level != kGameOver) {
                logLine("the end of the story: back to the menu");
                started = false;
                openMenu(false);
                return;
            }
            const original::Scenario::Level* next = scenario.find(to.mission, to.level);
            if (next && vfs.exists(next->path) && loadLevel(next->path)) {
                if (newGame) cameFrom.clear();
                else if (!isStory(levelPath)) cameFrom = levelPath;
                levelPath = next->path;
                clearShots();
                filmedHero.reset();
                cinemaIdle = 0;
                enter(std::size_t(std::max(to.entry, 0)) < next->entries.size() ? std::size_t(std::max(to.entry, 0)) : 0);
                logLine("arrived in " + levelPath);
                return;
            }
            logLine("level " + std::to_string(to.mission) + "/" + std::to_string(to.level) + (next ? " (" + next->path + ")" : "") + " is not available");
            if (to.mission != 9) break;
        }
        if (to.mission == 8) {
            started = false;
            openMenu(false);
        }
        if (level) level->restart();
        else mustLoad(levelPath);
        clearShots();
        enter(0);
        if (isStory(levelPath)) {  // nothing to go on with
            started = false;
            openMenu(false);
        }
    };
    const double freq = double(SDL_GetPerformanceFrequency());
    Uint64 last = SDL_GetPerformanceCounter();
    float uiTime = 0;
    HudState hudState;
    // The title of the original has its own music, until a key is pressed.
    enum class MenuMusic { None, Title, Menu } menuMusic = MenuMusic::None;
    bool titleSeen = false;
    int menuCursor = 0;
    auto menuScreen = Menu::Screen::Closed;
    const auto playMenu = [&](MenuMusic m) {
        if (m == menuMusic || !menuSounds) return;
        menuSounds->stop(kTitleMusic);
        menuSounds->stop(kMenuMusic);
        menuMusic = m;
        if (m != MenuMusic::None) menuSounds->play(m == MenuMusic::Title ? kTitleMusic : kMenuMusic);
    };
    const auto listener = [&] { return SoundSet::Listener{camera.eye, rightFrom(camera.yaw)}; };
    const auto levelPlace = [&](std::uint32_t emitter) -> std::optional<Vec3> {
        const int node = level ? level->scene.findAttached(emitter) : -1;
        if (node < 0) return std::nullopt;
        return level->place(node);
    };
    const auto heroPlaceAt = [&](Vec3 feet) {  // of his model
        return Mat4::scaleTranslate({kMetresPerUnit, kMetresPerUnit, kMetresPerUnit}, {}) * Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, feet);
    };
    const auto heroPlace = [&](std::uint32_t) -> std::optional<Vec3> { return player.position + Vec3{0, 0, 0.6f}; };
    const auto tellSounds = [&] {  // what the rules of the level want to hear
        using Request = Logic::SoundRequest;
        for (const Request& r : std::exchange(level->logic.soundRequests, {})) {
            if (!levelSounds) continue;
            if (r.kind == Request::Play) levelSounds->play(r.id);
            else if (r.kind == Request::Stop) levelSounds->stop(r.id);
            else if (r.kind == Request::Fade) levelSounds->fade(r.id, r.value);
            else levelSounds->groupVolume(r.id, r.value);
        }
    };
    double titleTime = 0;
    int titleFrames = 0;

    enum class Sheet { None, Inventory, Map } sheet = Sheet::None;
    int stickWasX = 0, stickWasY = 0;
    for (int frame = 0; !logosOnly && (!demo || frame < opt.demoFrames); ++frame) {
        if (frame == 35 && !opt.page.empty()) openPage(opt.page);
        const Uint64 now = SDL_GetPerformanceCounter();
        double dt = double(now - last) / freq;
        last = now;
        if (demo) dt = 1.0 / 60.0;
        const double passed = dt;  // also while the game stands still

        InputFrame in = platform.poll(cfg.settings.camera, menu.isOpen());
        if (in.quit) break;
        if (demo) in = poseInput(opt.pose, frame);
        if (demo && opt.pose == "hurt" && frame == 20) stricken(player.position + directionFrom(player.facing, 0));
        if (in.reload) {
            cfg = loadConfig(dataDir);
            readOptions(dataDir, cfg.settings);
            renderer.applySettings(cfg.settings.video);
            audio.applySettings(cfg.settings);
            logLine("settings reloaded");
        }
        if (leaving) {
            travel(*std::exchange(leaving, std::nullopt));
            last = SDL_GetPerformanceCounter();
        }
        if (in.changeLevel && !levels.empty()) {
            const auto now = std::find(levels.begin(), levels.end(), levelPath);
            int i = now == levels.end() ? (in.changeLevel > 0 ? -1 : 0) : int(now - levels.begin());
            const int n = int(levels.size());
            for (int tries = 0; tries < n; ++tries) {  // skips levels that cannot be read
                i = (i + in.changeLevel + n) % n;
                levelPath = levels[std::size_t(i)];
                if (loadLevel(levelPath)) break;
            }
            if (!level) mustLoad(startLevel);
            clearShots();
            enter(0);
            last = SDL_GetPerformanceCounter();
        } else if (in.nextSpawn) {
            if (level) level->restart();
            enter(spawnIndex + 1);
        }
        if (menu.isOpen()) {
            MenuInput mi;
            mi.move = in.menuMove;
            mi.accept = in.menuAccept;
            mi.back = in.menuBack;
            if (in.pointerMoved && menuGui) {
                mi.hover = menu.album() && hud ? albumRowAt(*hud, menu, in.pointerX, in.pointerY) : menuRowAt(*menuGui, menu, in.pointerX, in.pointerY);
                if (mi.hover < 0 && in.menuAccept) mi.accept = false;  // a click beside the rows
            }
            const Menu::Action action = menu.update(mi, cheats);
            const auto begin = [&](const std::string& path) {
                levelPath = path;
                mustLoad(path);
                clearShots();
                super = false;
                enter(0);
                started = true;
                menu.close();
                last = SDL_GetPerformanceCounter();
            };
            switch (action) {
                case Menu::Action::Quit: return 0;
                case Menu::Action::CheatsChanged:
                    if (!demo && !slots.storeCheats(cheats)) logLine("the cheats could not be saved");
                    break;
                case Menu::Action::OptionChanged: {
                    VideoSettings& v = cfg.settings.video;
                    switch (menu.option()) {
                        case Menu::Msaa: v.msaa = v.msaa > 1 ? 1 : 4; break;
                        case Menu::Smaa: v.smaa = !v.smaa; break;
                        case Menu::Compass: cfg.settings.compass = !cfg.settings.compass; break;
                        case Menu::Autosave: cfg.settings.autosave = !cfg.settings.autosave; break;
                        case Menu::Fullscreen: v.fullscreen = !v.fullscreen; platform.setVideo(v); break;
                        case Menu::Resolution: {  // the next size; after the largest that of the desktop again
                            const auto sizes = platform.resolutions();
                            auto next = std::upper_bound(sizes.begin(), sizes.end(), std::pair{v.width, v.height});
                            std::tie(v.width, v.height) = next == sizes.end() ? std::pair{0, 0} : *next;
                            platform.setVideo(v);
                            menu.setResolution(resolutionName(v));
                            break;
                        }
                    }
                    renderer.applySettings(v);
                    if (!demo && !storeOptions(dataDir, cfg.settings)) logLine("the options could not be saved");
                    break;
                }
                case Menu::Action::Save:
                    menu.close();
                    saveGame();
                    break;
                case Menu::Action::Keep:
                    menu.close();
                    // Orig: EvilTwin.exe 0x00477350: one save bonus is used before the game is written, not for the free place.
                    if (menu.slot() != SaveSlots::kFree) {
                        slot = menu.slot();
                        inventory.set(Item::Save, std::max(0, inventory.count(Item::Save) - 1));
                    }
                    saveGame(menu.slot());
                    break;
                case Menu::Action::NewGame:
                    slot = menu.slot();
                    savedProgress.clear();
                    inventory = Inventory{};
                    progress = {};
                    // The map of the original has its first island begin with the intro ("Ile.Demis": 9, 0).
                    if (const auto* intro = scenario.find(9, 0); intro && vfs.exists(intro->path) && cfg.settings.level.empty()) {
                        super = false;
                        started = true;
                        menu.close();
                        travel({9, 0, -1}, true);
                        last = SDL_GetPerformanceCounter();
                    } else begin(vfs.exists(startLevel) && cfg.settings.level.empty() ? startLevel : levelPath);
                    break;
                case Menu::Action::Load: {
                    slot = menu.slot();
                    const SaveGame game = slots[slot];
                    if (!vfs.exists(game.level)) { logLine("the level of this game is not there: " + game.level); break; }
                    inventory = game.inventory;
                    progress = Persistent::parse(game.progress);
                    savedProgress = game.progress;
                    begin(game.level);
                    if (level && !isStory(levelPath)) {
                        player.teleport(game.position);
                        camera.yaw = player.facing = game.yaw;
                        spawn = game.hasBack ? game.back : game.position;
                        spawnYaw = game.hasBack ? game.backYaw : game.yaw;
                        firm = {game.position, game.yaw};
                    }
                    saveDue = saveLater = entered = false;  // this is the saved game itself
                    sinceSave = 0;
                    glowing.clear();
                    break;
                }
                case Menu::Action::Erase:
                    if (!demo && !slots.erase(menu.slot(), cheats)) logLine("the saved game could not be deleted");
                    readSlots();
                    break;
                case Menu::Action::Continue: menu.close(); break;
                case Menu::Action::None: break;
            }
            if (saving && !menu.isOpen()) {
                saving = false;
                if (level) level->logic.saved();
            }
            in = {};
            if (mi.move || mi.accept || mi.back || menu.cursor() != menuCursor) titleSeen = true;
            if (mi.accept || mi.back)
                for (const char* s : mi.accept ? kMenuAccept : kMenuBack) menuSounds->play(s);
            else if (menu.isOpen() && menu.screen() == menuScreen && menu.cursor() != menuCursor) menuSounds->play(kMenuMove);
            if (menu.isOpen()) dt = 0;  // the game stands still
        } else if (in.menuPressed && menuGui) {
            openMenu(true);
            in = {};
        }
        menuCursor = menu.cursor();
        menuScreen = menu.screen();
        const bool cinema = level && isStory(levelPath);  // a scene of the story: he only plays his part
        if (cinema) {
            cinemaIdle = level->logic.filming() ? 0 : cinemaIdle + float(std::min(dt, 0.1));
            if (const auto* here = scenario.find(levelPath); here && cinemaIdle > 8 && !leaving) {  // own choice: never stuck in the dark
                logLine("nothing is shown in " + levelPath);
                leaving = here->mission == 8 ? Logic::Transport{8, 0, -1} : afterFilm(here->index);
            }
        }
        // The inventory (I, or View on the controller) and the map (M); the game waits.
        if (!menu.isOpen() && page.empty() && level && !cinema && level->logic.heroActive()) {
            if (in.inventoryPressed) sheet = sheet == Sheet::None ? Sheet::Inventory : Sheet::None;
            if (in.mapPressed) sheet = sheet == Sheet::Map ? Sheet::None : Sheet::Map;
        }
        if (demo && frame == 30 && opt.menu == "inventory") sheet = Sheet::Inventory;
        if (demo && frame == 30 && opt.menu == "map") sheet = Sheet::Map;
        if (menu.isOpen()) sheet = Sheet::None;
        if (sheet != Sheet::None) {
            // The stick moves the cursor as the arrows and the D-pad do, one place a push.
            const int stickX = std::fabs(in.moveX) > 0.6f ? (in.moveX > 0 ? 1 : -1) : 0;
            const int stickY = std::fabs(in.moveY) > 0.6f ? (in.moveY > 0 ? -1 : 1) : 0;
            const int across = in.weapon ? in.weapon : stickX != stickWasX ? stickX : 0;
            const int down = in.menuMove ? in.menuMove : stickY != stickWasY ? stickY : 0;
            stickWasX = stickX, stickWasY = stickY;
            if (sheet == Sheet::Map) {
                if (across) sheet = Sheet::Inventory;  // left and right
            } else if ((across || down) && !pick.move(across, down, int(carried(inventory).size()))) {
                sheet = Sheet::Map;
            }
            if (in.dropPressed || in.menuBack || in.menuPressed) sheet = Sheet::None;
            // The camera button of the original, or the button that accepts while the inventory is open.
            if (in.notebookPressed) sheet = Sheet::None, openNotes();
            else if (sheet == Sheet::Inventory && in.menuAccept) pick.take(inventory), sheet = Sheet::None;
            const bool quit = in.quit;
            in = {};
            in.quit = quit;
            dt = 0;
        }
        const bool fireNow = in.fireHeld;
        if (!menu.isOpen()) {
            if (page.empty() && in.notebookPressed && level && level->logic.heroActive() && !cinema) openNotes();
            else if (page.empty() && !noteDue.empty() && level && !cinema && level->logic.heroActive() && !level->logic.filming()) openPage(std::exchange(noteDue, {}));
            else if (!page.empty() && (in.jumpPressed || in.dropPressed || in.notebookPressed || in.menuAccept || (in.grabHeld && !grabBefore) ||
                                       (in.chargeHeld && !chargeBefore) || (in.fireHeld && !fireBefore))) {
                pageAt += kPageRows;
                if (pageAt >= page.size()) {
                    page.clear();
                    logLine("page closed");
                    if (level) level->logic.closeSign();
                }
                grabBefore = in.grabHeld;
                chargeBefore = in.chargeHeld;
                in = {};
            }
            if (!page.empty()) {
                grabBefore = in.grabHeld;
                chargeBefore = in.chargeHeld;
                in = {};
                dt = 0;
            }
        }
        fireBefore = fireNow;
        const bool paused = menu.isOpen() || sheet != Sheet::None;
        if (paused && !started) levelSounds.reset();
        playMenu(!paused || started ? MenuMusic::None : titleSeen ? MenuMusic::Menu : MenuMusic::Title);
        if (levelSounds) levelSounds->pause(paused);
        if (heroSounds) heroSounds->pause(paused);
        for (const auto& [speech, voice] : filmVoices) audio.mixer().pause(voice, paused);
        const float sideways = in.moveX;
        if (death.active()) {  // he can only look around
            InputFrame rest;
            rest.mouseX = in.mouseX;
            rest.mouseY = in.mouseY;
            rest.lookX = in.lookX;
            rest.lookY = in.lookY;
            in = rest;
            jumpLatch = dropLatch = useLatch = attackLatch = false;
            lock.release();
        } else if (cinema || (level && !level->logic.heroActive())) {  // a rule has taken over
            if (level->logic.filming()) {
                if (in.dropPressed || in.jumpPressed || in.menuAccept) {  // the first press only asks
                    if (skipAsked <= 0) skipAsked = kSkipAsks;
                    else if (skipAsked < kSkipAsks - 0.25f) { skipAsked = 0; level->logic.skipFilms(); }
                }
            } else if (level->logic.contest()) {
                useLatch |= in.dropPressed;
            }
            InputFrame rest;
            if (!level->logic.filming()) {  // during a film the view behind it stays as it is
                rest.mouseX = in.mouseX;
                rest.mouseY = in.mouseY;
                rest.lookX = in.lookX;
                rest.lookY = in.lookY;
            }
            rest.jumpHeld = in.jumpHeld;  // still tells whether the button was let go
            rest.grabHeld = in.grabHeld;
            in = rest;
        }
        if (in.weapon && !super) inventory.nextWeapon(in.weapon, cheats);
        const auto transform = [&] {
            if (!superAnimator || superOnly || !(super || cheats.energy || inventory.superEnergy > 0) || player.held() || stunned > 0) return false;
            super = !super;
            moves.stop();
            transformEffect();
            if (voice) voice->transform(super);
            return true;
        };
        if (in.transformPressed) transform();
        const CollisionWorld& world = level->collision;  // changes when lifts move
        const CollisionWorld& cameraWorld = level->cameraCollision;
        const float killZ = level->killZ;
        const Settings& s = cfg.settings;

        uiTime += float(std::min(dt, 0.1));
        noticeTime = std::max(0.0f, noticeTime - float(std::min(dt, 0.1)));
        skipAsked = level->logic.filming() ? std::max(0.0f, skipAsked - float(std::min(dt, 0.1))) : 0;
        if (demo && opt.page == "skip" && level->logic.filming()) skipAsked = kSkipAsks;
        hitMark = std::max(0.0f, hitMark - float(std::min(dt, 0.1)));
        for (auto& [who, left] : glowing) left -= float(std::min(dt, 0.1));
        std::erase_if(glowing, [](const auto& g) { return g.second <= 0; });
        if (std::exchange(entered, false)) {
            firm = {spawn, spawnYaw};
            glowing.clear();
            saveDue = !cinema;
            sinceSave = 30;  // a new level is kept at once
        }
        if (in.savePressed && !cinema) saveGame();
        if (level && !cinema && dt > 0 && !death.active()) {
            // Does he stand firmly, on something that stays where it is, with floor all around him?
            const bool own = level->logic.heroActive() && !level->logic.filming() && !level->logic.contest() && !player.held();
            firm.now = own && player.state == Player::State::Ground && player.platform() < 0;
            for (int i = 0; firm.now && i < 4; ++i)
                firm.now = world.castMesh(player.position + directionFrom(float(i) * kPi / 2, 0) * 0.7f + Vec3{0, 0, 0.5f}, {0, 0, -1}, 1.1f, 0).hit;
            sinceSave += float(dt);
            firm.still = firm.now ? firm.still + float(dt) : 0;
            if (firm.now) firm.at = player.position, firm.yaw = player.facing;
            // A place of his own to come back at after a stretch of the way. Not in the original.
            const bool calm = firm.still > 0.3f && unhurt <= 0 && inventory.health > 0 &&
                              std::none_of(level->logic.bosses.begin(), level->logic.bosses.end(), [](const auto& b) { return b->active(); }) &&
                              std::none_of(level->logic.characters.begin(), level->logic.characters.end(), [&](const Character& c) {
                                  return c.alive() && length(c.position() * kMetresPerUnit - player.position) < (c.awake() ? 15.0f : 6.0f);
                              });
            if (cfg.settings.autosave && calm) {
                const Vec3 gone = player.position - spawn;
                if (length(gone) > 60 || std::fabs(gone.z) > 15) {
                    spawn = player.position + Vec3{0, 0, 0.02f};
                    spawnYaw = player.facing;
                    saveLater = true;
                }
                if ((progressLook += float(dt)) > 1) {  // something of the story changed: a puzzle, a task
                    progressLook = 0;
                    level->logic.store(scenario, progress);
                    saveLater |= progress.text() != savedProgress;
                }
                if (slot >= 0 && ((saveDue && sinceSave > 30) || (saveLater && sinceSave > float(cfg.settings.autosaveSeconds)))) saveGame();
            }
        }
        hudState.update(inventory, super, float(std::min(dt, 0.1)));
        const float viewDt = float(std::min(dt, 0.1));
        // What he can hold on to: enemies, and where a boss can be hurt.
        std::vector<LockTarget> lockable;
        if (level) {
            for (const Enemy& e : level->enemies)
                if (e.alive()) lockable.push_back({e.id, e.feet + Vec3{0, 0, e.def.hitboxHeight * 0.6f}});
            for (const int node : level->logic.targets()) lockable.push_back({-1 - node, level->extent(node).middle});
        }
        if (!mayAim && !super) in.aimHeld = false;
        // While Steph's plane flies he stands still and the stick steers it.
        const Projectile* const flying = sling.plane();
        const float planeRight = flying ? std::clamp(in.moveX + in.lookX + in.mouseX * 0.05f, -1.0f, 1.0f) : 0;
        const float planeUp = flying ? std::clamp(in.moveY - in.lookY - in.mouseY * 0.05f, -1.0f, 1.0f) : 0;
        if (flying) {
            in.moveX = in.moveY = in.lookX = in.lookY = in.mouseY = 0;
            in.mouseX = 0;
            in.aimHeld = in.fireHeld = in.jumpHeld = false;
            jumpLatch = attackLatch = useLatch = false;
        }
        const bool mayLock = mayShoot && !cinema && (!level || (level->logic.heroActive() && level->logic.camera() < 0));
        if (!mayLock) lock.release();
        else if (in.lockPressed) lock.toggle(camera.eye, camera.forward, lockable, world, s.camera.lockRange);
        lock.step(camera.eye, lockable, world, s.camera.lockRange, viewDt);
        const bool flick = std::fabs(in.lookX) > 0.7f || std::fabs(in.mouseX) > 60;
        if (lock.active()) {
            if (flick && !flicked) lock.next((in.lookX != 0 ? in.lookX : in.mouseX) > 0 ? 1 : -1, camera.eye, lockable, world, s.camera.lockRange);
            camera.face(player.position + Vec3{0, 0, s.camera.height}, lock.at(), s.camera, in.aimHeld, viewDt);
        } else {
            camera.look({in.mouseX, in.mouseY, in.lookX, in.lookY}, s.camera, in.aimHeld, viewDt);
        }
        flicked = flick;
        const bool drawing = in.aimHeld || ((super || lock.active()) && in.fireHeld);  // the slingshot or a fireball
        jumpLatch |= in.jumpPressed;
        dropLatch |= in.dropPressed;
        useLatch |= in.dropPressed || (in.grabHeld && !grabBefore);
        // In the air the button to hold on with is for the edges.
        attackLatch |= in.dropPressed || (in.chargeHeld && !chargeBefore) || (super && in.grabHeld && !grabBefore);
        chargeBefore = in.chargeHeld;
        grabBefore = in.grabHeld;
        PhysicsSettings physics = s.physics;
        SlingshotSettings shooting = slingshotFor(s.slingshot, inventory, cheats);
        if (super) {
            physics.runSpeed = s.super.runSpeed;
            physics.minRunSpeed = s.super.minRunSpeed;
            physics.accel = s.super.accel;
            physics.accelSnap = s.super.accelSnap;
            physics.decel = s.super.decel;
            physics.decelSnap = s.super.decelSnap;
            physics.jumpSpeed = s.super.jumpSpeed;
            physics.gravity = s.super.gravity;
            physics.jumpCutTime1 = s.super.jumpCutTime1;
            physics.jumpCutTime2 = s.super.jumpCutTime2;
            physics.ledgeGrab = false;
            shooting.minSpeed = shooting.maxSpeed = s.super.fireballSpeed;
            shooting.gravity = 0;
            shooting.projectileRadius = s.super.fireballRadius;
            shooting.damage = s.super.fireballDamage * (hasMega(inventory, cheats) ? 3.0f : 1.0f);
        }
        const Vec3 ahead = directionFrom(camera.yaw, 0), right = rightFrom(camera.yaw);
        for (int n = clock.advance(dt); n > 0; --n) {
            PlayerInput pi;
            pi.move = (right * in.moveX + ahead * in.moveY) * (in.aimHeld ? 0.5f : 1.0f);
            pi.jumpPressed = std::exchange(jumpLatch, false);
            pi.dropPressed = std::exchange(dropLatch, false);
            pi.jumpHeld = in.jumpHeld;
            pi.strafes = drawing && !super;
            pi.ahead = ahead;
            bool attack = std::exchange(attackLatch, false);
            if (!mayShoot) in.fireHeld = false;
            if (level) {
                LogicInput li;
                li.super = super;
                li.dead = death.shown();
                li.grounded = player.state == Player::State::Ground;
                li.charging = charging;
                li.stomping = moves.stomping();
                li.wave = moves.wave() / kMetresPerUnit;
                li.waveAt = moves.waveAt() * (1 / kMetresPerUnit);
                li.points = moves.points();
                li.aiming = in.aimHeld;
                li.action = std::exchange(useLatch, false);
                li.inventory = &inventory;
                li.hanging = player.held();
                li.speed = std::hypot(player.velocity.x, player.velocity.y);
                li.flying = sling.plane() != nullptr;
                li.fireLetGo = fireWas && !in.fireHeld;
                fireWas = in.fireHeld;
                li.rayAt = rayAt;
                li.rayBeat = std::exchange(rayBeat, false);
                li.look = directionFrom(player.facing, 0);
                if (demo && frame == 40 && !death.active() && opt.give.starts_with("dead")) {  // --give dead, dead-water, dead-fall, dead-last
                    if (opt.give == "dead-last") inventory.set(Item::Life, 1);
                    dieNow(opt.give == "dead-water" ? HeroDeath::Way::Water : opt.give == "dead-fall" ? HeroDeath::Way::Fall : HeroDeath::Way::Ground);
                }
                if (demo && opt.film >= 0 && frame == 40 && opt.film < int(level->logic.data().films.size()))
                    if (const int o = level->logic.data().find(level->logic.data().films[std::size_t(opt.film)].uid); o >= 0 && !level->logic.property(o, 2)) level->logic.act(level->scene, o, 0);
                const Mat4 gameView = affineInverse(Mat4::lookTo(camera.eye * (1 / kMetresPerUnit), camera.forward));
                li.view = &gameView;
                li.pedal = pedals.step(level->logic.contest() ? sideways : 0, clock.dt());
                level->knockback = s.slingshot.knockback;
                level->step(li, player.position, player.platform(), std::exchange(struck, {}), clock.dt(), s.slingshot.damage);
                tellSounds();
                enemies = level->enemies;
                for (const Level::Wound& w : std::exchange(level->wounds, {})) {
                    glowing[w.character] = kGlow;
                    hitMark = 0.25f;
                    killMark = w.dead;
                    effects.burst("PCyp.PBLP.Imp", w.at, w.dead ? 7 : 3);
                    if (w.dead) effects.burst("PCyp.FX.Hop", w.at, 10);
                    if (voice) voice->struck(w.at, w.dead);
                    platform.rumble(w.dead ? 0.6f : 0.3f, w.dead ? 0.2f : 0.1f);
                }
                for (Enemy& e : enemies) e.def.hitboxScale = cfg.combat.fallback.hitboxScale;
                pi.force = level->logic.force() * (kMetresPerUnit * 1.5f);  // as PhysicsSettings
                pi.carried = level->logic.conveyor() * kMetresPerUnit;
                const Logic::Events happened = std::exchange(level->logic.events, {});
                if (happened.transport) {
                    leaving = happened.transport;
                    break;
                }
                filmedHero = level->logic.filmedHero();
                if (filmedHero && filmedHero->moved) player.placed(filmedHero->position * kMetresPerUnit, clock.dt());
                if (filmedHero && (filmedHero->moved || filmedHero->turned)) {
                    player.facing = std::atan2(-filmedHero->direction.x, filmedHero->direction.y);
                }
                if (happened.teleport) player.teleport(level->toFloor(*happened.teleport * kMetresPerUnit));
                if (happened.look && std::hypot(happened.look->x, happened.look->y) > 0.1f)
                    camera.yaw = player.facing = std::atan2(-happened.look->x, happened.look->y);
                if (happened.bounce > 0) player.launch(happened.bounce * (kMetresPerUnit * 1.5f));  // as PhysicsSettings
                if (happened.emptyHand) inventory.held = -1;
                if (happened.stopPlane) sling.dropPlane();
                for (const auto& [type, amount] : happened.items) {
                    if (amount > 0) inventory.add(type, amount);
                    else inventory.set(type, std::max(0, inventory.count(type) + amount));
                }
                if (const int c = level->logic.checkPoint(); c != checkPoint && c >= 0) {
                    checkPoint = c;
                    const SpawnPoint p = level->at(c);
                    spawn = p.position + Vec3{0, 0, 0.02f};
                    spawnYaw = p.yaw;
                    saveDue = true;
                }
                if (happened.superOnly) {
                    superOnly = *happened.superOnly;
                    // Own choice: whoever comes in empty would fall at the first blow.
                    if (superOnly && inventory.superEnergy <= 0) inventory.superEnergy = Inventory::kMaxSuperEnergy;
                }
                if (happened.notes)
                    if (const original::Scenario::Level* here = scenario.find(levelPath)) {
                        const std::string before = noteKey();
                        progress.set(0, here->mission, progress.get(0, here->mission).value_or(0) | happened.notes);
                        if (noteKey() != before && s.notebook) noteDue = noteKey();
                    }
                if (!level->logic.sign().empty() && !openPage(level->logic.sign())) level->logic.closeSign();
                if (cinema || (level->logic.filming() && !level->logic.heroActive())) unhurt = std::max(unhurt, 0.5f);
                if (happened.save) {
                    firm.at = player.position;
                    firm.yaw = player.facing;
                    if (hud && menuGui) {
                        readSlots();
                        menu.openAlbum(slot);
                        saving = true;
                    } else {
                        level->logic.saved();
                        inventory.set(Item::Save, std::max(0, inventory.count(Item::Save) - 1));
                        saveGame();
                    }
                }
                if (happened.mayAim) mayAim = *happened.mayAim;
                if (happened.mayShoot) mayShoot = *happened.mayShoot;
                for (const int e : happened.effects) heroSparks.act(e, super);
                if (happened.super && *happened.super != super && superAnimator) {
                    super = *happened.super;
                    transformEffect();
                    if (voice) voice->transform(super);
                }
                HeroDeath::Way dies = cinema || death.active() ? HeroDeath::Way::None : happened.die;
                if (happened.damage > 0 && unhurt <= 0 && dies == HeroDeath::Way::None && !death.active()) {
                    unhurt = kUnhurt;
                    if (inventory.damage(happened.damage, super, cheats, superOnly)) {
                        dies = HeroDeath::Way::Ground;
                    } else {
                        // By whoever is nearest; otherwise by something in front of him.
                        Vec3 from = player.position + directionFrom(player.facing, 0);
                        float nearest = 6;
                        for (const auto& b : level->logic.bosses)
                            if (b->active() && b->root() >= 0) from = level->place(b->root());
                        for (const Character& c : level->logic.characters) {
                            const Vec3 at = c.position() * kMetresPerUnit;
                            if (c.shown() && length(at - player.position) < nearest) {
                                nearest = length(at - player.position);
                                from = at;
                            }
                        }
                        stricken(from, happened.hitBy);
                        if (hitKind == HeroAnimator::Input::Hit::Shock) heroSparks.act(5, super);
                        if (voice) voice->hurt(super, hitKind);
                    }
                }
                if (dies != HeroDeath::Way::None) dieNow(dies);
            }
            // Orig: comportment 27, "FallHit", EvilTwin.exe 0x004A9B10: five of his energy, and he cannot move.
            if (player.takeHardLanding() && !super && !death.active() && !cinema && player.state == Player::State::Ground &&
                moves.move() == HeroMoves::Move::None && heroAnimator) {
                effects.burst("PCyp.FX.Hop", player.position, 61);
                platform.rumble(1, 0.3f);
                const bool hurts = unhurt <= 0;
                if (hurts) unhurt = kUnhurt;
                if (hurts && inventory.damage(kFallDamage, false, cheats, false)) dieNow(HeroDeath::Way::Ground);
                else stunned = heroAnimator->stunTime();
            }
            if (stunned > 0) {
                stunned = player.state == Player::State::Ground && !(filmedHero && filmedHero->moved) ? stunned - clock.dt() : 0;
                pi = {};
                attack = false;
                in.fireHeld = false;
                if (stunned > 0) player.halt();
            }
            if (death.active()) {
                pi = {};
                attack = false;
                if (death.step(clock.dt())) {
                    if (inventory.lives() > 0 || cheats.lives) {
                        comeBack();
                    } else {
                        inventory = Inventory{};
                        leaving = Logic::Transport{8, kGameOver, -1};
                    }
                    break;
                }
            }
            const bool ground = player.state == Player::State::Ground;
            charging = super && in.chargeHeld && ground && length(pi.move) > 0.1f && inventory.spendSuper(superOnly ? 0 : s.super.chargeCost * clock.dt(), cheats);
            // The death ray: only when he stands. Orig: Cyprien.Sco, "SCyp.Comp.Atk1"
            const bool aims = super && in.grabHeld && ground && length(pi.move) < 0.1f && !in.fireHeld && !charging && moves.move() == HeroMoves::Move::None;
            ray = aims ? ray + clock.dt() : 0;
            constexpr float kRayStart = 0.05f, kRayOut = kRayStart + 0.48f;  // own value; then "- Atk1.Imp -"
            rayOn = ray > kRayStart && inventory.spendSuper(superOnly || ray < kRayOut ? 0 : s.super.rayCost * clock.dt(), cheats);
            const bool rayBurns = rayOn && ray >= kRayOut;
            PhysicsSettings now = physics;
            if (charging) {
                now.runSpeed = s.super.chargeSpeed;
                now.minRunSpeed = s.super.minChargeSpeed;
            }
            if (player.state == Player::State::Ground) knocked = false;
            if (knocked) pi.move = {};
            if (level && level->logic.ball() >= 0) {  // the stick rolls the bubble; using or striking lets go
                level->logic.rollBall(pi.move);
                if (useLatch || attack) level->logic.leaveBall(), useLatch = false;
                pi = {};
                attack = false;
                in.fireHeld = in.aimHeld = false;
            }
            const bool acted = cinema || (level && filmedHero && filmedHero->moved);  // by a film
            if (death.way() == HeroDeath::Way::Water) {
                const float sink = std::min(0.2f * clock.dt(), 0.2f - sunk);  // 20 cm. Orig: EvilTwin.exe 0x004A7C20
                sunk += sink;
                player.placed(player.position - Vec3{0, 0, sink}, clock.dt());
            } else if (death.way() == HeroDeath::Way::Fall) {  // through whatever is below him
                fallSpeed = std::max(fallSpeed - physics.gravity * clock.dt(), -physics.maxFallSpeed);
                const Vec3 before = player.position;
                player.teleport(before + Vec3{0, 0, fallSpeed * clock.dt()});
                player.previous = before;
            } else if (!acted && (!level || !level->logic.contest())) {
                moves.before({super, attack, pi.jumpPressed, in.jumpHeld, superOnly || cheats.energy ? -1 : inventory.superEnergy}, player, pi, s.super, clock.dt());
                player.step(pi, now, world, clock.dt());
                moves.after(player);
            } else {
                moves.stop();
            }
            if (const float cost = moves.takeCost(); cost > 0 && !superOnly && !cheats.energy) inventory.superEnergy = std::max(0.0f, inventory.superEnergy - cost);
            if (moves.takeFlap()) {
                flapHeard = true;
            }
            if (moves.takeImpact()) {
                stompHeard = true;
                const Vec3 at = player.position + Vec3{0, 0, 0.1f};
                if (super) for (const char* e : {"SCyp.Atk3.1", "SCyp.Atk3.2", "SCyp.Atk3.3", "SCyp.Atk3.4"}) effects.burst(e, at, 12);
                else {
                    effects.burst("PCyp.FX.Hop", at, 10);
                    // The violet flash, as on a recording of the original: ten balls of light that fly apart.
                    effects.burst("PCyp.PBLP.Imp", at + Vec3{0, 0, 0.3f}, 10);
                }
            }
            // in a contest the wheel turns below him
            // While he has to stay SuperCyprien only blows cost energy. Orig: EvilTwin.exe 0x004ABC40
            if (!charging && !rayOn && !superOnly) inventory.drainSuper(s.super.drain * clock.dt(), cheats);
            if (super && !superOnly && !cheats.energy && inventory.superEnergy <= 0) {  // used up: Cyprien again
                super = false;
                transformEffect();
                if (voice) voice->transform(false);
            }
            unhurt = std::max(0.0f, unhurt - clock.dt());
            if (unhurt <= 0 && heroSparks.shocked()) heroSparks.act(31, super);
            if (const Projectile* p = sling.plane()) {
                sling.steer(planeRight, planeUp, clock.dt());
                player.facing = std::atan2(-p->velocity.x, p->velocity.y);
            }
            if (death.active()) sling.dropPlane();
            sling.wind = level ? level->logic.planeWind() * kMetresPerUnit : Vec3{};
            if (lock.active() && (drawing || rayOn)) player.facing = std::atan2(-(lock.at().x - player.position.x), lock.at().y - player.position.y);
            else if (in.aimHeld || rayOn) player.facing = camera.yaw;
            if (level && !death.active())
                if (const Level::Pickup* p = level->collect(player.position)) {
                    inventory.add(p->bonus.type, p->bonus.amount);
                    effects.burst("PCyp.FX.Bonus", p->position, 6);
                    if (voice) voice->collected(p->bonus.type);
                    if (p->bonus.type == Item::Save) {
                        spawn = player.position;
                        spawnYaw = player.facing;
                        firm.at = spawn;
                        firm.yaw = spawnYaw;
                        saveGame();
                    }
                }
            if (player.position.z < killZ && !acted) dieNow(HeroDeath::Way::Fall);
            const Vec3 muzzle = player.position + Vec3{0, 0, 0.85f} + right * 0.25f;
            const Vec3 target = lock.active() ? lock.ahead(muzzle, rayOn ? 1e3f : et::lerp(shooting.minSpeed, shooting.maxSpeed, sling.charge))
                                              : aimPoint(camera.eye, camera.forward, camera.distance, enemies, world);
            const int before = sling.fired;
            sling.kind = super ? ShotKind::Fireball : ShotKind(inventory.weapon);
            sling.thing = super ? -1 : inventory.held;
            sling.step(in.aimHeld || lock.active() || (super && in.fireHeld), in.fireHeld, muzzle, target, enemies, shooting, world, clock.dt());
            if (sling.fired != before) {
                if (!super) inventory.fired(cheats);
                if (sling.kind == ShotKind::Plain && sling.thing == Item::Ingot && !cheats.ammo)  // he shoots his ingots away. Orig: EvilTwin.exe 0x004AA230
                    inventory.set(Item::ObjectFirst + Item::Ingot, inventory.count(Item::ObjectFirst + Item::Ingot) - 1);
                else if (!cheats.energy && !superOnly) inventory.superEnergy = std::max(0.0f, inventory.superEnergy - s.super.fireballCost * sling.firedCharge);
            }
            struck = sling.impacts;
            if (level)
                for (const Slingshot::Impact& i : struck) {  // a boss, where he can be hurt now
                    if (i.mover < 0) continue;
                    const int hitNode = level->collision.movers[std::size_t(i.mover)].node;
                    for (const int node : level->logic.targets()) {
                        if (!level->scene.isBelow(hitNode, node)) continue;
                        glowing[-1 - node] = kGlow;
                        hitMark = 0.25f;
                        killMark = false;
                        if (voice) voice->struck(i.position, false);
                        platform.rumble(0.5f, 0.15f);
                    }
                }
            for (int i = 0; i < 2; ++i)
                if (shockBolt[i] >= 0) heroSparks.shocked() && super == bool(i) ? heroBolts.on(shockBolt[i]) : heroBolts.off(shockBolt[i]);
            if (rayBolt >= 0) {
                rayBurns ? heroBolts.on(rayBolt) : heroBolts.off(rayBolt);
                if (handBolt >= 0) rayOn && !rayBurns ? heroBolts.on(handBolt) : heroBolts.off(handBolt);
                heroBolts.aimAt(rayBolt, transformPoint(target, affineInverse(heroPlaceAt(player.position))));
                heroBolts.step(hero->scene, nullptr, clock.dt());
            }
            // Who the ray is on is paralysed by the level's rules (event 4) and hurt at each of its beats
            // (event 9); what is not a character takes it as an ordinary shot.
            rayAt = -1;
            rayBeat = false;
            rayHit = rayBurns ? rayHit - clock.dt() : 0;
            rayTick = rayBurns ? rayTick - clock.dt() : 0;
            if (rayBurns) {
                const Vec3 way = normalize(target - muzzle);
                float nearest = length(target - muzzle) + 0.5f;
                for (const Enemy& e : enemies)
                    if (const float t = e.alive() ? rayEnemy(e, muzzle, way, nearest, 0.2f) : -1; t >= 0) nearest = t, rayAt = e.id;
                // Own value, but shorter than the 1/6 s that a paralysed character takes to recover:
                // only a tick on one still paralysed hurts it.
                if (rayTick <= 0) {
                    rayTick = 0.1f;
                    rayBeat = true;
                }
                if (rayHit <= 0) {
                    rayHit = 0.25f;  // own value
                    if (rayAt < 0)
                        struck.push_back({target, ShotKind::Plain, -1, world.cast(muzzle, way, nearest, 0.0f).mover, s.slingshot.damage * (hasMega(inventory, cheats) ? 2.0f : 1.0f)});
                }
            }
            if (voice)
                for (const Slingshot::Impact& i : struck) voice->impact(i);
            effects.step(sling, clock.dt());
            if (level) {
                trapLooks.step(level->traps, effects, clock.dt());
                if (voice) voice->balls(trapLooks.balls());
                // Nothing reaches him inside a ball of Dave's. Orig: EvilTwin.exe 0x004A424E
                if (level->traps.shelters(player.position * (1 / kMetresPerUnit))) unhurt = std::max(unhurt, 0.05f);
            }
            for (const char* name : {"PCyp.FX.Sta1", "PCyp.FX.Sta2"})  // stars round his head. Orig: Cyprien.Sco, "PCyp.Comp.FallHit -> Gen.Stars"
                heroSparks.show(name, stunned > 0);
            for (const char* name : {"PCyp.Poudre", "PCyp.Boule"}) heroSparks.show(name, !super && heroAnimator && heroAnimator->loaded());
            for (const char* name : {"PCyp.FX.Luci1", "PCyp.FX.Luci2"})  // the lantern in his hand. Orig: Cyprien.Sco, "Lanterne a L."
                heroSparks.show(name, !super && inventory.held == Item::Lantern);
            heroSparks.follow({super, player.braking() && !charging, charging, moves.move() == HeroMoves::Move::Flap, rayOn, super && in.fireHeld && !cinema, sling.charge >= 1}, clock.dt());
            if (level && !level->logic.heroActive() && !filmedHero) heroSparks.quiet();  // Orig: EvilTwin.exe 0x004A8010
            heroSparks.step(Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, player.position * (1 / kMetresPerUnit)), clock.dt());
            sling.impacts.clear();
        }
        const float alpha = clock.alpha();
        const Vec3 feet = player.interpolated(alpha);
        if (level) {
            level->animate(alpha, viewDt);
            if (level->animated()) levelView->updateSkins();
            if (in.aimHeld || lock.active() || rayOn || super || !sling.shots.empty()) level->fitEnemies(player.position, 45);
            for (std::size_t n = 0; n < level->logic.visible.size(); ++n) {
                levelView->setVisible(int(n), level->logic.visible[n]);
                levelView->setOpacity(int(n), level->logic.opacity[n]);
                float glow = 0;
                for (const auto& [who, left] : glowing) {
                    const int root = who >= 0 ? level->logic.characters[std::size_t(who)].root() : -1 - who;
                    if (root >= 0 && level->scene.isBelow(int(n), root)) glow = std::max(glow, left / kGlow);
                }
                levelView->setGlow(int(n), glow);
            }
            levelView->updateLight();
            for (const Level::Pickup& p : level->pickups) {
                levelView->setVisible(p.bonus.node, !p.taken);
                const float away = length(p.position - (feet + Vec3{0, 0, 0.5f})) / kMetresPerUnit;
                levelView->setScale(p.bonus.node, p.bonus.scaleAt(away));
            }
        }
        if (heroAnimator) {
            HeroAnimator& a = super ? *superAnimator : *heroAnimator;
            a.update({player.state, player.velocity, player.facing, player.jumps(), drawing,
                      sling.fired, rayOn, charging, hits, hitBehind, hitKind, inventory.health, moves.move(), player.climbing(), player.crouching(), player.braking(), death.way(), player.velocity.z <= -physics.maxFallSpeed, stunned > 0,
                      level && level->logic.contest() ? level->logic.contest()->speed() : -1.0f}, viewDt);
            if (voice && !paused) {
                HeroSounds::Input hs;
                hs.super = super;
                hs.charging = charging;
                hs.winding = super && sling.charge > 0;
                hs.shot = sling.fired != shotsHeard;
                hs.state = player.state;
                hs.jumps = player.jumps();
                hs.flap = std::exchange(flapHeard, false);
                hs.stomp = std::exchange(stompHeard, false);
                hs.ray = rayOn && ray >= 0.68f;
                hs.aimed = in.aimHeld;
                hs.drawn = heroAnimator->drawn() >= 9;  // that picture. Orig: Cyprien.Sco, "PCyp.Ani.PBLP.Elas.Bnd.Frm"
                hs.zooming = in.aimHeld && hasSnipe(inventory, cheats) && (zoomed += viewDt) < kZoom;
                if (!in.aimHeld) zoomed = 0;
                hs.burning = heroSparks.burning();
                voice->update(hs, a.events());
                shotsHeard = sling.fired;
            }
            a.apply(hero->scene);
            if (level) level->logic.poseHeroFace(hero->scene);
            if (level && level->logic.poseHero(hero->scene, alpha)) hero->scene.updateWorld();
            if (level)
                level->logic.turnHeroHead(hero->scene, Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, feet * (1 / kMetresPerUnit)),
                                          level->scene, viewDt);
            std::vector<original::SceneLight> lamps;  // of the level, seen from the space of his model
            if (level) {
                const Mat4 turn = Mat4::rotationZ(-(player.facing + kPi));
                for (original::SceneLight l : level->scene.lamps) {
                    if (!l.onHero) continue;
                    l.position = transformVector(l.position - feet * (1 / kMetresPerUnit), turn);
                    l.direction = transformVector(l.direction, turn);
                    lamps.push_back(l);
                }
            }
            if (lamps.empty()) {  // a level that has none for him
                original::SceneLight white;
                white.kind = original::SceneLight::Kind::Ambient;
                white.color[0] = white.color[1] = white.color[2] = 1;
                lamps.push_back(white);
            }
            heroView->setLamps(std::move(lamps));
            (super ? superHair : hair)
                .step(hero->scene, Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, feet * (1 / kMetresPerUnit)), viewDt);
            heroView->updateSkins();
            heroView->setVisible(heroSkin, !super);
            if (superSkin >= 0) heroView->setVisible(superSkin, super);
            if (heroSling >= 0) heroView->setVisible(heroSling, !super && heroAnimator->slingshotVisible());
        }
        CameraSettings lens = s.camera;
        if (super) lens.aimDistance = std::max(lens.aimDistance, 4.5f);  // his blasts fill the screen from nearby
        if (hasSnipe(inventory, cheats)) lens.aimFovScale *= 0.4f;
        Vec3 watched = feet;
        if (level && level->logic.ball() >= 0) watched = level->logic.characters[std::size_t(level->logic.ball())].position() * kMetresPerUnit;
        // On a wall or a ledge the wall is right in front of him: the camera stays on his side of it
        // and keeps its distance, or it would end up in his head.
        const bool clings = player.held() && !(level && level->logic.ball() >= 0);
        if (clings) camera.within(player.facing, radians(70), viewDt);
        const Vec3 off = clings ? directionFrom(player.facing, 0) * -0.4f : Vec3{};
        if (death.way() != HeroDeath::Way::Fall) camera.follow(watched + off, lens, cameraWorld, in.aimHeld, viewDt, clings ? 2.5f : 0.0f);  // own choice: does not fall with him
        SoundSet::Listener ears = listener();
        if (const int c = level ? level->logic.camera() : -1; c >= 0) {
            const Mat4& m = level->scene.nodes[std::size_t(c)].world;
            ears = {level->place(c), normalize(Vec3{m.m[0][0], m.m[0][1], m.m[0][2]})};
        }
        if (heroSounds) heroSounds->update(ears, heroPlace);
        if (levelSounds) levelSounds->update(ears, levelPlace);
        if (levelSounds && !paused && !std::exchange(levelHeard, true)) levelSounds->start();
        menuSounds->update(ears, {});
        audio.advance(passed);

        int w = 0, h = 0;
        platform.drawableSize(w, h);
        if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(platform.window()) & SDL_WINDOW_MINIMIZED)) {
            SDL_Delay(50);
            continue;
        }
        Vec3 eye = camera.eye, forward = camera.forward, across = rightFrom(camera.yaw);
        if (const int c = level ? level->logic.camera() : -1; c >= 0) {  // a scripted view
            const Mat4& m = level->scene.nodes[std::size_t(c)].world;
            eye = level->place(c);
            forward = -normalize(Vec3{m.m[2][0], m.m[2][1], m.m[2][2]});  // cameras look along -Z
            across = normalize(Vec3{m.m[0][0], m.m[0][1], m.m[0][2]});  // and may lean
        }
        // Behind the plane while it flies: the camera "CAMSTepo" hangs 50 cm behind "FXASTepo" and
        // 18 cm above it, tipped 5 degrees down. Orig: Cyprien.Sco, EvilTwin.exe 0x004AB040
        if (const Projectile* p = sling.plane()) {
            const Vec3 ahead = normalize(p->velocity), at = lerp(p->previous, p->position, alpha);
            across = normalize(cross(ahead, {0, 0, 1}));
            const Vec3 above = cross(across, ahead), back = ahead * -0.5f + above * 0.18f;
            forward = normalize(ahead - above * 0.0915f);
            float away = length(back);  // nearer when a wall is in the way
            if (level)
                if (const MeshHit hit = level->cameraCollision.castMesh(at, back * (1 / away), away, 0.1f); hit.hit) away = hit.distance;
            eye = at + normalize(back) * away;
        }
        if (level) eye.z += level->logic.shake() * kMetresPerUnit;
        const float filmFov = level ? level->logic.cameraFov() : 0;
        const float fovY = filmFov > 0.05f ? verticalFovFrom4x3(filmFov) : verticalFovFrom4x3(radians(s.video.fov4x3)) * camera.fovScale;
        const Vec3 upward = normalize(cross(across, forward));
        FrameView view;
        view.eye = eye;
        view.view = Mat4::view(eye, across, upward, forward);
        view.projection = Mat4::perspectiveReversedZ(fovY, float(w) / float(h), 0.05f,
                                                      skyView ? std::max(s.video.drawDistance, kSkyDistance) : s.video.drawDistance);
        if (menu.isOpen() && !started) {
            view.clear = {0, 0, 0};
        } else if (level) {
            const original::Scene& sc = level->sky ? *level->sky : level->scene;
            view.clear = {0, 0, 0};  // "$bgc" is made black on loading. Orig: EvilTwin.exe 0x0040DF3F
            if (sc.fog.visible) {
                view.fog = {sc.fog.color[0], sc.fog.color[1], sc.fog.color[2]};
                view.fogStart = sc.fog.start * kMetresPerUnit;
                view.fogEnd = sc.fog.end * kMetresPerUnit;
            }
        } else {
            view.fogStart = s.video.fogStart;
            view.fogEnd = s.video.fogEnd;
        }
        if (demo && opt.film >= 0 && frame + 4 < opt.demoFrames) { arrived += viewDt; continue; }  // only the end is looked at
        if (renderer.begin(w, h, view)) {
            if (menu.isOpen() && !started) {  // nothing behind the start menu
                showMenu(float(w), float(h), uiTime, true);
                renderer.end(s.video.vsync && !demo);
                continue;
            }
            const Mat4 toMetres = Mat4::scaleTranslate({kMetresPerUnit, kMetresPerUnit, kMetresPerUnit}, {});
            if (skyView) {
                skyView->draw(toMetres, eye, level->time());
                const original::SceneFog& f = level->scene.fog;
                renderer.setFog({f.color[0], f.color[1], f.color[2]}, f.start * kMetresPerUnit, f.visible ? f.end * kMetresPerUnit : 0);
            }
            if (levelView) levelView->draw(toMetres, eye, level->time());
            Mat4 spot;
            if (level)
                for (const Shadows::Shadow& s : level->shadows.all()) {
                    if (s.owner < 0) continue;
                    Vec3 at;
                    if (s.bonus) {
                        const auto p = std::find_if(level->pickups.begin(), level->pickups.end(), [&](const Level::Pickup& q) { return q.bonus.node == s.owner; });
                        if (p == level->pickups.end() || p->taken) continue;
                        at = p->position;
                    } else {
                        if (!level->logic.visible[std::size_t(s.owner)]) continue;
                        at = level->place(s.owner);
                    }
                    if (length(at - eye) < kShadowReach && Shadows::place(s, at, world, spot)) levelView->drawAt(s.node, spot);
                }
            if (heroView && !(filmedHero && filmedHero->hidden) && (!cinema || (filmedHero && (filmedHero->moved || filmedHero->turned))))
                if (const Shadows::Shadow* s = heroShadows.find(hero->scene.findNode(super ? "SCyp.OMBrecs" : "PCyp.OMBrecs")); s && Shadows::place(*s, feet, world, spot))
                    heroView->drawAt(s->node, spot);
            const bool present = !cinema || (filmedHero && (filmedHero->moved || filmedHero->turned));
            const bool filming = cinema || (level && level->logic.filming() && (!level->logic.heroActive() || level->logic.camera() >= 0));
            if (heroView) {  // the model looks along -Y
                if (present && !(filmedHero && filmedHero->hidden) && length(eye - (feet + Vec3{0, 0, 0.8f})) > 0.5f)  // not from inside his head
                    heroView->draw(toMetres * Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, feet), eye);
            }
            if (level) {
                sprites.clear();
                level->logic.particles.sprites(alpha, eye, s.video.drawDistance, sprites);
                for (const Character& c : level->logic.characters)
                    if (c.shot().emitter >= 0)
                        for (const Character::Ball& b : c.shots()) {
                            const original::SceneEmitter& e = level->scene.emitters[std::size_t(c.shot().emitter)];
                            const float t = std::min(b.age / e.lifetime, 1.0f);
                            const Vec3 size = e.sizeAt(t) * kMetresPerUnit;
                            sprites.push_back({&e, lerp(b.previous, b.position, alpha) * kMetresPerUnit, size.x, size.y, e.spin * b.age, e.alphaAt(t), {}});
                        }
                std::sort(sprites.begin(), sprites.end(), [&](const Sprite& a, const Sprite& b) { return length(a.position - eye) > length(b.position - eye); });
                levelView->drawSprites(sprites, across, upward, eye);
                levelView->drawBolts(level->logic.bolts.all(), eye);
                levelView->drawTrails(level->logic.trailsOn, viewDt);
                // Where a boss can be hurt now: the light with which the interface marks a choice.
                const original::SceneEmitter* glow = hud ? hud->scene().findEmitter("Fx_Select_Ile") : nullptr;
                if (glow) {
                    sprites.clear();
                    if (s.bossTargets) for (const int node : level->logic.targets()) {
                        const auto [middle, radius] = level->extent(node);
                        const float beat = 0.5f + 0.5f * std::sin(uiTime * 6), away = length(eye - middle);
                        // Large enough to find from afar, and in front of the skin around it.
                        const float size = std::max(std::clamp(radius * 2.2f, 1.0f, 6.0f), away * 0.13f) * (1 + 0.15f * beat);
                        const Vec3 to = eye - middle;
                        sprites.push_back({glow, middle + normalize(to) * std::min(radius + 1.5f, away * 0.5f), size, size, uiTime, 0.45f + 0.4f * beat, {}});
                    }
                    if (lock.active() && lock.key() >= 0) {  // whom he holds on to
                        const float size = std::max(0.7f, length(eye - lock.at()) * 0.08f);
                        sprites.push_back({glow, lock.at() + normalize(eye - lock.at()) * 0.8f, size, size, uiTime, 0.9f, {}});
                    }
                    hud->view().drawSprites(sprites, across, upward, eye);
                }
            }
            if (((super && rayBolt >= 0) || heroSparks.shocked()) && !cinema) heroView->drawBolts(heroBolts.all(), eye, Mat4::rotationZ(player.facing + kPi) * Mat4::scaleTranslate({1, 1, 1}, feet));  // in metres already
            if (effects.available()) {
                Slingshot flying = sling;
                if (level)
                    for (const Character& c : level->logic.characters)
                        if (c.shot().emitter < 0) for (const Character::Ball& b : c.shots())
                            flying.shots.push_back({b.position * kMetresPerUnit, b.previous * kMetresPerUnit, {}, 0, b.age, ShotKind::Fireball});
                // The plane itself. Its vertices are where the file has it: a metre up, looking along +Y.
                if (const Projectile* p = sling.plane(); p && planeView) {
                    const Vec3 ahead = normalize(p->velocity), side = normalize(cross(ahead, {0, 0, 1})), above = cross(side, ahead);
                    const Vec3 at = lerp(p->previous, p->position, alpha);
                    Mat4 w{};
                    const Vec3 rows[4] = {side * kMetresPerUnit, ahead * kMetresPerUnit, above * kMetresPerUnit, at - above};
                    for (int i = 0; i < 4; ++i) w.m[i][0] = rows[i].x, w.m[i][1] = rows[i].y, w.m[i][2] = rows[i].z;
                    w.m[3][3] = 1;
                    planeView->drawNode(lights->scene.findNode("FXASTepo"), w, {1, 1, 1, 1}, 0, 0, 0);
                }
                heroView->drawSprites(effects.sprites(flying, alpha), across, upward);
                sprites.clear();
                heroSparks.sprites(alpha, eye, s.video.drawDistance, sprites);
                trapLooks.sprites(alpha, eye, s.video.drawDistance, sprites);
                heroView->drawSprites(sprites, across, upward, eye);
            }

            arrived += viewDt;
            if (cinema && level->logic.camera() < 0) renderer.hudRect({0, 0, float(w), float(h)}, {0, 0, 0, 1});  // between two films
            const float closed = std::max({level ? level->logic.fade() : 0.0f, death.closed(), Iris::opening(arrived)});
            const auto drawIris = [&] {
                if (closed <= 0 || closed >= 1 || !iris.available()) {
                    if (closed > 0) renderer.hudRect({0, 0, float(w), float(h)}, {0, 0, 0, std::min(closed, 1.0f)});
                } else {
                    const float unit = float(h) / 48 * std::max(1.0f, float(w) / float(h) * 0.75f);  // the hole is as wide as the picture
                    for (Iris::Triangle t : iris.triangles(closed)) {
                        for (auto& [x, y] : t) x = float(w) / 2 + x * unit, y = float(h) / 2 - y * unit;
                        renderer.hudTriangle(t, {0, 0, 0, 1});
                    }
                }
                renderer.flushHud();
            };
            const HudLayout layout(float(w), float(h), s.video.hudScale, s.video.hudMaxAspect);
            if (menu.isOpen()) {
                if (started) drawIris();
                if (menuGui) {
                    // The game stays in sight beside the page, a little darker.
                    const float fw = float(w), fh = float(h);
                    renderer.hudTriangle({{{0, 0}, {fw, 0}, {fw, fh}}}, {0, 0, 0, 0.45f});
                    renderer.hudTriangle({{{0, 0}, {fw, fh}, {0, fh}}}, {0, 0, 0, 0.45f});
                    renderer.flushHud();
                    showMenu(fw, fh, uiTime, false);
                }
            } else if (hud && sheet != Sheet::None) {
                hud->begin(float(w), float(h), 1, 4.0f / 3.0f);
                const original::Scenario::Level* where = scenario.find(levelPath);
                const int mission = where ? where->mission : 0;
                renderer.hudRect({0, 0, float(w), float(h)}, {0, 0, 0, 0.6f});  // own: the game dimmed behind it
                renderer.flushHud();
                if (sheet == Sheet::Inventory) {
                    drawInventory(*hud, inventory, pick, uiTime);
                    drawHint(*hud, "Take in hand: Enter (A)    Notebook: N (right stick)", -21.5f);
                }
                else {
                    const std::string key = "Mission #" + std::to_string(mission + 1);  // Orig: EvilTwin.exe 0x0047F640
                    drawMap(*hud, inventory, mission, texts.contains(key) ? texts.at(key) : std::string(), uiTime);
                }
            } else if (hud && !page.empty()) {
                hud->begin(float(w), float(h), pageIsSign || pageIsNote ? 1.1f : 0.95f, 4.0f / 3.0f);
                if (pageIsNote) drawNote(*hud, page, pageAt);
                else if (pageIsSign) drawSign(*hud, page, pageAt, uiTime);
                else drawPage(*hud, page, pageAt);
            } else if (hud && !filming) {
                hud->begin(float(w), float(h), s.video.hudScale, s.video.hudMaxAspect);
                if (s.video.hudAlways) hudState.face = hudState.bear = 1;
                drawHud(*hud, inventory, cheats, hudState, uiTime);
                hud->anchor(HudAnchor::Center);
                if (s.compass && level && !sling.plane() && page.empty() && !level->logic.subtitle()) {
                    std::vector<Way> ways;
                    std::vector<Vec3> aims;
                    for (const Logic::Exit& e : level->logic.exits(level->scene, true)) {
                        const original::Scenario::Level* to = scenario.find(e.mission, e.level);
                        ways.push_back({e.at * kMetresPerUnit, to && to->path == cameFrom});
                    }
                    for (const int node : level->logic.targets()) aims.push_back(level->extent(node).middle);
                    drawCompass(*hud, camera.yaw, player.position, ways, aims, uiTime);
                }
                if (hitMark > 0) {
                    const float k = hitMark / 0.25f, d = 1.3f + (1 - k) * 0.8f;
                    const Color c = killMark ? Color{1, 0.3f, 0.2f, k} : Color{1, 1, 1, k};
                    for (const float x : {-d, d})
                        for (const float y : {-d, d}) hud->image("mfxdavc2.tga", x, y, 1.6f, 1.6f, c, true);
                }
                if (level && level->logic.usable() && !death.active()) hud->picture("I_aide");  // something to read or to use
                if (in.aimHeld || sling.charge > 0) {  // how far the slingshot is drawn, in the frame of the gauge
                    hud->small("I_FondState_SCyp", "I_FondState_SCyp", 0, -4.2f, 0.4f, 1, {1, 1, 1, 1});
                    hud->small("I_State_SCyp", "I_FondState_SCyp", 0, -4.2f, 0.4f, sling.charge, {1, 1, 1, 1});
                }
            }
            if (!menu.isOpen()) drawIris();
            if (hud && !menu.isOpen() && page.empty() && sheet == Sheet::None) {
                if (filming) {  // as in the cinema: black bars
                    const float bar = float(h) * 0.1f;
                    renderer.hudRect({0, 0, float(w), bar}, {0, 0, 0, 1});
                    renderer.hudRect({0, float(h) - bar, float(w), bar}, {0, 0, 0, 1});
                }
                if (levelScreen && filming) {
                    levelScreen->begin(float(w), float(h), 1, 16.0f / 9.0f);
                    renderer.flushHud();
                    levelScreen->particles(level->logic.screenParticles, alpha);
                }
                bool voiced = false;
                if (const std::string* line = level->logic.subtitle(&voiced); line && (s.subtitles || !voiced)) {
                    hud->begin(float(w), float(h), 1, 16.0f / 9.0f);
                    drawSubtitle(*hud, renderer, float(w), float(h), *line);
                }
            }
            if (hud && skipAsked > 0 && filming && !menu.isOpen()) {
                hud->begin(float(w), float(h), 1, 16.0f / 9.0f);
                renderer.flushHud();
                hud->text(kSkipQuestion, 0, 21.6f, 1.9f, {1, 0.75f, 0.25f, std::min(skipAsked * 2, 1.0f)}, 0.5f);
            }
            if (hud && noticeTime > 0 && !menu.isOpen()) {
                hud->begin(float(w), float(h), s.video.hudScale, s.video.hudMaxAspect);
                hud->anchor(HudAnchor::Center);
                hud->text(notice, 0, -18.0f, 1.8f, {0.95f, 0.88f, 0.7f, std::min(noticeTime, 1.0f)}, 0.5f);
            }
            if (in.aimHeld && !lock.active() && !menu.isOpen()) {
                renderer.hudRect(layout.map({319, 232, 2, 16}, HudAnchor::Center), {1, 1, 1, 0.9f});
                renderer.hudRect(layout.map({312, 239, 16, 2}, HudAnchor::Center), {1, 1, 1, 0.9f});
            }
            renderer.end(s.video.vsync && !demo);
        }

        ++titleFrames;
        titleTime += dt;
        if (titleTime >= 0.5) {
            char title[160];
            std::snprintf(title, sizeof title, "Evil Twin Modern - %s - %.0f FPS - %dx%d",
                          levelPath.substr(levelPath.rfind('/') + 1).c_str(), titleFrames / titleTime, w, h);
            SDL_SetWindowTitle(platform.window(), title);
            titleTime = titleFrames = 0;
        }
        if (!demo && s.video.maxFps > 0) {  // sleep most of the wait, spin the rest
            const Uint64 due = now + Uint64(freq / s.video.maxFps);
            for (Uint64 t; (t = SDL_GetPerformanceCounter()) < due;)
                if (double(due - t) / freq > 0.002) SDL_Delay(1);
        }
    }

    if (!opt.record.empty() && !audio.saveRecording(pathFromUtf8(opt.record))) logLine("the sound could not be written");
    if (!opt.screenshot.empty()) {
        int w = 0, h = 0;
        std::vector<std::uint32_t> px = renderer.screenshot(w, h);
        SDL_Surface* image = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_XRGB8888);
        if (!image || SDL_SaveBMP(image, opt.screenshot.c_str()) != 0) logLine(SDL_GetError());
        SDL_FreeSurface(image);
    }
    if (demo) {
        char b[160];
        std::snprintf(b, sizeof b, "demo: player %.2f %.2f %.2f", player.position.x, player.position.y, player.position.z);
        std::string line = b;
        for (const Enemy& e : enemies) line += ", enemy " + std::to_string(e.health);
        line += ", health " + std::to_string(inventory.health) + ", items";
        for (int t = 1; t < Item::Count; ++t)
            if (const int n = inventory.count(t)) line += " " + std::to_string(t) + ":" + std::to_string(n);
        if (level && level->logic.filming()) line += std::string(", film: ") + (level->logic.subtitle() ? *level->logic.subtitle() : "nobody speaks");
        if (super) line += ", SuperCyp " + std::to_string(int(inventory.superEnergy));
        logLine(line);
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        logLine(std::string("fatal: ") + e.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Evil Twin Modern", e.what(), nullptr);
        return 1;
    }
}
