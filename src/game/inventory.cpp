#include "game/inventory.h"

#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace et {
bool& Cheats::at(int i) {
    bool* all[kCount] = {&lives, &energy, &ammo, &snipe, &mega, &rapid, &bounces};
    return *all[std::clamp(i, 0, kCount - 1)];
}
const char* Cheats::key(int i) {
    constexpr const char* keys[kCount] = {"InfiniteLives", "InfiniteEnergy", "InfiniteAmmo", "Snipe",
                                          "MegaShots",     "RapidFiring",    "Bounces"};
    return keys[std::clamp(i, 0, kCount - 1)];
}

Inventory::Inventory() { counts_[Item::Life] = kStartLives; }

bool Inventory::add(int type, int amount) {
    if (type <= 0 || type >= Item::Count || amount <= 0) return false;
    int& n = counts_[std::size_t(type)];
    switch (type) {
        case Item::SuperEnergy: {
            const float before = superEnergy;
            superEnergy = std::min(superEnergy + float(amount), float(kMaxSuperEnergy));
            return superEnergy > before;
        }
        case Item::LightHeal:
        case Item::HeavyHeal: {
            const int before = health;
            health = std::min(health + amount, kMaxHealth);
            return health > before;
        }
        case Item::Bear:
            for (int i = 0; i < amount && n < 999; ++i)
                if (++n % kBearsPerLife == 0) add(Item::Life, 1);
            return true;
        default: break;
    }
    const int limit = type >= Item::UpgradeFirst && type <= Item::UpgradeLast ? 1 : 99;
    n = std::min(n + amount, limit);
    return true;
}
void Inventory::set(int type, int amount) {
    if (type > 0 && type < Item::Count) counts_[std::size_t(type)] = std::clamp(amount, 0, 999);
    if (held >= 0 && count(Item::ObjectFirst + held) == 0) held = -1;  // used up. Orig: EvilTwin.exe 0x004AD960
}

// Orig: EvilTwin.exe 0x004A8530, 0x004A8EE0
bool Inventory::damage(int amount, bool super, const Cheats& c, bool superOnly) {
    if (c.energy) return false;
    if (super) {
        superEnergy = std::max(0.0f, superEnergy - float(amount));
        return superOnly && superEnergy <= 0;
    }
    health = std::max(0, health - amount);
    return health == 0;
}
bool Inventory::spendSuper(float energy, const Cheats& c) {
    if (c.energy) return true;
    if (superEnergy < energy) return false;
    superEnergy -= energy;
    return true;
}
void Inventory::drainSuper(float energy, const Cheats& c) {
    if (!c.energy) superEnergy = std::max(0.0f, superEnergy - energy);
}
bool Inventory::die(const Cheats& c) {
    health = 0;
    if (c.lives) return true;
    int& n = counts_[Item::Life];
    n = std::max(0, n - 1);
    return n > 0;
}
void Inventory::fired(const Cheats& c) {
    if (weapon == 0 || c.ammo) return;
    int& n = counts_[std::size_t(weapon)];
    n = std::max(0, n - 1);
    if (n == 0) weapon = 0;
}
void Inventory::nextWeapon(int step, const Cheats& c) {
    for (int i = 0; i < 5; ++i) {
        weapon = (weapon + (step < 0 ? 4 : 1)) % 5;
        if (canFire(c)) return;
    }
}

SlingshotSettings slingshotFor(const SlingshotSettings& base, const Inventory& inv, const Cheats& c) {
    SlingshotSettings s = base;
    if (inv.weapon > 0) s.damage *= base.ammoDamage[std::size_t(inv.weapon - 1)];
    s.damage *= base.power;
    if (hasMega(inv, c)) { s.damage *= 3; s.projectileRadius *= 2; }
    if (c.rapid || inv.count(Item::RapidFiring)) { s.chargeTime *= 0.3f; s.cooldown *= 0.25f; }
    if (c.bounces || inv.count(Item::Bounces)) s.bounces = 3;
    return s;
}

