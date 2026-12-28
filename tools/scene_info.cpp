// Usage: scene_info <file.Scn> ...   Summarises original scene files.
#include <cstdio>
#include <exception>

#include "assets/vfs.h"
#include "original/scene.h"

#include <fstream>
#include <iterator>

int main(int argc, char** argv) {
    int failed = 0;
    for (int i = 1; i < argc; ++i) try {
            std::ifstream in(et::pathFromUtf8(argv[i]), std::ios::binary);
            const et::original::Bytes b{std::istreambuf_iterator<char>(in), {}};
            for (const auto& s : et::original::parseScenes(et::original::parseChunks(b))) {
                std::size_t level = 0, objects = 0;
                for (const auto& c : s.colliders) (c.moving ? objects : level) += c.triangles.size();
                std::size_t tris = 0, verts = 0, batches = 0, skinned = 0;
                for (const auto& m : s.meshes) {
                    tris += m.indices.size() / 3;
                    verts += m.vertices.size();
                    batches += m.batches.size();
                    skinned += !m.bones.empty();
                }
                std::printf("%s [%s]: %zu textures, %zu materials, %zu nodes, %zu meshes (%zu skinned), %zu batches, "
                            "%zu vertices, %zu triangles, collision %zu level + %zu object triangles\n",
                            argv[i], s.name.c_str(), s.textures.size(), s.materials.size(), s.nodes.size(), s.meshes.size(),
                            skinned, batches, verts, tris, level, objects);
                for (const auto& m : s.meshes) {
                    if (m.bones.empty()) continue;
                    std::vector<et::Vec3> p, n;
                    s.pose(m, p, n);
                    et::Vec3 lo = p[0], hi = p[0];
                    for (const auto& v : p)
                        for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[k]); hi[k] = std::max(hi[k], v[k]); }
                    std::printf("  skin %-16s %5zu vertices, (%.1f %.1f %.1f) .. (%.1f %.1f %.1f)\n",
                                s.nodes[std::size_t(m.node)].name.c_str(), p.size(), lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
                }
                for (const auto& w : s.warnings) std::printf("  warning: %s\n", w.c_str());
            }
        } catch (const std::exception& e) {
            std::printf("%s: %s\n", argv[i], e.what());
            ++failed;
        }
    return failed != 0;
}
