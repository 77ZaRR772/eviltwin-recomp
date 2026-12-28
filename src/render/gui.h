#pragma once
#include <optional>
#include <string_view>

#include "core/view_math.h"
#include "game/particles.h"
#include "render/scene_view.h"

namespace et {
// Draws the original's flat interface: objects in front of the camera "<Front>",
// 64 x 48 units large at a distance of about 50.
class Gui {
public:
    // Throws std::runtime_error when the scene has no camera or font.
    Gui(Renderer& r, const original::Scene& scene, std::string_view fontTexture);

    void begin(float width, float height, float scale, float maxAspect);
    void anchor(HudAnchor a);
    void centre(std::string_view node);  // puts this picture, and all drawn after it, in the middle
    // For a window wider than the page: the page itself once more behind it, large enough to fill
    // the window, dark and soft, and a shadow on which the page lies. Not from the original.
    void backdrop(std::string_view node);
    void picture(std::string_view node, Color tint = {1, 1, 1, 1}, float u = 0, float v = 0, float time = 0);
    void stretched(std::string_view node, float amount, Color tint);  // keeps the left edge in place
    // The same picture smaller, with its middle at (x, y); `amount` as in stretched().
    void small(std::string_view node, std::string_view around, float x, float y, float scale, float amount, Color tint);
    SceneView& view() { return view_; }
    // image() also finds the textures of this scene, which has to stay.
    void borrow(const original::Scene& other) { lights_ = &other, lightView_.emplace(r_, other); }
    // Particles of this scene, over what is drawn already.
    void particles(const Particles& p, float alpha);
    const original::Scene& scene() const { return scene_; }
    struct Box { float left, bottom, right, top; };
    std::array<float, 2> corner(std::string_view node) const;  // top left of what it shows of its texture
    Box box(std::string_view node) const;  // in units from the middle, y up
    // Letters are two cells wide per four high, as in the texture. `align`: 0 left, 0.5 middle.
    // A texture of the scene, w wide and h high around x, y; as a light it adds to what is behind.
    void image(std::string_view texture, float x, float y, float w, float h, Color tint, bool light = false);
    void text(std::string_view cp1252, float x, float y, float height, Color tint, float align = 0);
    float textWidth(std::string_view cp1252, float height) const;
    // A line of the original's subtitles, centred on (0, y): their own letters, each as wide as
    // the next. False when the scene does not have that font.
    bool subtitleRow(std::string_view cp1252, float y, Color tint);
    // Window pixels to units, for the mouse.
    void toUnits(float px, float py, float& x, float& y) const;
    void rect(float x, float y, float w, float h, Color c);  // plain, around x, y; drawn at Renderer::flushHud

private:
    void place(float shift);  // pixels to the right
    int find(std::string_view node) const;  // "Name" or "Layer/Name"; -1 when it is not there
    Renderer& r_;
    const original::Scene& scene_;
    SceneView view_;
    const original::Scene* lights_ = nullptr;
    std::optional<SceneView> lightView_;
    int font_ = -1;
    Vec3 eye_;
    float width_ = 640, height_ = 480, unit_ = 10, usable_ = 640, shift_ = 0;
    std::array<std::array<float, 2>, 128> extent_{};  // used part of each cell, 0..1
};
}  // namespace et
