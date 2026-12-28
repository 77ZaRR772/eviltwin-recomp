#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

#include "assets/disc_image.h"
#include "assets/disc_install.h"
#include "assets/find_game.h"
#include "assets/vfs.h"
#include "core/fixed_step.h"
#include "core/mixer.h"
#include "core/view_math.h"
#include "game/invisible_walls.h"
#include "game/boss.h"
#include "game/hero_animator.h"
#include "game/hero_effects.h"
#include "game/traps.h"
#include "game/inventory.h"
#include "game/minigame.h"
#include "game/level.h"
#include "game/menu.h"
#include "game/camera.h"
#include "game/combat.h"
#include "game/hero_moves.h"
#include "game/player.h"
#include "game/shot_effects.h"
#include "game/sounds.h"
#include "original/animation.h"
#include "original/font.h"
#include "original/scene.h"
#include "original/bfile.h"
#include "original/bracket_config.h"
#include "original/movement.h"

using namespace et;
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); } } while (0)
static bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }

static CollisionWorld flat() { CollisionWorld w; w.boxes.push_back({{-50, -50, -1}, {50, 50, 0}}); return w; }
static Player grounded(const CollisionWorld& w, const PhysicsSettings& s) {
    Player p;
    p.teleport({0, 0, 0.01f});
    for (int i = 0; i < 20; ++i) p.step({}, s, w, 1 / 120.0f);
    return p;
}
static float jumpApex(int hz, bool hold) {
    PhysicsSettings s;
    const auto w = flat();
    Player p = grounded(w, s);
    float top = 0;
    for (int i = 0; i < hz * 2; ++i) {
        PlayerInput in;
        in.jumpPressed = i == 0;
        in.jumpHeld = hold || i < hz / 20;
        p.step(in, s, w, 1.0f / float(hz));
        top = std::max(top, p.position.z);
    }
    return top;
}

static void testConfig() {
    Ini ini = Ini::parse("\xEF\xBB\xBF[A]\r\nX = 1,5 ; note\nY=999\nbad\nZ=abc\n[enemy.Foo]\nHealth=5\n");
    CHECK(near(ini.number("a", "x", 0, 0, 10), 1.5f));
    CHECK(near(ini.number("a", "y", 0, 0, 10), 10));
    CHECK(near(ini.number("a", "z", 7, 0, 10), 7));
    CHECK(ini.warnings().size() == 3);
    const CombatConfig c = readCombat(ini);
    CHECK(near(c.find("FOO").health, 5) && near(c.find("foo").hitboxRadius, c.fallback.hitboxRadius));
    CHECK(c.find("unknown").name == "default");

    // The shipped files must have no typos and match the built-in defaults.
    bool found = false;
    Ini shipped = Ini::load(std::filesystem::path(ET_CONFIG_DIR) / "eviltwin_modern.ini", &found);
    const Settings a = readSettings(shipped), d;
    CHECK(found && shipped.unusedKeys().empty() && shipped.warnings().empty());
    CHECK(near(a.physics.coyoteTime, 0.12f) && near(a.physics.coyoteTime, d.physics.coyoteTime));
    CHECK(near(a.camera.distance, d.camera.distance) && a.video.msaa == d.video.msaa);
    CHECK(a.physics.ledgeGrab && near(a.physics.accel, d.physics.accel) && near(a.super.decel, d.super.decel) && near(a.slingshot.chargeTime, d.slingshot.chargeTime));
    Ini combat = Ini::load(std::filesystem::path(ET_CONFIG_DIR) / "config.ini", &found);
    CHECK(near(readCombat(combat).fallback.hitboxScale, 1.0f) && combat.unusedKeys().empty());
}

static void testTiming() {
    for (int fps : {30, 60, 120, 144, 240}) {
        FixedStep f(120);
        int n = 0;
        for (int i = 0; i < fps * 10; ++i) { n += f.advance(1.0 / fps); CHECK(f.alpha() >= 0 && f.alpha() <= 1); }
        CHECK(std::abs(n - 1200) <= 1);
    }
    FixedStep f(120);
    CHECK(f.advance(5.0) == 12);  // stall is capped at 0.1 s
}

static void testView() {
    const float v = verticalFovFrom4x3(radians(65));
    CHECK(near(degrees(horizontalFov(v, 4 / 3.0f)), 65, 0.01f));
    CHECK(near(degrees(horizontalFov(v, 16 / 9.0f)), 80.7f, 0.1f));
    const HudLayout uw(3440, 1440, 1, 16 / 9.0f);
    const Rect l = uw.map({0, 0, 10, 10}, HudAnchor::Left), r = uw.map({630, 470, 10, 10}, HudAnchor::Right);
    CHECK(near(l.x, 440) && near(l.w, 30) && near(l.h, 30));
    CHECK(near(r.x + r.w, 3000) && near(r.y + r.h, 1440));
    const HudLayout classic(640, 480, 1, 16 / 9.0f);
    for (auto a : {HudAnchor::Left, HudAnchor::Center, HudAnchor::Right})
        CHECK(near(classic.map({100, 50, 10, 10}, a).x, 100));  // identical to the original at 640x480
    const Mat4 p = Mat4::perspectiveReversedZ(v, 1.5f, 0.1f, 400);
    const auto depth = [&](float z) { return (z * p.m[2][2] + p.m[3][2]) / z; };
    CHECK(near(depth(0.1f), 1) && near(depth(400), 0) && depth(200.01f) < depth(200.0f));
    // A point to the camera's right must land on the right of the screen.
    const Mat4 look = Mat4::lookTo({}, directionFrom(0.7f, 0.2f));
    const Vec3 q = rightFrom(0.7f);
    CHECK(q.x * look.m[0][0] + q.y * look.m[1][0] + q.z * look.m[2][0] > 0.99f);
}

static void testPlayer() {
    PhysicsSettings s;
    const auto w = flat();
    for (int hz : {30, 60, 120, 240}) CHECK(near(jumpApex(hz, true), s.jumpHeight(), 0.04f));
    CHECK(near(s.jumpHeight(), 1.98f, 0.01f));  // measured in a recording of the original
    CHECK(jumpApex(120, false) < s.jumpHeight() * 0.95f);

    // Starting, stopping and turning, as in the original.
    {
        Player r = grounded(w, s);
        PlayerInput go;
        go.move = {0, 1, 0};
        const auto wait = [&](auto done) { int n = 0; while (!done() && n < 1200) { r.step(go, s, w, 1 / 120.0f); ++n; } return float(n) / 120; };
        CHECK(near(wait([&] { return length(r.velocity) >= 5; }), std::log(10.0f) / s.accel, 0.03f));
        go.move = {};
        r.step(go, s, w, 1 / 120.0f);
        CHECK(r.braking());
        CHECK(near(wait([&] { return length(r.velocity) == 0; }), std::log(5.0f) / s.decel, 0.03f) && !r.braking());
        go.move = {1, 0, 0};
        CHECK(wait([&] { return std::cos(r.facing + kPi / 2) > 0.9f; }) < 0.25f);
        for (int i = 0; i < 240; ++i) r.step(go, s, w, 1 / 120.0f);
        const float x = r.position.x;
        go.move = {-1, 0, 0};
        wait([&] { return length(r.velocity) == 0; });
        CHECK(r.position.x > x + 0.1f);  // slides on before he goes back
        wait([&] { return r.velocity.x < -4.9f; });
        CHECK(near(std::cos(r.facing - kPi / 2), 1, 0.01f));
        r.push({0, 3.75f, 5.25f});  // a blow
        go.move = {};
        r.step(go, s, w, 1 / 120.0f);
        CHECK(r.state == Player::State::Air && near(r.velocity.y, 3.75f));
        wait([&] { return r.state == Player::State::Ground; });
        r.step(go, s, w, 1 / 120.0f);
        CHECK(near(r.velocity.y, 0));
    }

    // Coyote time: run off an edge and jump late.
    const auto lateJump = [&](float delay) {
        CollisionWorld edge;
        edge.boxes.push_back({{-5, -5, 4}, {5, 5, 5}});
        Player p;
        p.teleport({0, 4.9f, 5.0f});
        PlayerInput in;
        in.move = {0, 1, 0};
        while (p.state != Player::State::Ground) p.step(in, s, edge, 1 / 120.0f);
        while (p.state == Player::State::Ground) p.step(in, s, edge, 1 / 120.0f);
        for (int i = 0; i < int(delay * 120); ++i) p.step(in, s, edge, 1 / 120.0f);
        in.jumpPressed = in.jumpHeld = true;
        PhysicsSettings t = s;
        t.takeOffRunning = 0;
        p.step(in, t, edge, 1 / 120.0f);
        return p.velocity.z > 0;
    };
    CHECK(lateJump(0.1f));
    CHECK(!lateJump(0.14f));

    // Jump buffer: press shortly before landing.
    const auto earlyJump = [&](float lead) {
        PhysicsSettings t = s;
        t.jumpBuffer = 0.12f;
        t.takeOffStanding = 0;
        Player p;
        p.teleport({0, 0, 2});
        bool pressed = false;
        for (int i = 0; i < 240; ++i) {
            PlayerInput in;
            const float untilLand = p.velocity.z < 0 ? p.position.z / -p.velocity.z : 9;
            in.jumpPressed = !pressed && untilLand < lead;
            pressed |= in.jumpPressed;
            in.jumpHeld = true;
            p.step(in, t, w, 1 / 120.0f);
            if (p.velocity.z > 0) return true;
        }
        return false;
    };
    CHECK(earlyJump(0.10f));
    CHECK(!earlyJump(0.20f));

    // Ledge grabs need intent.
    CollisionWorld wall = flat();
    wall.boxes.push_back({{-5, 1, 0}, {5, 5, 3}});
    const auto falls = [&](Vec3 move, bool grabs, bool jumpAfter = false) {
        PhysicsSettings t = s;
        t.ledgeGrab = grabs;
        Player p;
        p.teleport({0, 0.6f, 2.2f});
        PlayerInput in;
        in.move = move;
        for (int i = 0; i < 120 && p.state != Player::State::Hanging; ++i) p.step(in, t, wall, 1 / 120.0f);
        if (jumpAfter) {
            in.jumpPressed = true;
            for (int i = 0; i < 90; ++i) { p.step(in, t, wall, 1 / 120.0f); in.jumpPressed = false; }
        }
        return p;
    };
    CHECK(falls({0, 1, 0}, true).state == Player::State::Hanging);
    CHECK(falls({0.6f, 0.6f, 0}, true).state == Player::State::Hanging);
    CHECK(falls({0.95f, 0.3f, 0}, true).state != Player::State::Hanging);
    CHECK(falls({0, 1, 0}, false).state != Player::State::Hanging);
    CHECK(near(falls({0, 1, 0}, true, true).position.z, 3, 0.02f));

    // No tunnelling, even at absurd speed and low rate.
    s.runSpeed = 100;
    s.accelSnap = 100;
    Player p = grounded(w, s);
    PlayerInput in;
    in.move = {0, 1, 0};
    for (int i = 0; i < 60; ++i) p.step(in, s, wall, 1 / 30.0f);
    CHECK(p.position.y < 1);
}

static void testCamera() {
    float x = 0.1f, y = 0.05f;
    shapeStick(x, y, 0.15f, 1.6f);
    CHECK(x == 0 && y == 0);
    x = 1; y = 0;
    shapeStick(x, y, 0.15f, 1.6f);
    CHECK(near(x, 1));

    CameraSettings s;
    float reference = 0;
    for (int fps : {30, 60, 144}) {
        OrbitCamera c;
        c.distance = 1;
        for (int i = 0; i < fps; ++i) {
            c.look({0, 0, 0.5f, 0.1f}, s, false, 1.0f / float(fps));
            c.follow({0, 0, 0}, s, {}, false, 1.0f / float(fps));
        }
        CHECK(near(degrees(c.yaw), -100, 0.1f));
        if (fps == 30) reference = c.distance;
        CHECK(near(c.distance, reference, 0.01f));
    }
    // Walk along a wall while turning: the camera may never end up inside it.
    CollisionWorld w = flat();
    w.boxes.push_back({{-20, -2, 0}, {20, -1, 6}});
    OrbitCamera c;
    for (int i = 0; i < 600; ++i) {
        c.look({7, 0, 0, 0}, s, i % 200 > 100, 1 / 60.0f);
        c.follow({-5 + float(i) * 0.01f, 0, 0}, s, w, i % 200 > 100, 1 / 60.0f);
        CHECK(!w.overlaps(c.eye, {0.15f, 0.15f, 0.15f}));
    }
}

static void testExactHit() {
    Enemy e;
    e.health = 1;
    e.feet = {0, 10, 0};
    CHECK(rayEnemy(e, {0.4f, 0, 1}, {0, 1, 0}, 20, 0.05f) > 0);
    e.skin = std::make_shared<const TriangleMesh>(std::vector<Vec3>{{-0.2f, 0, 0}, {0.2f, 0, 0}, {0, 0, 2}}, std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}});
    CHECK(rayEnemy(e, {0.4f, 0, 1}, {0, 1, 0}, 20, 0.05f) < 0);  // beside what is drawn
    CHECK(near(rayEnemy(e, {0, 0, 1}, {0, 1, 0}, 20, 0), 10, 0.01f));
}
static void testInvisibleWalls() {
    std::vector<Vec3> v;
    std::vector<std::array<std::uint32_t, 3>> t;
    const auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        const auto n = std::uint32_t(v.size());
        for (const Vec3 p : {a, b, c, d}) v.push_back(p);
        t.push_back({n, n + 1, n + 2});
        t.push_back({n, n + 2, n + 3});
    };
    quad({0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0});       // a floor
    const TriangleMesh bare(v, t);
    quad({0, 0, 0}, {0, 10, 0}, {0, 10, 2}, {0, 0, 2});         // nothing behind it
    quad({10, 0, 0}, {10, 10, 0}, {10, 10, 2}, {10, 0, 2});     // keeps him from another floor
    quad({14, 0, -30}, {24, 0, -30}, {24, 10, -30}, {14, 10, -30});
    quad({0, 0, 0}, {10, 0, 0}, {10, 0, 2}, {0, 0, 2});         // can be climbed
    Surfaces climb(t.size(), 0);
    climb[8] = climb[9] = kClimbs;
    const std::vector<bool> gone = needlessWalls(v, t, climb, bare);
    CHECK(!gone[0] && !gone[1] && gone[2] && gone[3] && !gone[4] && !gone[5] && !gone[6] && !gone[8] && !gone[9]);
    const TriangleMesh fence({{0, 0, 0}, {0, 10, 0}, {0, 10, 2}, {0, 0, 2}}, {{0, 1, 2}, {0, 2, 3}});
    CHECK(!needlessWalls(v, t, climb, fence)[2]);               // it can be seen
}
static void testLockOn() {
    CollisionWorld w = flat();
    w.boxes.push_back({{3, 8, 0}, {6, 9, 5}});
    std::vector<LockTarget> all{{1, {0, 10, 1}}, {2, {-4, 10, 1}}, {3, {5, 12, 1}}, {4, {0, -5, 1}}};
    const Vec3 eye{0, 0, 1}, ahead{0, 1, 0};
    LockOn l;
    l.toggle(eye, ahead, all, w, 25);
    CHECK(l.active() && l.key() == 1);
    l.next(1, eye, all, w, 25);
    CHECK(l.key() == 1);  // the one on the right is behind a wall
    l.next(-1, eye, all, w, 25);
    CHECK(l.key() == 2);
    for (int i = 0; i < 60; ++i) { all[1].at.y += 0.05f; l.step(eye, all, w, 25, 1 / 60.0f); }
    CHECK(l.ahead(eye, 20).y > l.at().y + 0.5f);
    OrbitCamera c;
    for (int i = 0; i < 60; ++i) c.face(eye, l.at(), {}, true, 1 / 60.0f);
    const Vec3 to = directionFrom(c.yaw, c.pitch);
    CHECK(dot(to, normalize(l.at() - eye)) > 0.999f);
    all.erase(all.begin() + 1);
    l.step(eye, all, w, 25, 1 / 60.0f);
    CHECK(!l.active());
    l.toggle(eye, {1, 0, 0}, all, w, 25);
    CHECK(!l.active());
}
static void testCombat() {
    for (float d : {5.0f, 15.0f, 30.0f}) {
        const Vec3 target{0, d, 1.5f}, dir = ballisticDirection({}, target, 30, 9.8f);
        const float t = d / (dir.y * 30);
        CHECK(near(dir.z * 30 * t - 4.9f * t * t, 1.5f, 0.02f));
    }
    const auto shoot = [](float charge, bool behindWall, int hz) {
        CollisionWorld w = flat();
        if (behindWall) w.boxes.push_back({{-5, 5, 0}, {5, 5.2f, 5}});
        std::vector<Enemy> e(1);
        e[0].feet = {0, 12, 0};
        e[0].health = e[0].def.health;
        Slingshot g;
        SlingshotSettings s;
        const float dt = 1.0f / float(hz);
        for (float t = 0; t < charge; t += dt) g.step(true, true, {0, 0, 1.2f}, {0, 12, 0.8f}, e, s, w, dt);
        for (int i = 0; i < hz * 2; ++i) g.step(true, false, {0, 0, 1.2f}, {0, 12, 0.8f}, e, s, w, dt);
        return e[0].def.health - e[0].health;
    };
    for (int hz : {30, 120, 240}) CHECK(near(shoot(1, false, hz), 10));
    CHECK(shoot(0.1f, false, 120) > 3 && shoot(0.1f, false, 120) < 7);
    CHECK(shoot(1, true, 120) == 0);

    Enemy e;
    e.health = 1;
    e.feet = {0.6f, 5, 0};
    e.def.hitboxScale = 1;
    CHECK(rayEnemy(e, {0, 0, 0.8f}, {0, 1, 0}, 10, 0) < 0);
    e.def.hitboxScale = 1.3f;  // configurable hitbox turns a near miss into a hit
    CHECK(rayEnemy(e, {0, 0, 0.8f}, {0, 1, 0}, 10, 0) > 0);
}

static void testOriginalFormats() {
    std::vector<std::uint8_t> b;
    const auto i32 = [&](std::int32_t v) { const auto* p = reinterpret_cast<std::uint8_t*>(&v); b.insert(b.end(), p, p + 4); };
    const auto f32 = [&](float v) { std::int32_t i; std::memcpy(&i, &v, 4); i32(i); };
    const auto str = [&](const std::string& s) { b.insert(b.end(), s.begin(), s.end()); };
    str(std::string("BFILE\0", 6)); i32(0); i32(2); i32(3); str("xyz");
    str("000101010101"); i32(53);          // header 18 + 3 extra + 2 * 16 = 53
    str("000101010102"); i32(53 + 4 + 5 + 4 + 4 + 8);
    i32(5); str("Salut"); i32(2); f32(0); f32(1.5f); f32(2.5f);
    i32(25); i32(3); str("ab "); str("_cd");
    const auto f = original::BFile::parse(b);
    CHECK(f && f->size() == 2 && !f->find("nope"));
    if (f) {
        const auto rep = original::readReplica(*f, "000101010101");
        CHECK(rep && rep->text == "Salut" && rep->pageTimes.size() == 2 && near(rep->pageTimes[1], 2.5f));
        const auto lip = original::readLip(*f, "000101010102");
        CHECK(lip && lip->framesPerSecond == 25 && lip->pictures == "ab " && lip->shapes == "_cd");
    }
    for (std::size_t n = 0; n < b.size(); ++n) {  // truncated files must not crash
        const auto t = original::BFile::parse({b.begin(), b.begin() + std::ptrdiff_t(n)});
        if (t) { original::readReplica(*t, "000101010101"); original::readLip(*t, "000101010102"); }
    }
    const auto c = original::parseBracketConfig("junk\r\n[Root]=C:\\Games\r\n[NbMis]=4\n[Empty]\n[x]=a=b");
    CHECK(c.at("Root") == "C:\\Games" && c.at("NbMis") == "4" && c.at("Empty").empty() && c.at("x") == "a=b");
}

static void testOriginalMovement() {
    const auto simulate = [](int fps, bool ported) {
        original::GroundSpeed g;
        g.target = 10; g.maximum = 10; g.accelRate = 8; g.accelThreshold = 0.01f;
        for (int i = 0; i < fps / 5; ++i) ported ? g.step(1.0f / float(fps)) : g.stepOriginal(1.0f / float(fps));
        return g.current;
    };
    CHECK(near(simulate(40, true), simulate(40, false), 1e-3f));   // same as the original at 40 FPS
    CHECK(near(simulate(40, true), simulate(240, true), 1e-2f));   // and at any other rate
    CHECK(std::fabs(simulate(20, false) - simulate(240, false)) > 0.3f);  // the bug being fixed
    CHECK(near(std::pow(original::slideDamping(0.9f, 1 / 144.0f), 144.0f), std::pow(0.9f, 40.0f), 1e-3f));
    CHECK(near(original::clampFrameTime(0.2f), 0.05f) && near(original::clampFrameTime(0.01f), 0.01f));
}

