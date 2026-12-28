// Small math library. Conventions follow Direct3D 7: left-handed, row
// vectors (v * M), row-major storage. World space is Z-up like the original
// (Orig: EvilTwin.exe 0x0049CE20 flattens directions by zeroing Z).
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace et {
inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr float radians(float d) { return d * kPi / 180.0f; }
inline constexpr float degrees(float r) { return r * 180.0f / kPi; }

struct Vec3 {
    float x = 0, y = 0, z = 0;
    float& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(Vec3 o) { return *this = *this + o; }
    Vec3& operator-=(Vec3 o) { return *this = *this - o; }
};
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) {
    const float l = length(v);
    return l > 1e-8f ? v * (1.0f / l) : Vec3{};
}
// Heading/pitch to direction. Yaw 0 looks along +Y; increasing yaw turns left.
inline Vec3 directionFrom(float yaw, float pitch) {
    return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
}
inline Vec3 rightFrom(float yaw) { return {std::cos(yaw), std::sin(yaw), 0}; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline Vec3 moveTowards(Vec3 from, Vec3 to, float maxDelta) {
    const Vec3 d = to - from;
    const float l = length(d);
    return l <= maxDelta || l < 1e-8f ? to : from + d * (maxDelta / l);
}
// Blend factor for exponential smoothing; gives the same curve at any frame rate.
inline float expBlend(float rate, float dt) { return 1.0f - std::exp(-rate * dt); }

struct Mat4 {
    float m[4][4] = {};
    static Mat4 identity() {
        Mat4 r;
        for (int i = 0; i < 4; ++i) r.m[i][i] = 1;
        return r;
    }
    static Mat4 scaleTranslate(Vec3 s, Vec3 t) {
        Mat4 r = identity();
        r.m[0][0] = s.x; r.m[1][1] = s.y; r.m[2][2] = s.z;
        r.m[3][0] = t.x; r.m[3][1] = t.y; r.m[3][2] = t.z;
        return r;
    }
    static Mat4 rotationZ(float a) {
        Mat4 r = identity();
        r.m[0][0] = std::cos(a); r.m[0][1] = std::sin(a);
        r.m[1][0] = -std::sin(a); r.m[1][1] = std::cos(a);
        return r;
    }
    static Mat4 lookTo(Vec3 eye, Vec3 forward) {
        const Vec3 z = normalize(forward);
        const Vec3 x = normalize(cross(z, {0, 0, 1}));
        return view(eye, x, cross(x, z), z);
    }
    // The world is right-handed, seen in a space whose depth grows forward.
    static Mat4 view(Vec3 eye, Vec3 x, Vec3 y, Vec3 z) {
        Mat4 r = identity();
        for (int i = 0; i < 3; ++i) { r.m[i][0] = x[i]; r.m[i][1] = y[i]; r.m[i][2] = z[i]; }
        r.m[3][0] = -dot(x, eye); r.m[3][1] = -dot(y, eye); r.m[3][2] = -dot(z, eye);
        return r;
    }
    // Reversed depth: near -> 1, far -> 0. With a float depth buffer this spreads
    // precision evenly, which is what removes z-fighting at long draw distances.
    static Mat4 perspectiveReversedZ(float fovY, float aspect, float n, float f) {
        Mat4 r;
        const float ys = 1.0f / std::tan(fovY * 0.5f);
        r.m[0][0] = ys / aspect; r.m[1][1] = ys;
        r.m[2][2] = n / (n - f); r.m[2][3] = 1.0f;
        r.m[3][2] = f * n / (f - n);
        return r;
    }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                for (int k = 0; k < 4; ++k) r.m[i][j] += m[i][k] * o.m[k][j];
        return r;
    }
};
// Inverse of a transform without perspective; identity when it is singular.
inline Mat4 affineInverse(const Mat4& a) {
    const auto& m = a.m;
    const Vec3 x{m[0][0], m[0][1], m[0][2]}, y{m[1][0], m[1][1], m[1][2]}, z{m[2][0], m[2][1], m[2][2]};
    const float det = dot(x, cross(y, z));
    Mat4 r = Mat4::identity();
    if (std::fabs(det) < 1e-12f) return r;
    const Vec3 c[3] = {cross(y, z) * (1 / det), cross(z, x) * (1 / det), cross(x, y) * (1 / det)};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i][j] = c[j][i];
    for (int j = 0; j < 3; ++j) r.m[3][j] = -(m[3][0] * r.m[0][j] + m[3][1] * r.m[1][j] + m[3][2] * r.m[2][j]);
    return r;
}
inline Vec3 transformVector(Vec3 v, const Mat4& a) {
    return {v.x * a.m[0][0] + v.y * a.m[1][0] + v.z * a.m[2][0], v.x * a.m[0][1] + v.y * a.m[1][1] + v.z * a.m[2][1],
            v.x * a.m[0][2] + v.y * a.m[1][2] + v.z * a.m[2][2]};
}
inline Vec3 transformPoint(Vec3 v, const Mat4& a) {
    return transformVector(v, a) + Vec3{a.m[3][0], a.m[3][1], a.m[3][2]};
}
}  // namespace et
