#pragma once
#include <cstdint>
#include <vector>

#include "core/math.h"
#include "original/scene.h"

namespace et {
// Lightning ("FXLT"): jagged ribbons between a node and a point or another node.
// Orig: fnx_core.dll 0x1004FFF0 (shape), 0x1004FC10 (jags), 0x1004F7B0 (curve), 0x10050360 (ribbon);
// EvilTwin.exe 0x0041CA90 (on), 0x0041CAE0 (off), 0x0041D020 (follows its target)
class Bolts {
public:
    Bolts() = default;
    explicit Bolts(const original::Scene& scene);
    int find(std::uint32_t id) const;  // of the effect in the file, or -1
    void startAmbient();               // all that burn from the start
    void on(int bolt) { bolts_[std::size_t(bolt)].on = true; }
    void off(int bolt) { bolts_[std::size_t(bolt)].on = false; }
    static constexpr int kHero = -2;
    void aim(int bolt, int node) { bolts_[std::size_t(bolt)].target = node; }
    void aimAt(int bolt, Vec3 point) { bolts_[std::size_t(bolt)].target = -1; bolts_[std::size_t(bolt)].to = point; }
    // Bends a curved one; it keeps these points until the next call.
    void bend(int bolt, Vec3 first, Vec3 second);
    const std::vector<Vec3>& line(int bolt) const { return bolts_[std::size_t(bolt)].lines.front(); }
    void step(const original::Scene& scene, const Vec3* hero, float dt);  // his feet in cm, or null

    struct Bolt {
        const original::SceneBolt* kind;
        bool on = false;
        int target = -1;
        Vec3 from, to, first, second;          // cm; the last two bend a curved one
        float jitter = 1;                      // until the end point jumps again
        std::vector<std::vector<Vec3>> lines;  // cm
        std::vector<float> wait;               // until a line gets another shape
    };
    const std::vector<Bolt>& all() const { return bolts_; }

    // Two triangles per piece of a line; as many as fit the size of createMesh.
    static std::vector<Vec3> ribbon(const std::vector<Vec3>& line, float halfWidth, bool welded, Vec3 eye);

private:
    void shape(Bolt& b, std::vector<Vec3>& line);
    std::uint32_t random();
    std::vector<Bolt> bolts_;
    std::uint32_t seed_ = 7;
};
}  // namespace et