// A floor with a wall, stairs, a ramp and a ledge, made of triangles.
static CollisionWorld meshWorld() {
    std::vector<Vec3> v;
    std::vector<std::array<std::uint32_t, 3>> t;
    const auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        const auto n = std::uint32_t(v.size());
        for (Vec3 p : {a, b, c, d}) v.push_back(p);
        t.push_back({n, n + 1, n + 2});
        t.push_back({n, n + 2, n + 3});
    };
    const auto box = [&](Vec3 lo, Vec3 hi) {
        quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});
        quad({lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z});
        quad({hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z});
        quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z});
        quad({lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z});
    };
    for (float x = -20; x < 20; x += 2)  // many small tiles, to catch snagging on seams
        for (float y = -20; y < 20; y += 2) quad({x, y, 0}, {x + 2, y, 0}, {x + 2, y + 2, 0}, {x, y + 2, 0});
    box({-20, 5, 0}, {-4, 6, 6});                                                     // wall
    for (int i = 0; i < 8; ++i) box({4, 2 + 0.4f * float(i), 0}, {8, 8, 0.25f * float(i + 1)});  // stairs
    quad({10, 2, 0}, {14, 2, 0}, {14, 6, 2.3f}, {10, 6, 2.3f});                       // 30 degree ramp
    box({-2, 5, 0}, {2, 9, 2.4f});                                                    // ledge
    CollisionWorld w;
    w.mesh = std::make_shared<TriangleMesh>(v, t);
    return w;
}
// A strip 10 cm deep on a wall, like the trim of a door, is nothing to stand on.
static void testNarrowLedge() {
    std::vector<Vec3> v;
    std::vector<std::array<std::uint32_t, 3>> tris;
    const auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {  // counter-clockwise seen from the outside
        const auto n = std::uint32_t(v.size());
        v.insert(v.end(), {a, b, c, d});
        tris.push_back({n, n + 1, n + 2});
        tris.push_back({n, n + 2, n + 3});
    };
    quad({-5, -5, 0}, {5, -5, 0}, {5, 5, 0}, {-5, 5, 0});          // floor
    quad({-5, 2, 0}, {5, 2, 0}, {5, 2, 6}, {-5, 2, 6});            // wall, faces -y
    quad({-5, 1.9f, 1}, {5, 1.9f, 1}, {5, 2, 1}, {-5, 2, 1});      // top of the strip
    quad({-5, 1.9f, 0.9f}, {5, 1.9f, 0.9f}, {5, 1.9f, 1}, {-5, 1.9f, 1});
    CollisionWorld w;
    w.mesh = std::make_shared<TriangleMesh>(v, tris);
    const PhysicsSettings s;
    Player p;
    p.teleport({0, 2 - Player::kRadius - 0.01f, 1.4f});
    PlayerInput in;
    for (int i = 0; i < 240; ++i) {
        in.move = {0, 1, 0};  // keeps pushing at the wall
        p.step(in, s, w, 1 / 120.0f);
    }
    CHECK(p.state == Player::State::Ground && near(p.position.z, 0, 0.01f));
    // Jumping there again and again gets him no higher.
    float highest = 0;
    for (int i = 0; i < 960; ++i) {
        in.jumpPressed = i % 30 == 0;
        in.jumpHeld = i % 30 < 25;
        p.step(in, s, w, 1 / 120.0f);
        if (p.state == Player::State::Ground) highest = std::max(highest, p.position.z);
    }
    CHECK(highest < 0.01f);
}

// A seesaw or a lift takes what hangs from it along.
static void testHangRides() {
    CollisionWorld w;  // a floor far below, and the ledge that moves
    w.mesh = std::make_shared<TriangleMesh>(std::vector<Vec3>{{-9, -9, -20}, {9, -9, -20}, {9, 9, -20}},
                                            std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}});
    w.movers.resize(1);
    std::vector<Vec3> v{{-1, 2, 0}, {1, 2, 0}, {1, 2, 2}, {-1, 2, 2}, {-1, 4, 2}, {1, 4, 2}};
    std::vector<std::array<std::uint32_t, 3>> tris{{0, 1, 2}, {0, 2, 3}, {3, 2, 5}, {3, 5, 4}};  // a face and its top
    w.movers[0].mesh = std::make_shared<TriangleMesh>(v, tris);
    const PhysicsSettings s;
    Player p;
    p.teleport({0, 2 - Player::kRadius - 0.02f, 0.9f});
    p.facing = 0;
    PlayerInput in;
    in.move = {0, 1, 0};
    for (int i = 0; i < 6 && p.state != Player::State::Hanging; ++i) p.step(in, s, w, 1 / 120.0f);
    CHECK(p.state == Player::State::Hanging);
    const float z = p.position.z;
    in.move = {};
    w.movers[0].offset = {0, 0, -0.5f};
    p.step(in, s, w, 1 / 120.0f);
    CHECK(p.state == Player::State::Hanging && near(p.position.z, z - 0.5f, 0.001f));
    // What only shots strike ("Col Part") lets bodies through.
    w.movers[0].shotsOnly = true;
    CHECK(w.cast({0, 0, 1}, {0, 1, 0}, 10, 0).mover == 0);
    CHECK(!w.castMesh({0, 0, 1}, {0, 1, 0}, 10, 0).hit);
    CHECK(!w.overlaps(Vec3{0, 2, 0.5f}, Capsule{Player::kRadius, 1.0f}));
}

static void testMeshCollision() {
    const CollisionWorld w = meshWorld();
    const PhysicsSettings s;
    const auto run = [&](Player& p, Vec3 move, float seconds, bool jump = false) {
        PlayerInput in;
        in.move = move;
        for (int i = 0; i < int(seconds * 120); ++i) {
            in.jumpPressed = jump && i == 0;
            in.jumpHeld = jump;
            p.step(in, s, w, 1 / 120.0f);
        }
    };
    const MeshHit ray = w.mesh->cast({0.3f, 0.4f, 5}, {0, 0, -1}, 10, 0), ball = w.mesh->cast({0.3f, 0.4f, 5}, {0, 0, -1}, 10, 0.5f);
    CHECK(ray.hit && near(ray.distance, 5) && near(ray.normal.z, 1) && ball.hit && near(ball.distance, 4.5f));
    CHECK(near(w.cast({-10, 0, 1}, {0, 1, 0}, 20, 0.3f).distance, 4.7f) && !w.cast({0, 0, 1}, {0, 0, 1}, 50, 0.3f).hit);

    Player p;
    p.teleport({-10, -15, 0.5f});
    run(p, {}, 1);
    CHECK(p.state == Player::State::Ground && near(p.position.z, 0, 0.01f));
    run(p, {0.31f, 0.95f, 0}, 2);  // diagonally over tile seams: no loss of speed
    CHECK(near(length(p.velocity), s.runSpeed, 0.05f) && p.state == Player::State::Ground);
    p.teleport({-10, 0, 0.1f});
    run(p, {0.6f, 0.8f, 0}, 2);  // slides along the wall, does not enter it
    CHECK(p.position.y < 5 - Player::kRadius + 0.02f && p.position.x > -6 && p.position.z < 0.01f);
    p.teleport({6, 0, 0.1f});
    run(p, {0, 1, 0}, 1.2f);  // stairs
    CHECK(p.position.z > 1.9f && p.state == Player::State::Ground);
    run(p, {0, -1, 0}, 2);  // and down again without becoming airborne
    CHECK(p.position.z < 0.05f && p.state == Player::State::Ground);
    p.teleport({12, 0, 0.1f});
    run(p, {0, 1, 0}, 0.9f);
    CHECK(p.position.z > 1.0f && p.state == Player::State::Ground);  // ramp
    run(p, {}, 1);
    const float z = p.position.z;
    run(p, {}, 2);
    CHECK(near(p.position.z, z, 0.05f) && length(p.velocity) < 0.1f);  // no sliding while standing
    p.teleport({0, 4, 0.1f});
    run(p, {}, 0.2f);
    run(p, {0, 1, 0}, 0.2f, true);  // jump against the ledge and hold on
    for (int i = 0; i < 60 && p.state != Player::State::Hanging; ++i) run(p, {0, 1, 0}, 0.01f);
    CHECK(p.state == Player::State::Hanging && near(p.position.z, 2.4f - Player::kHeight, 0.02f));
    run(p, {}, 0.6f, true);
    CHECK(p.state == Player::State::Ground && near(p.position.z, 2.4f, 0.05f) && p.position.y > 5);
    p.teleport({0, 4.4f, 1.0f});  // just misses the wall, stick let go
    p.facing = 0;
    run(p, {}, 0.1f);
    CHECK(p.state == Player::State::Hanging && near(p.position.y, 5 - Player::kRadius, 0.03f));
    p.teleport({0, 5.4f, 2.41f});  // creeps to the edge of the ledge and stays; at full speed he goes over it
    run(p, {}, 0.1f);
    run(p, {0, -0.4f, 0}, 1);
    CHECK(p.state == Player::State::Ground && near(p.position.z, 2.4f, 0.02f) && p.position.y > 4.7f);
    run(p, {0, -1, 0}, 0.3f);
    CHECK(p.position.y < 4.6f);
    p.teleport({0, 0, 40});
    run(p, {}, 4);  // terminal velocity must not tunnel through the floor
    CHECK(near(p.position.z, 0, 0.01f));
}

// A wall 6 m high and 4 m wide that he can climb, with a floor on top of it.
static CollisionWorld wallWorld() {
    std::vector<Vec3> v;
    std::vector<std::array<std::uint32_t, 3>> t;
    Surfaces climb;
    const auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, bool ladder) {
        const auto n = std::uint32_t(v.size());
        for (Vec3 p : {a, b, c, d}) v.push_back(p);
        t.push_back({n, n + 1, n + 2});
        t.push_back({n, n + 2, n + 3});
        climb.resize(t.size(), ladder ? kClimbs : 0);
    };
    quad({-20, -20, 0}, {20, -20, 0}, {20, 20, 0}, {-20, 20, 0}, false);
    quad({-2, 5, 0}, {2, 5, 0}, {2, 5, 6}, {-2, 5, 6}, true);
    quad({2, 5, 0}, {9, 5, 0}, {9, 5, 6}, {2, 5, 6}, false);
    quad({-2, 5, 6}, {9, 5, 6}, {9, 9, 6}, {-2, 9, 6}, false);
    CollisionWorld w;
    w.mesh = std::make_shared<TriangleMesh>(v, t, climb);
    return w;
}
// Two faces too steep to stand on that meet: a cleft, as between a trunk and a rock.
static void testCleft() {
    std::vector<Vec3> v;
    std::vector<std::array<std::uint32_t, 3>> t;
    for (const float side : {-1.0f, 1.0f}) {
        const auto n = std::uint32_t(v.size());
        for (Vec3 p : {Vec3{0, -3, 0}, Vec3{side * 1.5f, -3, 3}, Vec3{side * 1.5f, 3, 3}, Vec3{0, 3, 0}}) v.push_back(p);
        t.push_back({n, n + 1, n + 2});
        t.push_back({n, n + 2, n + 3});
    }
    CollisionWorld w;
    w.mesh = std::make_shared<TriangleMesh>(v, t, Surfaces(t.size(), 0));
    const PhysicsSettings s;
    Player p;
    p.teleport({0.05f, 0, 2});
    PlayerInput in;
    for (int i = 0; i < 360; ++i) p.step(in, s, w, 1 / 120.0f);
    CHECK(std::fabs(p.velocity.z) < 3);  // does not keep on "falling" while he hangs there
    const float rest = p.position.z;
    float highest = rest;
    for (int i = 0; i < 240; ++i) {
        in.jumpPressed = in.jumpHeld = i == 60;
        p.step(in, s, w, 1 / 120.0f);
        highest = std::max(highest, p.position.z);
    }
    CHECK(highest > rest + 0.5f);  // and can jump out of it
}

static void testClimbing() {
    using State = Player::State;
    const CollisionWorld w = wallWorld();
    const PhysicsSettings s;
    PlayerInput in;
    in.ahead = {0, 1, 0};
    const auto run = [&](Player& p, Vec3 move, float seconds, bool jump = false) {
        in.move = move;
        for (int i = 0; i < int(seconds * 120); ++i) {
            in.jumpPressed = in.jumpHeld = jump && i == 0;
            p.step(in, s, w, 1 / 120.0f);
        }
    };
    Player p;
    p.teleport({0, 4, 0.02f});
    run(p, {0, 1, 0}, 2);  // walks at it, then up
    CHECK(p.state == State::OnWall && p.position.z > 0.8f && p.position.z < 1.6f && near(p.climbing().z, 1));
    CHECK(near(p.position.y, 5 - Player::kRadius - 0.01f, 0.02f));
    const float z = p.position.z;
    run(p, {}, 1);
    CHECK(p.state == State::OnWall && near(p.position.z, z, 0.001f));  // stays
    run(p, {0, -1, 0}, 0.5f);
    CHECK(near(p.position.z, z - 0.5f * s.climbSpeed, 0.02f));
    run(p, {1, 0, 0}, 1);
    CHECK(near(p.position.x, s.climbSideSpeed, 0.03f) && near(p.climbing().x, 1));
    run(p, {1, 0, 0}, 2);  // not past the edge
    CHECK(p.state == State::OnWall && p.position.x < 2.1f);
    run(p, {0, -1, 0}, 3);  // down to the ground
    CHECK(p.state == State::Ground && near(p.position.z, 0, 0.02f));
    p.teleport({0, 4, 0.02f});
    for (int i = 0; i < 100 && !(p.position.z > 5.9f && p.state == State::Ground); ++i) run(p, {0, 1, 0}, 0.1f);  // all the way up and over the edge
    CHECK(p.position.z > 5.9f && p.position.y > 5);
    p.teleport({0, 4, 0.02f});
    run(p, {0, 1, 0}, 3);
    run(p, {0, -1, 0}, 0.3f, true);  // jumps off
    CHECK(p.state == State::Air && p.position.y < 4.6f);
    p.teleport({5, 4, 0.02f});
    run(p, {0, 1, 0}, 2);  // an ordinary wall
    CHECK(p.state == State::Ground && p.position.z < 0.05f);
    PhysicsSettings off;
    off.climb = false;  // SuperCyprien
    p.teleport({0, 4, 0.02f});
    in.move = {0, 1, 0};
    for (int i = 0; i < 240; ++i) p.step(in, off, w, 1 / 120.0f);
    CHECK(p.state == State::Ground);
}
static void testMoves() {
    using Move = HeroMoves::Move;
    const CollisionWorld w = wallWorld();
    PhysicsSettings s;
    s.climb = false;
    const SuperSettings u;
    constexpr float dt = 1 / 120.0f;
    Player p;
    HeroMoves m;
    HeroMoves::Input in;
    float cost = 0, t = 0;
    const auto step = [&](bool jump, bool action) {
        PlayerInput pi;
        in.jumpPressed = pi.jumpPressed = jump;
        in.action = action;
        pi.jumpHeld = in.jumpHeld;
        m.before(in, p, pi, u, dt);
        p.step(pi, s, w, dt);
        m.after(p);
        cost += m.takeCost();
        t += dt;
    };
    const auto until = [&](auto done) { for (t = 0; !done() && t < 10;) step(false, false); return t; };
    // Cyprien comes down on it, bounces twice and stands.
    p.teleport({0, -5, 0.02f});
    until([&] { return p.state == Player::State::Ground; });
    in.jumpHeld = true;
    step(true, false);
    until([&] { return p.position.z > 0.5f; });
    step(false, true);
    CHECK(m.stomping() && m.points() == 2);
    CHECK(until([&] { return !m.stomping(); }) > 0.45f);  // long enough for his roll
    CHECK(m.move() == Move::Bounce && m.takeImpact() && !m.takeImpact() && p.velocity.z > 3);
    until([&] { return m.move() == Move::None; });
    CHECK(p.state == Player::State::Ground && cost == 0);
    // The super jump hangs still, shoots down and sends out a wave of 9 m.
    in.super = true;
    in.energy = 200;
    p.facing = 0;
    step(true, false);
    until([&] { return p.position.z > 1; });
    const float high = p.position.z, from = p.position.y;
    step(false, true);
    CHECK(near(until([&] { return m.move() == Move::Dive; }), 0.15f, 0.02f) && near(p.position.z, high, 0.25f));
    until([&] { return m.move() == Move::Landed; });
    CHECK(m.takeImpact() && near(length(m.waveAt() - p.position), 0) && p.position.y > from + 1);
    float far = 0;
    for (t = 0; t < 1;) { step(false, false); far = std::max(far, m.wave()); }
    CHECK(far > 8.8f && far <= 9.1f && m.wave() == 0 && near(cost, u.jumpAttackCost, 0.5f) && m.move() == Move::None);
    // Flaps on for as long as the button is held; every beat costs energy.
    in.jumpHeld = false;
    p.teleport({0, -5, 5});
    until([&] { return p.velocity.z < -1; });
    cost = 0;
    in.jumpHeld = true;
    step(true, false);
    CHECK(m.move() == Move::Flap && m.takeFlap());
    const float at = p.position.z;
    for (t = 0; t < u.flapTime - 0.02f;) step(false, false);
    CHECK(near(p.position.z, at, 0.05f));
    for (t = 0; t < 0.8f;) step(false, false);
    CHECK(near(cost, 3 * u.flapCost) && p.position.z > 3.5f);
    in.jumpHeld = false;
    until([&] { return m.move() == Move::None; });
    CHECK(p.state == Player::State::Air);
    in.energy = 5;  // too little
    step(true, false);
    CHECK(m.move() == Move::None);
}

