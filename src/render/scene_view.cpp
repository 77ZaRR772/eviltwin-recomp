#include "render/scene_view.h"

#include <algorithm>
#include <cmath>

#include "game/level.h"
#include "original/animation.h"

namespace et {
using original::SceneMaterial;

std::vector<Vertex> SceneView::vertices(const original::SceneMesh& m) const {
    std::vector<Vertex> out(m.vertices.size());
    std::vector<Vec3> positions, normals;
    scene_.pose(m, positions, normals);
    // Objects without precomputed colours get all their light at run time. Those
    // without any lamp are shown fully lit.
    const bool unlit = !m.coloured || std::all_of(m.vertices.begin(), m.vertices.end(), [](const original::SceneVertex& v) {
        return (v.color & 0xFFFFFF) == 0 && (v.specular & 0xFFFFFF) == 0;
    });
    std::vector<original::SceneLight> lamps = lamps_;
    for (const int l : m.lights) lamps.push_back(scene_.lamps[std::size_t(l)]);
    if (unlit)
        for (const int l : m.bakedLights)
            if (std::find(m.lights.begin(), m.lights.end(), l) == m.lights.end()) lamps.push_back(scene_.lamps[std::size_t(l)]);
    const bool full = unlit && std::none_of(lamps.begin(), lamps.end(), [](const original::SceneLight& l) {
        return l.strength * std::max({l.color[0], l.color[1], l.color[2]}) > 0;
    });
    std::erase_if(lamps, [](const original::SceneLight& l) { return !l.on; });
    // Rigid objects are stored where they were at construction, and lit where they are.
    const auto n = std::size_t(m.node);
    const bool moved = m.bones.empty() && scene_.nodes[n].animated;
    const Mat4 back = moved ? affineInverse(bindInverse_[n] * scene_.nodes[n].world) : Mat4::identity();
    std::vector<std::pair<int, std::vector<original::SceneLight>>> seen;  // per node
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto& v = m.vertices[i];
        std::uint32_t color = full && m.coloured ? v.color | 0xFFFFFF : v.color, specular = v.specular;
        if (!full && v.takes[0] + v.takes[1] + v.takes[2] > 0) {
            if (!m.coloured) color &= 0xFF000000;
            const int node = m.bones.empty() ? m.node : m.bones[i];
            auto own = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == node; });
            if (own == seen.end()) {
                own = seen.insert(seen.end(), {node, lamps});
                const Mat4 object = scene_.nodes[std::size_t(node)].object();
                for (original::SceneLight& l : own->second) l = original::seenFrom(l, object);
            }
            Vec3 light = original::lightAt(own->second, v.position, v.normal);
            for (int a = 0; a < 3; ++a) light[a] *= v.takes[a];
            original::lightVertex(light, color, specular);
        }
        out[i] = {moved ? transformPoint(positions[i], back) : positions[i], moved ? normalize(transformVector(normals[i], back)) : normals[i],
                  v.u, v.v, color, specular};
    }
    return out;
}
SceneView::SceneView(Renderer& r, const original::Scene& scene) : r_(r), scene_(scene) {
    for (const original::SceneTexture& t : scene.textures) {
        TextureImage image;
        using F = original::SceneTexture::Format;
        image.format = t.format == F::Bc1   ? TextureImage::Format::Bc1
                       : t.format == F::Bc3 ? TextureImage::Format::Bc3 : TextureImage::Format::Rgba;
        image.width = t.width;
        image.height = t.height;
        for (std::size_t l = 0; l < t.levels.size(); ++l) {
            const std::uint32_t w = std::max(t.width >> l, 1u);
            const std::uint32_t pitch = t.format == F::Rgba ? w * 4 : (w + 3) / 4 * (t.format == F::Bc1 ? 8 : 16);
            image.levels.push_back({t.pixels.data() + t.levels[l].offset, pitch});
        }
        textures_.push_back(r.createTexture(image));
    }
    makeQuad();
    for (const original::SceneNode& n : scene.nodes) {
        visible_.push_back(n.visible);
        opacity_.push_back(1);
        glow_.push_back(0);
        scale_.push_back(1);
        bindInverse_.push_back(affineInverse(n.world));
    }
    for (std::size_t i = 0; i < scene.meshes.size(); ++i) {
        const original::SceneMesh& m = scene.meshes[i];
        const std::vector<Vertex> v = vertices(m);
        const int mesh = r.createMesh(v, m.indices, !m.bones.empty() || !m.lights.empty());
        if (m.bones.empty() && !m.lights.empty() && !v.empty()) {
            Vec3 lo = v[0].position, hi = lo;
            for (const Vertex& q : v)
                for (int a = 0; a < 3; ++a) {
                    lo[a] = std::min(lo[a], q.position[a]);
                    hi[a] = std::max(hi[a], q.position[a]);
                }
            lit_.push_back({int(i), (lo + hi) * 0.5f, length(hi - lo) / 2, {}});
            lit_.back().state = lightState(lit_.back());
        }
        renderMeshes_.push_back(mesh);
        for (const original::SceneBatch& b : m.batches) {
            Part p{int(i), mesh, b.first, b.count, {}, {}, nullptr};
            for (const original::Flipbook& f : scene.flipbooks)
                if (f.texture == b.texture) p.flipbook = &f;
            const std::uint32_t type = b.material >= 0 ? scene.materials[std::size_t(b.material)].type : 0;
            p.state.mode = type & SceneMaterial::kBlended ? MaterialState::Mode::Blended
                           : type & SceneMaterial::kCutout ? MaterialState::Mode::Cutout : MaterialState::Mode::Opaque;
            p.state.twoSided = false;
            p.state.srcBlend = std::clamp(b.srcBlend, 1, 11);
            p.state.dstBlend = std::clamp(b.dstBlend, 1, 11);
            if (b.texture >= 0 && (b.material < 0 || type & SceneMaterial::kTextured)) {
                p.state.texture = textures_[std::size_t(b.texture)];
                p.state.addressU = scene.textures[std::size_t(b.texture)].addressU;
                p.state.addressV = scene.textures[std::size_t(b.texture)].addressV;
            }
            Vec3 lo{1e30f, 1e30f, 1e30f}, hi = -lo;
            for (std::uint32_t k = b.first; k < b.first + b.count; ++k)
                for (int a = 0; a < 3; ++a) {
                    lo[a] = std::min(lo[a], v[m.indices[k]].position[a]);
                    hi[a] = std::max(hi[a], v[m.indices[k]].position[a]);
                }
            p.centre = (lo + hi) * 0.5f;
            parts_.push_back(p);
        }
    }
    std::stable_sort(parts_.begin(), parts_.end(), [](const Part& a, const Part& b) { return a.state.mode < b.state.mode; });
}

