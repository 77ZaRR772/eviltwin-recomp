#include "core/settings.h"

#include <fstream>

namespace et {
Settings readSettings(Ini& i) {
    Settings s;
    s.gameDir = i.text("Game", "GameDir", "");
    s.level = i.text("Game", "Level", "");
    s.language = i.text("Game", "Language", s.language);
    s.subtitles = i.boolean("Game", "Subtitles", s.subtitles);
    s.notebook = i.boolean("Game", "NotebookOpens", s.notebook);
    s.autosave = i.boolean("Game", "Autosave", s.autosave);
    s.compass = i.boolean("Game", "Compass", s.compass);
    s.autosaveSeconds = i.integer("Game", "AutosaveSeconds", s.autosaveSeconds, 30, 3600);
    s.invisibleWalls = i.boolean("Game", "InvisibleWalls", s.invisibleWalls);
    s.bossTargets = i.boolean("Game", "BossTargets", s.bossTargets);
    auto& v = s.video;
    v.width = i.integer("Video", "Width", v.width, 0, 16384);
    v.height = i.integer("Video", "Height", v.height, 0, 16384);
    v.fullscreen = i.boolean("Video", "Fullscreen", v.fullscreen);
    v.vsync = i.boolean("Video", "VSync", v.vsync);
    v.maxFps = i.integer("Video", "MaxFPS", v.maxFps, 0, 1000);
    v.fov4x3 = i.number("Video", "FOV", v.fov4x3, 30, 110);
    v.msaa = i.integer("Video", "MSAA", v.msaa, 1, 8);
    v.smaa = i.boolean("Video", "SMAA", v.smaa);
    v.anisotropy = i.integer("Video", "Anisotropy", v.anisotropy, 1, 16);
    v.drawDistance = i.number("Video", "DrawDistance", v.drawDistance, 20, 10000);
    v.fogStart = i.number("Video", "FogStart", v.fogStart, 0, 10000);
    v.fogEnd = i.number("Video", "FogEnd", v.fogEnd, 1, 10000);
    if (v.fogEnd <= v.fogStart) v.fogEnd = v.fogStart + 1.0f;
    v.brightness = i.number("Video", "Brightness", v.brightness, 0.2f, 4);
    v.hudAlways = i.boolean("Video", "HudAlways", v.hudAlways);
    v.hudScale = i.number("Video", "HudScale", v.hudScale, 0.25f, 2);
    v.hudMaxAspect = i.number("Video", "HudMaxAspect", v.hudMaxAspect, 4.0f / 3.0f, 10);

    auto& c = s.camera;
    c.mouseSensitivity = i.number("Camera", "MouseSensitivity", c.mouseSensitivity, 0.001f, 5);
    c.stickSpeedX = i.number("Camera", "StickSpeedX", c.stickSpeedX, 1, 1000);
    c.stickSpeedY = i.number("Camera", "StickSpeedY", c.stickSpeedY, 1, 1000);
    c.stickDeadzone = i.number("Camera", "StickDeadzone", c.stickDeadzone, 0, 0.9f);
    c.stickCurve = i.number("Camera", "StickCurve", c.stickCurve, 0.5f, 4);
    c.invertX = i.boolean("Camera", "InvertX", c.invertX);
    c.invertY = i.boolean("Camera", "InvertY", c.invertY);
    c.distance = i.number("Camera", "Distance", c.distance, 0.5f, 50);
    c.height = i.number("Camera", "Height", c.height, 0, 10);
    c.minPitch = i.number("Camera", "MinPitch", c.minPitch, -85, 0);
    c.maxPitch = i.number("Camera", "MaxPitch", c.maxPitch, 0, 85);
    c.collisionRadius = i.number("Camera", "CollisionRadius", c.collisionRadius, 0.05f, 1);
    c.easeInRate = i.number("Camera", "EaseInRate", c.easeInRate, 0.1f, 100);
    c.easeOutRate = i.number("Camera", "EaseOutRate", c.easeOutRate, 0.1f, 100);
    c.lockRange = i.number("Camera", "LockRange", c.lockRange, 1, 200);
    c.aimDistance = i.number("Camera", "AimDistance", c.aimDistance, 0.5f, 20);
    c.aimShoulder = i.number("Camera", "AimShoulder", c.aimShoulder, -3, 3);
    c.aimSensitivity = i.number("Camera", "AimSensitivity", c.aimSensitivity, 0.05f, 3);
    c.aimFovScale = i.number("Camera", "AimFovScale", c.aimFovScale, 0.3f, 1);

    auto& p = s.physics;
    p.simulationHz = i.integer("Physics", "SimulationHz", p.simulationHz, 30, 480);
    p.runSpeed = i.number("Physics", "RunSpeed", p.runSpeed, 0.1f, 100);
    p.accel = i.number("Physics", "Accel", p.accel, 0.1f, 1000);
    p.accelSnap = i.number("Physics", "AccelSnap", p.accelSnap, 0, 100);
    p.decel = i.number("Physics", "Decel", p.decel, 0.1f, 1000);
    p.decelSnap = i.number("Physics", "DecelSnap", p.decelSnap, 0, 100);
    p.turnSlow = i.number("Physics", "TurnSlow", p.turnSlow, 0.1f, 1000);
    p.turnFast = i.number("Physics", "TurnFast", p.turnFast, 0.1f, 1000);
    p.climbSpeed = i.number("Physics", "ClimbSpeed", p.climbSpeed, 0, 20);
    p.climbSideSpeed = i.number("Physics", "ClimbSideSpeed", p.climbSideSpeed, 0, 20);
    p.jumpSpeed = i.number("Physics", "JumpSpeed", p.jumpSpeed, 0.1f, 100);
    p.gravity = i.number("Physics", "Gravity", p.gravity, 0.1f, 500);
    p.jumpCut = i.number("Physics", "JumpCut", p.jumpCut, 0, 100);
    p.takeOffStanding = i.number("Physics", "TakeOffStandingMs", p.takeOffStanding * 1000, 0, 1000) / 1000;
    p.takeOffRunning = i.number("Physics", "TakeOffRunningMs", p.takeOffRunning * 1000, 0, 1000) / 1000;
    p.maxFallSpeed = i.number("Physics", "MaxFallSpeed", p.maxFallSpeed, 1, 200);
    p.stepHeight = i.number("Physics", "StepHeight", p.stepHeight, 0, 1);
    p.coyoteTime = i.number("Physics", "CoyoteTimeMs", p.coyoteTime * 1000, 0, 1000) / 1000;
    p.jumpBuffer = i.number("Physics", "JumpBufferMs", p.jumpBuffer * 1000, 0, 1000) / 1000;
    p.ledgeGrab = i.boolean("Physics", "LedgeGrab", p.ledgeGrab);
    p.ledgeGap = i.number("Physics", "LedgeGap", p.ledgeGap, 0, 2);
    p.edgeStop = i.boolean("Physics", "EdgeStop", p.edgeStop);
    p.ledgeRegrabDelay = i.number("Physics", "LedgeRegrabMs", p.ledgeRegrabDelay * 1000, 0, 5000) / 1000;
    p.ledgeReach = i.number("Physics", "LedgeReach", p.ledgeReach, 0.05f, 2);

    auto& g = s.slingshot;
    g.minSpeed = i.number("Slingshot", "MinSpeed", g.minSpeed, 1, 500);
    g.maxSpeed = i.number("Slingshot", "MaxSpeed", g.maxSpeed, 1, 500);
    g.chargeTime = i.number("Slingshot", "ChargeTimeMs", g.chargeTime * 1000, 1, 10000) / 1000;
    g.cooldown = i.number("Slingshot", "CooldownMs", g.cooldown * 1000, 0, 10000) / 1000;
    g.gravity = i.number("Slingshot", "Gravity", g.gravity, 0, 100);
    g.projectileRadius = i.number("Slingshot", "ProjectileRadius", g.projectileRadius, 0, 2);
    g.damage = i.number("Slingshot", "Damage", g.damage, 0, 10000);
    g.minChargeDamage = i.number("Slingshot", "MinChargeDamage", g.minChargeDamage, 0, 1);
    g.power = i.number("Slingshot", "Power", g.power, 0.1f, 20);
    g.knockback = i.number("Slingshot", "Knockback", g.knockback, 0, 20);

    constexpr const char* ammo[4] = {"VinceDamage", "JoceDamage", "StephDamage", "DaveDamage"};
    for (std::size_t k = 0; k < 4; ++k) g.ammoDamage[k] = i.number("Slingshot", ammo[k], g.ammoDamage[k], 0, 100);

    auto& u = s.super;
    u.runSpeed = i.number("Super", "RunSpeed", u.runSpeed, 0.1f, 100);
    u.accel = i.number("Super", "Accel", u.accel, 0.1f, 1000);
    u.decel = i.number("Super", "Decel", u.decel, 0.1f, 1000);
    u.jumpSpeed = i.number("Super", "JumpSpeed", u.jumpSpeed, 0.1f, 100);
    u.gravity = i.number("Super", "Gravity", u.gravity, 0.1f, 500);
    u.chargeSpeed = i.number("Super", "ChargeSpeed", u.chargeSpeed, 0.1f, 100);
    u.jumpAttackCost = i.number("Super", "SuperJumpCost", u.jumpAttackCost, 0, 240);
    u.flapCost = i.number("Super", "FlapCost", u.flapCost, 0, 240);
    u.flapTime = i.number("Super", "FlapTimeMs", u.flapTime * 1000, 0, 5000) / 1000;
    u.drain = i.number("Super", "Drain", u.drain, 0, 240);
    u.rayCost = i.number("Super", "DeathRayCost", u.rayCost, 0, 240);
    u.chargeCost = i.number("Super", "ChargeCost", u.chargeCost, 0, 240);
    u.fireballCost = i.number("Super", "FireballCost", u.fireballCost, 0, 240);
    u.fireballSpeed = i.number("Super", "FireballSpeed", u.fireballSpeed, 1, 200);
    u.fireballDamage = i.number("Super", "FireballDamage", u.fireballDamage, 0, 10000);
    u.fireballRadius = i.number("Super", "FireballRadius", u.fireballRadius, 0, 2);

    s.masterVolume = i.number("Audio", "MasterVolume", s.masterVolume, 0, 1);
    s.effectsVolume = i.number("Audio", "EffectsVolume", s.effectsVolume, 0, 2);
    s.musicVolume = i.number("Audio", "MusicVolume", s.musicVolume, 0, 2);
    s.speechVolume = i.number("Audio", "SpeechVolume", s.speechVolume, 0, 2);
    return s;
}

const EnemyDef& CombatConfig::find(std::string_view name) const {
    const std::string n = toLower(name);
    for (const auto& e : enemies)
        if (e.name == n) return e;
    return fallback;
}

CombatConfig readCombat(Ini& ini) {
    const auto read = [&](const std::string& section, EnemyDef d) {
        d.health = ini.number(section, "Health", d.health, 1, 1e6f);
        d.contactDamage = ini.number(section, "ContactDamage", d.contactDamage, 0, 1e6f);
        d.hitboxRadius = ini.number(section, "HitboxRadius", d.hitboxRadius, 0.01f, 100);
        d.hitboxHeight = ini.number(section, "HitboxHeight", d.hitboxHeight, 0.01f, 100);
        d.hitboxScale = ini.number(section, "HitboxScale", d.hitboxScale, 0.1f, 10);
        d.headMultiplier = ini.number(section, "HeadMultiplier", d.headMultiplier, 0, 100);
        return d;
    };
    CombatConfig c;
    c.fallback = read("enemy.default", {});
    for (const std::string& s : ini.sections())
        if (s.rfind("enemy.", 0) == 0 && s != "enemy.default") {
            EnemyDef d = read(s, c.fallback);  // unspecified keys inherit from default
            d.name = s.substr(6);
            c.enemies.push_back(d);
        }
    return c;
}
void readOptions(const std::filesystem::path& folder, Settings& s) {
    Ini i = Ini::load(folder / "eviltwin_options.ini");
    VideoSettings& v = s.video;
    v.msaa = i.integer("Options", "MSAA", v.msaa, 1, 8);
    v.smaa = i.boolean("Options", "SMAA", v.smaa);
    v.fullscreen = i.boolean("Options", "Fullscreen", v.fullscreen);
    v.width = i.integer("Options", "Width", v.width, 0, 16384);
    v.height = i.integer("Options", "Height", v.height, 0, 16384);
    s.compass = i.boolean("Options", "CompassStrip", s.compass);  // not "Compass": it was on by itself once
    s.autosave = i.boolean("Options", "Autosave", s.autosave);
    v.vsync = i.boolean("Options", "VSync", v.vsync);
    s.language = i.text("Options", "Language", s.language);
    s.subtitles = i.boolean("Options", "Subtitles", s.subtitles);
}
bool storeOptions(const std::filesystem::path& folder, const Settings& s) {
    std::ofstream out(folder / "eviltwin_options.ini", std::ios::binary | std::ios::trunc);
    const VideoSettings& v = s.video;
    out << "; set in the menu under Graphical Options\n[Options]\nMSAA = " << v.msaa << "\nSMAA = " << int(v.smaa) << "\nFullscreen = " << int(v.fullscreen)
        << "\nWidth = " << v.width << "\nHeight = " << v.height << "\nCompassStrip = " << int(s.compass) << "\nAutosave = " << int(s.autosave)
        << "\nVSync = " << int(v.vsync) << "\nLanguage = " << s.language << "\nSubtitles = " << int(s.subtitles) << "\n";
    out.close();
    return bool(out);
}
}  // namespace et
