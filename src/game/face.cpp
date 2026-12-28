#include "game/face.h"

#include <algorithm>
#include <map>
#include <optional>

namespace et {
FacePlayer::FacePlayer(const original::Face& face, const original::Scene& scene) : face_(face), blinks_(face.blinks) {
    for (const auto& r : face_.regions) shown_.push_back({r.column, r.row});
    const int node = scene.findAttached(face_.state);
    std::map<std::uint32_t, int> moved, region;
    for (const auto& s : face_.shapes)
        for (const auto& p : s.points)
            if (moved.emplace(p.index, int(moved_.size())).second) moved_.push_back({p.index, p.position});
    for (std::size_t r = 0; r < face_.regions.size(); ++r)
        for (const std::uint32_t p : face_.regions[r].points) region.emplace(p, int(r));
    if (node >= 0)
        for (std::size_t m = 0; m < scene.meshes.size(); ++m) {
            const original::SceneMesh& mesh = scene.meshes[m];
            if (mesh.node != node || mesh.sources.size() != mesh.vertices.size()) continue;
            Part part{int(m), {}, {}};
            for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
                const auto [point, text] = mesh.sources[v];
                if (const auto i = moved.find(point); i != moved.end()) {
                    part.points.push_back({int(v), i->second, 0, 0});
                    moved_[std::size_t(i->second)].position = mesh.vertices[v].position;
                }
                if (const auto i = region.find(text); i != region.end())
                    part.texts.push_back({int(v), i->second, mesh.vertices[v].u, mesh.vertices[v].v});
            }
            if (!part.points.empty() || !part.texts.empty()) meshes_.push_back(std::move(part));
        }
    if (face_.usual >= 0) express(face_.usual);
}

void FacePlayer::show(std::size_t region, int column, int row) {
    if (face_.regions[region].has(column, row)) shown_[region] = {column, row};
}
void FacePlayer::express(int mood) {
    if (mood < 0 || mood >= int(face_.moods.size())) return;
    mood_ = mood;
    for (const auto& p : face_.moods[std::size_t(mood)].pictures)
        show(std::size_t(p.region), p.column, face_.regions[std::size_t(p.region)].talks ? row_ : p.row);
    going_.clear();
    for (const auto& [shape, frames] : face_.moods[std::size_t(mood)].shapes) going_.push_back({shape, float(frames) / 30});
}
// The mouth of a sound, in the column of the mood. Orig: 0x0042A280
void FacePlayer::sound(int index) {
    if (index < 0 || index >= int(face_.sounds.size()) || mood_ < 0) return;
    row_ = face_.sounds[std::size_t(index)].second;
    for (const auto& p : face_.moods[std::size_t(mood_)].pictures)
        if (face_.regions[std::size_t(p.region)].talks) show(std::size_t(p.region), p.column, row_);
}
// Orig: 0x0042A9E0, which counts frames; `seconds` is how long it may still take.
void FacePlayer::toward(int shape, float seconds, float dt) {
    if (shape < 0) return;
    const float share = seconds > dt ? dt / seconds : 1;
    for (const auto& p : face_.shapes[std::size_t(shape)].points)
        for (Moved& m : moved_)
            if (m.index == p.index) m.position = lerp(m.position, p.position, share);
}
void FacePlayer::shapeOf(int sound, float seconds, float dt) {
    if (sound < 0 || mood_ < 0) return;
    for (const auto& p : face_.moods[std::size_t(mood_)].pictures) {
        const auto& shapes = face_.regions[std::size_t(p.region)].shapes;
        if (sound < int(shapes.size())) toward(shapes[std::size_t(sound)], seconds, dt);
    }
}

void FacePlayer::speak(original::LipRecord lips) {
    rows_.clear();
    shapes_.clear();
    for (std::size_t i = 0; i < lips.pictures.size(); ++i)
        if (lips.pictures[i] != ' ') rows_.push_back({int(i), face_.soundOf(lips.pictures[i])});
    for (std::size_t i = 0; i < lips.shapes.size(); ++i)
        if (lips.shapes[i] != '_') shapes_.push_back({int(i), face_.soundOf(lips.shapes[i])});
    rate_ = std::max(lips.framesPerSecond, 1);
    time_ = 0;
    rowKey_ = -1;
    speaking_ = !rows_.empty() || !shapes_.empty();
}
void FacePlayer::hush() {
    if (!speaking_) return;
    speaking_ = false;
    const int closed = face_.soundOf('m');
    sound(closed >= 0 ? closed : rows_.empty() ? -1 : rows_[0].sound);
    shapeOf(closed >= 0 ? closed : shapes_.empty() ? -1 : shapes_[0].sound, 0, 1);
}
void FacePlayer::updateLips(float dt) {  // Orig: 0x00429090
    if (!speaking_) return;
    time_ += dt;
    const float at = time_ * float(rate_);
    const int frame = int(at);
    if ((rows_.empty() || rows_.back().frame < frame) && (shapes_.empty() || shapes_.back().frame < frame)) {
        speaking_ = false;
        if (!rows_.empty()) sound(rows_[0].sound);
        if (!shapes_.empty()) shapeOf(shapes_[0].sound, 0, 1);
        return;
    }
    int key = rowKey_;
    while (key + 1 < int(rows_.size()) && rows_[std::size_t(key + 1)].frame <= frame) ++key;
    if (key != rowKey_) sound(rows_[std::size_t(rowKey_ = key)].sound);
    // The points are on their way to the shape that comes next.
    for (const Key& k : shapes_)
        if (k.frame >= frame) {
            shapeOf(k.sound, (float(k.frame) + 1 - at) / float(rate_), dt);
            break;
        }
}
void FacePlayer::updateBlink(float dt) {  // Orig: 0x0042C2B0
    if (!face_.canBlink || !blinks_ || mood_ < 0 || (blinkIn_ -= dt) > 0) return;
    closed_ = !closed_;
    if (closed_) {
        blinkIn_ = face_.blinkFor;
    } else {
        blinkIn_ = face_.blinkEvery + face_.blinkSpread * (std::uniform_real_distribution<float>()(random_) - 0.5f);
    }
    std::optional<Picture> open;  // as in the original, the first eye decides for both
    for (const auto& p : face_.moods[std::size_t(mood_)].pictures)
        if (face_.regions[std::size_t(p.region)].blinks) {
            if (!open) open = closed_ ? Picture{face_.blinkColumn, face_.blinkRow} : Picture{p.column, p.row};
            show(std::size_t(p.region), open->column, open->row);
        }
}
void FacePlayer::step(float dt) {
    updateBlink(dt);
    for (Going& g : going_) {
        toward(g.shape, g.left, dt);
        g.left -= dt;
    }
    std::erase_if(going_, [](const Going& g) { return g.left <= 0; });
    updateLips(dt);
}
void FacePlayer::apply(original::Scene& scene) const {
    for (const Part& part : meshes_) {
        auto& vertices = scene.meshes[std::size_t(part.mesh)].vertices;
        for (const Spot& s : part.points) vertices[std::size_t(s.vertex)].position = moved_[std::size_t(s.which)].position;
        for (const Spot& s : part.texts) {
            const auto& r = face_.regions[std::size_t(s.which)];
            const Picture& p = shown_[std::size_t(s.which)];
            vertices[std::size_t(s.vertex)].u = s.u + float(p.column - r.column) * r.stepU;
            vertices[std::size_t(s.vertex)].v = s.v - float(p.row - r.row) * r.stepV;
        }
    }
}
}  // namespace et
