#include "game/iris.h"

namespace et {
Iris::Iris(const original::Scene& scene, const std::vector<original::AnimationSet>& sets) {
    for (const original::AnimationSet& s : sets) {
        const int clip = s.findClip("I_FadeOut");
        if (clip < 0) continue;
        for (const original::SceneMesh& m : scene.meshes)
            for (std::size_t t = 0; t < s.targets.size(); ++t) {
                if (scene.nodes[std::size_t(m.node)].id != s.targets[t]) continue;
                for (const std::uint32_t i : m.indices) corners_.push_back(m.vertices[i].position);
                target_ = int(t);
            }
        set_ = s;
        clip_ = clip;
        break;
    }
}
std::vector<Iris::Triangle> Iris::triangles(float closed) const {
    std::vector<Triangle> out;
    if (corners_.empty()) return out;
    original::Pose pose;
    set_.sample(set_.clips[std::size_t(clip_)].animation, 1 + 27 * std::clamp(closed, 0.0f, 1.0f), pose);
    const original::NodePose& p = pose[std::size_t(target_)];
    const Mat4 turn = original::rotationMatrix(p.rotation);
    for (std::size_t i = 0; i + 2 < corners_.size(); i += 3) {
        Triangle t;
        for (std::size_t k = 0; k < 3; ++k) {
            const Vec3 c = corners_[i + k];
            const Vec3 v = transformVector({c.x * p.scale.x, c.y * p.scale.y, c.z * p.scale.z}, turn);
            t[k] = {v.x, v.z};
        }
        out.push_back(t);
    }
    return out;
}
}  // namespace et
