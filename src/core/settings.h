#pragma once
#include <filesystem>
#include <array>
#include <string>
#include <vector>

#include "core/ini.h"

namespace et {
struct VideoSettings {
    int width = 0, height = 0;  // 0 = desktop resolution
    bool fullscreen = true, vsync = true;
    int maxFps = 0;  // 0 = unlimited
    float fov4x3 = 65.0f;
    int msaa = 4, anisotropy = 16;
    bool smaa = true;
    float drawDistance = 3000.0f, fogStart = 40.0f, fogEnd = 220.0f;
    float brightness = 1.0f;
    bool hudAlways = true;
    float hudScale = 1.0f, hudMaxAspect = 16.0f / 9.0f;
};
struct CameraSettings {
    float mouseSensitivity = 0.12f;  // degrees per mouse count
    float stickSpeedX = 200.0f, stickSpeedY = 130.0f;  // degrees per second
    float stickDeadzone = 0.15f, stickCurve = 1.6f;
    bool invertX = false, invertY = false;
    float distance = 5.0f, height = 1.0f;
    float minPitch = -70.0f, maxPitch = 55.0f;
    float collisionRadius = 0.2f;
    float easeInRate = 12.0f, easeOutRate = 4.0f;
    float lockRange = 25.0f;  // metres
    float aimDistance = 2.0f, aimShoulder = 0.55f, aimSensitivity = 0.5f, aimFovScale = 0.8f;
};
struct PhysicsSettings {
    int simulationHz = 120;
    // Orig: "PCyp.Move" and the rules around it in Objects/Cyprien.Sco. The original counts what is
    // thrown or falls one and a half times (EvilTwin.exe 0x00423A60), which is worked out here.
    // Speeds, heights and gravity are the original's. By the player's wish he answers faster: the
    // original has accel 3, decel 4 and 2, turnSlow 2, take-off 183 and 50 ms, no jump buffer.
    float runSpeed = 5.0f, minRunSpeed = 0;        // stick fully over; just out of its dead zone
    float accel = 16.0f, accelSnap = 0.5f;         // per second of what is missing; the last bit at once
    float decel = 22.0f, decelSnap = 1.0f;
    float turnSlow = 14.0f, turnFast = 30.0f;       // per second: nearly there; the wrong way round
    float jumpSpeed = 10.35f, gravity = 27.0f, groundGravity = 15.0f, maxFallSpeed = 25.5f;
    float jumpCut = 2.25f, jumpCutTime1 = 0.25f, jumpCutTime2 = 0.35f;  // twice, if the button is up by then
    float takeOffStanding = 0, takeOffRunning = 0;                       // crouches first
    float coyoteTime = 0.120f, jumpBuffer = 0.120f;
    float jumpHeight() const { return jumpSpeed * jumpSpeed / (2 * gravity); }
    float stepHeight = 0.35f;
    bool ledgeGrab = true;      // by himself, when he comes past an edge
    bool edgeStop = true;       // does not slide or creep off an edge
    bool climb = true;  // on the walls made for it; speeds of the original
    float climbSpeed = 0.8f, climbSideSpeed = 1.3f;
    float ledgeRegrabDelay = 0.35f, ledgeReach = 0.5f, ledgeGap = 0.4f;
};
struct SlingshotSettings {
    // Orig: "PBLP.Tir" in Objects/Cyprien.Sco, a shot while aiming: straight on, for 4 s at most
    float minSpeed = 20.0f, maxSpeed = 20.0f, chargeTime = 0.4f, cooldown = 0.12f;
    float gravity = 0.0f, projectileRadius = 0.1f, damage = 10.0f, minChargeDamage = 0.5f;
    float power = 2;       // times the original's, for a shot that is fully drawn
    float knockback = 2.5f;  // m/s, for those who are hit
    std::array<float, 4> ammoDamage{2, 2, 3, 4};  // Vince, Joce, Steph, Dave: times the damage
    int bounces = 0;  // off walls
};
// Cyprien transformed ("SuperCyp"). Speeds in m/s, energy out of 240.
struct SuperSettings {
    // Orig: "SCyp.Move" in Objects/Cyprien.Sco; see PhysicsSettings
    float runSpeed = 7.0f, minRunSpeed = 3.0f, chargeSpeed = 12.5f, minChargeSpeed = 5.0f;
    float accel = 12.0f, accelSnap = 1.0f, decel = 16.0f, decelSnap = 1.5f;  // original: 3 and 1, 2 and 4
    float jumpSpeed = 12.75f, gravity = 30.0f, jumpCutTime1 = 0.2f, jumpCutTime2 = 0.25f;
    float jumpAttackCost = 50.0f, flapCost = 16.0f, flapTime = 0.3f;
    // Orig: EvilTwin.exe 0x004ABC40: one point every 50 (always), 4.16 (death ray) or
    // 6.25 (charging) hundredths of a second. The fireball: at most, 0x004A8FF0.
    float drain = 2.0f, rayCost = 24.0f, chargeCost = 16.0f, fireballCost = 40.0f;
    float fireballSpeed = 20.0f, fireballDamage = 40.0f, fireballRadius = 0.1f;  // Orig: "SCyp.FB.Lnch"
};
struct Settings {
    std::string gameDir, level, language = "Us";
    bool subtitles = true, notebook = true, bossTargets = true, autosave = true, compass = false, invisibleWalls = false;
    int autosaveSeconds = 180;  // at least, between two; new levels and checkpoints do not wait for it
    VideoSettings video;
    CameraSettings camera;
    PhysicsSettings physics;
    SlingshotSettings slingshot;
    SuperSettings super;
    float masterVolume = 0.8f, effectsVolume = 1, musicVolume = 1, speechVolume = 1;
};

struct EnemyDef {
    std::string name = "default";
    float health = 30.0f, contactDamage = 10.0f;
    float hitboxRadius = 0.5f, hitboxHeight = 1.6f, hitboxScale = 1.0f;
    float headMultiplier = 2.0f;
};
struct CombatConfig {
    EnemyDef fallback;
    std::vector<EnemyDef> enemies;
    const EnemyDef& find(std::string_view name) const;
};

Settings readSettings(Ini& ini);       // eviltwin_modern.ini
CombatConfig readCombat(Ini& ini);     // config.ini
// What the Options screen of the menu switches: kept in a file of its own, so that a new
// eviltwin_modern.ini does not undo it. What is there wins.
void readOptions(const std::filesystem::path& folder, Settings& s);
bool storeOptions(const std::filesystem::path& folder, const Settings& s);
}  // namespace et