// Little-endian builder for synthetic scene files.
struct ChunkWriter {
    std::string out;
    static std::string u32(std::uint32_t v) { return {char(v), char(v >> 8), char(v >> 16), char(v >> 24)}; }
    static std::string f32(float f) { std::uint32_t v; std::memcpy(&v, &f, 4); return u32(v); }
    static std::string chunk(const std::string& tag, const std::string& data) {
        return tag + u32(std::uint32_t(data.size())) + data + (data.size() & 1 ? std::string(1, '\0') : "");
    }
    static std::string list(const std::string& tag, const std::string& children) { return chunk("LIST", tag + children); }
};
static void testSceneFormat() {
    using W = ChunkWriter;
    using namespace original;
    const auto bytes = [](const std::string& s) { return Bytes(s.begin(), s.end()); };
    // Two deflate pieces made by zlib (raw, sync flush); the second one refers
    // back into the first, as the "zip!" chunks of the game do.
    const std::string first("\x4a\x4c\x4a\x4e\x49\x4d\x4b\xcf\xd0\x4d\x84\x32\x00\x00\x00\x00\xff\xff", 18);
    const std::string second("\x42\xe1\x28\x02\x00\x00\x00\xff\xff", 9);
    Inflater z;
    CHECK(z.decode(bytes(first), 17) == bytes("abcdefgh-abcdefgh"));
    CHECK(z.decode(bytes(second), 14) == bytes("efgh-abcdefgh!"));
    const std::string stored("\x00\x03\x00\xfc\xffxyz", 8);
    CHECK(Inflater().decode(bytes(stored), 3) == bytes("xyz"));

    std::string positions = W::u32(4), normals = W::u32(4), uv = W::u32(4), color = W::u32(4);
    for (int i = 0; i < 4; ++i) {
        for (float f : {float(i & 1), float(i >> 1), 0.0f, 1.0f}) positions += W::f32(f);
        for (float f : {0.0f, 0.0f, 1.0f, 0.0f}) normals += W::f32(f);
        uv += W::f32(float(i & 1)) + W::f32(float(i >> 1));
        color += W::u32(0x80102030) + W::u32(0x00000005);
    }
    const std::string vertices = W::u32(0x101F2) + positions + normals + color + uv + std::string(28, '\0');
    const std::string material = W::list("MATL", W::chunk("def!", W::u32(7)) + W::chunk("type", W::u32(0x101)) +
                                                     W::chunk("Aopa", W::f32(0.5f)));
    std::string indices;
    for (int i : {0, 1, 2, 3}) indices += std::string{char(i), 0, char(i), 0};
    const std::string geometry =
        W::list("PRIM", W::chunk("vrtx", vertices) + W::chunk("indx", indices) +
                            W::chunk("face", W::u32(0x90) + W::u32(7) + W::u32(0x1000) + W::u32(0x00020005) +
                                                 W::u32(0x10) + W::u32(4)));
    const auto transform = [&](float x, std::uint32_t flags = 0) {
        std::string m;
        for (float f : {2.f, 0.f, 0.f, 0.f, 0.f, 2.f, 0.f, 0.f, 0.f, 0.f, 2.f, 0.f, x, 0.f, 0.f, 1.f}) m += W::f32(f);
        return W::chunk("\x11xfr", m + W::u32(flags));
    };
    const std::string child = W::list("MESH", W::chunk("@nam", "child") + transform(3) + geometry);
    const std::string parent = W::list("NODE", W::chunk("@nam", "parent") + transform(10) + child);
    const std::string file = W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", W::chunk("@nam", "test") + parent + material));
    const auto scenes = parseScenes(parseChunks(bytes(file)));
    CHECK(scenes.size() == 1 && scenes[0].nodes.size() == 2 && scenes[0].meshes.size() == 1 && scenes[0].warnings.empty());
    if (scenes.size() == 1 && scenes[0].meshes.size() == 1) {
        const Scene& s = scenes[0];
        CHECK(s.nodes[1].parent == 0 && near(s.nodes[1].world.m[3][0], 16) && near(s.nodes[1].world.m[0][0], 4));
        const SceneMesh& m = s.meshes[0];
        CHECK(m.indices == std::vector<std::uint32_t>({0, 1, 2, 2, 1, 3}) && m.batches.size() == 1);
        CHECK(m.batches[0].material == 0 && m.batches[0].srcBlend == 5 && m.batches[0].dstBlend == 2);
        CHECK(m.vertices[3].color == 0x40102030 && m.vertices[3].specular == 5 && near(m.vertices[3].u, 1));
    }
    {   // The user matrix comes before the own one, and children inherit it; broken numbers count as nothing.
        std::string user, broken;
        for (float f : {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 4.f, 0.f, 0.f, 1.f}) user += W::f32(f);
        for (int i = 0; i < 16; ++i) broken += W::f32(std::numeric_limits<float>::quiet_NaN());
        const std::string node = W::list("NODE", W::chunk("@nam", "u") + transform(10) + W::chunk("usrm", user) + child);
        const std::string bad = W::list("NODE", W::chunk("@nam", "n") + W::chunk("\x11xfr", broken + W::u32(0)));
        auto s = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", node + bad)))));
        CHECK(s.size() == 1 && s[0].nodes.size() == 3);
        CHECK(near(s[0].nodes[0].world.m[3][0], 18) && near(s[0].nodes[1].world.m[3][0], 24) && near(s[0].nodes[2].world.m[3][0], 0));
        s[0].nodes[0].local = Mat4::identity();  // as an animation does
        s[0].updateWorld();
        CHECK(near(s[0].nodes[0].world.m[3][0], 4));
    }
    {   // Faces of the level belong to objects, and not all of those stop somebody.
        const auto state = [&](int id, int collides, int material) {
            return W::list("CMS\xC8", W::chunk("def!", W::u32(std::uint32_t(id))) + W::chunk("ncol", W::u32(std::uint32_t(collides))) +
                                          W::chunk("nco3", W::u32(0) + W::u32(std::uint32_t(material))));
        };
        std::string corners, faces, owner;
        for (int i = 0; i < 4; ++i) {
            for (float f : {float(i & 1), float(i >> 1), 0.0f, 1.0f}) corners += W::f32(f);
            for (int v : {0, 1, i == 1 ? 3 : 2, 0}) faces += W::u32(std::uint32_t(v));
            owner += W::u32(std::uint32_t(i));  // 0: of nobody
        }
        const std::string mesh = W::list("CSTC", W::chunk("vrtx", corners) + W::chunk("face", faces) + W::chunk("pgix", owner) +
                                                     state(91, 1, 0) + state(92, 0, 0) + state(93, 1, 21000));
        const std::string node = W::list("MESH", W::chunk("@nam", "ground") + transform(0) + mesh);
        const auto s = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", node)))));
        CHECK(s.size() == 1 && s[0].colliders.size() == 4);
        if (s.size() == 1 && s[0].colliders.size() == 4)
            CHECK(s[0].colliders[0].solid && s[0].colliders[1].solid && !s[0].colliders[2].solid && !s[0].colliders[3].solid &&
                  near(s[0].colliders[1].vertices[2].x, 1) && near(s[0].colliders[1].vertices[2].y, 1));
    }
    {   // The pivot moves the geometry of a node, not its children; the logic object names the film.
        std::string pivot;
        for (float f : {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 5.f, 0.f, 1.f}) pivot += W::f32(f);
        const std::string node = W::list("MESH", W::chunk("@nam", "p") + transform(10, 0x1000) + W::chunk("pvot", pivot) + geometry + child);
        const auto s = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", node)))));
        CHECK(s.size() == 1 && s[0].nodes.size() == 2 && s[0].meshes.size() == 2 && s[0].nodes[0].billboard && !s[0].nodes[1].billboard);
        std::vector<Vec3> at, n;
        s[0].pose(s[0].meshes[0], at, n);
        CHECK(near(at[0].x, 10) && near(at[0].y, 10));
        s[0].pose(s[0].meshes[1], at, n);
        CHECK(near(at[0].x, 16) && near(at[0].y, 0));
        // A bonus names the state object of its picture.
        const std::string state = W::list("CMS\xC8", W::chunk("def!", W::u32(77)));
        const std::string picture = W::list("MESH", W::chunk("@nam", "b") + transform(10, 0x1000) + W::list("cust", state) + geometry);
        const std::string bonus = W::list("ABN\xD3", W::chunk("def!", W::u32(78)) + W::chunk("CMS\xC8", W::u32(77)) +
                                          W::chunk("abns", W::u32(3) + W::u32(8)) +
                                          W::chunk("abn2", W::u32(1) + W::f32(0.33f) + W::f32(1) + W::f32(200)) +
                                          W::chunk("abn4", W::u32(1) + W::f32(60)));
        const auto t = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", picture) + bonus))));
        CHECK(t.size() == 1 && t[0].bonuses.size() == 1);
        if (t.size() == 1 && t[0].bonuses.size() == 1) {
            const SceneBonus& b = t[0].bonuses[0];
            CHECK(near(b.reach, 100) && near(b.middle.z, 50));
            CHECK(b.node == 0 && b.type == 8 && b.amount == 3 && near(b.respawn, 60) && near(b.scaleFar, 0.33f) && near(b.scaleDistance, 200));
        }
        const Flipbook f{0, 0.1f, 0.25f, 0.25f, 14};
        CHECK(near(f.offset(0.05f)[0], 0) && near(f.offset(0.65f)[0], 0.5f) && near(f.offset(0.65f)[1], 0.25f) && near(f.offset(1.45f)[0], 0));
    }
    {   // Level geometry: the low two bits are the operation, the rest of the low half how far to skip.
        const std::string other = W::list("MATL", W::chunk("def!", W::u32(8)) + W::chunk("type", W::u32(0x111)));
        const auto command = [&](std::uint32_t c) { return std::string(16, '\0') + W::u32(c); };
        std::string tree;
        for (std::uint32_t v : {0u, 4u << 16, 0u, 0u, 0u, 0u, 0u, 0u}) tree += W::u32(v);
        const std::string block = W::list("data", W::list("VRTX", W::chunk("vrtx", vertices)) + W::chunk("tree", tree));
        const std::string level = W::list("STGM", W::chunk("matl", W::u32(2) + W::u32(7) + W::u32(8)) + block +
                                              W::chunk("comd", command(0x0000) + command(0x0017) + command(0x10064) + command(0x0003)));
        const auto s = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + W::list("SCEN", material + other + W::list("MESH", transform(0) + level))))));
        CHECK(s.size() == 1 && s[0].warnings.empty() && s[0].meshes.size() == 1 && s[0].meshes[0].batches.size() == 2);
        if (s.size() == 1 && s[0].meshes.size() == 1 && s[0].meshes[0].batches.size() == 2)
            CHECK(s[0].meshes[0].batches[0].material == 0 && s[0].meshes[0].batches[1].material == 1 && s[0].materials[1].type == 0x111);
    }
    {   // A section defined in the portal of another one, listed in the scene by its number, is placed once.
        const std::string far = W::list("SECT", W::chunk("def!", W::u32(21)) + child);
        const std::string near1 = W::list("SECT", W::chunk("def!", W::u32(20)) + child + W::list("SCLK", far));
        const auto s = parseScenes(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" +
            W::list("SCEN", near1 + W::chunk("SECT", W::u32(21)) + W::chunk("SECT", W::u32(20)))))));
        CHECK(s.size() == 1 && s[0].meshes.size() == 2);
    }
    {   // Lamps
        SceneLight ambient, omni, spot;
        ambient.color[0] = ambient.color[1] = ambient.color[2] = 0.25f;
        omni.kind = SceneLight::Kind::Omni;
        omni.position = {0, 0, 10};
        omni.fades = true;
        omni.fadeStart = 5;
        omni.fadeEnd = 15;
        CHECK(near(lightAt({ambient}, {}, {0, 0, 1}).x, 0.25f));
        CHECK(near(lightAt({ambient, omni}, {}, {0, 0, 1}).y, 0.875f) && near(lightAt({omni}, {}, {0, 0, -1}).y, 0));
        spot.kind = SceneLight::Kind::Spot;
        spot.position = {0, 0, 10};
        spot.direction = {0, 0, -1};
        CHECK(near(lightAt({spot}, {}, {0, 0, 1}).z, 1) && near(lightAt({spot}, {20, 0, 0}, {0, 0, 1}).z, 0));
        // A small model: the lamp comes closer instead of further, and the spot has no strength left.
        const Mat4 half = Mat4::scaleTranslate({0.5f, 0.5f, 0.5f}, {0, 0, 2});
        CHECK(near(seenFrom(omni, half).position.z, 4) && near(lightAt({seenFrom(spot, half)}, {}, {0, 0, 1}).z, 0));
    }
    {   // The sky comes first in the file, but is not the level. Opaque images have an unused fourth byte.
        const std::string image = W::list("IMAG", W::chunk("info", "RGB " + W::u32(1) + W::u32(1) + W::u32(1)) +
                                                      W::chunk("bufr", std::string("\x10\x20\x30\x00", 4)));
        const std::string textured = W::list("PRIM", W::chunk("vrtx", vertices) + W::chunk("indx", indices) + W::chunk("face",
            W::u32(0x90) + W::u32(7) + W::u32(0x80) + W::u32(5) + W::u32(0x10) + W::u32(4)));
        const std::string sky = W::list("SCEN", W::chunk("@nam", "Ciel") + material + W::list("TEXU", W::chunk("def!", W::u32(5)) + image) +
                                                    W::list("MESH", transform(0) + textured));
        const std::string level = W::list("SCEN", W::chunk("@nam", "world") + W::list("MESH", transform(0) + geometry));
        const auto dir = std::filesystem::temp_directory_path() / "eviltwin_sky_test";
        std::filesystem::create_directories(dir);
        std::ofstream(dir / "a.scn", std::ios::binary) << W::chunk("RIFF", "CMN\xC7" + sky + level);
        Vfs vfs;
        vfs.mount(dir);
        const Model m = loadModel(vfs, "a.scn", "");
        CHECK(m.scene.name == "world" && m.scene.meshes.size() == 1 && m.sky && m.sky->name == "Ciel" && m.sky->meshes.size() == 1);
        CHECK(m.sky && m.sky->textures.size() == 1 && m.sky->textures[0].pixels == bytes("\x10\x20\x30\xff"));
        std::filesystem::remove_all(dir);
    }
    for (std::size_t n = 0; n < file.size(); ++n) {  // truncated and damaged files: an exception, never a crash
        try { parseScenes(parseChunks(bytes(file.substr(0, n)))); } catch (const std::exception&) {}
        std::string bad = file;
        bad[n] = char(bad[n] ^ 0x5A);
        try { parseScenes(parseChunks(bytes(bad))); } catch (const std::exception&) {}
    }
    CHECK(true);
}

static void testAnimation() {
    using namespace original;
    using W = ChunkWriter;
    const auto bytes = [](const std::string& f) { return Bytes(f.begin(), f.end()); };
    const float h = std::sqrt(0.5f);
    const Vec3 turned = transformVector({1, 0, 0}, rotationMatrix({0, 0, h, h}));  // 90 degrees about Z
    CHECK(near(turned.x, 0) && near(turned.y, 1));
    const Quat q = slerp({}, {0, 0, h, h}, 0.5f);
    CHECK(near(q.z, std::sin(kPi / 8)) && near(q.w, std::cos(kPi / 8)));
    const Mat4 m = Mat4::scaleTranslate({2, 3, 4}, {5, 6, 7}) * Mat4::rotationZ(0.7f);
    const Vec3 back = transformPoint(transformPoint({1, 2, 3}, m), affineInverse(m));
    CHECK(near(back.x, 1) && near(back.y, 2) && near(back.z, 3));

    // One target: position keyed from x=0 to x=10 over frames 0..20, constant rotation.
    std::string xf;
    for (int i = 0; i < 16; ++i) xf += W::f32(i % 5 == 0 ? 1.0f : 0.0f);
    const auto vec = [](std::initializer_list<float> v) { std::string s; for (float f : v) s += W::f32(f); return s; };
    const std::string keys = vec({0, 0, 0, 0, 20, 10, 0, 0});
    const std::string anim = W::list("anim", W::list("posn", W::list("LIN\x04", W::chunk("keys", keys))) +
                                                 W::list("rotn", W::chunk("cach", W::u32(1))) +
                                                 W::list("scal", W::chunk("cach", W::u32(0))));
    const std::string clip = W::list("CAN\xC9", W::chunk("cnam", W::u32(5) + std::string("Move", 5)) +
                                                    W::chunk("cani", W::u32(0) + W::u32(0) + vec({0, 20, 10})));
    const std::string mani = W::list("MANI", W::chunk("NODE", W::u32(9)) + W::chunk("valv", vec({1, 1, 1, 0})) +
                                                 W::chunk("valq", vec({0, 0, 0, 1, 0, 0, h, h})) + anim);
    const std::string scene = W::list("SCEN", W::chunk("@nam", "s") + W::list("NODE", W::chunk("def!", W::u32(9)) +
                                                  W::chunk("@nam", "n") + W::chunk("\x11xfr", xf + W::u32(0))));
    const std::string file = W::chunk("RIFF", "CMN\xC7" + scene + W::list("CMN\xC9", mani + clip));
    const Chunk root = parseChunks(bytes(file));
    auto scenes = parseScenes(root);
    const auto sets = parseAnimations(root);
    CHECK(scenes.size() == 1 && sets.size() == 1 && sets[0].findClip("Move") == 0 && sets[0].findClip("x") < 0);
    if (scenes.size() == 1 && sets.size() == 1 && sets[0].clips.size() == 1) {
        const AnimationBinding binding(sets[0], scenes[0]);
        Pose p;
        sets[0].sampleClip(sets[0].clips[0], 1, p);  // 1 s = frame 10
        CHECK(!binding.empty() && p.size() == 1 && near(p[0].position.x, 5) && near(p[0].rotation.z, h) && near(p[0].scale.x, 1));
        binding.apply(p, scenes[0]);
        scenes[0].updateWorld();
        CHECK(near(scenes[0].nodes[0].world.m[3][0], 5) && near(scenes[0].nodes[0].world.m[0][1], 1));
        sets[0].sampleClip(sets[0].clips[0], 99, p);
        CHECK(near(p[0].position.x, 10));
    }
    {  // the same with a Bezier curve: per key time, control points before and after, value
        const std::string bezier = W::list("BEZ\x04", W::chunk("keys", vec({0, 0, 0, 0, 1, 10, 0, 0, 1, 0, 0, 0, 1, 20, 10, 0, 0, 1, 10, 0, 0, 1, 10, 0, 0, 1})));
        const std::string moved = W::list("MANI", W::chunk("NODE", W::u32(9)) + W::chunk("valv", vec({1, 1, 1, 0})) + W::chunk("valq", vec({0, 0, 0, 1, 0, 0, h, h})) +
                                          W::list("anim", W::list("posn", bezier) + W::list("rotn", W::chunk("cach", W::u32(1))) + W::list("scal", W::chunk("cach", W::u32(0)))));
        const auto smooth = parseAnimations(parseChunks(bytes(W::chunk("RIFF", "CMN\xC7" + scene + W::list("CMN\xC9", moved + clip)))));
        Pose p;
        CHECK(smooth.size() == 1 && smooth[0].clips.size() == 1);
        smooth[0].sampleClip(smooth[0].clips[0], 1, p);
        CHECK(near(p[0].position.x, 8.75f));
    }
    for (std::size_t n = 0; n < file.size(); ++n) {
        std::string bad = file;
        bad[n] = char(bad[n] ^ 0x5A);
        for (const std::string& f : {file.substr(0, n), bad}) try {
                for (const AnimationSet& a : parseAnimations(parseChunks(bytes(f))))
                    for (const Clip& c : a.clips) { Pose p; a.sampleClip(c, 0.5f, p); }
            } catch (const std::exception&) {}
    }
}
static void testLift() {
    CollisionWorld w = meshWorld();
    w.movers.push_back({w.mesh, {40.5f, 0, 1}});  // the same shapes, elsewhere: floor at z = 1
    const PhysicsSettings s;
    Player p;
    p.teleport({40, -10, 1.2f});
    for (int i = 0; i < 60; ++i) p.step({}, s, w, 1 / 120.0f);
    CHECK(p.state == Player::State::Ground && p.platform() == 0 && near(p.position.z, 1, 0.01f));
    bool grounded = true;
    const auto ride = [&](Vec3 d) {
        for (int i = 0; i < 240; ++i) {
            w.movers[0].offset += d * (1 / 240.0f);
            p.step({}, s, w, 1 / 120.0f);
            grounded &= p.state == Player::State::Ground;
        }
    };
    ride({0, 0, 3});
    CHECK(near(p.position.z, 4, 0.02f));
    ride({2, 1, -2});
    CHECK(grounded && near(p.position.x, 42, 0.02f) && near(p.position.y, -9, 0.02f) && near(p.position.z, 2, 0.02f));
}

