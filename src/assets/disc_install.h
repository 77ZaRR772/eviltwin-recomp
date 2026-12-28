#pragma once
// Unpacks the game from CD 1 (or a copy of it) without running its old installer: the files lie
// in InstallShield 6 cabinets, "data1.hdr" the list and "data2.cab" the contents.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <array>
#include <vector>

namespace et {
struct InstallResult {
    int files = 0;
    std::vector<std::string> damaged;  // files that are not as the list says; they are left out
    std::string error;  // empty: the game stands in the folder
};
// The folder that holds the cabinets: `dir` itself or one right below it. Empty if there is none.
std::filesystem::path installDisc(const std::filesystem::path& dir);
// Writes the game into `dest`, which appears only when it is complete.
InstallResult installGame(const std::filesystem::path& disc, const std::filesystem::path& dest,
                          const std::function<void(float)>& progress = {});
std::array<std::uint8_t, 16> md5(std::span<const std::uint8_t> data);
// Where the two discs are under a folder the player points out.
struct Discs {
    std::filesystem::path game;    // CD 1: a folder with the cabinets, or an image of the disc
    std::filesystem::path voices;  // CD 2: its folder "cines", or an image of the disc; may be empty
};
// Looks in `chosen` and at most two folders deep, at folders and at disc images.
Discs findDiscs(const std::filesystem::path& chosen);
// Puts the whole game together in `dest`: unpacks CD 1 unless the game stands there already,
// and copies the voices of CD 2 into it if they are not there yet.
using AssembleProgress = std::function<void(float, const char*)>;  // how far, and what is being done
InstallResult assembleGame(const Discs& discs, const std::filesystem::path& dest, const AssembleProgress& progress = {});
// The folder to build the game in when the player points out `dir`: a folder "Evil Twin" in it, or
// the next name that is free. A folder with anything else in it is never taken.
std::filesystem::path buildSpot(const std::filesystem::path& dir);
// Are spoken lines (cines/voices_*) in this folder?
bool hasVoices(const std::filesystem::path& gameDir);
// A name out of the list is used only if it stays inside the folder.
bool safeName(const std::string& folder, const std::string& file);
}  // namespace et
