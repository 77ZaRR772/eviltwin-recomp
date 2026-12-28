#pragma once
#include <array>
#include <vector>

#include "game/bolts.h"
#include "game/shot_effects.h"
#include "original/scene.h"
#include "render/renderer.h"

namespace et {
// Draws an original scene. The scene must outlive the view.
class SceneView {
public:
    SceneView(Renderer& r, const original::Scene& scene);
    // Skins the characters for the current node transforms.
    // Draws particles of this scene, turned to a camera with these axes.
    void drawSprites(const std::vector<Sprite>& sprites, Vec3 right, Vec3 up, Vec3 eye = {});
    // Lightning of this scene that burns, seen from `eye` (m).
    void drawBolts(const std::vector<Bolts::Bolt>& bolts, Vec3 eye, const Mat4& world = Mat4::identity());
    // The ribbons of light behind the nodes of the scene that have one; `on` per ribbon.
    void drawTrails(const std::vector<std::uint8_t>& on, float dt);
    void updateSkins();
    // Light of a level on a scene that has no lamps of its own (Cyprien), in the space of
    // this scene. Without any lamps he is fully lit.
    void setLamps(std::vector<original::SceneLight> lamps) { lamps_ = std::move(lamps); }
    // Colours of fixed objects near lamps that changed.
    void updateLight();
    // Opaque parts first, then blended parts from far to near.
    void draw(const Mat4& world, Vec3 eye, float time = 0);
    // For the interface: one node, or a square of 1 x 1 with a texture of the scene.
    void drawNode(int node, const Mat4& world, Color tint, float u, float v, float time);
    // One node somewhere else: `world` starts from the space of its mesh.
    void drawAt(int node, const Mat4& world) { drawNode(node, bindInverse_[std::size_t(node)] * world, {1, 1, 1, 1}, 0, 0, 0); }
    void drawQuad(int texture, const Mat4& world, std::array<float, 2> uvScale, std::array<float, 2> uvOffset, Color tint, bool light = false);
    // Size of a billboard, for bonuses that grow when he comes near.
    void setScale(int node, float scale) { scale_[std::size_t(node)] = scale; }
    // Hides or shows a node by name regardless of the flag in the file.
    void setVisible(int node, bool visible) { visible_[std::size_t(node)] = visible; }
    void setGlow(int node, float glow) { glow_[std::size_t(node)] = glow; }  // 1: lights up white, as when it is hit
    void setOpacity(int node, float opacity) { opacity_[std::size_t(node)] = opacity; }

private:
    struct Part {
        int mesh, renderMesh;
        std::uint32_t first, count;
        MaterialState state;
        Vec3 centre;  // scene space
        const original::Flipbook* flipbook;
    };
    std::vector<Vertex> vertices(const original::SceneMesh& m) const;
    std::vector<original::SceneLight> lamps_;
    struct Lit { int mesh; Vec3 centre; float radius; std::vector<float> state; };
    std::vector<float> lightState(const Lit& q) const;
    std::vector<Lit> lit_;  // rigid, with lamps that can change
    Renderer& r_;
    const original::Scene& scene_;
    std::vector<int> renderMeshes_, textures_;
    int quad_ = -1;
    std::vector<int> boltMeshes_;
    struct Trail { std::vector<std::array<Vec3, 2>> past; int mesh = -1; float due = 0; };  // newest first
    std::vector<Trail> trails_;
    std::vector<Part> parts_;
    std::vector<bool> visible_;
    std::vector<float> scale_, opacity_, glow_;
    static void fade(MaterialState& s, float opacity);
    void makeQuad();
    std::vector<Mat4> bindInverse_;  // rigid meshes are stored in scene space at construction
};
}  // namespace et
