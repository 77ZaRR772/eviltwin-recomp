#pragma once
#include "core/math.h"

namespace et {
// Hor+ widescreen: the config FOV is the horizontal angle on a 4:3 screen (the way
// the original stores it). Vertical FOV stays fixed; wider screens see more.
inline float verticalFovFrom4x3(float horizontalFovRad) {
    return 2.0f * std::atan(std::tan(horizontalFovRad * 0.5f) * 3.0f / 4.0f);
}
inline float horizontalFov(float verticalFovRad, float aspect) {
    return 2.0f * std::atan(std::tan(verticalFovRad * 0.5f) * aspect);
}

enum class HudAnchor { Left, Center, Right };

struct Rect { float x, y, w, h; };

// Maps the original 640x480 HUD canvas to any resolution without stretching.
// maxAspect keeps edge elements in view on ultrawide screens.
struct HudLayout {
    float screenW, screenH, scale, left, right;
    HudLayout(float w, float h, float hudScale, float maxAspect)
        : screenW(w), screenH(h), scale(std::min(w / 640.0f, h / 480.0f) * hudScale) {
        const float usable = std::min(w, h * std::max(maxAspect, 4.0f / 3.0f));
        left = (w - usable) * 0.5f;
        right = left + usable;
    }
    Rect map(Rect r, HudAnchor a) const {
        const float x = a == HudAnchor::Left    ? left + r.x * scale
                        : a == HudAnchor::Right ? right - (640.0f - r.x) * scale
                                                : screenW * 0.5f + (r.x - 320.0f) * scale;
        // Top third hangs from the top, bottom third from the bottom, rest is centred.
        const float cy = r.y + r.h * 0.5f;
        const float y = cy < 160   ? r.y * scale
                        : cy > 320 ? screenH - (480.0f - r.y) * scale
                                   : screenH * 0.5f + (r.y - 240.0f) * scale;
        return {x, y, r.w * scale, r.h * scale};
    }
};
}  // namespace et