static void testShotEffects() {
    original::Scene scene;
    original::SceneEmitter shot, trail, impact;
    shot.name = "PCyp.Tir"; shot.sizes[0] = {30, 30, 30}; shot.maxParticles = 10; shot.lifetime = 4;
    trail.name = "PCyp.Tir.Trail"; trail.sizes[0] = {10, 10, 1}; trail.maxParticles = trail.burst = 3; trail.lifetime = 0.4f;
    trail.acceleration = {0, 0, -500};
    impact.name = "PCyp.PBLP.Imp"; impact.maxParticles = impact.burst = 10; impact.lifetime = 0.3f;
    impact.sizes = {Vec3{400, 400, 1}, {300, 300, 1}, {200, 200, 1}, {100, 100, 1}};
    impact.sizeTime = impact.alphaTime = {0, 0.3f, 0.7f, 1};
    impact.alpha = {0, 1, 1, 0};
    impact.sizeCurve = impact.alphaCurve = true;
    CHECK(near(impact.sizeAt(0.5f).x, 250) && near(impact.alphaAt(0.15f), 0.5f) && near(impact.alphaAt(2), 0) && near(shot.sizeAt(0.9f).x, 30));
    scene.emitters = {shot, trail, impact};
    ShotEffects fx(scene);
    Slingshot sling;
    sling.shots.push_back({{1, 2, 3}, {1, 2, 3}, {}, 1, 0});
    CHECK(fx.available() && !ShotEffects(original::Scene{}).available());
    for (int i = 0; i < 6; ++i) fx.step(sling, 1 / 120.0f);
    const auto s = fx.sprites(sling, 1);
    CHECK(s.size() == 4 && s.back().emitter->name == "PCyp.Tir" && near(s.back().width, 0.3f) && near(s[0].width, 0.1f) && s[0].position.z < 3);
    sling.shots.clear();
    sling.impacts.push_back({{0, 0, 0}, ShotKind::Plain});
    fx.step(sling, 1 / 120.0f);
    CHECK(sling.impacts.empty() && fx.sprites(sling, 1).size() == 13);
    for (int i = 0; i < 60; ++i) fx.step(sling, 1 / 120.0f);
    CHECK(fx.sprites(sling, 1).empty());
}
static void testInventory() {
    Cheats none;
    Inventory v;
    CHECK(v.lives() == 5 && v.health == 10 && v.superEnergy == 0);
    v.health = 4;
    CHECK(v.injury() == 1 && v.add(Item::LightHeal, 3) && v.health == 7 && v.injury() == 0);
    CHECK(v.add(Item::HeavyHeal, 10) && v.health == 10 && !v.add(Item::LightHeal, 3));
    CHECK(v.add(Item::Bear, 49) && v.lives() == 5 && v.add(Item::Bear, 1) && v.lives() == 6 && v.count(Item::Bear) == 50);
    v.add(Item::SuperEnergy, 1000);
    CHECK(v.superEnergy == 240 && v.spendSuper(40, none) && v.superEnergy == 200 && !v.spendSuper(201, none));
    CHECK(!v.damage(50, true, none) && v.superEnergy == 150 && v.health == 10);
    CHECK(!v.damage(9, false, none) && v.injury() == 2 && v.damage(1, false, none));
    CHECK(v.die(none) && v.lives() == 5 && v.health == 0);
    v.revive();
    CHECK(v.health == 10);
    v.add(Item::Vince, 200);
    CHECK(v.count(Item::Vince) == 99);
    v.set(Item::Vince, 1);
    v.nextWeapon(1, none);
    CHECK(v.weapon == Item::Vince && v.canFire(none));
    v.fired(none);
    CHECK(v.weapon == 0 && v.count(Item::Vince) == 0);
    v.nextWeapon(1, none);
    CHECK(v.weapon == 0);
    v.add(0x32, 5);
    CHECK(v.count(0x32) == 1 && !v.add(0, 1) && !v.add(Item::Count, 1) && !v.add(Item::Bear, -1));
    v.set(Item::Life, 1);
    CHECK(!v.die(none));

    Cheats all;
    for (int i = 0; i < Cheats::kCount; ++i) all.at(i) = true;
    Inventory c;
    c.weapon = Item::Dave;
    c.fired(all);
    CHECK(c.canFire(all) && c.weapon == Item::Dave && !c.damage(100, false, all) && c.health == 10 && c.spendSuper(100, all));
    Inventory low;
    low.superEnergy = 1;
    low.drainSuper(2, all);
    CHECK(low.superEnergy == 1);
    low.drainSuper(2, none);
    CHECK(low.superEnergy == 0);
    for (int i = 0; i < 20; ++i) CHECK(c.die(all));
    c.revive();
    CHECK(c.lives() == 5);
    const SlingshotSettings base, s = slingshotFor(base, c, all);
    CHECK(near(s.damage, base.damage * base.ammoDamage[3] * base.power * 3) && s.bounces == 3 && s.cooldown < base.cooldown);

    SaveGame g{true, "niveauxiles/a/b.scn", {1.5f, -2, 3}, 0.5f, c, "5:1:2 9:3:1", false, {}, 0, 0}, back;
    g.inventory.set(Item::Bear, 123);
    g.inventory.superEnergy = 77;
    Cheats some, loaded;
    some.ammo = some.bounces = true;
    // What he holds goes into the save, and leaves his hand when he has none of it left.
    const int file = Item::ObjectFirst + 16;
    g.inventory.add(file, 1);
    g.inventory.held = 16;
    Ini ini = Ini::parse(writeSave(g, some));
    readSave(ini, back, loaded);
    CHECK(back.valid && back.level == g.level && near(back.position.y, -2) && back.inventory.count(Item::Bear) == 123 &&
          back.inventory.lives() == 5 && near(back.inventory.superEnergy, 77) && back.progress == g.progress);
    CHECK(back.inventory.held == 16);
    back.inventory.set(file, 0);
    CHECK(back.inventory.held == -1);
    CHECK(loaded.ammo && loaded.bounces && !loaded.lives && !loaded.energy && ini.warnings().empty());
    Ini empty = Ini::parse(writeSave({}, some));
    readSave(empty, back, loaded);
    CHECK(!back.valid && loaded.ammo);
}
static void testMenu() {
    const auto texts = parseTexts("junk\r\n[Begin]=New Game\r\n[Quit]=Quitter\n[CheatCode#1]=Infinite Lives");
    CHECK(texts.size() == 3 && texts.at("Begin") == "New Game");
    Menu m;
    Cheats c;
    m.setTexts(texts);
    CHECK(m.update({0, true}, c) == Menu::Action::None && !m.isOpen());
    using A = Menu::Action;
    using S = Menu::Screen;
    const MenuInput ok{0, true}, back{0, false, true};
    // The title: New Game takes the first empty place at once.
    m.setSlots({"", "", ""}, -1);
    m.open(false);
    CHECK(m.rows().size() == 5 && m.rows()[0].text == "New Game" && m.rows()[1].text == "Load Game" && m.rows()[4].text == "Quitter");
    CHECK(m.cursor() == 0 && m.update(ok, c) == A::NewGame && m.slot() == 0);
    CHECK(m.update(back, c) == A::None && m.isOpen());  // no game to go back to
    m.setSlots({"Demi Island", "", "Folks City"}, 2);
    m.open(false);
    CHECK(m.cursor() == 1 && m.update({-1, true}, c) == A::NewGame && m.slot() == 1);
    // Loading: a filled place offers to load or delete, an empty one does nothing.
    m.open(false);
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Slots && !m.picking() && m.cursor() == 2);
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Slot && m.rows().size() == 2 && m.update(ok, c) == A::Load);
    CHECK(m.update({1, true}, c) == A::None && m.screen() == S::Delete && m.cursor() == 0 && m.hint() == "Delete Save 3 for good?");
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Slot);
    m.update({-1, true}, c);
    CHECK(m.update({1, true}, c) == A::Erase && m.slot() == 2 && m.screen() == S::Slots && m.cursor() == 2);
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Slots);
    m.update(back, c);
    CHECK(m.screen() == S::Main);
    // With every place taken, New Game asks which one to replace.
    m.setSlots({"a", "b", "c"}, 1);
    m.open(false);
    CHECK(m.update({-1, true}, c) == A::None && m.screen() == S::Slots && m.picking() && m.cursor() == 1);
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Sure);
    CHECK(m.update(ok, c) == A::None && m.screen() == S::Slots && m.cursor() == 1);
    m.update(ok, c);
    CHECK(m.update({1, true}, c) == A::NewGame && m.slot() == 1);
    m.open(false);
    CHECK(!m.picking());
    m.setSlots({"", "", "Demi Island"}, 2);
    m.open(true);
    CHECK(m.rows().size() == 6 && m.rows()[1].text == "Save Game" && m.rows()[2].text == "Load Game" && m.update(ok, c) == A::Continue);
    CHECK(m.update({1, true}, c) == A::Save);
    CHECK(m.update({-1}, c) == A::None && m.update({-1, true}, c) == A::Quit);
    // Graphical Options
    m.setResolution("Resolution: Desktop");
    CHECK(m.update({-1, true}, c) == A::None && m.screen() == S::Options && m.boxes() && int(m.rows().size()) == Menu::kVisibleCheats);
    CHECK(m.update(ok, c) == A::OptionChanged && m.option() == Menu::Msaa);
    CHECK(m.update({1, true}, c) == A::OptionChanged && m.option() == Menu::Smaa);
    CHECK(m.update({-2, true}, c) == A::OptionChanged && m.option() == Menu::Resolution && m.rows()[5].text == "Resolution: Desktop");
    m.setResolution("Resolution: 1280 x 720");
    CHECK(m.rows()[5].text == "Resolution: 1280 x 720");
    m.update(back, c);
    CHECK(m.screen() == S::Main && m.cursor() == 4);
    m.update({-1, true}, c);
    CHECK(m.screen() == S::Cheats);
    CHECK(m.update(ok, c) == A::CheatsChanged && c.lives);
    m.update({1, true}, c);
    m.update({1, true}, c);
    CHECK(c.energy && c.ammo && !c.snipe);
    m.update(ok, c);
    CHECK(!c.ammo);
    for (int i = 0; i < 4; ++i) m.update({1}, c);
    CHECK(m.cursor() == 6 && m.firstVisible() == 1);
    m.update({1}, c);
    CHECK(m.cursor() == 0 && m.firstVisible() == 0);
    m.update(back, c);
    CHECK(m.screen() == S::Main && m.cursor() == 3);
    // The album: the free save on top, then the three games.
    m.setSlots({"Demi Island", "Joey's Island", "", ""}, 1);
    m.open(false);
    m.update(ok, c);
    CHECK(m.album() && m.rows().size() == 4 && m.cursor() == 2 && m.rows()[0].slot == SaveSlots::kFree);
    CHECK(m.update({-2, true}, c) == A::None && m.screen() == S::Slots);  // nothing in the free save, and no new game there
    m.openAlbum(0);
    CHECK(m.album() && m.rows().size() == 5 && m.cursor() == 1 && m.update(ok, c) == A::Keep && m.slot() == 0);  // his own
    m.openAlbum(0);
    CHECK(m.update({1, true}, c) == A::None && m.screen() == S::Replace);  // another game asks first
    m.update(back, c);
    CHECK(m.screen() == S::Album && m.cursor() == 2 && m.update({1, true}, c) == A::Keep && m.slot() == 2);
    m.openAlbum(0);
    CHECK(m.update({-1, true}, c) == A::Keep && m.slot() == SaveSlots::kFree);
    m.openAlbum(0);
    CHECK(m.update({3, true}, c) == A::Continue && m.update(back, c) == A::Continue);  // away without saving
}
static void testSaveSlots() {
    const auto folder = std::filesystem::temp_directory_path() / "eviltwin_test_slots";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    Cheats c;
    c.ammo = true;
    std::vector<std::string> trouble;
    SaveSlots s;
    s.load(folder, c, trouble);
    CHECK(s.latest() < 0);
    SaveGame g;
    g.valid = true;
    g.level = "niveauxiles/a/b.scn";
    g.hasBack = true;
    g.back = {1, 2, -3};
    g.time = 5000000000;
    CHECK(s.store(2, g, c));
    g.level = "niveauxiles/a/c.scn";
    CHECK(s.store(0, g, c) && s.latest() == 0 && s.store(2, s[2], c) && s.latest() == 2);
    SaveSlots t;
    Cheats d;
    t.load(folder, d, trouble);
    CHECK(t.latest() == 2 && t[0].level == g.level && !t[1].valid && t[2].level == "niveauxiles/a/b.scn" && t[2].hasBack && near(t[2].back.z, -3) && t[2].time == g.time);
    CHECK(d.ammo && !d.lives && trouble.empty());
    // A thrown away game is gone from the disk; the cheats in the first file stay.
    CHECK(t.erase(2, d) && t.erase(0, d) && t.latest() < 0);
    SaveSlots u;
    Cheats e;
    u.load(folder, e, trouble);
    CHECK(u.latest() < 0 && e.ammo && !std::filesystem::exists(folder / "eviltwin_save3.ini"));
    std::filesystem::remove_all(folder);
}
static void testFont() {
    using namespace original;
    CHECK(glyphOf('a') == 0 && glyphOf('A') == 26 && glyphOf('0') == 52 && glyphOf(' ') == -1 && glyphOf('-') == 79 && glyphOf('\xE9') == 85);
    SceneTexture t;
    t.format = SceneTexture::Format::Bc3;
    t.width = 64;
    t.height = 32;  // cells of one block
    t.levels = {{0, 64 * 32}};
    t.pixels.assign(64 * 32, 0);
    std::uint8_t* q = t.pixels.data() + 7 * 16 * 16;  // bottom row, first cell: 'a'
    q[0] = 255;
    for (int y = 0; y < 4; ++y) {  // index 0 (opaque) in the two middle columns, else 1 (clear)
        const int bits = 1 | 0 << 3 | 0 << 6 | 1 << 9;
        const int at = y * 12;
        q[2 + at / 8] = std::uint8_t(q[2 + at / 8] | bits << (at % 8));
        q[3 + at / 8] = std::uint8_t(q[3 + at / 8] | bits >> (8 - at % 8));
    }
    const auto e = glyphExtents(t);
    CHECK(near(e[0][0], 0.25f) && near(e[0][1], 0.75f) && near(e[1][0], 0.1f));
}
static void testBounce() {
    CollisionWorld w;
    w.boxes.push_back({{-5, 5, -5}, {5, 6, 5}});
    CHECK(near(w.cast({0, 0, 0}, {0, 1, 0}, 10, 0).normal.y, -1));
    std::vector<Enemy> none;
    SlingshotSettings s;
    s.gravity = 0;
    s.bounces = 1;
    Slingshot g;
    for (int i = 0; i < 100; ++i) g.step(true, i < 90, {0, 0, 0}, {0, 10, 0}, none, s, w, 1 / 120.0f);
    for (int i = 0; i < 60 && !g.shots.empty() && g.shots[0].velocity.y > 0; ++i) g.step(false, false, {}, {}, none, s, w, 1 / 120.0f);
    CHECK(g.shots.size() == 1 && g.shots[0].velocity.y < 0 && g.impacts.size() == 1 && g.shots[0].bounces == 0);
}
static void testBonuses() {
    original::SceneBonus b;
    CHECK(b.scaleAt(5) == 1);
    b.scaleFar = 0.33f;
    b.scaleDistance = 200;
    CHECK(near(b.scaleAt(0), 1) && near(b.scaleAt(500), 0.33f) && near(b.scaleAt(100), 0.665f));
    Level l;
    b.type = Item::LightHeal;
    b.respawn = 60;
    l.pickups.push_back({b, {1, 0, 0.5f}});
    CHECK(!l.collect({5, 0, 0}));
    const Level::Pickup* p = l.collect({0.8f, 0, 0});
    CHECK(p && p->bonus.type == Item::LightHeal && !l.collect({0.8f, 0, 0}));
    l.step({}, {}, -1, {}, 59);
    CHECK(!l.collect({0.8f, 0, 0}));
    l.step({}, {}, -1, {}, 2);
    CHECK(l.collect({0.8f, 0, 0}));
    // The original takes everything within a ball around his middle, also overhead.
    Level high;
    b.reach = 100;
    b.middle = {0, 0, 50};
    high.pickups.push_back({b, {0, 0, 1.45f}});
    CHECK(!high.collect({0.65f, 0, 0}) && high.collect({0.2f, 0, 0}));
}
// A room with a door at x = 1 m, a trigger before it and a way out behind it.
static void testFaces() {
    using W = ChunkWriter;
    const auto def = [](std::uint32_t id) { return W::chunk("def~", W::u32(id)); };
    const auto shape = [&](std::uint32_t id, float z) {
        return W::list("CEM\xD4", def(id) + W::chunk("cemt", W::u32(1) + W::u32(7) + W::f32(0) + W::f32(0) + W::f32(z)) + W::chunk("CMX\xD0", W::u32(1)));
    };
    // A mouth of 2 moods by 3 sounds, the last of which has no shape, and an eye.
    const std::string mouth = W::list("CEO\xC2", def(2) + W::chunk("ceob", W::u32(32) + W::u32(32) + W::u32(64) + W::u32(96) + W::u32(0) + W::u32(0) + W::f32(0.5f) + W::f32(0.25f) +
                                                                          W::u32(1) + W::u32(1) + W::u32(4) + W::u32(3) + W::u32(0) + W::u32(1) + W::u32(2) + W::u32(3)) +
                                                    W::chunk("ceo1", W::u32(0)) + shape(3, 0) + shape(4, 9));
    const std::string eye = W::list("CEO\xC2", def(5) + W::chunk("ceob", W::u32(32) + W::u32(32) + W::u32(64) + W::u32(64) + W::u32(0) + W::u32(0) + W::f32(0.5f) + W::f32(0.5f) +
                                                                        W::u32(0) + W::u32(1) + W::u32(5) + W::u32(0) + W::u32(0)) + W::chunk("ceo1", W::u32(1)));
    const auto mood = [&](std::uint32_t id, const std::string& name, int column, int eyes) {
        const auto picture = [&](std::uint32_t own, std::uint32_t region, int c, int r) {
            return W::list("CEO\xC3", def(own) + W::chunk("ceoc", W::u32(std::uint32_t(c)) + W::u32(std::uint32_t(r))) + W::chunk("CEO\xC2", W::u32(region)) + W::chunk("CEX\xD0", W::u32(id)));
        };
        return W::list("CEX\xD0", def(id) + W::chunk("cnam", W::u32(std::uint32_t(name.size())) + name) + picture(id + 1, 2, column, 0) + picture(id + 2, 5, 0, eyes));
    };
    const auto letter = [](char c, std::uint32_t row) { return std::string(1, c) + W::u32(row); };
    const std::string file = W::chunk("RIFF", "CMN\xC7" + W::list("CMX\xD0", def(1) + W::chunk("cent", W::u32(600)) + W::chunk("CMS\xC8", W::u32(9)) + mouth + eye +
        W::chunk("cmxp", W::u32(1) + W::u32(3) + letter('m', 0) + letter('a', 1) + letter('e', 2)) +
        W::chunk("cmx1", W::u32(3) + W::u32(1) + W::u32(0) + W::f32(4.05f) + W::f32(8) + W::f32(0.05f)) +
        mood(10, "calm", 0, 0) + mood(20, "glad", 1, 1) + W::chunk("CEX\xD0", W::u32(10))));
    const auto faces = original::parseFaces(original::parseChunks(original::Bytes(file.begin(), file.end())));
    CHECK(faces.size() == 1);
    if (faces.size() != 1) return;
    const original::Face& f = faces[0];
    CHECK(f.uid == 600 && f.state == 9 && f.regions.size() == 2 && f.moods.size() == 2 && f.usual == 1 && f.moods[0].name == "glad" && f.shapes.size() == 2);
    CHECK(f.regions[0].talks && f.regions[0].shapes == std::vector<int>({0, 1}) && f.regions[1].blinks && f.soundOf('e') == 2 && f.soundOf('x') == -1);
    CHECK(f.canBlink && f.blinks && near(f.blinkSpread, 8));

    original::Scene scene;
    scene.nodes.resize(1);
    scene.attachments = {{9, 0}};
    original::SceneMesh mesh;
    mesh.node = 0;
    mesh.vertices.resize(3);
    mesh.vertices[2].u = 0.25f;
    mesh.vertices[0].v = 0.75f;
    mesh.sources = {{7, 4}, {8, 6}, {8, 5}};
    scene.meshes.push_back(mesh);
    FacePlayer p(f, scene);
    CHECK(p.works() && p.mood() == 1);
    p.step(0.01f);  // the first thing is a blink
    CHECK(p.pictures()[1].column == 1);
    p.step(0.1f);
    CHECK(p.pictures()[1].column == 0);
    p.blink(false);
    p.speak({30, "m         a         e         ", "m___________________a_________"});
    const auto& v = scene.meshes[0].vertices;
    const auto run = [&](int frames) { for (int i = 0; i < frames * 4; ++i) p.step(1 / 120.0f); p.apply(scene); };
    run(5);
    CHECK(p.speaking() && p.pictures()[0].row == 0 && near(v[0].v, 0.75f));
    run(7);
    CHECK(p.pictures()[0].row == 1 && near(v[0].v, 0.5f) && v[0].position.z > 3 && v[0].position.z < 7);  // half way
    p.express(0);
    p.apply(scene);
    CHECK(p.pictures()[0].column == 1 && p.pictures()[0].row == 1 && near(v[0].u, 0.5f) && near(v[2].v, -0.5f) && near(v[2].u, 0.25f));
    run(9);
    CHECK(p.pictures()[0].row == 2 && near(v[0].position.z, 9, 0.1f) && near(v[1].u, 0));
    run(2);
    CHECK(!p.speaking() && p.pictures()[0].row == 0 && near(v[0].position.z, 0));  // shut again
    p.speak({30, "a", "a"});
    p.step(0.001f);
    CHECK(p.pictures()[0].row == 1);
    p.hush();
    CHECK(!p.speaking() && p.pictures()[0].row == 0);
    p.express(7);
    CHECK(p.mood() == 0);
}
static void testHeads() {
    using original::Film;
    using original::fourcc;
    Film f;
    f.uid = 200;
    f.players.push_back({"talker", {fourcc("CPR\xC7"), 500}, -1, {0, 1, 2}});
    Film::Tool head, wait, walk;
    walk.kind = Film::Kind::Movement;
    walk.player = 0;
    walk.path = {{{0, 0, 0}, 20, 100, true}, {{9000, 0, 0}, 20, 100, true}, {{100, 0, 0}, 20, 0, true}};  // he stands at the last point
    head.kind = Film::Kind::Body;
    wait.kind = Film::Kind::Timer;
    head.player = wait.player = 0;
    head.target.uid = 501;
    f.tools = {head, wait, walk};
    const auto look = [](int op, std::uint32_t at) { Film::Signal s; s.tool = 0; s.op = op; s.object.uid = at; return s; };
    Film::Signal always, later, along, arrived;
    along.tool = arrived.tool = 2;
    along.op = 13;  // from that point on, without the ones before
    along.type = arrived.type = 2;
    along.value = arrived.value = 2;
    later.op = 2;
    later.number[0] = 3;
    f.events.push_back({"look", false, true, {always}, {look(4, 502), along}});
    f.events.push_back({"behind", false, true, {later, arrived}, {look(4, 503)}});
    later.number[0] = 6;
    f.events.push_back({"enough", true, true, {later}, {look(5, 0)}});
    original::LogicData d;
    original::LogicObject o;
    o.uid = 200;
    o.type = original::LogicObject::Cinematic;
    d.objects.push_back(o);
    d.films.push_back(f);
    d.ids = {{500, 1}, {501, 2}, {502, 3}, {503, 4}};
    // A figure turned a quarter round, its head at 150 cm; what it looks at is aside, then behind.
    original::Scene scene;
    scene.nodes.resize(4);
    scene.nodes[0].local = Mat4::rotationZ(kPi / 2) * Mat4::scaleTranslate({1, 1, 1}, {100, 0, 0});
    scene.nodes[1].parent = 0;
    scene.nodes[1].local.m[3][2] = 150;
    scene.updateWorld();
    const auto put = [&](int n, Vec3 p) { scene.nodes[std::size_t(n)].local = Mat4::scaleTranslate({1, 1, 1}, p); };
    const Vec3 ahead = -Vec3{scene.nodes[1].world.m[1][0], scene.nodes[1].world.m[1][1], 0};
    const Vec3 eye{100, 0, 150}, aside = eye + ahead * 100 + cross({0, 0, 1}, ahead) * 100;
    put(2, aside);
    put(3, eye - ahead * 100);
    scene.attachments = {{1, 0}, {2, 1}, {3, 2}, {4, 3}};
    scene.updateWorld();
    std::vector<original::AnimationSet> none;
    Logic l(std::move(d), none, scene);
    l.start(scene, nullptr, nullptr);
    l.act(scene, 0, 0);
    const auto run = [&](float seconds) {
        for (float t = 0; t < seconds; t += 0.02f) {
            l.step(scene, LogicInput{}, 0.02f);
            l.turnHeads(scene, 0.02f);
        }
        const auto& m = scene.nodes[1].world.m;
        return -Vec3{m[1][0], m[1][1], m[1][2]};
    };
    const Mat4 before = scene.nodes[1].local;
    const Vec3 soon = run(0.1f), there = run(2);
    CHECK(dot(soon, ahead) < 0.9999f && dot(soon, normalize(aside - eye)) < 0.99f);  // on its way
    CHECK(dot(there, normalize(aside - eye)) > 0.999f);
    CHECK(near(scene.nodes[1].world.m[3][2], 150) && scene.nodes[1].world.m[2][2] > 0.999f);  // in its place, upright
    CHECK(dot(run(2.5f), normalize(aside - eye)) > 0.999f);  // not over its shoulder
    CHECK(l.filmTrouble.empty());
    CHECK(dot(run(4), ahead) > 0.9999f && std::memcmp(&before, &scene.nodes[1].local, sizeof before) == 0);
}