void SceneView::makeQuad() {
    std::vector<Vertex> v;
    for (const auto& [x, y] : {std::pair{-0.5f, 0.5f}, {-0.5f, -0.5f}, {0.5f, 0.5f}, {0.5f, -0.5f}})
        v.push_back({{x, y, 0}, {0, 0, 1}, x + 0.5f, 0.5f - y, 0xFFFFFFFF, 0});
    quad_ = r_.createMesh(v, {0, 1, 2, 2, 1, 3});
}
void SceneView::drawQuad(int texture, const Mat4& world, std::array<float, 2> uvScale, std::array<float, 2> uvOffset, Color tint, bool light) {
    MaterialState m;
    if (light) {  // adds to what is there
        m.mode = MaterialState::Mode::Blended;
        m.srcBlend = m.dstBlend = 2;
    }
    m.texture = texture >= 0 ? textures_[std::size_t(texture)] : -1;
    m.addressU = m.addressV = 3;
    for (std::size_t i : {0u, 1u}) {
        m.uvScale[i] = uvScale[i];
        m.uvOffset[i] = uvOffset[i];
    }
    m.tint = tint;
    r_.draw(quad_, 0, 6, m, world);
}
void SceneView::fade(MaterialState& s, float opacity) {
    s.tint.a *= opacity;
    if (s.mode == MaterialState::Mode::Blended) return;
    s.mode = MaterialState::Mode::Blended;
    s.srcBlend = 5;
    s.dstBlend = 6;
}
void SceneView::drawNode(int node, const Mat4& world, Color tint, float u, float v, float time) {
    for (const Part& p : parts_) {
        if (scene_.meshes[std::size_t(p.mesh)].node != node) continue;
        MaterialState s = p.state;
        s.tint = tint;
        if (tint.a < 1) fade(s, 1);
        const auto frame = p.flipbook ? p.flipbook->offset(time) : std::array<float, 2>{};
        s.twoSided = true;  // the flat interface is seen in a mirrored space
        s.uvOffset[0] = u + frame[0];
        s.uvOffset[1] = v + frame[1];
        r_.draw(p.renderMesh, p.first, p.count, s, world);
    }
}

