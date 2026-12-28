#pragma once
#include "core/settings.h"
#include "game/collision.h"

namespace et {
struct LookInput {
    float mouseX = 0, mouseY = 0;  // counts since last frame
    float stickX = 0, stickY = 0;  // after deadzone, -1..1, up positive
};

// Radial deadzone with rescaling and a response curve; diagonals stay circular.
void shapeStick(float& x, float& y, float deadzone, float curve);

// Free orbit camera. Updated once per rendered frame for minimal latency.
class OrbitCamera {
public:
    float yaw = 0, pitch = radians(-12.0f);
    Vec3 eye, forward{0, 1, 0};
    float fovScale = 1;
    float distance = 5;  // current distance after collision

    void look(const LookInput& in, const CameraSettings& s, bool aiming, float dt);
    void face(Vec3 from, Vec3 at, const CameraSettings& s, bool aiming, float dt);  // turns to it
    // `closest`: walls nearby do not pull it in further than this, unless they are in the way.
    void follow(Vec3 feet, const CameraSettings& s, const CollisionWorld& w, bool aiming, float dt, float closest = 0);
    // Turns it, if needed, so that it looks within `most` radians of this heading.
    void within(float heading, float most, float dt);

private:
    float aim_ = 0;
};
}  // namespace et
