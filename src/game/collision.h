#pragma once
#include <memory>
#include <vector>

#include "game/triangle_mesh.h"

namespace et {
struct Aabb { Vec3 min, max; };

struct RayHit {
    bool hit = false;
    float distance = 0;
    int box = -1;
    Vec3 normal;
    int mover = -1;  // index in CollisionWorld::movers
};

// What the game moves through: the collision mesh of an original level, or the
// boxes of the test level.
class CollisionWorld {
public:
    std::vector<Aabb> boxes;
    std::shared_ptr<const TriangleMesh> mesh;
    // Lifts, doors and the like: a mesh that moves as a whole. `mesh` holds the turned
    // shape, so only the offset is added; `turn` is how it got there from its place
    // at the start (for carrying the player along).
    struct Mover {
        std::shared_ptr<const TriangleMesh> mesh;
        Vec3 offset;
        bool enabled = true;
        int node = -1;  // in the scene
        Mat4 turn = Mat4::identity();
        bool shotsOnly = false;  // shots strike it, bodies pass through it
        Mat4 motion() const { return turn * Mat4::scaleTranslate({1, 1, 1}, offset); }
    };
    std::vector<Mover> movers;

    // Swept sphere, conservatively treated as a ray against boxes grown by radius.
    // Boxes that already overlap the start point are ignored.
    RayHit cast(Vec3 from, Vec3 dir, float maxDistance, float radius) const;
    // Moves a box centre along one axis; returns the index of the blocking box or -1.
    int slide(Vec3& centre, Vec3 half, int axis, float delta) const;
    bool overlaps(Vec3 centre, Vec3 half) const;

    // The same operations as TriangleMesh, for `mesh` and `movers` together.
    MeshHit castMesh(Vec3 from, Vec3 dir, float maxDistance, float radius, int* mover = nullptr, bool shot = false) const;
    CapsuleContacts resolve(Vec3& feet, Capsule c) const;
    bool overlaps(Vec3 feet, Capsule c) const;
};
}  // namespace et
