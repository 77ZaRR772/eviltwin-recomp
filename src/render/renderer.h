#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/settings.h"
#include "core/view_math.h"

struct SDL_Window;

namespace et {
struct Vertex {
    Vec3 position, normal;
    float u = 0, v = 0;
    std::uint32_t color = 0xFFFFFFFF;  // ARGB
    std::uint32_t specular = 0;        // ARGB, added after texturing
};
struct Color { float r, g, b, a = 1; };

struct FrameView {
    Mat4 view, projection;
    Vec3 eye;
    Color clear{0.42f, 0.38f, 0.50f};
    Color fog = clear;
    float fogStart = 0, fogEnd = 0;  // no fog unless end > start
};

struct TextureImage {
    enum class Format { Bc1, Bc3, Rgba };
    struct Level { const void* data; std::uint32_t rowPitch; };
    Format format = Format::Rgba;
    std::uint32_t width = 0, height = 0;
    std::vector<Level> levels;
};

struct MaterialState {
    enum class Mode { Opaque, Cutout, Blended };
    int texture = -1;  // -1 = plain white
    Mode mode = Mode::Blended;
    int srcBlend = 5, dstBlend = 6;      // D3DBLEND numbering, equal to D3D11_BLEND
    int addressU = 1, addressV = 1;      // D3DTADDRESS numbering, equal to D3D11's
    bool twoSided = true;
    bool shaded = false;                 // simple built-in light for the test level
    float uvScale[2] = {1, 1}, uvOffset[2] = {0, 0};
    Color tint{1, 1, 1, 1};
};

// Direct3D 11 replacement for the original's fnx_dx7.dll.
class Renderer {
public:
    Renderer(SDL_Window* window, const VideoSettings& v);
    ~Renderer();
    int createMesh(const std::vector<Vertex>& v, const std::vector<std::uint32_t>& indices, bool dynamic = false);
    void updateMesh(int mesh, const std::vector<Vertex>& v);  // dynamic meshes only, same vertex count
    int createTexture(const TextureImage& image);
    int createTexture(int w, int h, const std::vector<std::uint32_t>& rgba);  // full mip chain
    // Everything created after `mark` can be released again, when a level is left.
    std::pair<int, int> mark() const;
    void release(std::pair<int, int> mark);
    void applySettings(const VideoSettings& v);  // while running

    bool begin(int width, int height, const FrameView& view);  // false while minimised
    void setFog(Color color, float start, float end);  // for the next draws; none unless end > start
    void draw(int mesh, std::uint32_t first, std::uint32_t count, const MaterialState& s, const Mat4& world);
    void draw(int mesh, int texture, const Mat4& world, Color tint, float uvScale = 1);  // shaded, whole mesh
    // Everything drawn from here until end() lies on top, without fog or depth.
    void overlay(const Mat4& viewProjection);
    void hudRect(Rect r, Color c);
    void hudTriangle(const std::array<std::array<float, 2>, 3>& corners, Color c);  // in pixels
    void flushHud();  // draws the rectangles so far, so that what follows lies on top of them
    void end(bool vsync);
    // Reads back the presented image as top-down BGRA; call between end() calls.
    std::vector<std::uint32_t> screenshot(int& w, int& h);
    const std::string& description() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
}  // namespace et