void SceneView::drawSprites(const std::vector<Sprite>& sprites, Vec3 right, Vec3 up, Vec3 eye) {
    using Facing = original::SceneEmitter::Facing;
    for (const Sprite& s : sprites) {
        MaterialState m;
        m.texture = s.emitter->texture >= 0 ? textures_[std::size_t(s.emitter->texture)] : -1;
        m.srcBlend = std::clamp(s.emitter->srcBlend, 1, 11);
        m.dstBlend = std::clamp(s.emitter->dstBlend, 1, 11);
        // Added light, and what darkens by the colour that is there, fade by their colour: the
        // alpha does nothing in those mixes. Orig: fnx_core.dll 0x100525C0
        const bool byColour = m.dstBlend == 2 || (m.srcBlend == 1 && m.dstBlend == 4);
        const float light = byColour ? s.intensity : 1.0f;
        m.tint = {light, light, light, s.intensity};
        Vec3 across = right, along = up;
        switch (s.emitter->facing) {
            case Facing::Camera: break;
            case Facing::AboutX: across = {1, 0, 0}; along = normalize(cross(eye - s.position, across)); break;
            case Facing::AboutY: along = {0, 1, 0}; across = normalize(cross(along, eye - s.position)); break;
            case Facing::Flat: {
                const Mat4 turn = rotationMatrix(original::Quat{std::sin(s.turn.x / 2), 0, 0, std::cos(s.turn.x / 2)}) *
                                  rotationMatrix(original::Quat{0, std::sin(s.turn.y / 2), 0, std::cos(s.turn.y / 2)});
                across = transformVector({1, 0, 0}, turn);
                along = transformVector({0, 1, 0}, turn);
                break;
            }
        }
        const Vec3 x = (across * std::cos(s.angle) + along * std::sin(s.angle)) * s.width;
        const Vec3 y = (along * std::cos(s.angle) - across * std::sin(s.angle)) * s.height;
        const Vec3 z = cross(across, along);
        Mat4 w = Mat4::identity();
        for (int a = 0; a < 3; ++a) {
            w.m[0][a] = x[a];
            w.m[1][a] = y[a];
            w.m[2][a] = z[a];
            w.m[3][a] = s.position[a];
        }
        r_.draw(quad_, 0, 6, m, w);
    }
}

void SceneView::drawBolts(const std::vector<Bolts::Bolt>& bolts, Vec3 eye, const Mat4& world) {
    eye = transformPoint(eye, affineInverse(world));
    boltMeshes_.resize(bolts.size(), -1);
    std::uint32_t seed = 1;
    for (std::size_t i = 0; i < bolts.size(); ++i) {
        const Bolts::Bolt& b = bolts[i];
        const original::SceneBolt& k = *b.kind;
        if (!b.on) continue;
        std::vector<Vertex> v;
        for (const std::vector<Vec3>& line : b.lines) {
            const std::vector<Vec3> p = Bolts::ribbon(line, k.halfWidth, k.welded, eye * (1 / kMetresPerUnit));
            for (std::size_t q = 0; q < p.size(); ++q) {
                if (q % 4 == 0) seed = seed * 1664525u + 1013904223u;
                const float strip = float((seed >> 8) % std::uint32_t(k.frames));  // of the texture, per piece
                v.push_back({p[q] * kMetresPerUnit, {0, 0, 1}, float(q % 4 / 2), (strip + float(q % 2)) / float(k.frames), 0xFFFFFFFF, 0});
            }
        }
        if (v.empty()) continue;
        if (boltMeshes_[i] < 0) {
            std::vector<std::uint32_t> indices;
            for (std::uint32_t q = 0; q + 3 < v.size(); q += 4)
                for (const std::uint32_t a : {0u, 1u, 2u, 2u, 1u, 3u}) indices.push_back(q + a);
            boltMeshes_[i] = r_.createMesh(v, indices, true);
        } else {
            r_.updateMesh(boltMeshes_[i], v);
        }
        MaterialState m;
        m.mode = MaterialState::Mode::Blended;
        m.texture = k.texture >= 0 ? textures_[std::size_t(k.texture)] : -1;
        m.srcBlend = std::clamp(k.srcBlend, 1, 11);
        m.dstBlend = std::clamp(k.dstBlend, 1, 11);
        r_.draw(boltMeshes_[i], 0, std::uint32_t(v.size() / 4 * 6), m, world);
    }
}