static void testFilms() {
    using original::Film;
    using original::fourcc;
    using K = Film::Kind;
    {  // from a file
        using W = ChunkWriter;
        const auto name = [](const std::string& s) { return W::chunk("xnam", W::u32(std::uint32_t(s.size() + 1)) + s + '\0'); };
        const auto def = [](std::uint32_t id) { return W::chunk("def~", W::u32(id)); };
        const std::string body = W::list("MMS\xC8", def(3) + name("cup") + W::chunk("mms1", W::u32(fourcc("CMS\xC8")) + W::u32(77)) +
                                                        W::list("MAC\xC8", def(4) + W::chunk("mact", W::u32(1) + W::u32(0))));
        const std::string timer = W::list("MTI\xCD", def(5) + W::list("MTA\xC7", def(6) + W::chunk("mtag", W::u32(2) + W::u32(3) + W::f32(1.5f))));
        const std::string player = W::list("MOB\xCA", def(2) + name("cook") + W::chunk("mob3", W::u32(fourcc("CPR\xC7")) + W::u32(76)) + body + timer);
        const auto event = [&](std::uint32_t id, const std::string& n, const std::string& what) { return W::list("MEV\xD4", def(id) + name(n) + what); };
        const std::string film = W::list("MMN\xC7", def(1) + W::chunk("xnam", W::u32(4) + std::string("tea\0", 4) + W::u32(9)) + player +
                                                         event(7, "drink", W::chunk("MTA\xC7", W::u32(6)) + W::chunk("MAC\xC8", W::u32(4))) + event(8, "<CUT>", ""));
        const std::string file = W::chunk("RIFF", "CMN\xC7" + film);
        const auto films = original::parseFilms(original::parseChunks(original::Bytes(file.begin(), file.end())));
        CHECK(films.size() == 1);
        if (films.size() == 1) {
            const Film& f = films[0];
            CHECK(f.uid == 9 && f.name == "tea" && f.players.size() == 1 && f.players[0].object.uid == 76 && f.tools.size() == 2 && f.events.size() == 2 && f.cut == 1);
            CHECK(f.tools[0].kind == K::Body && f.tools[0].target.uid == 77 && f.tools[1].kind == K::Timer);
            const Film::Event& e = f.events[0];
            CHECK(e.conditions.size() == 1 && e.conditions[0].tool == 1 && e.conditions[0].op == 2 && near(e.conditions[0].number[0], 1.5f));
            CHECK(e.actions.size() == 1 && e.actions[0].tool == 0 && e.actions[0].op == 1);
        }
    }
    // Someone walks a metre while a sentence of two seconds is spoken, leaves, and is back in the end.
    Film f;
    f.uid = 200;
    f.players.push_back({"walker", {fourcc("CPR\xC7"), 500}, -1, {0, 1, 2}});
    const auto tool = [&](K kind) { Film::Tool t; t.kind = kind; t.player = 0; t.target.uid = 500; f.tools.push_back(t); };
    tool(K::Movement);
    tool(K::Speech);
    tool(K::Body);
    f.tools[0].path = {{{0, 0, 0}, 20, 100, true}, {{100, 0, 0}, 5, 0, true}};
    f.tools[1].voices = {"000000000001", "000000000002"};
    const auto signal = [](int t, int op, std::uint32_t v) { Film::Signal s; s.tool = t; s.op = op; s.type = v ? 2 : 0; s.value = v; return s; };
    f.events.push_back({"start", false, true, {signal(-1, 0, 0)}, {signal(0, 7, 1), signal(1, 0, 1)}});
    f.events.push_back({"there", false, true, {signal(0, 0, 1), signal(1, 2, 1)}, {signal(2, 1, 0), signal(1, 0, 2)}});
    f.events.push_back({"end", true, true, {signal(1, 2, 2)}, {signal(2, 0, 0)}});
    f.events.push_back({"<CUT>", true, true, {}, {signal(2, 0, 0)}});
    f.cut = 3;
    original::LogicData d;
    original::LogicObject o;
    o.uid = 200;
    o.type = original::LogicObject::Cinematic;
    d.objects.push_back(o);
    d.films.push_back(f);
    d.ids[500] = 9;
    original::Scene scene;
    scene.nodes.resize(2);
    scene.nodes[1].parent = 0;
    scene.attachments = {{9, 1}};
    std::vector<original::AnimationSet> none;
    Logic l(std::move(d), none, scene);
    l.start(scene, nullptr, nullptr);
    std::vector<std::string> said;
    bool heard = true;
    l.say = [&](const std::string& key, int) { said.push_back(key); return heard ? 2.0f : 0.0f; };
    l.written = [](const std::string& key) { return std::vector<Logic::Line>{{"text " + key, 1}}; };
    const auto run = [&](float seconds) {
        for (int i = 0; i < int(seconds * 120); ++i) l.step(scene, {}, 1 / 120.0f);
        l.pose(scene, 1);
        scene.updateWorld();
    };
    run(0.1f);
    CHECK(!l.filming());
    l.act(scene, 0, 0);
    run(0.5f);
    CHECK(l.filming() && said.size() == 1 && said[0] == "000000000001");
    CHECK(scene.nodes[1].world.m[3][0] > 30 && scene.nodes[1].world.m[3][0] < 70);
    bool voiced = false;
    CHECK(l.subtitle(&voiced) && voiced);
    run(1);  // he is there, but the sentence is not over
    CHECK(near(scene.nodes[1].world.m[3][0], 97, 5) && l.visible[1] && said.size() == 1);
    run(0.7f);
    CHECK(!l.visible[1] && said.size() == 2);
    run(2.2f);
    CHECK(!l.filming() && l.visible[1] && l.filmTrouble.empty());
    // Without recordings the text decides how long it takes; one press skips it all.
    heard = false;
    l.act(scene, 0, 0);
    run(1.3f);
    CHECK(l.filming() && l.subtitle(&voiced) && !voiced && *l.subtitle() == "text 000000000002" && !l.visible[1]);
    l.skipFilms();
    run(0.1f);
    CHECK(!l.filming() && l.visible[1] && !l.subtitle());
    // Someone with a weight falls to a point below, 2000 cm/s2.
    Film drop;
    drop.uid = 201;
    drop.players.push_back({"faller", {fourcc("CPR\xC7"), 500}, -1, {0}});
    drop.tools.push_back(f.tools[0]);
    drop.tools[0].path = {{{0, 0, 1000}, 20, 0, true}, {{0, 0, 0}, 20, 0, true}};
    Film::Signal weight = signal(0, 12, std::uint32_t(-2000));
    drop.events.push_back({"start", false, true, {signal(-1, 0, 0)}, {signal(0, 10, 0), weight, signal(0, 8, 0)}});
    drop.events.push_back({"down", true, true, {signal(0, 0, 1)}, {}});
    original::LogicData falling;
    o.uid = 201;
    falling.objects.push_back(o);
    falling.films.push_back(drop);
    falling.ids[500] = 9;
    l = Logic(std::move(falling), none, scene);
    l.start(scene, nullptr, nullptr);
    l.act(scene, 0, 0);
    run(0.5f);
    CHECK(l.filming() && near(scene.nodes[1].world.m[3][2], 750, 40));
    run(0.6f);
    CHECK(!l.filming() && near(scene.nodes[1].world.m[3][2], 0, 1));
    // A lamp goes to strength 3 in two seconds; it is not needed for the film to end.
    Film light;
    light.uid = 202;
    light.players.push_back({"lamp", {fourcc("CNO\xC4"), 500}, -1, {0}});
    Film::Tool bulb;
    bulb.kind = K::Light;
    bulb.player = 0;
    bulb.target.uid = 500;
    light.tools = {bulb, f.tools[1]};
    Film::Signal fade = signal(0, 2, 0);
    fade.number[0] = 3;
    fade.number[1] = -1;
    light.events.push_back({"start", false, true, {signal(-1, 0, 0)}, {fade, signal(1, 0, 1)}});
    light.events.push_back({"end", true, true, {signal(1, 2, 1)}, {}});
    original::LogicData lit;
    o.uid = 202;
    lit.objects.push_back(o);
    lit.films.push_back(light);
    lit.ids[500] = 9;
    scene.lamps.resize(1);
    scene.lamps[0].node = 1;
    scene.lamps[0].strength = 1;
    l = Logic(std::move(lit), none, scene);
    l.say = [&](const std::string&, int) { return 3.0f; };
    l.start(scene, nullptr, nullptr);
    l.act(scene, 0, 0);
    run(1);
    CHECK(near(scene.lamps[0].strength, 2, 0.05f));
    run(1.5f);
    CHECK(l.filming() && scene.lamps[0].strength == 3);
}
static void testLogic() {
    using original::fourcc;
    using O = original::LogicObject;
    using R = original::LogicRule;
    const auto bytes = [](std::initializer_list<std::uint32_t> v) {
        original::Bytes b(v.size() * 4);
        std::memcpy(b.data(), v.begin(), b.size());
        return b;
    };
    CHECK(original::compareProperty(14, 5, 5) && !original::compareProperty(15, 5, 5) && original::compareProperty(12, std::uint32_t(-1), 0));

    const auto build = [&](Logic& l, original::Scene& scene, const original::Scenario* sc, const Persistent* kept) {
        scene.nodes.resize(2);
        scene.nodes[1].name = "door";
        scene.nodes[1].parent = 0;
        scene.attachments = {{9, 1}};
        const auto zone = [&](std::uint32_t id, float from) {
            original::SceneZone z;
            z.id = id;
            z.splits.push_back({{1, 0, 0}, -from, original::SceneZone::kInside, original::SceneZone::kOutside});
            scene.zones.push_back(z);
        };
        zone(20, 50);
        zone(21, 200);
        CHECK(scene.zones[0].contains({60, 0, 0}) && !scene.zones[0].contains({40, 0, 0}));
        original::LogicData d;
        const auto object = [&](std::uint32_t uid, int type, O::Reference r = {}) {
            O o;
            o.uid = uid;
            o.type = type;
            if (r.id) o.references.push_back(r);
            d.objects.push_back(o);
            return int(d.objects.size()) - 1;
        };
        const std::uint32_t zoneTag = fourcc("CTR\xC7");
        const int hero = object(100, O::Hero), trigger = object(101, O::Trigger, {zoneTag, 20});
        const int door = object(102, O::Mesh, {fourcc("CMS\xC8"), 9}), open = object(103, O::Bool);
        const int exit = object(104, O::SceneTrigger, {zoneTag, 21}), fade = object(105, O::BiState);
        d.objects[std::size_t(exit)].data[fourcc("atgs")] = bytes({2, 7});
        d.objects[std::size_t(exit)].data[fourcc("ats2")] = bytes({1});
        d.objects[std::size_t(fade)].external = true;
        d.rules.push_back({"open", {}, {{trigger, 0, hero, R::Started}}, {{door, 3, -1, 0}, {door, 5, -1, 0}, {open, 2, -1, 0}}});
        d.rules.push_back({"dark", {{open, 1, 1, 1}}, {{exit, 0, hero, R::Started}}, {{hero, 1, -1, 0}, {fade, 2, -1, 0}}});
        d.rules.push_back({"go", {{fade, 1, 1, 1}}, {{exit, 0, hero, R::Touching}}, {{exit, 2, -1, 0}}});
        std::vector<original::AnimationSet> none;
        l = Logic(std::move(d), none, scene);
        l.start(scene, sc, kept);
    };
    original::Scenario sc;
    sc.variables = {{103, 1, 0, true}};
    original::Scene scene;
    Logic l;
    build(l, scene, &sc, nullptr);
    const auto run = [&](float x, int steps) {
        LogicInput in;
        in.feet = {x, 0, 0};
        for (int i = 0; i < steps && !l.events.transport; ++i) l.step(scene, in, 1 / 120.0f);
    };
    run(0, 60);
    CHECK(l.visible[1] && l.solid[1] && l.heroActive());
    run(60, 1);
    CHECK(!l.visible[1] && !l.solid[1] && l.property(3, 1) == 1);
    run(300, 2);
    CHECK(!l.heroActive() && !l.events.transport);  // first the screen turns black
    run(300, 360);
    CHECK(l.events.transport && l.events.transport->mission == 2 && l.events.transport->level == 7 && l.events.transport->entry == 1);
    CHECK(near(l.fade(), 1));

    // What the scenario lists is kept, until the next mission.
    Persistent kept;
    l.store(sc, kept);
    CHECK(kept.get(103, 1) == 1u && !kept.get(102, 1));
    kept = Persistent::parse(kept.text());
    CHECK(kept.get(103, 1) == 1u && Persistent::parse("5:x").empty());
    // Someone who arrives in the way out can stay there.
    original::Scene again;
    build(l, again, &sc, &kept);
    CHECK(l.property(3, 1) == 1);
    LogicInput in;
    in.feet = {300, 0, 0};
    for (int i = 0; i < 240; ++i) l.step(again, in, 1 / 120.0f);
    CHECK(!l.events.transport && l.heroActive());
    kept.newMission(sc);
    CHECK(kept.empty());
    {   // A film that was seen stays seen.
        original::LogicData d;
        original::LogicObject film;
        film.uid = 200, film.id = 1, film.type = original::LogicObject::Type::Cinematic;
        d.objects.push_back(film);
        std::vector<original::AnimationSet> sets;
        original::Scene empty;
        original::Scenario listed;
        listed.variables = {{200, 1, 0, false}};
        Persistent seen;
        seen.set(200, 1, 1);
        Logic cinema(std::move(d), sets, empty, {});
        cinema.start(empty, &listed, &seen);
        CHECK(cinema.property(0, 1) == 1);
        Persistent after;
        cinema.store(listed, after);
        CHECK(after.get(200, 1) == 1u);
    }
}
// What moves by itself in a level: seesaws, skipping ropes, the shaking camera, shadows, sparks.
static void testMechanics() {
    using original::fourcc;
    using O = original::LogicObject;
    const auto floats = [](std::initializer_list<float> v) {
        original::Bytes b(v.size() * 4);
        std::memcpy(b.data(), std::data(v), b.size());
        return b;
    };
    std::vector<original::AnimationSet> none;
    constexpr float dt = 1 / 120.0f;
    {   // He stands 2 m beside the middle of a plank: his side goes down to the limit, then it swings back to rest.
        original::Scene scene;
        scene.nodes.resize(1);
        scene.attachments = {{9, 0}};
        original::LogicData d;
        O o;
        o.type = O::Seesaw;
        o.references = {{fourcc("CMS\xC8"), 9}};
        o.data[fourcc("abas")] = floats({0.9f, 1.005f, 1, -20, 20, 1, 0, 0});
        o.data[fourcc("aba2")] = floats({0.2f});
        o.data[fourcc("aba4")] = floats({0.1f});
        d.objects.push_back(o);
        Logic l(std::move(d), none, scene);
        l.start(scene, nullptr, nullptr);
        LogicInput in;
        in.feet = {200, 0, 0};
        l.act(scene, 0, 2, -1);
        for (int i = 0; i < 240; ++i) l.step(scene, in, dt);
        l.pose(scene, 1);
        scene.updateWorld();
        const float end = transformPoint({200, 0, 0}, scene.nodes[0].world).z;
        CHECK(near(end, -200 * std::sin(radians(20.f)), 1));
        l.act(scene, 0, 3, -1);
        in.feet = {5000, 0, 0};
        for (int i = 0; i < 1200; ++i) l.step(scene, in, dt);
        l.pose(scene, 1);
        scene.updateWorld();
        CHECK(std::fabs(transformPoint({200, 0, 0}, scene.nodes[0].world).z) < 4);
    }
    {   // One turn per second between two hands 4 m apart: it hits who stands below, but not all the time.
        original::Scene scene;
        scene.nodes.resize(1);
        scene.nodes[0].world = scene.nodes[0].local = Mat4::scaleTranslate({1, 1, 1}, {-200, 0, 100});
        original::SceneBolt bolt;
        bolt.id = 5;
        bolt.node = 0;
        bolt.curved = true;
        bolt.amplitude = 0;
        bolt.end = {200, 0, 100};
        scene.bolts.push_back(bolt);
        original::LogicData d;
        O o;
        o.type = O::Rope;
        o.references = {{fourcc("CFX\xCC"), 5}};
        o.data[fourcc("aecl")] = floats({-100, 0, -20, 100, 0, -20, 2 * kPi, 0, 1, 0, 0});
        d.objects.push_back(o);
        Logic l(std::move(d), none, scene);
        l.start(scene, nullptr, nullptr);
        LogicInput in;
        in.feet = {0, 0, 0};
        const auto turn = [&] {
            int hits = 0;
            for (int i = 0; i < 120; ++i) { l.step(scene, in, dt); hits += l.property(0, 1) != 0; }
            return hits;
        };
        CHECK(turn() == 0);
        l.act(scene, 0, 3, -1);
        const int hits = turn();
        CHECK(l.property(0, 3) == 1 && hits > 0 && hits < 80);
        in.feet.y = 400;
        CHECK(turn() == 0);
    }
    {
        original::Scene scene;
        scene.nodes.resize(1);
        original::LogicData d;
        O o;
        o.type = O::CameraShake;
        o.data[fourcc("acsh")] = floats({30, 0.5f});
        d.objects.push_back(o);
        Logic l(std::move(d), none, scene);
        l.start(scene, nullptr, nullptr);
        l.act(scene, 0, 2, -1);
        float most = 0;
        for (int i = 0; i < 50; ++i) { l.step(scene, {}, dt); most = std::max(most, l.shake()); CHECK(l.shake() >= 0 && l.shake() <= 30); }
        for (int i = 0; i < 20; ++i) l.step(scene, {}, dt);
        CHECK(most > 5 && l.shake() == 0);
    }
    {   // A shadow lies on the floor and shrinks or grows with the height.
        const CollisionWorld w = meshWorld();
        Shadows::Shadow s;
        s.far = 0.5f;
        s.near = 1.5f;
        s.height = 200;
        CHECK(near(s.size(0), 1.5f) && near(s.size(100), 1) && near(s.size(500), 0.5f));
        Mat4 m;
        CHECK(Shadows::place(s, {0, 0, 1}, w, m) && near(m.m[3][2], 0.01f) && near(m.m[0][0] * m.m[0][0] + m.m[0][1] * m.m[0][1], 1e-4f, 1e-5f));
        CHECK(!Shadows::place(s, {900, 900, 1}, w, m));
    }
    {   // Sparks fall; a burst gives as many as the file says, and they burn out.
        original::Scene scene;
        scene.nodes.resize(1);
        original::SceneEmitter e;
        e.id = 3;
        e.node = 0;
        e.maxParticles = 10;
        e.burst = 4;
        e.lifetime = 0.5f;
        e.once = true;
        e.acceleration = {0, 0, -1000};
        scene.emitters.push_back(e);
        Particles p(scene);
        CHECK(p.size() == 1 && p.find(3) == 0 && p.find(4) == -1);
        p.burst(0);
        for (int i = 0; i < 24; ++i) p.step(scene, nullptr, nullptr, dt);
        CHECK(p[0].particles.size() == 4 && p[0].particles[0].position.z < -10);
        for (int i = 0; i < 60; ++i) p.step(scene, nullptr, nullptr, dt);
        CHECK(p[0].particles.empty());
    }
}
// An enemy made of the same words as in a level file, on the floor of the test mesh.
// Two speak at once, each with a number of its own; the camera of the hero is not the hero.
static void testFilmVoices() {
    using original::Film;
    using original::fourcc;
    Film f;
    f.uid = 200;
    f.players.push_back({"hero", {fourcc("CMN\xC7"), 700}, -1, {0}});
    f.players.push_back({"his camera", {fourcc("CCA\xCD"), 700}, -1, {1, 2}});
    for (int i = 0; i < 2; ++i) {
        Film::Tool t;
        t.kind = Film::Kind::Speech;
        t.player = i;
        t.voices = {i ? "000000000002" : "000000000001", "000000000003"};
        f.tools.push_back(t);
    }
    Film::Tool way;
    way.kind = Film::Kind::Movement;
    way.player = 1;
    way.path = {{{500, 0, 0}, 20, 100, true}, {{900, 0, 0}, 5, 0, true}};
    f.tools.push_back(way);
    const auto signal = [](int t, int op, std::uint32_t v) { Film::Signal x; x.tool = t; x.op = op; x.type = v ? 2 : 0; x.value = v; return x; };
    f.events.push_back({"start", false, true, {signal(-1, 0, 0)}, {signal(0, 0, 1), signal(1, 0, 1), signal(2, 7, 1)}});
    f.events.push_back({"off", false, false, {signal(0, 2, 1)}, {signal(0, 1, 0)}});  // switched off: would silence the first
    f.events.push_back({"end", true, true, {signal(0, 2, 1), signal(1, 2, 1)}, {}});
    original::LogicData d;
    original::LogicObject o;
    o.uid = 200;
    o.type = original::LogicObject::Cinematic;
    d.objects.push_back(o);
    d.films.push_back(f);
    original::Scene scene;
    scene.nodes.resize(1);
    std::vector<original::AnimationSet> none;
    const original::Scene model;
    const std::map<std::uint32_t, std::uint32_t> ids{{700, 7}};
    Logic l(std::move(d), none, scene, HeroModel{&model, &none, &ids});
    l.start(scene, nullptr, nullptr);
    std::vector<int> speaking, hushed;
    l.say = [&](const std::string& key, int speech) { speaking.push_back(speech); return key.ends_with("1") ? 2.0f : 1.0f; };
    l.hush = [&](int speech) { hushed.push_back(speech); };
    l.written = [](const std::string& key) { return std::vector<Logic::Line>{{key, 1}}; };
    l.act(scene, 0, 0);
    for (int i = 0; i < 60; ++i) l.step(scene, {}, 1 / 120.0f);
    CHECK(speaking.size() == 2 && speaking[0] != speaking[1] && speaking[0] > 0 && speaking[1] > 0);
    CHECK(l.subtitle() && *l.subtitle() == "000000000002");
    CHECK(l.filmedHero() && !l.filmedHero()->moved);  // only his camera did
    for (int i = 0; i < 120; ++i) l.step(scene, {}, 1 / 120.0f);
    CHECK(l.filming() && std::find(hushed.begin(), hushed.end(), speaking[0]) == hushed.end());  // the first goes on
    for (int i = 0; i < 120; ++i) l.step(scene, {}, 1 / 120.0f);
    CHECK(!l.filming());
    // One tool that speaks on: its first line is heard beneath the second, but stops when the film is skipped.
    Film g = f;
    g.events.clear();
    g.events.push_back({"start", false, true, {signal(-1, 0, 0)}, {signal(0, 0, 1)}});
    g.events.push_back({"on", false, true, {signal(0, 1, 1)}, {signal(0, 0, 2)}});
    g.events.push_back({"end", true, true, {signal(0, 2, 2)}, {}});
    original::LogicData e;
    e.objects.push_back(o);
    e.films.push_back(g);
    std::vector<original::AnimationSet> bare;
    Logic m(std::move(e), bare, scene, HeroModel{&model, &none, &ids});
    m.start(scene, nullptr, nullptr);
    speaking.clear();
    hushed.clear();
    m.say = l.say;
    m.hush = l.hush;
    m.act(scene, 0, 0);
    for (int i = 0; i < 30; ++i) m.step(scene, {}, 1 / 120.0f);
    CHECK(speaking.size() == 2 && hushed.empty());
    m.skipFilms();
    m.step(scene, {}, 1 / 120.0f);
    CHECK(!m.filming() && hushed.size() == 2);
    // What is said as the film ends of itself is finished, with its text.
    g.events[2] = {"end", true, true, {signal(0, 1, 2)}, {}};
    original::LogicData e2;
    e2.objects.push_back(o);
    e2.films.push_back(g);
    Logic q(std::move(e2), bare, scene, HeroModel{&model, &none, &ids});
    q.start(scene, nullptr, nullptr);
    hushed.clear();
    q.say = l.say;
    q.hush = l.hush;
    q.written = l.written;
    q.act(scene, 0, 0);
    for (int i = 0; i < 30; ++i) q.step(scene, {}, 1 / 120.0f);
    CHECK(!q.filming() && hushed.empty() && q.subtitle() && *q.subtitle() == "000000000003");
    for (int i = 0; i < 120; ++i) q.step(scene, {}, 1 / 120.0f);
    CHECK(!q.subtitle());
}
static void testNet() {
    using original::fourcc;
    using O = original::LogicObject;
    using R = original::LogicRule;
    const auto f = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    const auto run = [&](bool byFall, float force, float most, float fall, int times) {
        original::LogicData d;
        O hero, net;
        hero.uid = 1;
        hero.type = O::Hero;
        net.uid = 2;
        net.type = O::Net;
        net.references.push_back({fourcc("CMS\xC8"), 9});
        original::Bytes b(29);
        const float numbers[4] = {3, 0.994f, 40, 0.5f}, rest[3] = {0.8f, force, 10};
        std::memcpy(b.data(), numbers, 16);
        b[16] = 1;
        std::memcpy(b.data() + 17, rest, 12);
        net.data[fourcc("anet")] = b;
        const auto words = [](std::vector<std::uint32_t> v) { original::Bytes q(v.size() * 4); std::memcpy(q.data(), v.data(), q.size()); return q; };
        net.data[fourcc("ane4")] = words({f(500), f(most)});
        net.data[fourcc("ane5")] = words({byFall});
        d.objects = {hero, net};
        d.rules.push_back({"on", {}, {{0, 0, 1, R::Started}}, {{1, 3, -1, 0}}});
        d.rules.push_back({"off", {}, {{0, 0, 1, R::Stopped}}, {{1, 4, -1, 0}, {0, 50, -1, 0}}});
        original::Scene scene;
        scene.nodes.resize(2);
        scene.nodes[1].parent = 0;
        scene.attachments = {{9, 1}};
        std::vector<original::AnimationSet> none;
        Logic l(std::move(d), none, scene);
        l.start(scene, nullptr, nullptr);
        std::vector<float> thrown;
        for (int n = 0; n < times; ++n) {
            LogicInput in;
            in.grounded = false;
            in.feet.z = 1000;
            l.step(scene, in, 1 / 120.0f);
            in.feet.z -= fall / 120;
            l.step(scene, in, 1 / 120.0f);
            in.grounded = true;
            in.standingOn = 1;
            for (int i = 0; i < 60 && l.events.bounce == 0; ++i) l.step(scene, in, 1 / 120.0f);
            thrown.push_back(std::exchange(l.events.bounce, 0.0f));
        }
        return thrown;
    };
    const auto steady = run(false, 1250, 2500, 900, 7);
    CHECK(near(steady[0], 1250) && near(steady[1], 1000) && near(steady[2], 800) && near(steady[4], 512, 0.1f) && steady[5] == 0 && near(steady[6], 1250));
    CHECK(near(run(false, 1250, 1000, 900, 1)[0], 1000));       // its most
    CHECK(near(run(true, 35, 1000, 900, 1)[0], 1050, 2));       // by how fast he comes down
}
static void testCharacter() {
    using original::fourcc;
    using O = original::LogicObject;
    original::Scene scene;
    scene.nodes.resize(1);
    scene.nodes[0].id = 9;
    original::AnimationSet set;
    set.targets = {9};
    set.animations.resize(1);
    set.animations[0].position.resize(1);
    set.animations[0].scale.resize(1);
    set.animations[0].rotation.resize(1);
    const auto put = [](O& o, std::uint32_t tag, std::vector<std::uint32_t> v) {
        original::Bytes b(v.size() * 4);
        std::memcpy(b.data(), v.data(), b.size());
        o.data[tag] = b;
    };
    const auto f = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    O perso, mover, see, strike;
    perso.type = O::Character;
    perso.uid = 77;
    std::vector<std::uint32_t> w(146, 0);
    w[0] = 0x4 | 0x200 | 0x20000;  // keeps to its home, stands, strikes
    w[1] = Character::StateCount;
    w[2] = f(4); w[8] = f(1); w[9] = f(3);
    w[10] = 3; w[11] = 2; w[111] = 5;
    w[17] = f(2); w[18] = 2;  // comes back after 2 s
    w[20] = w[21] = Character::Chase;
    w[22] = 1; w[24] = 1;
    for (std::uint32_t i = 0; i < Character::StateCount; ++i) {
        w[25 + 4 * i] = f(i == Character::Chase ? 300.0f : 0.0f);
        w[26 + 4 * i] = 1;
        w[28 + 4 * i] = f(30);
        original::Clip c;
        c.id = 100 + i;
        c.length = 15;
        set.clips.push_back(c);
        perso.references.push_back({fourcc("CAN\xC9"), 100 + i});
    }
    w[114] = w[138] = f(-1500);
    w[113] = w[137] = f(-1000);
    w[117] = f(700.0f * 700.0f);
    w[135] = f(1);
    w[123] = f(5);  // how long the bubble lasts
    put(perso, fourcc("ape5"), w);
    put(perso, fourcc("ape6"), {1, 0, 0, 0, 0, 0x40000000});
    put(perso, fourcc("ape8"), {f(2), f(8)});
    put(perso, fourcc("ap10"), {5, f(0.8f)});
    perso.references.push_back({fourcc("CMV\xD4"), 1});
    perso.references.push_back({fourcc("CDE\xD4"), 2});
    perso.references.push_back({fourcc("CDE\xD4"), 3});
    std::vector<std::uint32_t> m(37, 0);
    m[20] = f(60); m[34] = f(-60); m[35] = f(50);  // the hand
    put(mover, fourcc("cmvt"), m);
    put(mover, fourcc("cmv8"), {f(1), 0, 0, f(1)});
    put(mover, fourcc("PRUN"), {9});
    put(strike, fourcc("cdet"), {f(0), f(1), 0, f(110.0f * 110.0f), 0, 0, 0, 1, 0, 1, f(50), f(50)});
    put(see, fourcc("cdet"), {f(0.5f), f(1), 0, f(900.0f * 900.0f), 0, 1, 1, 1, 0, 1, f(50), f(50)});
    original::LogicData d;
    d.objects.push_back(perso);
    d.parts = {{{fourcc("CMV\xD4"), 1}, mover}, {{fourcc("CDE\xD4"), 2}, strike}, {{fourcc("CDE\xD4"), 3}, see}};
    const std::vector<original::AnimationSet> sets{set};
    {  // its shots are as its generator says
        original::Scene armed = scene;
        armed.emitters.resize(2);
        armed.emitters[1].id = 5;
        armed.emitters[1].velocity = {0, -1500, 400};
        armed.emitters[1].acceleration = {0, 0, -100};
        armed.emitters[1].lifetime = 1.5f;
        armed.emitters[1].radius = 30;
        original::LogicData with = d;
        with.objects[0].references.push_back({fourcc("CGE\xCE"), 5});
        const auto shooter = Character::create(with, 0, sets, armed);
        CHECK(shooter && shooter->shot().emitter == 1 && near(shooter->shot().speed, 1500) && near(shooter->shot().fall, 100) &&
              near(shooter->shot().life, 1.5f) && near(shooter->shot().radius, 30));
    }
    auto made = Character::create(d, 0, sets, scene);
    CHECK(made && made->root() == 0);
    if (!made) return;
    Character c = std::move(*made);
    const CollisionWorld world = meshWorld();
    Character::Target hero{{-1500, -1500, 0}};  // behind it
    bool struck = false;
    const auto run = [&](float seconds) {
        for (int i = 0; i < int(seconds * 120); ++i) {
            c.step(hero, world, 1 / 120.0f);
            c.pose(scene, 1);
            scene.updateWorld();
            c.strike(scene, hero);
            struck |= c.striking();
        }
    };
    CHECK(!c.shown());
    c.activate();
    run(1);
    CHECK(c.shown() && c.state() == Character::Stand && std::fabs(c.position().z) < 2 && !c.awake());
    hero.feet = {-500, -1500, 0};  // in front
    run(0.2f);
    CHECK(c.state() == Character::Chase && c.awake());
    run(3);
    CHECK(struck && length(hero.feet - c.position()) < 130 && c.touchDamage() == 2 && c.attackDamage() == 5);
    // Three hits, not faster than it lets itself be hit; then it is gone, and comes back.
    c.hit(Character::Hit, 1);
    c.hit(Character::Hit, 1);
    CHECK(c.life() == 2 && c.state() == Character::Hit);
    run(1);
    c.hit(Character::Hit, 1);
    run(1);
    c.hit(Character::Hit, 1);
    CHECK(c.life() == 0 && c.state() == Character::Die && !c.alive());
    run(1);
    CHECK(c.active() && !c.shown());
    hero.feet = {-1500, -1500, 0};
    run(2);
    CHECK(c.shown() && c.life() == 3 && length(c.position() - Vec3{-1000, -1500, 0}) < 5);
    // Out of sight, or without a way to come closer, it gives up.
    c.setLooking(false);
    hero.feet = {-500, -1500, 0};
    run(1);
    CHECK(c.state() == Character::Stand);
    c.holdByJoce();
    CHECK(c.state() == Character::HeldByJoce);
    {  // the bubble is rolled with the stick
        const Vec3 from = c.position();
        c.drive({1, 0, 0});
        run(0.5f);
        CHECK(c.driven() && c.position().x > from.x + 150 && std::fabs(c.position().y - from.y) < 5);
        c.drive({});
    }
    c.hit(Character::Hit, 1);
    CHECK(c.life() <= 0 && c.joceDone());
    c.deactivate();
    CHECK(!c.active() && !c.shown());
}
// The parts that a boss of a test needs: one node per id, clips of half a second.
struct BossStage {
    original::Scene scene;
    original::LogicData data;
    original::AnimationSet set;
    BossStage() { data.objects.resize(1); }
    static std::uint32_t f(float v) { return std::bit_cast<std::uint32_t>(v); }
    static void put(original::LogicObject& o, std::uint32_t tag, const std::vector<std::uint32_t>& v) {
        original::Bytes b(v.size() * 4);
        std::memcpy(b.data(), v.data(), b.size());
        o.data[tag] = b;
    }
    int node(std::uint32_t id, Vec3 at = {}) {
        original::SceneNode n;
        n.id = id;
        n.name = "node" + std::to_string(id);
        n.local = Mat4::scaleTranslate({1, 1, 1}, at);
        scene.nodes.push_back(n);
        scene.attachments.push_back({id, int(scene.nodes.size()) - 1});
        return int(scene.nodes.size()) - 1;
    }
    void refer(std::uint32_t tag, std::uint32_t id) { data.objects[0].references.push_back({tag, id}); }
    void clips(std::uint32_t first, std::uint32_t n, float frames) {
        set.targets = {1};
        set.animations.resize(1);
        set.animations[0].position.resize(1);
        set.animations[0].scale.resize(1);
        set.animations[0].rotation.resize(1);
        for (std::uint32_t i = 0; i < n; ++i) {
            original::Clip c;
            c.id = first + i;
            c.length = frames;
            c.segments.push_back({0, frames, 30, false, true, true});
            set.clips.push_back(c);
            refer(original::fourcc("CAN\xC9"), c.id);
        }
    }
};
static void testBosses() {
    using original::fourcc;
    using O = original::LogicObject;
    const auto f = [](float v) { return BossStage::f(v); };
    {  // on his throne: faces the statues in turn, each can fall on him once
        BossStage t;
        t.node(1);
        t.scene.updateWorld();
        t.data.objects[0].type = O::ThroneEvilCyp;
        t.clips(100, 12, 15);
        t.refer(fourcc("CNO\xC4"), 1);
        std::vector<std::uint32_t> w(35, 0);
        w[14] = f(1); w[15] = f(9);
        w[32] = w[33] = 1;
        w[34] = f(20);
        BossStage::put(t.data.objects[0], fourcc("aec2"), w);
        Particles particles(t.scene);
        Bolts bolts(t.scene);
        const auto b = Boss::create(t.data, 0, {t.set}, t.scene, particles, bolts);
        CHECK(b != nullptr);
        if (!b) return;
        Boss::World world{t.scene, nullptr, particles, bolts, {}, true, {}, [](int, bool) {}, [](int, bool) {}, [](int) {}, [](int, float) {}, 0, {}, -1, {}, 1 / 120.0f};
        b->reset(world);
        b->activate(world);
        const auto run = [&](float seconds) { for (int i = 0; i < int(seconds * 120); ++i) b->step(world); };
        run(1);
        CHECK(b->state() == 13);  // waits for the film
        b->act(7, 0, world);
        CHECK(b->state() == 0);
        run(1);
        CHECK(b->state() == 5 && b->property(5) == 1 && b->property(10) == 1);
        run(5);  // his patience runs four times as fast
        CHECK(b->state() == 1 || b->state() == 6);
        CHECK(b->property(5) == 0);
        for (int fallen = 0; fallen < 4; ++fallen) {
            CHECK(b->property(1) == 1);
            for (int i = 0; i < 1200 && !(b->state() >= 4 && b->state() < 8); ++i) b->step(world);
            const int facing = b->state() - 4;
            b->act(3 + (facing + 1) % 4, 0, world);  // one that he does not face does nothing
            CHECK(b->state() == facing + 4);
            b->act(3 + facing, 0, world);
            CHECK(b->state() == facing + 8);
            run(1);
        }
        CHECK(b->property(1) == 0 && !b->active());
    }
    {  // the last fight: what is struck burns, and he jumps on until nothing is left
        BossStage t;
        t.node(1, {0, 0, 0});
        t.data.objects[0].type = O::MasterEvilCyp;
        t.clips(100, 4, 60);
        t.refer(fourcc("CMV\xD4"), 2);
        O mover;
        std::vector<std::uint32_t> m(37, 0);
        BossStage::put(mover, fourcc("cmvt"), m);
        BossStage::put(mover, fourcc("PRUN"), {1});
        t.data.parts[{fourcc("CMV\xD4"), 2}] = mover;
        for (std::uint32_t i = 0; i < 39; ++i) {
            original::SceneEmitter e;
            e.id = 200 + i;
            e.node = 0;
            t.scene.emitters.push_back(e);
            t.refer(fourcc("CGE\xCE"), e.id);
        }
        for (std::uint32_t i = 0; i < 36; ++i) {
            t.node(300 + i, {float(i / 6) * 500, float(i % 6) * 500, 0});
            t.refer(fourcc("CMS\xC8"), 300 + i);
        }
        t.scene.updateWorld();
        std::vector<std::uint32_t> w(101, 0);
        w[12] = f(21); w[13] = f(35); w[16] = f(35); w[17] = f(40);
        w[18] = f(2); w[19] = f(3); w[24] = f(15); w[25] = f(5);
        w[98] = f(13); w[99] = f(24); w[100] = f(300);
        BossStage::put(t.data.objects[0], fourcc("aec3"), w);
        Particles particles(t.scene);
        Bolts bolts(t.scene);
        const auto b = Boss::create(t.data, 0, {t.set}, t.scene, particles, bolts);
        CHECK(b != nullptr);
        if (!b) return;
        Boss::World world{t.scene, nullptr, particles, bolts, {2500, 2500, 0}, true, {}, [](int, bool) {}, [](int, bool) {}, [](int) {}, [](int, float) {}, 0, {}, -1, {}, 1 / 120.0f};
        b->reset(world);
        b->activate(world);
        b->step(world);
        CHECK(b->state() == 6);
        b->act(5, 0, world);
        CHECK(b->state() == 2 && b->property(2) == 1);
        const auto run = [&](float seconds) { for (int i = 0; i < int(seconds * 120); ++i) { b->step(world); world.struck.clear(); } };
        run(6.5f);
        CHECK(b->state() == 0 && b->property(2) == 0);  // Cyprien's turn
        run(15);
        CHECK(b->state() == 2 && b->property(2) == 1);
        world.struck = {1};  // his own platform: the first node after his
        run(3);
        b->pose(t.scene, 1);
        t.scene.updateWorld();
        const auto& at = t.scene.nodes[0].world.m;
        CHECK(near(at[3][0], 500, 1) && near(at[3][1], 500, 1));  // of the neighbours the one worth most
        world.standingOn = 1;  // and Cyprien on what burns
        run(0.1f);
        CHECK(b->property(3) == 1);
        world.standingOn = -1;
        b->heroRestarted(world);
        CHECK(b->property(3) == 0 && world.placeHero.has_value());
        for (int i = 1; i <= 36; ++i)
            if (i != 8) world.struck.push_back(i);
        world.struck.push_back(8);
        run(3);
        CHECK(b->property(1) == 0 && !b->active());
    }
}
static void testScenario() {
    const auto sc = original::parseScenario(
        "[NbMis]=001\r\n[Mis000 - Name]=isle\r\n[Mis000 - Path]=niveauxiles\\Isle\\\r\n[Mis000 - NbLvl]=002\r\n"
        "[Mis000 - LvlName000]=one\r\n[Mis000 - LvlPath000]=one\\\r\n[Mis000 - LvlFile000]=One.Scn\r\n[Mis000 - Lvl000 - NbRpt]=001\r\n"
        "[Mis000 - Lvl000 - Rpt000 - Name]=XDoor\r\n[Mis000 - Lvl000 - Rpt000 - Position002]=250.5\r\n"
        "[Mis000 - LvlName001]=two\r\n[Mis000 - LvlPath001]=two\\\r\n[Mis000 - LvlFile001]=<Aucun>\r\n[Mis000 - Lvl001 - NbRpt]=000\r\n");
    const auto* one = sc.find("niveauxiles/isle/one/one.scn");
    CHECK(one && one->index == 0 && one->entries.size() == 1 && one->entries[0].name == "XDoor" && near(one->entries[0].position.y, 250.5f));
    CHECK(sc.find(0, 1) && sc.find(0, 1)->path == "niveauxiles/isle/two/two.scn" && !sc.find(0, 2) && !sc.find(3, 0));
    // The flags of the story ("PtsSck") hold for the whole game; the hero's own list does not count here.
    const auto flags = original::parseScenario(
        "[NbSco]=002\r\n[Sco 000 - NbUID]=001\r\n[Sco 000 - Name]=PtsSck\r\n[Sco 000 - UID 000]=71492141\r\n"
        "[Sco 001 - NbUID]=001\r\n[Sco 001 - Name]=Cyprien\r\n[Sco 001 - UID 000]=4024329\r\n");
    const auto* flag = flags.variable(71492141, 1);
    CHECK(flag && flag->initial == 0 && !flag->perMission && !flags.variable(4024329, 1));
}
static void testVfs() {
    namespace fs = std::filesystem;
    const fs::path d = fs::temp_directory_path() / "et_vfs_test";
    fs::remove_all(d);
    fs::create_directories(d / "Main" / "Loading");
    std::ofstream(d / "Main" / "Loading" / "Loading-1.4X3", std::ios::binary) << "data";
    Vfs v;
    CHECK(v.mount(d) == 1);
    CHECK(v.exists("main\\LOADING\\loading-1.4x3") && v.exists("main/../Main/./loading/loading-1.4x3"));
    const auto data = v.read("MAIN/loading/loading-1.4x3");
    CHECK(data && data->size() == 4 && !v.read("missing"));
    CHECK(v.countByExtension()[".4x3"] == 1);
    // The game is found next to the program, and in a folder below; a half one does not count.
    const fs::path game = d / "a" / "Evil Twin", half = d / "a" / "Demo";
    fs::create_directories(game / "NiveauxIles");
    fs::create_directories(half / "niveauxiles");
    CHECK(!isGameFolder(game) && findGame({d}).empty());
    std::ofstream(game / "DEFAULT.SCE") << "x";
    CHECK(isGameFolder(game) && !isGameFolder(half) && findGame({d / "missing", d}) == game && findGame({game}) == game);
    // The voices of the films are on the second CD, or in a copy of it next to the game.
    CHECK(findVoices(game, d / "a" / "b").empty());
    fs::create_directories(d / "a" / "cd2" / "Cines" / "voices_EN");
    fs::create_directories(game / "cines");
    std::ofstream(d / "a" / "cd2" / "Cines" / "voices_EN" / "1.MP3") << "voice";
    std::ofstream(d / "a" / "cd2" / "Cines" / "texts_en.bf") << "other";
    std::ofstream(game / "cines" / "texts_en.bf") << "own";
    const fs::path cines = findVoices(game, d / "a" / "b");
    CHECK(cines == d / "a" / "cd2" / "Cines");
    Vfs g;
    g.mount(game);
    CHECK(g.add(cines, "cines") == 1 && g.exists("cines/voices_en/1.mp3") && g.read("cines/texts_en.bf")->size() == 3);
    const auto places = likelyPlaces(d / "a" / "b" / "");
    CHECK(places.size() >= 2 && places[0] == d / "a" / "b" && places[1] == d / "a");
    fs::remove_all(d);
}

