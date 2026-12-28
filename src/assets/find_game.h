#pragma once
#include <filesystem>
#include <vector>

namespace et {
// Is this the folder of the installed game (Default.sce next to NiveauxIles)?
bool isGameFolder(const std::filesystem::path& dir);
// The first of `places` that is the game or has it in a folder at most two deep;
// empty if there is none. Folders that cannot be read are skipped.
std::filesystem::path findGame(const std::vector<std::filesystem::path>& places);
// Where to look when nothing is set: around the program and in the usual places.
std::vector<std::filesystem::path> likelyPlaces(const std::filesystem::path& exeDir);
// The voices of the films were not installed: the original played them from the second CD. This is
// the folder "cines" that has them (voices_*), on a CD or copied next to the game; empty if there is none.
std::filesystem::path findVoices(const std::filesystem::path& gameDir, const std::filesystem::path& exeDir);
}  // namespace et