void SceneView::drawTrails(const std::vector<std::uint8_t>& on, float dt) {
    constexpr float kPicture = 1.0f / 30;  // the original kept one state per picture
    trails_.resize(scene_.trails.size());
    for (std::size_t i = 0; i < scene_.trails.size(); ++i) {
        const original::SceneTrail& k = scene_.trails[i];
        Trail& t = trails_[i];
        const Mat4& at = scene_.nodes[std::size_t(k.node)].world;
        const std::array<Vec3, 2> now = {transformPoint({}, at), transformPoint(k.reach, at)};
        if (i >= on.size() || !on[i] || (!t.past.empty() && length(now[0] - t.past.front()[0]) > 500)) t.past.clear();  // off, or he was put elsewhere
        if (i >= on.size() || !on[i]) continue;
        t.due += dt;
        if (t.past.size() < 2 || t.due >= kPicture) {
            t.due = std::fmod(t.due, kPicture);
            t.past.insert(t.past.begin(), now);
            if (t.past.size() > std::size_t(k.samples)) t.past.pop_back();
        }
        t.past.front() = now;
        if (t.past.size() < 2) continue;
        // A smooth line through the kept states, fading out towards the oldest.
        const int last = int(t.past.size()) - 1, pieces = (k.samples - 1) * k.steps;
        std::vector<Vertex> v;
        for (int p = 0; p <= pieces; ++p) {
            const float along = float(p) / float(pieces), x = along * float(last);
            const int s = std::min(int(x), last - 1);
            const float f = x - float(s);
            std::uint32_t colour = 0xFF000000u;
            for (int c = 0; c < 3; ++c) {
                const float value = (k.head[c] + (k.tail[c] - k.head[c]) * along) * (1 - along);
                colour |= std::uint32_t(std::clamp(value, 0.0f, 1.0f) * 255) << (16 - 8 * c);
            }
            for (std::size_t edge = 0; edge < 2; ++edge) {
                const Vec3 a = t.past[std::size_t(std::max(s - 1, 0))][edge], b = t.past[std::size_t(s)][edge];
                const Vec3 c = t.past[std::size_t(s + 1)][edge], d = t.past[std::size_t(std::min(s + 2, last))][edge];
                const Vec3 q = b + ((c - a) * f + (a * 2 - b * 5 + c * 4 - d) * (f * f) + (b * 3 - a - c * 3 + d) * (f * f * f)) * 0.5f;
                v.push_back({q * kMetresPerUnit, {0, 0, 1}, 0, 0, colour, 0});
            }
        }
        if (t.mesh < 0) {
            std::vector<std::uint32_t> indices;
            for (std::uint32_t q = 0; q + 3 < v.size(); q += 2)
                for (const std::uint32_t a : {0u, 1u, 2u, 2u, 1u, 3u}) indices.push_back(q + a);
            t.mesh = r_.createMesh(v, indices, true);
        } else {
            r_.updateMesh(t.mesh, v);
        }
        MaterialState m;
        m.mode = MaterialState::Mode::Blended;
        m.texture = -1;
        m.srcBlend = 2;  // added to the picture
        m.dstBlend = 2;
        r_.draw(t.mesh, 0, std::uint32_t(pieces * 6), m, Mat4::identity());
    }
}

