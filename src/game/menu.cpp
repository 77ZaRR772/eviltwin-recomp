#include "game/menu.h"

#include <algorithm>

namespace et {
std::map<std::string, std::string> parseTexts(std::string_view file) {
    std::map<std::string, std::string> out;
    while (!file.empty()) {
        const std::size_t n = file.find('\n');
        std::string_view line = file.substr(0, n);
        file = n == std::string_view::npos ? std::string_view{} : file.substr(n + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
        const std::size_t end = line.find("]=");
        if (line.empty() || line[0] != '[' || end == std::string_view::npos) continue;
        out.emplace(std::string(line.substr(1, end - 1)), std::string(line.substr(end + 2)));
    }
    return out;
}

std::string Menu::text(const std::string& key, const std::string& fallback) const {
    const auto i = texts_.find(key);
    return i == texts_.end() || i->second.empty() ? fallback : i->second;
}
std::string Menu::slotName(int slot) const {
    if (slot == SaveSlots::kFree) return text("AutoSave", "Free save");
    const std::string n = std::to_string(slot + 1);
    return text("Save #" + n, "Save " + n);
}
std::string Menu::hint() const {
    if (cursor_ < 0 || cursor_ >= int(rows_.size())) return "";
    const Row& row = rows_[std::size_t(cursor_)];
    switch (screen_) {
        case Screen::Main:
            if (row.action == Action::Save) return own_ < 0 ? "Saves in an empty place" : "Saves in " + slotName(own_);
            return "";
        case Screen::Slots:
            if (newGame_) return row.slot != SaveSlots::kFree && filled(row.slot) ? "Choose the game to replace with a new one." : "";
            if (row.slot == SaveSlots::kFree)
                return filled(row.slot) ? "Extra place: saving in it costs no save bonus. Choose it to load or delete."
                                        : "Extra place that costs no save bonus. Fill it at Wilbur's camera.";
            return filled(row.slot) ? "Choose it to load or delete." : "";
        case Screen::Album:
            if (row.slot < 0) return "";
            if (row.slot == SaveSlots::kFree) return "Extra place: saving here costs no save bonus.";
            return !filled(row.slot) || row.slot == own_ ? "Saving here uses 1 save bonus." : "Saving here uses 1 save bonus and replaces this game.";
        case Screen::Slot: return slotName(slot_) + " - " + (filled(slot_) ? slots_[std::size_t(slot_)] : "");
        case Screen::Sure: return "The game in " + slotName(slot_) + " will be lost.";
        case Screen::Delete:
            return playing_ && slot_ == own_ ? "You are playing this game: the next autosave writes it again."
                                             : "Delete " + slotName(slot_) + " for good?";
        default: return "";
    }
}
void Menu::show(Screen s) {
    if (s == Screen::Cheats) return showCheats();
    if (s == Screen::Options) return showOptions();
    screen_ = s;
    rows_.clear();
    cursor_ = first_ = 0;
    const std::string begin = "New Game", load = text("Load", "Load");
    switch (s) {
        case Screen::Main:
            if (playing_) {
                // As the title, with the game itself in place of New Game.
                rows_ = {{text("Continue", "Continue"), Action::Continue}, {"Save Game", Action::Save}, {"Load Game", Action::None, -1, Screen::Slots}};
            } else {
                // A new game takes the first empty place; only when there is none it asks which one.
                int empty = -1;
                for (int k = SaveSlots::kSlots - 1; k >= 0; --k)
                    if (!filled(k)) empty = k;
                rows_ = {{begin, empty < 0 ? Action::None : Action::NewGame, -1, empty < 0 ? Screen::Slots : Screen::Closed, empty},
                         {"Load Game", Action::None, -1, Screen::Slots}};
                if (filled(latest_) || (int(slots_.size()) > SaveSlots::kSlots && filled(SaveSlots::kFree))) cursor_ = 1;
            }
            rows_.push_back({"Cheats", Action::None, -1, Screen::Cheats});
            rows_.push_back({"Graphical Options", Action::None, -1, Screen::Options});
            rows_.push_back({text("Quit", "Quit"), Action::Quit});
            break;
        case Screen::Slots:
        case Screen::Album:
            for (int k = 0; k < int(slots_.size()); ++k) {
                const bool four = int(slots_.size()) > SaveSlots::kSlots;
                const int i = !four ? k : k ? k - 1 : SaveSlots::kFree;
                const bool free = i == SaveSlots::kFree;
                const std::string name = slotName(i);
                if (i == (s == Screen::Album ? own_ : filled(latest_) ? latest_ : 0)) cursor_ = k;
                if (s == Screen::Album) {
                    const bool ask = filled(i) && i != own_ && !free;
                    rows_.push_back({name, ask ? Action::None : Action::Keep, -1, ask ? Screen::Replace : Screen::Closed, i});
                    continue;
                }
                const std::string label = name + " - " + (filled(i) ? slots_[std::size_t(i)] : text("EmptySlot", "Location empty"));
                Screen to = filled(i) ? Screen::Slot : Screen::Closed;
                if (newGame_) to = !free && filled(i) ? Screen::Sure : Screen::Closed;
                rows_.push_back({free ? name : label, newGame_ && !free && !filled(i) ? Action::NewGame : Action::None, -1, to, i});
            }
            if (s == Screen::Album) rows_.push_back({text("Quit", "Quit"), Action::Continue});
            break;
        case Screen::Slot:
            rows_ = {{load, Action::Load, -1, Screen::Closed, slot_}};
            rows_.push_back({text("Delete", "Delete"), Action::None, -1, Screen::Delete});
            break;
        case Screen::Delete:
            rows_ = {{text("No", "No"), Action::None, -1, Screen::Slot}, {text("Delete", "Delete") + ": " + text("Yes", "Yes"), Action::Erase, -1, Screen::Closed, slot_}};
            break;
        case Screen::Replace:
            rows_ = {{text("No", "No"), Action::None, -1, Screen::Album}, {text("Save #" + std::to_string(slot_ + 1), "Save") + ": " + text("Yes", "Yes"), Action::Keep, -1, Screen::Closed, slot_}};
            break;
        case Screen::Sure:  // the game in it will be lost
            rows_ = {{text("No", "No"), Action::None, -1, Screen::Slots}, {begin + ": " + text("Yes", "Yes"), Action::NewGame, -1, Screen::Closed, slot_}};
            break;
        default: break;
    }
}
void Menu::open(bool playing) {
    playing_ = playing;
    newGame_ = false;
    show(Screen::Main);
}
void Menu::openAlbum(int slot) {
    playing_ = true;
    own_ = slot;
    show(Screen::Album);
}
void Menu::showCheats() {
    screen_ = Screen::Cheats;
    rows_ = {{text("CheatCode#1", "Infinite Lives"), Action::CheatsChanged, 0},
             {"Infinite Energy", Action::CheatsChanged, 1},  // these two are new
             {"Infinite Ammo", Action::CheatsChanged, 2},
             {text("CheatCode#3", "Snipe"), Action::CheatsChanged, 3},
             {text("CheatCode#4", "Mega-shots"), Action::CheatsChanged, 4},
             {text("CheatCode#5", "Rapid firing"), Action::CheatsChanged, 5},
             {text("CheatCode#6", "Bounces"), Action::CheatsChanged, 6}};
    cursor_ = first_ = 0;
}
void Menu::showOptions() {  // not from the original
    screen_ = Screen::Options;
    rows_ = {{"MSAA", Action::OptionChanged}, {"SMAA", Action::OptionChanged}, {"Compass", Action::OptionChanged},
             {"Autosave", Action::OptionChanged}, {"Fullscreen", Action::OptionChanged}, {resolution_, Action::OptionChanged}};
    for (int i = 0; i < int(rows_.size()); ++i) rows_[std::size_t(i)].option = i;
    cursor_ = first_ = 0;
}
void Menu::setResolution(const std::string& r) {
    resolution_ = r;
    if (screen_ == Screen::Options && int(rows_.size()) > Resolution) rows_[Resolution].text = r;
}
Menu::Action Menu::update(const MenuInput& in, Cheats& cheats) {
    if (!isOpen()) return Action::None;
    const int n = int(rows_.size());
    if (in.hover >= 0 && in.hover < n) cursor_ = in.hover;
    if (in.move) cursor_ = (cursor_ + in.move + n) % n;
    if (screen_ == Screen::Cheats) first_ = std::clamp(first_, cursor_ - kVisibleCheats + 1, cursor_);
    if (in.back) {
        const Screen from = screen_;
        if (from == Screen::Main) return playing_ ? Action::Continue : Action::None;
        if (from == Screen::Album) return Action::Continue;
        const Screen back = from == Screen::Replace ? Screen::Album : from == Screen::Delete ? Screen::Slot : from == Screen::Slot || from == Screen::Sure ? Screen::Slots : Screen::Main;
        if (back == Screen::Main) newGame_ = false;
        show(back);
        for (int i = 0; i < int(rows_.size()); ++i)
            if (rows_[std::size_t(i)].to == from && ((from != Screen::Slot && from != Screen::Replace && from != Screen::Sure) || rows_[std::size_t(i)].slot == slot_)) cursor_ = i;
        return Action::None;
    }
    if (!in.accept) return Action::None;
    const Row row = rows_[std::size_t(cursor_)];
    if (row.slot >= 0) slot_ = row.slot;
    // Which way into the album: to load from it, or to make room for a new game.
    if (screen_ == Screen::Main && row.to == Screen::Slots) newGame_ = row.text == "New Game";
    if (row.action == Action::Erase) {  // gone: back to the album
        if (slot_ < int(slots_.size())) slots_[std::size_t(slot_)].clear();
        if (latest_ == slot_) latest_ = -1;
        show(Screen::Slots);
        for (int i = 0; i < int(rows_.size()); ++i)
            if (rows_[std::size_t(i)].slot == slot_) cursor_ = i;
        return row.action;
    }
    if (row.option >= 0) option_ = row.option;
    if (row.cheat >= 0) cheats.at(row.cheat) = !cheats.at(row.cheat);
    else if (row.to != Screen::Closed) show(row.to);
    return row.action;
}
}  // namespace et
