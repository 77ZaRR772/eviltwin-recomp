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
// A name out of the list is used only if it stays inside the folder.
bool safeName(const std::string& folder, const std::string& file);
}  // namespace et