std::string writeSave(const SaveGame& s, const Cheats& c) {
    std::string out = "; Evil Twin Modern\n[Cheats]\n";
    for (int i = 0; i < Cheats::kCount; ++i) out += std::string(Cheats::key(i)) + " = " + (c.at(i) ? "1" : "0") + "\n";
    if (!s.valid) return out;
    char b[256];
    std::snprintf(b, sizeof b, "\n[Save]\nX = %.3f\nY = %.3f\nZ = %.3f\nYaw = %.4f\nHealth = %d\nSuperEnergy = %.1f\n",
                  s.position.x, s.position.y, s.position.z, s.yaw, s.inventory.health, s.inventory.superEnergy);
    out += b;
    if (s.hasBack) {
        std::snprintf(b, sizeof b, "BackX = %.3f\nBackY = %.3f\nBackZ = %.3f\nBackYaw = %.4f\n", s.back.x, s.back.y, s.back.z, s.backYaw);
        out += b;
    }
    out += "Played = " + std::to_string(s.played) + "\n";
    if (s.inventory.held >= 0) out += "Held = " + std::to_string(s.inventory.held) + "\n";
    if (s.time > 0) out += "Time = " + std::to_string(s.time) + "\n";
    out += "Level = " + s.level + "\nProgress = " + s.progress + "\n\n[Items]\n";
    for (int i = 1; i < Item::Count; ++i)
        if (const int n = s.inventory.count(i)) out += "Item" + std::to_string(i) + " = " + std::to_string(n) + "\n";
    return out;
}
void readSave(Ini& ini, SaveGame& s, Cheats& c) {
    for (int i = 0; i < Cheats::kCount; ++i) c.at(i) = ini.boolean("Cheats", Cheats::key(i), false);
    s = {};
    s.level = ini.text("Save", "Level", "");
    s.valid = !s.level.empty();
    if (!s.valid) return;
    s.progress = ini.text("Save", "Progress", "");
    constexpr float kFar = 1e5f;
    s.position = {ini.number("Save", "X", 0, -kFar, kFar), ini.number("Save", "Y", 0, -kFar, kFar), ini.number("Save", "Z", 0, -kFar, kFar)};
    s.yaw = ini.number("Save", "Yaw", 0, -10, 10);
    const float none = 2 * kFar;
    s.back = {ini.number("Save", "BackX", none, -kFar, none), ini.number("Save", "BackY", 0, -kFar, kFar), ini.number("Save", "BackZ", 0, -kFar, kFar)};
    s.backYaw = ini.number("Save", "BackYaw", 0, -10, 10);
    s.hasBack = s.back.x <= kFar;
    s.played = ini.integer("Save", "Played", 0, 0, 1000000000);
    s.time = std::max(0LL, std::strtoll(ini.text("Save", "Time", "0").c_str(), nullptr, 10));
    s.inventory.health = ini.integer("Save", "Health", Inventory::kMaxHealth, 1, Inventory::kMaxHealth);
    s.inventory.superEnergy = ini.number("Save", "SuperEnergy", 0, 0, float(Inventory::kMaxSuperEnergy));
    for (int i = 1; i < Item::Count; ++i) s.inventory.set(i, ini.integer("Items", "Item" + std::to_string(i), 0, 0, 999));
    if (s.inventory.lives() == 0) s.inventory.set(Item::Life, 1);
    s.inventory.held = ini.integer("Save", "Held", -1, -1, Item::Objects - 1);
    if (s.inventory.held >= 0 && s.inventory.count(Item::ObjectFirst + s.inventory.held) == 0) s.inventory.held = -1;
}

namespace {
std::string saveName(int slot) {
    if (slot == SaveSlots::kFree) return "eviltwin_save_free.ini";
    return slot ? "eviltwin_save" + std::to_string(slot + 1) + ".ini" : "eviltwin_save.ini";
}
}  // namespace
void SaveSlots::load(const std::filesystem::path& folder, Cheats& cheats, std::vector<std::string>& warnings) {
    folder_ = folder;
    for (int i = 0; i < kCount; ++i) {
        if (!std::filesystem::exists(folder / saveName(i))) continue;
        Ini ini = Ini::load(folder / saveName(i));
        Cheats unused;
        readSave(ini, games_[std::size_t(i)], i ? unused : cheats);
        for (const std::string& w : ini.warnings()) warnings.push_back(saveName(i) + ": " + w);
    }
}
bool SaveSlots::write(int slot, const Cheats& cheats) const {
    // Beside the old one first: a save that is cut short costs nothing.
    const std::filesystem::path file = folder_ / saveName(slot), fresh = folder_ / (saveName(slot) + ".new");
    std::error_code e;
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out << writeSave(games_[std::size_t(slot)], cheats);
        out.close();
        if (!out) return false;
    }
    std::filesystem::rename(fresh, file, e);
    return !e;
}
bool SaveSlots::erase(int slot, const Cheats& cheats) {
    games_[std::size_t(slot)] = {};
    if (slot == 0) return write(0, cheats);  // the cheats are kept in this file too
    std::error_code e;
    std::filesystem::remove(folder_ / saveName(slot), e);
    return !e;
}
bool SaveSlots::store(int slot, SaveGame s, const Cheats& cheats) {
    int last = 0;
    for (const SaveGame& g : games_) last = std::max(last, g.played);
    s.played = last + 1;
    games_[std::size_t(slot)] = std::move(s);
    return write(slot, cheats);
}
int SaveSlots::latest() const {
    int best = -1;
    for (int i = 0; i < kCount; ++i)
        if (games_[std::size_t(i)].valid && (best < 0 || games_[std::size_t(i)].played > games_[std::size_t(best)].played)) best = i;
    return best;
}
}  // namespace et