static void testSound() {
    using namespace original;
    const auto tone = [](int rate, int n) {
        std::vector<std::int16_t> v;
        for (int i = 0; i < n; ++i) v.push_back(std::int16_t(16000 * std::sin(2 * kPi * 440 * float(i) / float(rate))));
        return v;
    };
    // The mixer: length after resampling, loudness per ear, looping, stopping.
    {
        const auto samples = tone(22050, 2205);
        Mixer m(48000);
        const auto source = [&] { Mixer::Source s; s.pcm = {22050, 1, samples.data(), samples.size()}; return s; };
        const auto run = [&](std::size_t frames, float peak[2]) {
            std::vector<float> out(frames * 2);
            m.mix(out.data(), frames);
            peak[0] = peak[1] = 0;
            for (std::size_t i = 0; i < out.size(); ++i) peak[i & 1] = std::max(peak[i & 1], std::fabs(out[i]));
        };
        float p[2];
        int v = m.play(source(), false, 0, {0.5f, 0.25f});
        CHECK(v > 0 && m.playing(v));
        run(4700, p);  // it lasts 4800
        CHECK(m.playing(v));
        CHECK(std::fabs(p[0] - 0.244f) < 0.01f && std::fabs(p[1] - 0.122f) < 0.01f);
        run(200, p);
        CHECK(!m.playing(v));
        v = m.play(source(), true, 2, {1, 1});
        run(20000, p);
        CHECK(m.playing(v));
        m.setVolumes(0.5f, {1, 1, 0.5f});
        run(100, p);
        CHECK(p[0] < 0.13f);
        m.pause(v, true);
        run(9600, p);
        run(100, p);
        CHECK(p[0] == 0 && m.playing(v));
        m.pause(v, false);
        run(4800, p);
        CHECK(p[0] > 0.1f);
        m.stop(v);
        CHECK(!m.playing(v));
        run(4800, p);
        run(100, p);
        CHECK(p[0] == 0);
        v = m.play(source(), false, 0, {1, 1}, 2);  // twice as fast
        run(2500, p);
        CHECK(!m.playing(v));
        Mixer::Source broken;
        broken.mp3 = std::make_shared<const std::vector<std::uint8_t>>(5000, std::uint8_t(7));
        CHECK(m.play(broken, true, 2, {}) == 0);
        CHECK(m.play({}, false, 0, {}) == 0);
        for (int i = 0; i < 40; ++i) m.play(source(), true, 0, {1, 1});
        m.setVolumes(1, {1, 1, 1});
        run(4800, p);
        CHECK(p[0] <= 1);
    }
    // Which sound may cut off which, and where it is heard.
    SoundBank bank;
    auto w = std::make_shared<Wave>();
    w->samples = tone(22050, 22050);
    const auto add = [&](std::uint32_t id, const char* name, bool interrupts, std::uint32_t emitter) {
        Sound s;
        s.id = id;
        s.name = name;
        s.wave = w;
        s.interrupts = interrupts;
        s.spatial = emitter != 0;
        s.emitter = emitter;
        bank.sounds.push_back(s);
    };
    add(1, "a", true, 50);
    add(2, "b", false, 50);
    add(3, "c", true, 0);
    add(4, "d", true, 0);
    add(5, "music", true, 0);
    bank.sounds[4].file = "Song.mp3";
    bank.sounds[4].wave = nullptr;
    bank.multis.push_back({20, "in order", MultiSound::InOrder, 0.5f, false, {2, 3}});
    bank.multis.push_back({21, "random", MultiSound::Random, 1, false, {2, 3}});
    CHECK(bank.find("A") == 1 && bank.find("Random") == 21 && bank.find("x") == 0);
    CHECK(bank.sounds[0].gainAt(50) == 1 && std::fabs(bank.sounds[0].gainAt(200) - 0.5f) < 1e-5f && bank.sounds[0].gainAt(1001) == 0);
    Mixer m(48000);
    int asked = 0;
    SoundSet set(bank, m, [&](const std::string&) { ++asked; return SoundSet::File(); });
    std::vector<float> out(48000 * 2);
    const auto listen = [&](std::size_t frames, float& left, float& right) {
        m.mix(out.data(), frames);
        left = right = 0;
        for (std::size_t i = frames; i < frames * 2; i += 2) { left = std::max(left, std::fabs(out[i])); right = std::max(right, std::fabs(out[i + 1])); }
    };
    float l = 0, r = 0;
    Vec3 at{0.5f, 0, 0};  // to the right
    const auto place = [&](std::uint32_t e) -> std::optional<Vec3> { return e == 50 ? std::optional(at) : std::nullopt; };
    set.update({}, place);
    set.play(1);
    set.update({}, place);
    listen(9600, l, r);
    CHECK(l < 0.01f && r > 0.4f);
    at = {0, 2, 0};
    set.update({}, place);
    listen(9600, l, r);
    CHECK(std::fabs(l - r) < 0.01f && l > 0.2f && l < 0.27f);
    at = {0, 20, 0};
    set.update({}, place);
    listen(9600, l, r);
    CHECK(l < 0.01f && set.playing(1));
    set.play(2);  // the same emitter: takes over, and lets nobody in
    CHECK(set.playing(2) && !set.playing(1));
    set.play(1);
    CHECK(set.playing(2) && !set.playing(1));
    set.stop(2);
    set.play(1);
    CHECK(set.playing(1));
    set.stop(1);
    set.play(20);
    CHECK(set.playing(3) && !set.playing(4) && set.playing(20));
    listen(48000, l, r);
    listen(100, l, r);
    set.update({}, place);
    CHECK(!set.playing(3) && set.playing(4));
    listen(48000, l, r);
    listen(100, l, r);
    set.update({}, place);
    CHECK(!set.playing(20));
    set.play(21);
    CHECK(set.playing(3) != set.playing(4));
    set.pause(true);
    listen(48000, l, r);
    set.update({}, place);
    CHECK(set.playing(21));
    set.stop(21);
    CHECK(!set.playing(21));
    set.play(5);
    set.play(5);
    CHECK(asked == 1 && !set.playing(5) && set.missing().size() == 1);
    // A WAV file from disk.
    std::vector<std::uint8_t> file;
    const auto text = [&](const char* s) { file.insert(file.end(), s, s + 4); };
    const auto word = [&](std::uint32_t v, int n) { for (int i = 0; i < n; ++i) file.push_back(std::uint8_t(v >> (8 * i))); };
    text("RIFF"); word(44, 4); text("WAVE"); text("fmt "); word(16, 4); word(1, 2); word(1, 2); word(8000, 4); word(16000, 4); word(2, 2); word(16, 2);
    text("data"); word(8, 4); word(5, 2); word(6, 2); word(7, 2); word(8, 2);
    const auto wav = parseWav(file);
    CHECK(wav && wav->rate == 8000 && wav->samples.size() == 4 && wav->samples[3] == 8);
    file.resize(20);
    CHECK(!parseWav(file));

    {   // From the file: a shared voice, an emitter in the scene, a clip of Cyprien, an enemy.
        using W = ChunkWriter;
        const auto name = [](const std::string& s) { return W::chunk("cnam", W::u32(std::uint32_t(s.size())) + s); };
        const std::string wave = W::list("WAVE", W::chunk("def!", W::u32(30)) + W::chunk("fmt ", W::u32(0x00010001) + W::u32(11025) + W::u32(22050) + W::u32(0x00100002)) + W::chunk("data", W::u32(0x00020001)));
        const std::string voice = W::list("VOIC", W::chunk("def!", W::u32(31)) + W::chunk("!sfl", W::u32(0x80000003)) + W::chunk("Aspi", W::f32(0.5f)) + W::chunk("Afae", W::f32(700)) + wave);
        const std::string stream = W::list("VOIC", W::chunk("@nam", "D:\\x\\Song.mp3") + W::chunk("!sfl", W::u32(0x101)));
        const std::string all =
            W::list("CS3\xC4", W::chunk("def!", W::u32(1)) + W::chunk("cent", W::u32(100)) + name("one") + W::chunk("cvo2", W::f32(0.5f)) + W::chunk("cvo6", W::u32(8)) + voice + W::chunk("CES\xC4", W::u32(40))) +
            W::list("CS2\xC4", W::chunk("def!", W::u32(2)) + name("two") + W::chunk("cvo4", W::u32(2)) + stream) +
            W::list("CMS\xC4", W::chunk("def!", W::u32(3)) + name("both") + W::chunk("cmsd", W::u32(1) + W::f32(0.25f)) + W::chunk("CS3\xC4", W::u32(1)) + W::chunk("CS2\xC4", W::u32(2))) +
            W::list("CAN\xC9", W::chunk("def!", W::u32(5)) + W::chunk("cent", W::u32(101)) + name("clip")) +
            W::list("KLC\xC2", W::chunk("cct3", W::u32(1) + W::u32(1) + W::u32(fourcc("CAN\xC9")) + W::u32(101) + W::u32(0x10007) + W::u32(1) +
                                                    W::u32(9) + W::u32(0) + W::u32(fourcc("CS3\xC4")) + W::u32(100) + W::u32(0x10001))) +
            W::list("CBH\xD3", W::chunk("def!", W::u32(6)) + W::chunk("CBHS", W::u32(2) + W::u32(2) + "ab" + W::u32(0) + W::u32(1) + "c" + W::u32(1) + W::u32(1) + W::f32(12) + W::f32(10) + W::f32(90)) +
                                    W::chunk("CAN\xC9", W::u32(5)) + W::chunk("CS3\xC4", W::u32(1))) +
            W::list("SCEN", W::list("SONO", W::chunk("@nam", "spot") + W::list("cust", W::list("CES\xC4", W::chunk("def!", W::u32(40))))));
        const std::string text = W::chunk("RIFF", "CMN\xC7" + all);
        const Chunk root = parseChunks(Bytes(text.begin(), text.end()));
        const SoundBank b = parseSounds(root);
        CHECK(b.sounds.size() == 2 && b.multis.size() == 1 && b.clipCues.size() == 1);
        if (b.sounds.size() == 2 && b.multis.size() == 1 && b.clipCues.size() == 1) {
            const Sound &one = b.sounds[0], &two = b.sounds[1];
            CHECK(one.id == 1 && one.name == "one" && one.spatial && one.loop && one.automatic && !one.interrupts && one.emitter == 40);
            CHECK(one.volume == 0.5f && one.pitch == 0.5f && one.farthest == 700 && one.wave && one.wave->rate == 11025 && one.wave->samples.size() == 2);
            CHECK(two.file == "Song.mp3" && two.kind == Sound::Music && !two.automatic && !two.wave);
            CHECK(b.multis[0].mode == MultiSound::OneByOne && b.multis[0].volume == 0.25f && b.multis[0].sounds == std::vector<int>({0, 1}));
            CHECK(b.clipCues[0].clip == "clip" && b.clipCues[0].atEnd && b.clipCues[0].stop && b.clipCues[0].sound == 1);
        }
        const auto enemy = b.characters.find(6);
        CHECK(enemy != b.characters.end() && enemy->second.states.size() == 2 && enemy->second.states[0].empty() && enemy->second.states[1].size() == 1);
        if (enemy != b.characters.end() && enemy->second.states.size() == 2 && enemy->second.states[1].size() == 1) {
            const auto& cue = enemy->second.states[1][0];
            CHECK(cue.clip == 5 && cue.sound == 1 && cue.moment == 12 && cue.from == 10 && cue.width == 90);
        }
        const auto scenes = parseScenes(root);
        CHECK(scenes.size() == 1 && scenes[0].findAttached(40) == 0);
    }

    // The logic object "Son": repeats, fades, tells when it has ended.
    using O = LogicObject;
    const auto son = [](std::vector<std::uint32_t> v) {
        LogicData d;
        O o;
        o.type = O::Sound;
        o.uid = 7;
        o.references.push_back({fourcc("CS2\xC4"), 3});
        Bytes b(v.size() * 4);
        std::memcpy(b.data(), v.data(), b.size());
        o.data[fourcc("asnd")] = b;
        d.objects.push_back(o);
        return d;
    };
    const auto f = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    Scene scene;
    scene.nodes.resize(1);
    std::vector<AnimationSet> noSets;
    using Request = Logic::SoundRequest;
    const auto plays = [](const Logic& g) { return std::count_if(g.soundRequests.begin(), g.soundRequests.end(), [](const Request& q) { return q.kind == Request::Play; }); };
    {
        Logic g(son({1, f(20), 0, 0, 1}), noSets, scene);  // every two seconds
        g.start(scene, nullptr, nullptr);
        for (int i = 0; i < 50; ++i) g.step(scene, {}, 0.1f);
        CHECK(plays(g) == 3);
    }
    {
        Logic g(son({0, f(10), f(10), 1}), noSets, scene);  // once, by itself
        bool sounding = true;
        g.soundPlaying = [&](std::uint32_t) { return sounding; };
        g.start(scene, nullptr, nullptr);
        CHECK(plays(g) == 1 && g.property(0, 1) == 1);
        g.step(scene, {}, 0.1f);
        CHECK(g.property(0, 1) == 1);
        g.act(scene, 0, 6, 0);
        for (int i = 0; i < 5; ++i) g.step(scene, {}, 0.1f);
        CHECK(g.property(0, 3) == 1 && g.soundRequests.back().kind == Request::Fade && std::fabs(g.soundRequests.back().value - 0.5f) < 0.01f);
        for (int i = 0; i < 6; ++i) g.step(scene, {}, 0.1f);
        CHECK(g.property(0, 1) == 0 && g.soundRequests.back().kind == Request::Stop);
        g.act(scene, 0, 5, 0);
        g.step(scene, {}, 0.1f);
        CHECK(g.property(0, 2) == 1);
        g.soundRequests.clear();
        sounding = false;
        g.step(scene, {}, 0.1f);
        CHECK(g.property(0, 1) == 0);
    }
}

