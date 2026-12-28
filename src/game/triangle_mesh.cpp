#include "game/triangle_mesh.h"

namespace et {
namespace {
constexpr float kContact = 0.002f;

Vec3 closestOnSegment(Vec3 p, Vec3 a, Vec3 b) {
    const Vec3 d = b - a;
    const float l = dot(d, d);
    return l < 1e-12f ? a : a + d * std::clamp(dot(p - a, d) / l, 0.0f, 1.0f);
}
template <class T> bool inside(const T& t, Vec3 p) {
    return dot(cross(t.b - t.a, p - t.a), t.normal) >= 0 && dot(cross(t.c - t.b, p - t.b), t.normal) >= 0 &&
           dot(cross(t.a - t.c, p - t.c), t.normal) >= 0;
}
template <class T> Vec3 closestOnTriangle(const T& t, Vec3 p) {
    const Vec3 q = p - t.normal * dot(p - t.a, t.normal);
    if (inside(t, q)) return q;
    Vec3 best;
    float bestD = 1e30f;
    for (const auto& [a, b] : {std::pair{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
        const Vec3 c = closestOnSegment(p, a, b);
        const float d = dot(c - p, c - p);
        if (d < bestD) { bestD = d; best = c; }
    }
    return best;
}
// Closest points between a vertical segment and a triangle.
template <class T> void closestSegment(const T& t, Vec3 lo, Vec3 hi, Vec3& onSegment, Vec3& onTriangle) {
    float best = 1e30f;
    const auto test = [&](Vec3 s, Vec3 q) {
        const float d = dot(s - q, s - q);
        if (d < best) { best = d; onSegment = s; onTriangle = q; }
    };
    test(lo, closestOnTriangle(t, lo));
    test(hi, closestOnTriangle(t, hi));
    const Vec3 d1 = hi - lo;
    const float denom = dot(d1, t.normal);
    if (std::fabs(denom) > 1e-8f) {  // segment passes through the face
        const float k = dot(t.a - lo, t.normal) / denom;
        if (k >= 0 && k <= 1) {
            const Vec3 p = lo + d1 * k;
            if (inside(t, p)) test(p, p);
        }
    }
    for (const auto& [a, b] : {std::pair{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
        const Vec3 d2 = b - a, r = lo - a;
        const float A = dot(d1, d1), E = dot(d2, d2), F = dot(d2, r), C = dot(d1, r), B = dot(d1, d2);
        const float den = A * E - B * B;
        float s = den > 1e-9f ? std::clamp((B * F - C * E) / den, 0.0f, 1.0f) : 0.0f;
        const float u = E > 1e-12f ? std::clamp((B * s + F) / E, 0.0f, 1.0f) : 0.0f;
        const Vec3 q = a + d2 * u;
        const Vec3 p = closestOnSegment(q, lo, hi);
        test(p, q);
    }
}
// Ray against a sphere; first entry or -1.
float raySphere(Vec3 o, Vec3 d, Vec3 c, float r) {
    const Vec3 m = o - c;
    const float b = dot(m, d), k = dot(m, m) - r * r;
    if (k <= 0) return b < 0 ? 0.0f : -1.0f;
    const float disc = b * b - k;
    return b >= 0 || disc < 0 ? -1.0f : -b - std::sqrt(disc);
}
float rayCylinder(Vec3 o, Vec3 d, Vec3 a, Vec3 b, float r, Vec3& on) {
    const Vec3 ab = b - a, ao = o - a;
    const float l = dot(ab, ab);
    if (l < 1e-12f) return -1;
    const Vec3 dp = d - ab * (dot(d, ab) / l), op = ao - ab * (dot(ao, ab) / l);
    const float A = dot(dp, dp), B = dot(op, dp), C = dot(op, op) - r * r;
    float t;
    if (C <= 0) t = B < 0 ? 0.0f : -1.0f;
    else {
        const float disc = B * B - A * C;
        if (A < 1e-12f || B >= 0 || disc < 0) return -1;
        t = (-B - std::sqrt(disc)) / A;
    }
    if (t < 0) return -1;
    const float k = dot(o + d * t - a, ab) / l;
    if (k < 0 || k > 1) return -1;
    on = a + ab * k;
    return t;
}
}  // namespace

TriangleMesh::TriangleMesh(std::vector<Vec3> v, const std::vector<std::array<std::uint32_t, 3>>& tris, const Surfaces& surfaces) {
    for (std::size_t i = 0; i < tris.size(); ++i) {
        const auto& t = tris[i];
        Triangle k{v[t[0]], v[t[1]], v[t[2]], {}, i < surfaces.size() ? surfaces[i] : std::uint8_t(0)};
        const Vec3 n = cross(k.b - k.a, k.c - k.a);
        if (length(n) < 1e-9f) continue;  // degenerate
        k.normal = normalize(n);
        triangles_.push_back(k);
    }
    if (triangles_.empty()) return;
    nodes_.reserve(triangles_.size() * 2);
    nodes_.emplace_back();
    build(0, 0, int(triangles_.size()), 0);
}

void TriangleMesh::build(int index, int first, int count, int depth) {
    Node n{{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, first, count};
    for (int i = first; i < first + count; ++i)
        for (const Vec3 p : {triangles_[std::size_t(i)].a, triangles_[std::size_t(i)].b, triangles_[std::size_t(i)].c})
            for (int k = 0; k < 3; ++k) { n.min[k] = std::min(n.min[k], p[k]); n.max[k] = std::max(n.max[k], p[k]); }
    if (count > 4 && depth < 40) {
        const Vec3 e = n.max - n.min;
        const int axis = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2);
        const auto begin = triangles_.begin() + first;
        const int half = count / 2;
        std::nth_element(begin, begin + half, begin + count, [axis](const Triangle& a, const Triangle& b) {
            return a.a[axis] + a.b[axis] + a.c[axis] < b.a[axis] + b.b[axis] + b.c[axis];
        });
        n.first = int(nodes_.size());
        n.count = 0;
        nodes_.emplace_back();
        nodes_.emplace_back();
        nodes_[std::size_t(index)] = n;
        build(n.first, first, half, depth + 1);
        build(n.first + 1, first + half, count - half, depth + 1);
        return;
    }
    nodes_[std::size_t(index)] = n;
}

template <class F> void TriangleMesh::query(Vec3 lo, Vec3 hi, F&& f) const {
    if (nodes_.empty()) return;
    int stack[64], top = 0;
    stack[top++] = 0;
    while (top) {
        const Node& n = nodes_[std::size_t(stack[--top])];
        if (n.min.x > hi.x || n.max.x < lo.x || n.min.y > hi.y || n.max.y < lo.y || n.min.z > hi.z || n.max.z < lo.z) continue;
        if (n.count) for (int i = n.first; i < n.first + n.count; ++i) f(i);
        else { stack[top++] = n.first; stack[top++] = n.first + 1; }
    }
}

MeshHit TriangleMesh::cast(Vec3 from, Vec3 dir, float maxDistance, float radius) const {
    MeshHit best;
    best.distance = maxDistance;
    const Vec3 to = from + dir * maxDistance, grow{radius, radius, radius};
    const Vec3 lo{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)};
    const Vec3 hi{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    query(lo - grow, hi + grow, [&](int i) {
        const Triangle& t = triangles_[std::size_t(i)];
        const float side = dot(from - t.a, t.normal);
        const Vec3 n = side >= 0 ? t.normal : -t.normal;
        const float approach = dot(dir, n), height = std::fabs(side);
        const auto take = [&](float d, Vec3 normal) {
            if (d >= 0 && d < best.distance) best = {true, d, normal, i, t.surface};
        };
        if (approach < -1e-7f) {  // the face itself
            const float d = std::max((height - radius) / -approach, 0.0f);
            if (inside(t, from + dir * d - n * std::min(radius, height))) return take(d, n);
        }
        if (radius <= 0) return;
        for (const auto& [a, b] : {std::pair{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
            Vec3 on;
            const float e = rayCylinder(from, dir, a, b, radius, on);
            if (e >= 0) take(e, normalize(from + dir * e - on));
            const float s = raySphere(from, dir, a, radius);
            if (s >= 0) take(s, normalize(from + dir * s - a));
        }
    });
    return best;
}

CapsuleContacts TriangleMesh::resolve(Vec3& feet, Capsule c) const {
    CapsuleContacts out;
    float floor = 0;
    const Vec3 grow{c.radius + 0.1f, c.radius + 0.1f, 0.1f};
    for (int pass = 0; pass < 6; ++pass) {
        // Always handle the deepest contact first; this keeps the capsule from
        // catching on the inner edges between coplanar triangles.
        float deepest = 0;
        Vec3 push;
        query(feet - grow, feet + Vec3{0, 0, c.height} + grow, [&](int i) {
            const Triangle& t = triangles_[std::size_t(i)];
            Vec3 s, q;
            closestSegment(t, feet + Vec3{0, 0, c.radius}, feet + Vec3{0, 0, c.height - c.radius}, s, q);
            const Vec3 d = s - q;
            const float l = length(d);
            if (l >= c.radius + kContact) return;
            const Vec3 n = l > 1e-5f ? d * (1 / l) : t.normal;
            if (n.z > kFloor || (n.z > 0.1f && t.normal.z > kFloor)) {
                out.ground = true;
                if (n.z > floor) { floor = n.z; out.groundNormal = n; }
            } else if (n.z < -0.5f) {
                out.ceiling = true;
            } else if (l < c.radius) {
                out.wall = true;
                out.climb |= (t.surface & kClimbs) != 0;
                out.wallNormal = normalize({n.x, n.y, 0});
            }
            if (c.radius - l > deepest) { deepest = c.radius - l; push = n * deepest; }
        });
        if (deepest <= 1e-5f) break;
        feet += push;
    }
    return out;
}

bool TriangleMesh::overlaps(Vec3 feet, Capsule c) const {
    bool hit = false;
    const Vec3 grow{c.radius, c.radius, 0};
    query(feet - grow, feet + Vec3{0, 0, c.height} + grow, [&](int i) {
        if (hit) return;
        Vec3 s, q;
        closestSegment(triangles_[std::size_t(i)], feet + Vec3{0, 0, c.radius}, feet + Vec3{0, 0, c.height - c.radius}, s, q);
        hit = length(s - q) < c.radius - kContact;
    });
    return hit;
}
}  // namespace et
