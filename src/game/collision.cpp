#include "game/collision.h"

namespace et {
namespace {
constexpr float kSkin = 1e-4f;
bool overlapsAxis(const Aabb& b, Vec3 c, Vec3 h, int a) {
    return c[a] + h[a] > b.min[a] + kSkin && c[a] - h[a] < b.max[a] - kSkin;
}
}  // namespace

RayHit CollisionWorld::cast(Vec3 from, Vec3 dir, float maxDistance, float radius) const {
    RayHit best;
    best.distance = maxDistance;
    for (int i = 0; i < int(boxes.size()); ++i) {
        float t0 = -1e30f, t1 = 1e30f;
        bool miss = false;
        int axis = 0;
        for (int a = 0; a < 3; ++a) {
            const float lo = boxes[i].min[a] - radius, hi = boxes[i].max[a] + radius;
            if (std::fabs(dir[a]) < 1e-8f) {
                if (from[a] < lo || from[a] > hi) miss = true;
                continue;
            }
            float a0 = (lo - from[a]) / dir[a], a1 = (hi - from[a]) / dir[a];
            if (a0 > a1) std::swap(a0, a1);
            if (a0 > t0) { t0 = a0; axis = a; }
            t1 = std::min(t1, a1);
        }
        if (miss || t0 > t1 || t0 < 0 || t0 >= best.distance) continue;
        best = {true, t0, i, {}, -1};
        best.normal[axis] = dir[axis] > 0 ? -1.0f : 1.0f;
    }
    int mover = -1;
    if (const MeshHit h = castMesh(from, dir, best.distance, radius, &mover, true); h.hit) best = {true, h.distance, -1, h.normal, mover};
    return best;
}

int CollisionWorld::slide(Vec3& c, Vec3 h, int axis, float delta) const {
    int hit = -1;
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    for (int i = 0; i < int(boxes.size()); ++i) {
        const Aabb& b = boxes[i];
        if (!overlapsAxis(b, c, h, u) || !overlapsAxis(b, c, h, v)) continue;
        if (delta > 0) {
            const float gap = b.min[axis] - (c[axis] + h[axis]);
            if (gap >= -2 * kSkin && gap < delta) { delta = std::max(gap, 0.0f); hit = i; }
        } else if (delta < 0) {
            const float gap = b.max[axis] - (c[axis] - h[axis]);
            if (gap <= 2 * kSkin && gap > delta) { delta = std::min(gap, 0.0f); hit = i; }
        }
    }
    c[axis] += delta;
    return hit;
}

bool CollisionWorld::overlaps(Vec3 c, Vec3 h) const {
    for (const Aabb& b : boxes)
        if (overlapsAxis(b, c, h, 0) && overlapsAxis(b, c, h, 1) && overlapsAxis(b, c, h, 2)) return true;
    return false;
}

MeshHit CollisionWorld::castMesh(Vec3 from, Vec3 dir, float maxDistance, float radius, int* mover, bool shot) const {
    MeshHit best;
    best.distance = maxDistance;
    if (mover) *mover = -1;
    if (mesh)
        if (const MeshHit h = mesh->cast(from, dir, maxDistance, radius); h.hit) best = h;
    for (std::size_t i = 0; i < movers.size(); ++i)
        if (movers[i].enabled && (shot || !movers[i].shotsOnly))
            if (const MeshHit h = movers[i].mesh->cast(from - movers[i].offset, dir, best.distance, radius); h.hit) {
                best = h;
                if (mover) *mover = int(i);
            }
    return best;
}
CapsuleContacts CollisionWorld::resolve(Vec3& feet, Capsule c) const {
    CapsuleContacts all;
    const auto add = [&](const TriangleMesh& m, Vec3 offset) {
        Vec3 local = feet - offset;
        const CapsuleContacts k = m.resolve(local, c);
        feet = local + offset;
        if (k.ground) { all.ground = true; all.groundNormal = k.groundNormal; }
        if (k.wall) { all.wall = true; all.wallNormal = k.wallNormal; }
        all.climb |= k.climb;
        all.ceiling |= k.ceiling;
    };
    for (const Mover& m : movers)
        if (m.enabled && !m.shotsOnly) add(*m.mesh, m.offset);
    if (mesh) add(*mesh, {});
    return all;
}
bool CollisionWorld::overlaps(Vec3 feet, Capsule c) const {
    if (mesh && mesh->overlaps(feet, c)) return true;
    for (const Mover& m : movers)
        if (m.enabled && !m.shotsOnly && m.mesh->overlaps(feet - m.offset, c)) return true;
    return false;
}
}  // namespace et