void testHurtAnimation() {
    using namespace original;
    AnimationSet body, sling;
    body.targets = {1};
    AnimationSet::Tracks none;
    none.position.resize(1); none.scale.resize(1); none.rotation.resize(1);
    body.animations = {none};
    const auto add = [](AnimationSet& s, const char* name, float frames, bool loop) {
        Clip c;
        c.name = name;
        c.length = frames;
        c.loop = loop;
        s.clips.push_back(c);
    };
    for (const char* n : {"ZzGrdStd.Max.Norm", "ZzGrdWlk.Max.Norm", "ZzGrdTro", "ZzGrdRun", "- CypCht.Min.Bcl -", "- CypAccStd -"}) add(body, n, 30, true);
    for (const char* n : {"- Cyp.Std.LeftRight -", "- CypAccImp -", "- CypAccUp -", "- CypAccRcp -", "- CypAtk1.Bnd -", "- CypAtk1.Bcl -",
                          "- CypAtk1.Tir -", "- CypAtk1.Rng -", "ZzSoStdUp", "ZzSoStdBcl", "ZzSoStdRcp", "ZzSoRunGUp", "ZzSoRunGBcl",
                          "ZzSoRunGRcp", "ZzSoRunDUp", "ZzSoRunDBcl", "ZzSoRunDRcp"}) add(body, n, 20, false);
    for (const char* n : {"- CypHitGenFrt.Imp -", "- CypHitGenBck.Imp -"}) add(body, n, 16, false);
    for (const char* n : {"- CypCht.Max.Bcl -", "- CypCht.Max.Rcp -"}) add(body, n, 30, true);
    for (const char* n : {"- CypDie -", "- CypWat.Die.Imp -"}) add(body, n, 30, false);
    for (const char* n : {"- CypWat.Die.Bcl -", "- CypCht.Inf.Bcl -"}) add(body, n, 30, true);
    for (const char* n : {"- CypStopG.Imp -", "- CypStopG.Bcl -", "- CypStopG.Rcp -", "ZzSoStdImp", "ZzSoRunGImp", "ZzSoRunDImp"}) add(body, n, 3, false);
    for (const char* n : {"- CypRodA -", "- CypRodA.Bcl -", "- CypRodR -", "- CypRodR.Bcl -", "- CypRodS -",
        "- CypEscStdD.Bcl -", "- CypEscUpD2G.Bcl -", "- CypEscDwnD2G.Bcl -", "- CypVarDD.Bcl -", "- CypvarDG.Bcl -",
        "- CypEscStdG.Bcl -", "- CypEscUpG2D.Bcl -", "- CypEscDwnG2D.Bcl -", "- CypVarGD.Bcl -", "- CypVarGG.Bcl -", "- CypHitGenFrt.Rcp -", "- CypHitGenBck.Rcp -"}) add(body, n, 12, false);
    sling.targets = {2};
    sling.animations = {none};
    for (const char* n : {"AtkBnd", "AtkBcl", "AtkTir", "AtkRng"}) add(sling, n, 20, false);
    Scene scene;
    HeroAnimator a({body, sling}, scene);
    HeroAnimator::Input in;
    const auto run = [&](float seconds) { for (float t = 0; t < seconds; t += 1 / 60.0f) a.update(in, 1 / 60.0f); };
    run(0.5f);
    CHECK(a.clip() == "ZzGrdStd.Max.Norm");
    in.state = Player::State::Air;
    in.plunging = true;
    run(0.5f);
    CHECK(a.clip() == "- CypCht.Max.Bcl -" && near(a.stunTime(), 1));
    in.state = Player::State::Ground;
    in.plunging = false;
    in.stunned = true;
    run(0.9f);
    CHECK(a.clip() == "- CypCht.Max.Rcp -");
    in.stunned = false;
    run(0.3f);
    CHECK(a.clip() == "ZzGrdStd.Max.Norm");
    in.death = HeroDeath::Way::Ground;
    run(2);
    CHECK(a.clip() == "- CypDie -" && near(a.deathTime(in.death), 1));
    in.death = HeroDeath::Way::Water;
    run(0.5f);
    CHECK(a.clip() == "- CypWat.Die.Imp -");
    run(1);
    CHECK(a.clip() == "- CypWat.Die.Bcl -");
    in.death = HeroDeath::Way::Fall;
    run(0.1f);
    CHECK(a.clip() == "- CypCht.Inf.Bcl -");
    in.death = HeroDeath::Way::None;
    run(0.1f);
    CHECK(a.clip() == "ZzGrdStd.Max.Norm");
    in.hits = 1;
    run(0.2f);
    CHECK(a.clip() == "- CypHitGenFrt.Imp -");
    run(0.5f);
    CHECK(a.clip() == "- CypHitGenFrt.Rcp -");
    run(0.6f);
    CHECK(a.clip() == "ZzGrdStd.Max.Norm");
    in.hits = 2;
    in.hitBehind = true;
    in.velocity = {0, 5, 0};
    run(0.2f);
    CHECK(a.clip() == "- CypHitGenBck.Imp -");  // also while running
    run(0.6f);
    CHECK(a.clip() == "ZzGrdRun");  // and then he runs on
    in.braking = true;
    run(0.05f);
    CHECK(a.clip() == "- CypStopG.Imp -");
    run(0.3f);
    CHECK(a.clip() == "- CypStopG.Bcl -");
    in.braking = false;
    in.velocity = {};
    run(0.05f);
    CHECK(a.clip() == "- CypStopG.Rcp -");
    in.crouching = true;
    run(0.05f);
    CHECK(a.clip() == "ZzSoStdImp");
    in.crouching = false;
    in.state = Player::State::Air;
    in.jumps = 1;
    run(0.05f);
    CHECK(a.clip() == "ZzSoStdUp");
    in.state = Player::State::Hanging;
    in.hits = 3;
    run(0.1f);
    CHECK(a.clip() == "- CypAccImp -");  // does not let go of an edge
}

