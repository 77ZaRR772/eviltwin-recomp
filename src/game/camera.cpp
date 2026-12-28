#include "game/camera.h"

namespace et {
void shapeStick(float& x, float& y, float deadzone, float curve) {
    const float l = std::sqrt(x * x + y * y);
    if (l <= deadzone) { x = y = 0; return; }
    const float t = std::pow(std::min((l - deadzone) / (1 - deadzone), 1.0f), curve);
    x *= t / l;
    y *= t / l;
}

void OrbitCamera::look(const LookInput& in, const CameraSettings& s, bool aiming, float dt) {
    const float k = aiming ? s.aimSensitivity : 1.0f;
    const float dx = (in.mouseX * s.mouseSensitivity + in.stickX * s.stickSpeedX * dt) * k;
    const float dy = (-in.mouseY * s.mouseSensitivity + in.stickY * s.stickSpeedY * dt) * k;
    yaw -= radians(s.invertX ? -dx : dx);
    yaw = std::remainder(yaw, 2 * kPi);
    pitch = std::clamp(pitch + radians(s.invertY ? -dy : dy), radians(s.minPitch), radians(s.maxPitch));
}

void OrbitCamera::face(Vec3 from, Vec3 at, const CameraSettings& s, bool aiming, float dt) {
    const Vec3 to = at - from;
    const float flat = std::hypot(to.x, to.y);
    if (flat < 0.3f) return;
    const float k = expBlend(aiming ? 18.0f : 9.0f, dt);
    yaw = std::remainder(yaw + std::remainder(std::atan2(-to.x, to.y) - yaw, 2 * kPi) * k, 2 * kPi);
    // From behind him a little from above, so that he does not hide it.
    const float want = std::clamp(std::atan2(to.z, flat) - (aiming ? 0.0f : 0.17f), radians(s.minPitch), radians(s.maxPitch));
    pitch += (want - pitch) * k;
}

void OrbitCamera::within(float heading, float most, float dt) {
    const float off = std::remainder(yaw - heading, 2 * kPi);
    if (std::fabs(off) <= most) return;
    yaw = std::remainder(yaw - (off - std::copysign(most, off)) * expBlend(9.0f, dt), 2 * kPi);
}

void OrbitCamera::follow(Vec3 feet, const CameraSettings& s, const CollisionWorld& w, bool aiming, float dt, float closest) {
    aim_ += ((aiming ? 1.0f : 0.0f) - aim_) * expBlend(14.0f, dt);
    fovScale = lerp(1.0f, s.aimFovScale, aim_);
    forward = directionFrom(yaw, pitch);

    // Shoulder offset, itself blocked by walls.
    Vec3 pivot = feet + Vec3{0, 0, s.height};
    const float side = s.aimShoulder * aim_;
    if (std::fabs(side) > 1e-3f) {
        const Vec3 dir = rightFrom(yaw) * (side > 0 ? 1.0f : -1.0f);
        pivot += dir * w.cast(pivot, dir, std::fabs(side), s.collisionRadius).distance;
    }

    const float wanted = lerp(s.distance, s.aimDistance, aim_);
    const float hard = w.cast(pivot, -forward, wanted, s.collisionRadius).distance;
    // A wider probe starts pulling in before the wall is reached, so corners and
    // pillars give a glide instead of a pop. The hard limit prevents clipping.
    const float soft = w.cast(pivot, -forward, wanted, s.collisionRadius * 3).distance;
    const float goal = std::max(std::min(hard, soft), std::min(hard, closest));
    distance += (goal - distance) * expBlend(goal < distance ? s.easeInRate : s.easeOutRate, dt);
    distance = std::min(distance, hard);
    eye = pivot - forward * distance;
}
}  // namespace et
