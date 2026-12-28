#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "game/triangle_mesh.h"

namespace et {
// Which triangles of a level belong to walls that nobody sees and that only keep him from falling
// into the depth? True for those that can go. What stays: every wall with something to be seen near
// it or behind it, every wall that can be climbed, and every wall behind which there is anywhere to stand, because
// that would open a way the level does not mean him to go. In metres. Not in the original.
// `drawn`: everything that is drawn, see-through things included.
std::vector<bool> needlessWalls(const std::vector<Vec3>& vertices, const std::vector<std::array<std::uint32_t, 3>>& triangles,
                                const Surfaces& surfaces, const TriangleMesh& drawn);
}  // namespace et