static void testTrials() {
    constexpr float dt = 1 / 120.0f;
    // To and fro `rate` times a second; the contest as it stands after `seconds`.
    const auto play = [&](Contest c, float rate, float seconds) {
        Pedals p;
        unsigned seed = 1;
        c.start();
        for (int i = 0; i < int(seconds * 120) && c.state() == Contest::Running; ++i) {
            if (const int n = p.step(rate > 0 ? std::sin(2 * kPi * rate * float(i) * dt) : 0, dt); n >= 0) c.pedal(n);
            c.step(dt, [&] { return float((seed = seed * 1103515245u + 12345u) >> 16 & 0x7FFF) / 32767.0f; });
        }
        return c;
    };
    Pedals still;
    for (int i = 0; i < 240; ++i) CHECK(still.step(0, dt) < 0);
    const Contest helm(Contest::Settings{});
    CHECK(helm.state() == Contest::Rest && helm.balance() == 50);
    CHECK(play(helm, 0, 20).balance() > 50);
    CHECK(play(helm, 3, 120).state() == Contest::Won);
    CHECK(play(helm, 3, 1).state() == Contest::Running);
    Contest left = helm;
    left.start();
    left.abandon();
    left.step(dt, [] { return 0.5f; });
    CHECK(left.state() == Contest::Abandoned);
}
static void testWords() {
    using original::fourcc;
    using O = original::LogicObject;
    {   // The pages of what is said: in order, none lost, each long enough to read.
        original::ReplicaRecord r;
        r.text = "one two three four five six";
        r.pageTimes = {2, 0.5f, 2};
        const auto pages = original::subtitlePages(r);
        CHECK(pages.size() == 3);
        std::string all;
        for (const auto& [text, seconds] : pages) { all += (all.empty() ? "" : " ") + text; CHECK(seconds >= 1.2f); }
        CHECK(all == r.text);
        CHECK(original::subtitlePages({}).empty());
    }
    std::vector<original::AnimationSet> none;
    original::Scene scene;
    original::LogicData d;
    O book;
    book.type = O::HelpBook;
    d.objects.push_back(book);
    O door;  // without a clip of its own it takes the time of a fade
    door.type = O::BiState;
    door.external = true;
    d.objects.push_back(door);
    Logic l(std::move(d), none, scene);
    l.start(scene, nullptr, nullptr);
    l.act(scene, 0, 2, -1);
    CHECK(l.events.notes == 1u << 2);
    // A door that is told to close while it still opens does so afterwards.
    const auto run = [&](float seconds) { for (int i = 0; i < int(seconds * 120); ++i) l.step(scene, {}, 1 / 120.0f); };
    l.act(scene, 1, 2, -1);
    run(0.1f);
    CHECK(l.property(1, 3) == 1);
    l.act(scene, 1, 3, -1);
    run(10);
    CHECK(l.property(1, 1) == 0 && l.property(1, 3) == 0);
    l.act(scene, 1, 2, -1);
    run(10);
    CHECK(l.property(1, 1) == 1);
    // Super energy is what he lives on where he stays SuperCyprien, and only there.
    Inventory inv;
    inv.superEnergy = 30;
    CHECK(!inv.damage(10, true, {}, true));
    CHECK(inv.damage(40, true, {}, true));
    inv.superEnergy = 30;
    CHECK(!inv.damage(40, true, {}, false));
    Cheats cheats;
    cheats.energy = true;
    inv.superEnergy = 5;
    CHECK(!inv.damage(40, true, cheats, true));
}

// From high up he comes down hard, except on something soft.
void testHardLanding() {
    PhysicsSettings s;
    for (const bool soft : {false, true})
        for (const float height : {6.0f, 20.0f}) {
            CollisionWorld w;
            w.mesh = std::make_shared<TriangleMesh>(std::vector<Vec3>{{-9, -9, 0}, {9, -9, 0}, {9, 9, 0}, {-9, 9, 0}},
                                                    std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}, {0, 2, 3}}, Surfaces(2, soft ? kSoft : 0));
            Player p;
            p.teleport({1, 2, height});
            for (int i = 0; i < 360; ++i) p.step({}, s, w, 1 / 120.0f);
            CHECK(p.state == Player::State::Ground);
            CHECK(p.takeHardLanding() == (height > 15 && !soft) && !p.takeHardLanding());
        }
}

// What burns and drips on him, turned and moved with him.
void testPlane() {
    Slingshot sling;
    SlingshotSettings s;
    CollisionWorld w;
    std::vector<Enemy> none;
    sling.kind = ShotKind::Steph;
    for (int i = 0; i < 30; ++i) sling.step(true, true, {0, 0, 1}, {0, 10, 1}, none, s, w, 1 / 120.0f);
    sling.step(true, false, {0, 0, 1}, {0, 10, 1}, none, s, w, 1 / 120.0f);
    CHECK(sling.plane() && near(sling.plane()->velocity.z, 0));
    const float speed = length(sling.plane()->velocity);
    CHECK(speed >= 3 && speed <= 5);
    for (int i = 0; i < 120; ++i) sling.step(true, true, {0, 0, 1}, {0, 10, 1}, none, s, w, 1 / 120.0f);
    CHECK(sling.shots.size() == 1 && near(sling.plane()->position.z, 1));  // does not fall, and no second one
    for (int i = 0; i < 120; ++i) sling.steer(1, 1, 1 / 120.0f);
    CHECK(sling.plane()->velocity.x > 0 && sling.plane()->velocity.z > 0 && near(length(sling.plane()->velocity), speed));
    sling.dropPlane();
    CHECK(!sling.plane() && sling.shots.empty());
    for (int i = 0; i < 90; ++i) sling.step(true, true, {0, 0, 1}, {0, 5, 0}, none, s, w, 1 / 120.0f);  // aimed at the floor
    sling.step(true, false, {0, 0, 1}, {0, 5, 0}, none, s, w, 1 / 120.0f);
    CHECK(sling.plane() && near(sling.plane()->velocity.z, 0) && sling.plane()->velocity.y > 0);  // starts level
}
void testTraps() {
    Traps t;
    t.plant(ShotKind::Plain, {0, 0, 0});
    CHECK(!t.roots()[0] && !t.balls()[0]);
    t.plant(ShotKind::Vince, {100, 0, 0});
    CHECK(!t.grips({100, 25, 0}));  // not grown yet
    t.step(3);
    CHECK(t.grips({100, 25, 0}) && !t.grips({100, 35, 0}) && !t.shelters({100, 0, 0}));
    t.step(13);
    CHECK(!t.grips({100, 0, 0}) && !t.roots()[0]);
    t.plant(ShotKind::Dave, {0, 0, 100});
    CHECK(t.shelters({0, 0, 60}) && t.shelters({90, 0, 60}) && !t.shelters({110, 0, 60}));
    t.step(9);
    CHECK(t.balls()[0]);
    t.step(2);
    CHECK(!t.balls()[0]);
    for (int i = 0; i < 7; ++i) t.plant(ShotKind::Dave, {float(i) * 1000, 0, 40});
    CHECK(t.shelters({6000, 0, 0}) && !t.shelters({0, 0, 0}) && !t.shelters({1000, 0, 0}) && t.shelters({2000, 0, 0}));
}
void testHeroEffects() {
    using namespace original;
    Scene scene;
    scene.nodes.resize(1);
    int id = 1;
    for (const char* n : {"PCyp.FX.Fire", "PCyp.FX.Smoke", "PCyp.FX.FireBut", "PCyp.FX.Ble", "SCyp.FX.Fire", "SCyp.FX.Ble", "PCyp.FX.GouttdsVin", "PCyp.FX.TraceNoir", "PCyp.Frein", "SCyp.Frein", "SCyp.Fast1", "SCyp.FB.Prep", "SCyp.FB.Grow"}) {
        SceneEmitter e;
        e.id = std::uint32_t(id++);
        e.name = n;
        e.node = 0;
        e.maxParticles = 50;
        e.burst = 5;
        e.once = std::string_view(n).ends_with("Vin");
        e.lifetime = 0.2f;
        scene.emitters.push_back(e);
    }
    HeroEffects f(scene);
    const Mat4 at = Mat4::scaleTranslate({1, 1, 1}, {1000, 0, 0});
    const float dt = 1 / 120.0f;
    const auto on = [&](const char* n) { const auto& g = f.particles()[std::size_t(f.find(n))]; return g.on && !g.ending; };
    CHECK(f.find("PCyp.FX.Fire") == 0 && f.find("nothing") == -1);
    f.act(34, false);
    CHECK(f.burning() && on("PCyp.FX.Fire") && on("PCyp.FX.Smoke") && !on("PCyp.FX.FireBut") && !on("SCyp.FX.Fire"));
    for (int i = 0; i < 300; ++i) f.step(at, dt);
    CHECK(f.burning());
    for (const auto& p : f.particles()[0].particles) CHECK(near(p.position.x, 1000, 50));
    f.act(34, false);  // touched again: three seconds more
    for (int i = 0; i < 300; ++i) f.step(at, dt);
    CHECK(f.burning());
    for (int i = 0; i < 80; ++i) f.step(at, dt);
    CHECK(!f.burning() && !on("PCyp.FX.Fire") && !on("PCyp.FX.Smoke"));
    f.act(39, true);  // wheat: not for Super Cyprien
    CHECK(!on("PCyp.FX.Ble") && !on("SCyp.FX.Ble"));
    f.act(39, false);
    CHECK(on("PCyp.FX.Ble"));
    f.act(40, true);
    CHECK(!on("PCyp.FX.Ble"));
    f.act(36, false);
    f.step(at, dt);
    CHECK(!f.particles()[6].particles.empty());
    f.act(34, true);
    CHECK(on("SCyp.FX.Fire") && !on("PCyp.FX.Fire"));
    f.quiet();
    CHECK(!f.burning() && !on("SCyp.FX.Fire"));
    f.act(6, false);  // a shock
    CHECK(f.shocked() && on("PCyp.FX.TraceNoir"));
    f.act(31, false);
    CHECK(!f.shocked() && !on("PCyp.FX.TraceNoir"));
    HeroEffects::Doing doing;
    doing.braking = true;
    f.follow(doing, dt);
    CHECK(on("PCyp.Frein") && !on("SCyp.Frein"));
    doing = {};
    doing.super = doing.charging = doing.winding = true;
    f.follow(doing, dt);
    CHECK(!on("PCyp.Frein") && on("SCyp.Fast1") && !on("SCyp.FB.Prep"));
    for (int i = 0; i < 40; ++i) f.follow(doing, dt);
    CHECK(on("SCyp.FB.Prep") && !on("SCyp.FB.Grow"));
    doing.wound = true;
    f.follow(doing, dt);
    CHECK(on("SCyp.FB.Grow"));
    f.follow({}, dt);
    CHECK(!on("SCyp.FB.Grow") && !on("SCyp.FB.Prep") && !on("SCyp.Fast1"));
    HeroEffects none;
    none.act(34, false);
    none.step(at, dt);
    none.quiet();
}

// His death: the animation, the iris that closes, and the way back.
void testDeath() {
    HeroDeath d;
    CHECK(!d.active() && !d.step(1) && d.closed() == 0);
    d.start(HeroDeath::Way::Ground, 3);
    CHECK(d.active() && !d.step(2.9f) && !d.shown() && d.closed() == 0);
    CHECK(!d.step(0.2f) && d.shown() && d.closed() > 0.1f && d.closed() < 0.3f);
    CHECK(!d.step(2.2f) && d.closed() > 0.9f && d.step(0.2f) && d.closed() == 1);
    d.start(HeroDeath::Way::Fall, 3);
    CHECK(!d.step(0.01f) && d.shown());
    d.stop();
    CHECK(!d.active());
    CHECK(Iris::opening(0) == 1 && Iris::opening(9) == 0 && near(Iris::closing(9), 1));

    using namespace original;
    Scene scene;
    scene.nodes.resize(1);
    scene.nodes[0].id = 7;
    SceneMesh m;
    m.node = 0;
    m.vertices.resize(3);
    m.vertices[1].position = {10, 0, 0};
    m.vertices[2].position = {0, 0, 10};
    m.indices = {0, 1, 2};
    scene.meshes.push_back(m);
    AnimationSet set;
    set.targets = {7};
    AnimationSet::Tracks tracks;
    Track<Vec3> size;
    size.keys = {{1, {1, 1, 1}, {}, {}}, {28, {0, 0, 0}, {}, {}}};
    tracks.position.resize(1);
    tracks.rotation.resize(1);
    tracks.scale = {size};
    set.animations = {tracks};
    CHECK(!Iris(scene, {set}).available());
    Clip c;
    c.name = "I_FadeOut";
    set.clips = {c};
    const Iris iris(scene, {set});
    CHECK(iris.available() && iris.triangles(0).size() == 1);
    CHECK(near(iris.triangles(0)[0][1][0], 10) && near(iris.triangles(0.5f)[0][1][0], 5) && near(iris.triangles(1)[0][2][1], 0));
}

// A raw CD image made by hand: the folder "cines/voices_en" with one line in it.
static void testDiscImage() {
    namespace fs = std::filesystem;
    constexpr int kSector = 2352;
    std::vector<std::uint8_t> img(std::size_t(kSector) * 24, 0);
    const auto data = [&](int lba) { return img.data() + std::size_t(lba) * kSector + 16; };
    const auto put = [](std::uint8_t* p, std::uint32_t v) { for (int k = 0; k < 4; ++k) p[k] = std::uint8_t(v >> (8 * k)); };
    const auto record = [&](std::uint8_t*& at, const std::string& name, int lba, std::uint32_t size, bool folder) {
        const std::size_t len = (33 + name.size() + 1) & ~std::size_t(1);
        at[0] = std::uint8_t(len), put(at + 2, std::uint32_t(lba)), put(at + 10, size), at[25] = folder ? 2 : 0, at[32] = std::uint8_t(name.size());
        std::memcpy(at + 33, name.data(), name.size());
        at += len;
    };
    std::memcpy(data(16), "\1CD001", 6);
    put(data(16) + 158, 18), put(data(16) + 166, 2048);
    std::memcpy(data(17), "\xff" "CD001", 6);
    std::uint8_t* at = data(18);
    record(at, "CINES", 19, 2048, true);
    at = data(19);
    record(at, "VOICES_EN", 20, 2048, true);
    at = data(20);
    record(at, "A.WAV;1", 21, 5, false);
    record(at, "..\\B;1", 21, 5, false);  // a name that would leave the folder
    std::memcpy(data(21), "hello", 5);

    const fs::path top = fs::temp_directory_path() / "et_disc_test";
    fs::remove_all(top);
    fs::create_directories(top / "discs" / "images");
    std::ofstream(top / "discs" / "images" / "two.img", std::ios::binary).write(reinterpret_cast<const char*>(img.data()), std::streamsize(img.size()));
    const auto disc = DiscImage::open(top / "discs" / "images" / "two.img");
    CHECK(disc && disc->files().size() == 1 && disc->files()[0].path == "CINES/VOICES_EN/A.WAV");

    const Discs found = findDiscs(top / "discs");
    CHECK(found.game.empty() && found.voices.filename() == "two.img");
    fs::create_directories(top / "game" / "NiveauxIles");
    std::ofstream(top / "game" / "Default.sce") << "x";
    CHECK(!hasVoices(top / "game"));
    CHECK(assembleGame(found, top / "game").error.empty());
    std::string said;
    std::ifstream(top / "game" / "cines" / "VOICES_EN" / "A.WAV") >> said;
    CHECK(said == "hello" && hasVoices(top / "game"));

    // Where the game is built: never over something that is there already.
    CHECK(buildSpot(top) == top / "Evil Twin");
    fs::create_directories(top / "Evil Twin");
    std::ofstream(top / "Evil Twin" / "mine.txt") << "x";
    CHECK(buildSpot(top) == top / "Evil Twin 2");
    CHECK(!installGame(top / "discs", top / "Evil Twin").error.empty() && fs::exists(top / "Evil Twin" / "mine.txt"));
    // An installed game is copied, never moved, and never into itself.
    CHECK(findDiscs(top / "game").game == top / "game");
    CHECK(assembleGame({top / "game", {}}, top / "copy").error.empty() && isGameFolder(top / "copy") && isGameFolder(top / "game"));
    CHECK(!assembleGame({top / "game", {}}, top / "game" / "inside").error.empty());
    fs::remove_all(top);
}

static void testInstaller() {
    const auto sum = [](const std::string& s) {
        std::string hex;
        for (const std::uint8_t b : md5({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}))
            hex += "0123456789abcdef"[b >> 4], hex += "0123456789abcdef"[b & 15];
        return hex;
    };
    CHECK(sum("") == "d41d8cd98f00b204e9800998ecf8427e");  // the examples of RFC 1321
    CHECK(sum("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(sum("12345678901234567890123456789012345678901234567890123456789012345678901234567890") == "57edf4a22be3c955ac49da2e2107b67a");
    CHECK(safeName("niveauxiles\\village", "village.Scn") && safeName("", "Default.sce"));
    CHECK(!safeName("..\\x", "a") && !safeName("a/../b", "a") && !safeName("C:\\x", "a") && !safeName("", "..\\a") && !safeName("\\x", "a"));
}

int main() {
    testInstaller(); testDiscImage(); testPlane(); testTraps(); testHeroEffects();
    testDeath(); testHardLanding(); testConfig(); testTiming(); testView(); testPlayer(); testCamera(); testCombat(); testLockOn(); testInvisibleWalls(); testExactHit();
    testOriginalFormats(); testOriginalMovement(); testMeshCollision(); testNarrowLedge();
    testHangRides(); testClimbing(); testCleft(); testMoves(); testSceneFormat(); testAnimation(); testLift(); testHurtAnimation(); testShotEffects(); testInventory(); testMenu(); testSaveSlots(); testFont(); testBounce(); testBonuses(); testFaces(); testHeads(); testFilms(); testFilmVoices(); testNet(); testLogic(); testMechanics(); testCharacter(); testBosses(); testScenario(); testSound(); testTrials(); testWords(); testVfs();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