// Everything that the light on an object depends on.
std::vector<float> SceneView::lightState(const Lit& q) const {
    std::vector<float> out;
    const original::SceneMesh& m = scene_.meshes[std::size_t(q.mesh)];
    const auto n = std::size_t(m.node);
    const Mat4 move = scene_.nodes[n].animated ? bindInverse_[n] * scene_.nodes[n].world : Mat4::identity();
    const Vec3 centre = transformPoint(q.centre, move);
    bool trueSize = true;  // see seenFrom()
    const Mat4 object = scene_.nodes[n].object();
    for (const auto& row : object.m)
        if (&row != &object.m[3]) trueSize &= std::abs(length(Vec3{row[0], row[1], row[2]}) - 1) < 0.01f;
    for (const int i : m.lights) {
        const original::SceneLight& l = scene_.lamps[std::size_t(i)];
        if (!l.on || (trueSize && l.fades && length(l.position - centre) > l.fadeEnd + q.radius)) continue;
        out.insert(out.end(), {float(i), l.strength, l.color[0], l.color[1], l.color[2], l.position.x, l.position.y, l.position.z,
                               l.direction.x, l.direction.y, l.direction.z});
    }
    if (!out.empty() && scene_.nodes[n].animated)
        for (const auto& row : move.m) out.insert(out.end(), row, row + 3);
    return out;
}
void SceneView::updateLight() {
    for (Lit& q : lit_) {
        if (!visible_[std::size_t(scene_.meshes[std::size_t(q.mesh)].node)]) continue;
        std::vector<float> now = lightState(q);
        if (now == q.state) continue;
        q.state = std::move(now);
        r_.updateMesh(renderMeshes_[std::size_t(q.mesh)], vertices(scene_.meshes[std::size_t(q.mesh)]));
    }
}

void SceneView::updateSkins() {
    for (std::size_t i = 0; i < scene_.meshes.size(); ++i)
        if (!scene_.meshes[i].bones.empty()) r_.updateMesh(renderMeshes_[i], vertices(scene_.meshes[i]));
}

void SceneView::draw(const Mat4& world, Vec3 eye, float time) {
    // Animated rigid objects: how far each node moved since construction.
    std::vector<Mat4> moved(scene_.nodes.size(), world);
    for (const original::SceneMesh& m : scene_.meshes)
        if (const auto n = std::size_t(m.node); m.bones.empty() && scene_.nodes[n].animated)
            moved[n] = bindInverse_[n] * scene_.nodes[n].world * world;
    for (std::size_t n = 0; n < scene_.nodes.size(); ++n) {
        if (!scene_.nodes[n].billboard) continue;  // turn about the vertical axis until its front faces the camera
        const Mat4& w = scene_.nodes[n].world;
        const Vec3 at{w.m[3][0], w.m[3][1], w.m[3][2]}, front = transformVector({w.m[2][0], w.m[2][1], w.m[2][2]}, world);
        const Vec3 to = eye - transformPoint(at, moved[n]);
        const float size = scale_[n];
        moved[n] = Mat4::scaleTranslate({1, 1, 1}, -at) * Mat4::scaleTranslate({size, size, size}, {}) * Mat4::rotationZ(std::atan2(to.y, to.x) - std::atan2(front.y, front.x)) *
                   Mat4::scaleTranslate({1, 1, 1}, at) * moved[n];
    }
    const auto state = [&](const Part& p) {
        MaterialState s = p.state;
        if (p.flipbook) {  // the texture coordinates already select one frame
            const auto o = p.flipbook->offset(time);
            s.uvOffset[0] = o[0];
            s.uvOffset[1] = o[1];
        }
        if (const float o = opacity_[std::size_t(scene_.meshes[std::size_t(p.mesh)].node)]; o < 1) fade(s, o);
        if (const float g = glow_[std::size_t(scene_.meshes[std::size_t(p.mesh)].node)]; g > 0) {
            s.tint.r *= 1 + 5 * g;
            s.tint.g *= 1 + 5 * g;
            s.tint.b *= 1 + 5 * g;
        }
        return s;
    };
    std::vector<std::pair<float, const Part*>> blended;
    for (const Part& p : parts_) {
        const auto node = std::size_t(scene_.meshes[std::size_t(p.mesh)].node);
        if (!visible_[node] || opacity_[node] <= 0) continue;
        if (p.state.mode == MaterialState::Mode::Blended || opacity_[node] < 1) blended.emplace_back(length(transformPoint(p.centre, moved[node]) - eye), &p);
        else r_.draw(p.renderMesh, p.first, p.count, state(p), moved[node]);
    }
    std::stable_sort(blended.begin(), blended.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [distance, p] : blended) r_.draw(p->renderMesh, p->first, p->count, state(*p), moved[std::size_t(scene_.meshes[std::size_t(p->mesh)].node)]);
}
}  // namespace et
