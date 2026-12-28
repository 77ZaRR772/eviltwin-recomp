#include "render/gui.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "original/font.h"

namespace et {
namespace {
constexpr float kDistance = 50.27f;  // where the 64 x 48 plane lies
constexpr float kSubtitleStep = 0.942f;
}

Gui::Gui(Renderer& r, const original::Scene& scene, std::string_view fontTexture)
    : r_(r), scene_(scene), view_(r, scene) {
    const int camera = scene.findNode("<Front>");
    if (camera < 0) throw std::runtime_error("no <Front> camera");
    const Mat4& w = scene.nodes[std::size_t(camera)].world;
    eye_ = {w.m[3][0], w.m[3][1], w.m[3][2]};
    for (std::size_t i = 0; i < scene.textures.size(); ++i)
        if (scene.textures[i].name == fontTexture) font_ = int(i);
    if (fontTexture.empty()) return;  // a sheet without text
    if (font_ < 0) throw std::runtime_error("no font " + std::string(fontTexture));
    extent_ = original::glyphExtents(scene.textures[std::size_t(font_)]);
}
int Gui::find(std::string_view node) const {
    const std::size_t slash = node.find('/');
    if (slash == node.npos) return scene_.findNode(node);
    const int layer = scene_.findNode(node.substr(0, slash));
    for (std::size_t i = 0; layer >= 0 && i < scene_.nodes.size(); ++i)
        if (scene_.nodes[i].name == node.substr(slash + 1) && scene_.isBelow(int(i), layer)) return int(i);
    return -1;
}
void Gui::begin(float width, float height, float scale, float maxAspect) {
    width_ = width;
    height_ = height;
    unit_ = std::min(width / 64, height / 48) * scale;
    usable_ = std::min(width, height * std::max(maxAspect, 4.0f / 3.0f));
    anchor(HudAnchor::Center);
}
void Gui::anchor(HudAnchor a) {
    const float side = usable_ * 0.5f - 32 * unit_;
    place(a == HudAnchor::Left ? -side : a == HudAnchor::Right ? side : 0);
}
void Gui::centre(std::string_view node) {
    const Box b = box(node);
    place(b.left < b.right ? -(b.left + b.right) * 0.5f * unit_ : 0);
}
void Gui::place(float shift) {
    shift_ = shift;
    const float sx = 2 * unit_ / width_, sy = 2 * unit_ / height_;
    const float ox = 2 * shift_ / width_, oy = 1 - 24 * sy;  // hangs from the top
    // Row vectors; x, y in units after dividing by the depth in front of the eye.
    Mat4 m{};
    m.m[0][0] = kDistance * sx;
    m.m[2][1] = kDistance * sy;
    m.m[1][0] = ox;
    m.m[1][1] = oy;
    m.m[1][2] = 0.5f;
    m.m[1][3] = 1;
    r_.overlay(Mat4::scaleTranslate({1, 1, 1}, -eye_) * m);
}
void Gui::picture(std::string_view node, Color tint, float u, float v, float time) {
    view_.drawNode(find(node), Mat4::identity(), tint, u, v, time);
}
void Gui::particles(const Particles& p, float alpha) {
    constexpr float kUnits = 100;  // Particles::sprites() answers in metres
    std::vector<Sprite> sprites;
    p.sprites(alpha, eye_ * (1 / kUnits), 1e6f, sprites);
    for (Sprite& s : sprites) {
        s.position = s.position * kUnits;
        s.width *= kUnits;
        s.height *= kUnits;
    }
    view_.drawSprites(sprites, {1, 0, 0}, {0, 0, 1}, eye_);
}
void Gui::backdrop(std::string_view node) {
    const int n = find(node);
    if (n < 0) return;
    const Box b = box(node);
    const float wide = b.right - b.left, high = b.top - b.bottom;
    if (wide <= 0 || high <= 0) return;
    centre(node);
    const float cx = (b.left + b.right) * 0.5f, cy = (b.bottom + b.top) * 0.5f;
    const float depth = (scene_.nodes[std::size_t(n)].world.m[3][1] - eye_.y) / kDistance;
    const auto draw = [&](float k, float dx, float dy, Color tint) {  // k times as large about its middle
        view_.drawNode(n, Mat4::scaleTranslate({k, 1, k}, {(eye_.x + cx * depth) * (1 - k) + dx * depth, 0, (eye_.z + cy * depth) * (1 - k) + dy * depth}), tint, 0, 0, 0);
    };
    const float cover = 1.08f * std::max(width_ / unit_ / wide, height_ / unit_ / high);
    draw(cover, 0, 0, {0.22f, 0.2f, 0.18f, 1});
    for (int i = 0; i < 8; ++i) {
        const float a = float(i) * 0.785398f;
        draw(cover, 0.7f * std::cos(a), 0.7f * std::sin(a), {0.22f, 0.2f, 0.18f, 0.2f});
    }
    for (int i = 1; i <= 5; ++i) draw(1 + 0.012f * float(i), 0.4f, -0.4f, {0, 0, 0, 0.16f});
}
void Gui::stretched(std::string_view node, float amount, Color tint) {
    const int n = find(node);
    if (n < 0) return;
    const Mat4& w = scene_.nodes[std::size_t(n)].world;
    const float x = w.m[3][0];
    view_.drawNode(n, Mat4::scaleTranslate({amount, 1, 1}, {x - x * amount, 0, 0}), tint, 0, 0, 0);
}
void Gui::small(std::string_view node, std::string_view around, float x, float y, float scale, float amount, Color tint) {
    const int n = find(node);
    if (n < 0) return;
    const Box b = box(around);
    const Vec3 at{scene_.nodes[std::size_t(n)].world.m[3][0], scene_.nodes[std::size_t(n)].world.m[3][1], 0};
    const float k = (at.y - eye_.y) / kDistance;  // units there, farther or nearer than the plane
    const float dx = (x - (b.left + b.right) * 0.5f * scale) * k, dz = (y - (b.bottom + b.top) * 0.5f * scale) * k;
    view_.drawNode(n, Mat4::scaleTranslate({amount * scale, 1, scale}, {eye_.x + (at.x * (1 - amount) - eye_.x) * scale + dx, 0, eye_.z * (1 - scale) + dz}), tint, 0, 0, 0);
}
std::array<float, 2> Gui::corner(std::string_view node) const {
    std::array<float, 2> c{1e9f, -1e9f};
    const int n = find(node);
    for (const original::SceneMesh& m : scene_.meshes)
        if (m.node == n)
            for (const original::SceneVertex& v : m.vertices) c = {std::min(c[0], v.u), std::max(c[1], v.v)};
    return c;
}
Gui::Box Gui::box(std::string_view node) const {
    const int n = find(node);
    Box b{1e9f, 1e9f, -1e9f, -1e9f};
    std::vector<Vec3> p, normals;
    for (const original::SceneMesh& m : scene_.meshes) {
        if (m.node != n) continue;
        scene_.pose(m, p, normals);
        for (const Vec3 q : p) {
            const Vec3 d = q - eye_;
            const float k = kDistance / std::max(0.01f, d.y), x = d.x * k, y = d.z * k;
            b = {std::min(b.left, x), std::min(b.bottom, y), std::max(b.right, x), std::max(b.top, y)};
        }
    }
    return b;
}
float Gui::textWidth(std::string_view s, float height) const {
    float w = 0;
    for (const char c : s) {
        const int g = original::glyphOf(c);
        w += g < 0 ? 0.22f : extent_[std::size_t(g)][1] - extent_[std::size_t(g)][0] + 0.06f;
    }
    return w * height * 0.5f;
}
void Gui::text(std::string_view s, float x, float y, float height, Color tint, float align) {
    const float cell = height * 0.5f;
    x -= textWidth(s, height) * align;
    for (const char c : s) {
        const int g = original::glyphOf(c);
        if (g < 0) { x += 0.22f * cell; continue; }
        const auto [from, to] = extent_[std::size_t(g)];
        const float centre = x + (0.5f - from) * cell;
        Mat4 w{};
        w.m[0][0] = cell;
        w.m[1][2] = height;
        w.m[2][1] = 1;
        w.m[3][0] = eye_.x + centre;
        w.m[3][2] = eye_.z + y;
        w.m[3][1] = eye_.y + kDistance;
        w.m[3][3] = 1;
        view_.drawQuad(font_, w, {1 / 16.0f, -1 / 8.0f}, {float(g % 16) / 16, 1 - float(g / 16) / 8}, tint);
        x += (to - from + 0.06f) * cell;
    }
}
// Orig: objects\cyprien.sco, "Typo01" and "Typo02": 65 squares of 1.152 by 2.304 units, 0.942 apart.
bool Gui::subtitleRow(std::string_view s, float y, Color tint) {
    int font = -1;
    for (std::size_t i = 0; i < scene_.textures.size(); ++i)
        if (scene_.textures[i].name == "I_TypoStitre03.tga") font = int(i);
    if (font < 0) return false;
    float x = -kSubtitleStep * float(s.size() - 1) * 0.5f;
    for (const char c : s) {
        if (const int g = original::glyphOf(c); g >= 0) {
            Mat4 w{};
            w.m[0][0] = 1.152f;
            w.m[1][2] = 2.304f;
            w.m[2][1] = 1;
            w.m[3][0] = eye_.x + x;
            w.m[3][1] = eye_.y + kDistance;
            w.m[3][2] = eye_.z + y;
            w.m[3][3] = 1;
            view_.drawQuad(font, w, {1 / 16.0f, -1 / 8.0f}, {float(g % 16) / 16, 1 - float(g / 16) / 8}, tint);
        }
        x += kSubtitleStep;
    }
    return true;
}
void Gui::image(std::string_view texture, float x, float y, float w, float h, Color tint, bool light) {
    Mat4 at{};
    at.m[0][0] = w;
    at.m[1][2] = h;
    at.m[2][1] = 1;
    at.m[3][0] = eye_.x + x;
    at.m[3][1] = eye_.y + kDistance;
    at.m[3][2] = eye_.z + y;
    at.m[3][3] = 1;
    for (std::size_t i = 0; i < scene_.textures.size(); ++i)
        if (scene_.textures[i].name == texture) return view_.drawQuad(int(i), at, {1, -1}, {0, 1}, tint, light);
    for (std::size_t i = 0; lights_ && i < lights_->textures.size(); ++i)
        if (lights_->textures[i].name == texture) return lightView_->drawQuad(int(i), at, {1, -1}, {0, 1}, tint, light);
}
void Gui::toUnits(float px, float py, float& x, float& y) const {
    x = (px - width_ * 0.5f - shift_) / unit_;
    y = 24 - py / unit_;
}
void Gui::rect(float x, float y, float w, float h, Color c) {
    r_.hudRect({width_ * 0.5f + shift_ + (x - w / 2) * unit_, (24 - y - h / 2) * unit_, w * unit_, h * unit_}, c);
}
}  // namespace et
