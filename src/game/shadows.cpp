#include "game/shadows.h"

#include <algorithm>
#include <cmath>

#include "game/level.h"

namespace et {
using original::fourcc;

float Shadows::Shadow::size(float drop) const {
    return height > 0 && drop < height ? far + (near - far) * (height - drop) / height : far;
}

Shadows::Shadows(const original::LogicData& logic, const original::Scene& scene) {
    constexpr std::uint32_t mover = fourcc("CMV\xD4"), values = fourcc("asha");
    for (const original::LogicObject& o : logic.objects) {
        if (o.type != 13) continue;
        Shadow s;
        s.node = scene.findAttached(o.reference(fourcc("CMS\xC8")));
        if (s.node < 0) continue;
        s.far = o.f32(values, 0);
        s.near = o.f32(values, 1);
        s.height = o.f32(values, 2);
        if (const auto m = logic.parts.find({mover, o.reference(mover)}); m != logic.parts.end())
            if (const std::uint32_t root = m->second.u32(fourcc("PRUN"), 0))
                for (std::size_t i = 0; i < scene.nodes.size(); ++i)
                    if (scene.nodes[i].id == root) s.owner = int(i);
        all_.push_back(s);
    }
    // The spot of a bonus hangs on the bonus and keeps its size. Orig: EvilTwin.exe 0x004833C0
    for (const original::SceneBonus& b : scene.bonuses)
        for (std::size_t i = 0; i < scene.nodes.size(); ++i)
            if (scene.nodes[i].parent == b.node && scene.nodes[i].name.starts_with("B.ombre") && !find(int(i))) {
                Shadow s;
                s.node = int(i);
                s.owner = b.node;
                s.bonus = true;
                all_.push_back(s);
            }
}
const Shadows::Shadow* Shadows::find(int node) const {
    const auto i = std::find_if(all_.begin(), all_.end(), [&](const Shadow& s) { return s.node == node; });
    return i == all_.end() ? nullptr : &*i;
}

bool Shadows::place(const Shadow& s, Vec3 at, const CollisionWorld& ground, Mat4& out) {
    constexpr float kLift = 0.01f, kReach = 100;  // metres. Orig: 0x004DC378, 0x004DF178
    constexpr float kStart = 0.3f;                // own value: feet may sink into a slope a little
    const MeshHit hit = ground.castMesh(at + Vec3{0, 0, kStart}, {0, 0, -1}, kReach, 0);
    if (!hit.hit) return false;
    const float drop = std::max(0.0f, hit.distance - kStart);
    const float size = s.size(drop / kMetresPerUnit) * kMetresPerUnit;
    const Vec3 up = hit.normal, on = at + Vec3{0, 0, kStart - hit.distance} + up * kLift;
    const Vec3 x = normalize(std::fabs(up.x) < 0.9f ? cross({0, 1, 0}, up) : cross({0, 0, 1}, up)), y = cross(up, x);
    out = Mat4::identity();
    const Vec3 rows[4] = {x * size, y * size, up * size, on};
    for (int r = 0; r < 4; ++r) {
        out.m[r][0] = rows[r].x;
        out.m[r][1] = rows[r].y;
        out.m[r][2] = rows[r].z;
    }
    return true;
}
}  // namespace et
