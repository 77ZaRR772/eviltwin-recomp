// Movement rules of the original "CMVT" (Mouvement) object, plus versions that
// behave the same at every frame rate. Field offsets refer to the CMVT object.
#pragma once
#include <cmath>

namespace et::original {
// Orig: EvilTwin.exe 0x004042B0 initialises the frame time to 0.025 s (40 FPS).
inline constexpr float kReferenceDt = 0.025f;

// Orig: EvilTwin.exe 0x00405880. The original already scales by a variable delta
// time; below 20 FPS it pretends the frame took 0.05 s, i.e. the game slows down.
inline float clampFrameTime(float dt) { return 1.0f / dt < 20.0f ? 0.05f : dt; }

struct GroundSpeed {
    float target = 0;        // +0x344
    float current = 0;       // +0x348
    float maximum = 0;       // +0x34C (inferred name)
    bool accelEnabled = true, decelEnabled = true;       // +0x358, +0x35C
    float accelThreshold = 0, decelThreshold = 0;        // +0x36C, +0x370
    float accelRate = 0, decelRate = 0;                  // +0x374, +0x378

    enum class Phase { Direct, Accelerating, Decelerating };
    Phase phase() const {
        const float diff = target - current;
        if (diff > accelThreshold && accelEnabled) return Phase::Accelerating;
        if (diff < decelThreshold && decelEnabled && maximum - current > decelThreshold)
            return Phase::Decelerating;
        return Phase::Direct;
    }
    // Orig: EvilTwin.exe 0x00423060 (grounded branch). Explicit Euler, so the
    // acceleration curve depends on the frame rate.
    void stepOriginal(float dt) {
        const float diff = target - current;
        switch (phase()) {
            case Phase::Accelerating: current += accelRate * dt * diff; break;
            case Phase::Decelerating: current += decelRate * dt * diff; break;
            case Phase::Direct: current = target; break;
        }
    }
    // Same curve as the original at kReferenceDt, at any frame rate.
    void step(float dt) {
        const Phase p = phase();
        if (p == Phase::Direct) { current = target; return; }
        const float k = (p == Phase::Accelerating ? accelRate : decelRate) * kReferenceDt;
        const float keep = k >= 1.0f ? 0.0f : std::pow(1.0f - k, dt / kReferenceDt);
        current += (target - current) * (1.0f - keep);
    }
};

// Orig: EvilTwin.exe 0x00423060 multiplies the slide velocity by the ground
// material's factor (+0x98) once per FRAME, without delta time: at 144 FPS sliding
// stops 3.6x sooner than at 40 FPS. This converts the factor to elapsed time.
inline float slideDamping(float perFrameFactor, float dt) {
    return std::pow(perFrameFactor, dt / kReferenceDt);
}
}  // namespace et::original
