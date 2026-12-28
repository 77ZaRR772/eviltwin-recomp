#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "core/math.h"

namespace et {
// What a triangle is, besides solid.
enum Surface : std::uint8_t { kClimbs = 1, kSoft = 2 };  // kSoft: he can fall on it from any height
using Surfaces = std::vector<std::uint8_t>;

struct MeshHit {
    bool hit = false;
    float distance = 0;
    Vec3 normal;
    int triangle = -1;
    std::uint8_t surface = 0;
};
// Upright capsule: `feet` is its lowest point.
struct Capsule { float radius, height; };

struct CapsuleContacts {
    bool ground = false, wall = false, ceiling = false;
    bool climb = false;  // the wall is one to climb
    Vec3 groundNormal{0, 0, 1};
    Vec3 wallNormal;  // horizontal, pointing away from the wall
};

// Static collision mesh of an original level, with a bounding volume tree.
class TriangleMesh {
public:
    // Steepest slope that counts as floor (cosine of about 50 degrees).
    static constexpr float kFloor = 0.64f;

    TriangleMesh(std::vector<Vec3> vertices, const std::vector<std::array<std::uint32_t, 3>>& triangles,
                 const Surfaces& surfaces = {});  // per triangle; empty: none
    // Swept sphere (radius 0 = ray). Surfaces already touching the start are
    // ignored when the sphere moves away from them.
    MeshHit cast(Vec3 from, Vec3 dir, float maxDistance, float radius) const;
    // Pushes a capsule out of the mesh and reports what it touches.
    CapsuleContacts resolve(Vec3& feet, Capsule c) const;
    bool overlaps(Vec3 feet, Capsule c) const;
    Vec3 min() const { return nodes_.empty() ? Vec3{} : nodes_[0].min; }
    Vec3 max() const { return nodes_.empty() ? Vec3{} : nodes_[0].max; }
    std::size_t size() const { return triangles_.size(); }

private:
    struct Triangle { Vec3 a, b, c, normal; std::uint8_t surface = 0; };
    struct Node { Vec3 min, max; int first, count; };  // count 0: children at first, first + 1
    void build(int node, int first, int count, int depth);
    template <class F> void query(Vec3 min, Vec3 max, F&& f) const;
    std::vector<Triangle> triangles_;
    std::vector<Node> nodes_;
};
}  // namespace et
