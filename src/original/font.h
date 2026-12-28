#pragma once
#include <array>

#include "original/scene.h"

namespace et::original {
// The letters of the interface fonts ("I_TYPO_Bold.tga", "I_TypoInterf.tga"):
// 16 x 8 cells, stored bottom row first. -1 for a space or an unknown character.
int glyphOf(char cp1252);
// First and last used column of each cell, as a part of its width (from the alpha of a DXT5 texture).
std::array<std::array<float, 2>, 128> glyphExtents(const SceneTexture& t);
}  // namespace et::original
