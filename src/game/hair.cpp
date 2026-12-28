#include "game/hair.h"

#include <cmath>
#include <map>

#include "original/chunk.h"

namespace et {
void Hair::load(const original::Scene& scene, int skin, const original::LogicData& logic, std::string_view name) {
    locks_.clear();
    started_ = false;
    mesh_ = -1;
    const int object = logic.find(name);
    if (skin < 0 || object < 0) return;
    const auto data = logic.objects[std::size_t(object)].data.find(original::fourcc("ahai"));
    if (data == logic.objects[std::size_t(object)].data.end()) return;
    for (std::size_t i = 0; i < scene.meshes.size(); ++i)
        if (scene.meshes[i].node == skin && !scene.meshes[i].bones.empty()) mesh_ = int(i);
    if (mesh_ < 0) return;
    const original::SceneMesh& mesh = scene.meshes[std::size_t(mesh_)];
    std::map<std::uint32_t, std::vector<std::uint32_t>> made;  // vertex of the file -> those made of it
    for (std::size_t v = 0; v < mesh.sources.size(); ++v) made[mesh.sources[v][0]].push_back(std::uint32_t(v));
    try {
        original::Reader r(data->second);
        gain_ = r.f32() * 100;
        most_ = r.f32();
        least_ = r.f32();
        const auto skipName = [&] { r.skip(r.u32() + 1); };
        for (std::uint32_t locks = r.u32(); locks--;) {
            Lock lock;
            skipName();
            for (std::uint32_t links = r.u32(); links--;) {
                Link link;
                r.skip(4);
                for (std::uint32_t points = r.u32(); points--;) {
                    skipName();
                    const std::uint32_t index = r.u32();
                    Point p;
                    p.rest = {r.f32(), r.f32(), r.f32()};
                    r.skip(4);
                    if (const auto i = made.find(index); i != made.end()) {
                        p.vertices = i->second;
                        bone_ = mesh.bones[p.vertices.front()];
                    }
                    link.points.push_back(std::move(p));
                }
                lock.links.push_back(std::move(link));
            }
            if (!lock.links.empty() && !lock.links.front().points.empty()) locks_.push_back(std::move(lock));
        }
    } catch (const std::exception&) {  // cut short: no hair that moves
        locks_.clear();
    }
    if (bone_ < 0) locks_.clear();
}

void Hair::step(original::Scene& scene, const Mat4& place, float dt) {
    if (locks_.empty()) return;
    const Mat4 head = scene.nodes[std::size_t(bone_)].object() * place;
    if (!started_) {
        for (Lock& l : locks_) l.root = transformPoint(l.links.front().points.front().rest, head);
        started_ = true;
    }
    // The axes of the head, to bring a movement of the world back into its space.
    const Vec3 axis[3] = {normalize(transformVector({1, 0, 0}, head)), normalize(transformVector({0, 1, 0}, head)),
                          normalize(transformVector({0, 0, 1}, head))};
    for (due_ = std::min(due_ + dt, 4 * kStep); due_ >= kStep; due_ -= kStep)
        for (Lock& l : locks_) {
            for (std::size_t i = l.links.size() - 1; i > 0; --i) l.links[i].sway = l.links[i - 1].sway;
            const Vec3 rest = l.links.front().points.front().rest;
            const Vec3 moved = transformPoint(rest, head) - l.root;
            Vec3 d = Vec3{dot(moved, axis[0]), dot(moved, axis[1]), dot(moved, axis[2])} * gain_;
            const float square = dot(d, d);
            if (square > 0) {
                if (square > most_) d = d * std::sqrt(most_ / square);
                else if (square <= least_) d = d * std::sqrt(least_ / square);
                l.links.front().sway = d;
            }
            for (std::size_t i = 0; i + 1 < l.links.size(); ++i) l.links[i + 1].sway = l.links[i + 1].sway + l.links[i].sway * 0.5f;
            l.root = transformPoint(rest - l.links.front().sway * 0.5f, head);
        }
    original::SceneMesh& mesh = scene.meshes[std::size_t(mesh_)];
    for (const Lock& l : locks_)
        for (const Link& link : l.links)
            for (const Point& p : link.points)
                for (const std::uint32_t v : p.vertices) mesh.vertices[v].position = p.rest - link.sway * 0.5f;
}
}  // namespace et
