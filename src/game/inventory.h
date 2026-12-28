#pragma once
#include <vector>
#include <filesystem>
#include <array>
#include <cstdint>
#include <string>

#include "core/ini.h"
#include "core/math.h"
#include "core/settings.h"

namespace et {
// What can be picked up; the numbers are those of the "abns" data.
// Names follow the objects in the levels (TBAVini, TBGEne, TBSCyp, ...).
struct Item {
    enum : int {
        Vince = 1, Joce = 2, Steph = 3, Dave = 4,  // special ammunition
        Life = 5, Bear = 6, SuperEnergy = 7, LightHeal = 8, HeavyHeal = 9, Save = 10,
        // TULViseur, TULElastique, TULBiplomb, TULPoignee, TULCaoutchouc; that they do what
        // the cheats of the same order do is inferred.
        Sights = 0x32, Snipe = 0x33, MegaShots = 0x34, RapidFiring = 0x35, Bounces = 0x36,
        UpgradeFirst = 0x32, UpgradeLast = 0x36, Count = 0x40,
        ObjectFirst = 12, Objects = 32,  // the things of the story, which can be held
        Lantern = 30,                    // as a thing held: the lantern with the fireflies
        Ingot = 29,                      // and what is used up when shot
    };
};

struct Cheats {
    bool lives = false, energy = false, ammo = false;             // infinite
    bool snipe = false, mega = false, rapid = false, bounces = false;  // from the original's cheat screen
    static constexpr int kCount = 7;
    bool& at(int i);
    bool at(int i) const { return const_cast<Cheats*>(this)->at(i); }
    static const char* key(int i);  // in the save file
};

class Inventory {
public:
    static constexpr int kMaxHealth = 10, kStartLives = 5, kMaxSuperEnergy = 240, kBearsPerLife = 50;
    int health = kMaxHealth;
    float superEnergy = 0;
    int weapon = 0;  // 0 = ordinary shots, else one of the four ammunition types
    int held = -1;   // the object of the story in his hand, 0..31; -1 nothing. The player chooses it in the inventory.

    int count(int type) const { return type >= 0 && type < Item::Count ? counts_[std::size_t(type)] : 0; }
    int lives() const { return count(Item::Life); }
    Inventory();
    // Orig: EvilTwin.exe 0x004AD420. False when nothing could be added.
    bool add(int type, int amount);
    void set(int type, int amount);

    // Orig: EvilTwin.exe 0x004A8530 (normal), 0x004A8EE0 (as SuperCyp). True when this was fatal.
    // `superOnly`: he cannot change back, so without energy he dies.
    bool damage(int amount, bool super, const Cheats& c, bool superOnly = false);
    bool spendSuper(float energy, const Cheats& c);  // false: not enough
    void drainSuper(float energy, const Cheats& c);  // down to 0 at most
    // Loses a life, at the moment he dies. False: that was the last. Orig: EvilTwin.exe 0x004A8530
    bool die(const Cheats& c);
    void revive() { health = kMaxHealth; }  // when he comes back. Orig: EvilTwin.exe 0x004AE880
    bool canFire(const Cheats& c) const { return weapon == 0 || c.ammo || count(weapon) > 0; }
    void fired(const Cheats& c);                 // uses up a shot, falls back to ordinary shots
    void nextWeapon(int step, const Cheats& c);  // skips what he does not have
    // 0 healthy, 1 hurt, 2 badly hurt. Orig: EvilTwin.exe 0x004A8BD0
    int injury() const { return health >= 6 ? 0 : health >= 3 ? 1 : 2; }

private:
    std::array<int, Item::Count> counts_{};
};

inline bool hasSnipe(const Inventory& inv, const Cheats& c) { return c.snipe || inv.count(Item::Snipe) > 0; }
inline bool hasMega(const Inventory& inv, const Cheats& c) { return c.mega || inv.count(Item::MegaShots) > 0; }
// The slingshot with ammunition, upgrades and cheats applied.
SlingshotSettings slingshotFor(const SlingshotSettings& base, const Inventory& inv, const Cheats& c);

struct SaveGame {
    bool valid = false;
    std::string level;
    Vec3 position;
    float yaw = 0;
    Inventory inventory;
    std::string progress;  // Persistent::text()
    bool hasBack = false;  // the last place the level itself lets him come back at
    Vec3 back;
    float backYaw = 0;
    int played = 0;  // the highest is the last one played
    std::int64_t time = 0;  // when, in seconds since 1970; 0 if not known
};
std::string writeSave(const SaveGame& s, const Cheats& c);
void readSave(Ini& ini, SaveGame& s, Cheats& c);

// Three games next to each other, each in a file of its own. The first also keeps the cheats, which
// hold for all, and is the file of before there were three. A fourth, the "free save" of the
// original's album, is a copy that costs no save bonus and that no new game starts in.
class SaveSlots {
public:
    static constexpr int kSlots = 3, kFree = 3, kCount = 4;
    void load(const std::filesystem::path& folder, Cheats& cheats, std::vector<std::string>& warnings);
    bool store(int slot, SaveGame s, const Cheats& cheats);
    bool erase(int slot, const Cheats& cheats);
    bool storeCheats(const Cheats& cheats) const { return write(0, cheats); }
    const SaveGame& operator[](int slot) const { return games_[std::size_t(slot)]; }
    int latest() const;  // -1: all are empty

private:
    bool write(int slot, const Cheats& cheats) const;
    std::filesystem::path folder_;
    std::array<SaveGame, kCount> games_;
};
}  // namespace et
