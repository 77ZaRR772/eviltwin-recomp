#pragma once
#include "core/settings.h"
#include "game/collision.h"

#include <utility>

namespace et {
struct PlayerInput {
    Vec3 move;  // world space, horizontal, length 0..1
    bool jumpPressed = false, jumpHeld = false;
    bool dropPressed = false;
    bool strafes = false;     // keeps facing the same way
    Vec3 ahead;               // of the camera; zero: not known
    bool hover = false;       // stays at this height
    bool steers = true;       // off: keeps going the way he goes
    Vec3 force;    // m/s2, on top of gravity: wind, water, a jet of steam
    Vec3 carried;  // m/s: a conveyor belt
};

class Player {
public:
    enum class State { Ground, Air, Hanging, Climbing, OnWall };  // Climbing: over an edge
    static constexpr float kRadius = 0.28f, kHeight = 1.1f;  // the original model is 1.07 m tall

    Vec3 position, previous;  // feet; `previous` is for render interpolation
    Vec3 velocity;
    float facing = 0;
    State state = State::Air;

    int platform() const { return platform_; }  // index in CollisionWorld::movers, or -1
    int jumps() const { return jumps_; }        // counts take-offs

    bool held() const { return state == State::Hanging || state == State::Climbing || state == State::OnWall; }
    Vec3 climbing() const { return climbing_; }  // on a wall: to the right and up, -1..1
    void letGo();  // of the wall or the edge

    void teleport(Vec3 p);
    void placed(Vec3 position, float dt);  // by a film: he stands or walks there, whatever is below him
    void launch(float speed);                // thrown up
    void push(Vec3 speed);                   // a blow: on top of his own speed, until he stands again
    void halt();                             // stands still at once
    bool crouching() const { return takeOff_ > 0; }  // about to jump
    // Fell as fast as he can and is down on something hard; true once.
    bool takeHardLanding() { return std::exchange(hardLanding_, false); }
    bool braking() const { return state == State::Ground && braking_; }  // slides to a stop
    void step(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w, float dt);
    Vec3 interpolated(float alpha) const {
        Vec3 p = lerp(previous, position, alpha);
        p.z += lerp(previousStepOffset_, stepOffset_, alpha);
        return p;
    }

private:
    void moveBoxes(const CollisionWorld& w, const PlayerInput& in, const PhysicsSettings& s, float dz, float dt);
    void moveMesh(const CollisionWorld& w, const PlayerInput& in, const PhysicsSettings& s, float dz, float dt);
    void grabWall(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w, Vec3 intoWall, float dt);
    void climbWall(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w, float dt);
    bool findLedge(const CollisionWorld& w, Vec3 intoWall, float gap, float reach, Vec3& at, Vec3& stand, int* mover = nullptr) const;
    void grabMesh(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w);
    bool wantsGrab(const PlayerInput& in, const PhysicsSettings& s, Vec3 intoWall) const;
    bool clears(float edge, const PhysicsSettings& s) const;  // will he get his feet above it?
    // `mover`: what he hangs from, if that moves; he goes with it.
    void hang(Vec3 at, Vec3 stand, Vec3 intoWall, const CollisionWorld* w = nullptr, int mover = -1);
    void move(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w, float dt);
    void tryGrab(const PlayerInput& in, const PhysicsSettings& s, const CollisionWorld& w,
                 int box, Vec3 intoWall);
    void turn(Vec3 towards, const PhysicsSettings& s, float dt);
    void setOff(const PhysicsSettings& s);
    float speed_ = 0, heading_ = 0;  // his own, and which way it goes
    Vec3 inertia_;                   // what he was thrown with, horizontal
    bool braking_ = false, hardLanding_ = false;
    float turnClock_ = 0;
    float takeOff_ = 0, jumpAge_ = 9;
    int cuts_ = 2;
    Vec3 off_{};     // away from the narrow strip that he slides off
    float slip_ = 0;
    float held_ = 0;     // how long he has been falling without coming down
    bool wedged_ = false;  // stuck between faces too steep to stand on: they count as a floor
    float coyote_ = 0, buffer_ = 0, contact_ = 0, regrab_ = 0, climb_ = 0;
    float stepOffset_ = 0, previousStepOffset_ = 0;  // hides the jolt of stair steps
    int platform_ = -1, jumps_ = 0;
    Mat4 platformMotion_ = Mat4::identity();
    bool fromWall_ = false;  // came to hang by climbing
    float hung_ = 0;
    Vec3 climbing_;
    Vec3 wall_, stand_, climbFrom_, climbTo_;
};
}  // namespace et
