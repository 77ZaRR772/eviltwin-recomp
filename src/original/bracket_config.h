#pragma once
#include <map>
#include <string>
#include <string_view>

namespace et::original {
// The original's text files (Config.txt, Default.sce, Viewer.ini, ...) hold lines
// of the form "[Key]=value"; anything outside brackets is ignored.
// Orig: EvilTwin.exe 0x00406C40
std::map<std::string, std::string> parseBracketConfig(std::string_view text);
}  // namespace et::original
