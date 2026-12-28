#pragma once
#include <map>
#include <string>
#include <vector>

#include "game/inventory.h"

namespace et {
// The texts of "item_Us.txt" and its translations: lines "[Key]=text".
std::map<std::string, std::string> parseTexts(std::string_view file);

struct MenuInput {
    int move = 0;  // -1 up, 1 down
    bool accept = false, back = false;
    int hover = -1;  // row under the mouse, when it moved
};

// The start menu, also used as pause menu, with the cheat screen of the original and three saved games.
class Menu {
public:
    enum class Screen { Closed, Main, Cheats, Options, Slots, Slot, Sure, Album, Replace, Delete };
    // NewGame and Load are about slot().
    // Keep: save in slot(), chosen in the album.
    enum class Action { None, Continue, NewGame, Load, Save, Keep, Quit, CheatsChanged, OptionChanged, Erase };
    enum Option { Msaa, Smaa, Compass, Autosave, Fullscreen, Resolution };  // what Graphical Options changes
    struct Row { std::string text; Action action = Action::None; int cheat = -1; Screen to = Screen::Closed; int slot = -1; int option = -1; };
    static constexpr int kVisibleCheats = 6;  // the picture has room for six

    void setTexts(std::map<std::string, std::string> t) { texts_ = std::move(t); }
    std::string text(const std::string& key, const std::string& fallback) const;
    // What is in the slots: a name for each, empty if nothing is; and which was played last, or -1.
    // One more than SaveSlots::kSlots is the free save, which the album shows on top.
    void setSlots(std::vector<std::string> names, int latest) { slots_ = std::move(names); latest_ = latest; }
    void open(bool playing);
    int slot() const { return slot_; }
    void openAlbum(int slot);  // to save in; `slot` is the one that is played
    void setCurrent(int slot) { own_ = slot; }  // the one that is played, or -1
    // A line that says what the row under the cursor does; empty if that is plain. Not from the original.
    std::string hint() const;
    std::string slotName(int slot) const;
    void showCheats();
    void showOptions();
    void setResolution(const std::string& r);  // as the options page names it
    bool picking() const { return newGame_; }  // the album asks which game a new one replaces
    int option() const { return option_; }  // the one that OptionChanged is about
    bool boxes() const { return screen_ == Screen::Cheats || screen_ == Screen::Options; }  // rows with a tick
    void close() { screen_ = Screen::Closed; }
    Action update(const MenuInput& in, Cheats& cheats);
    Screen screen() const { return screen_; }
    bool isOpen() const { return screen_ != Screen::Closed; }
    bool album() const { return screen_ == Screen::Slots || screen_ == Screen::Album; }  // both are pages of it
    const std::vector<Row>& rows() const { return rows_; }
    int cursor() const { return cursor_; }
    int firstVisible() const { return first_; }

private:
    void show(Screen s);
    bool filled(int slot) const { return slot >= 0 && slot < int(slots_.size()) && !slots_[std::size_t(slot)].empty(); }
    Screen screen_ = Screen::Closed;
    std::vector<Row> rows_;
    int cursor_ = 0, first_ = 0, option_ = -1;
    bool playing_ = false;
    std::vector<std::string> slots_;
    std::string resolution_;
    bool newGame_ = false;
    int latest_ = -1, slot_ = 0, own_ = -1;
    std::map<std::string, std::string> texts_;
};
}  // namespace et
