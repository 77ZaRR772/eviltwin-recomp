#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/math.h"
#include "original/chunk.h"

namespace et::original {
// The face of a figure ("CMX\xD0"): pictures of the mouth and the eyes that lie side by side
// in a texture, and places for the points around the mouth. See "Faces" in docs/FORMATS.md.
struct Face {
    // A part of the face with a grid of pictures: a column per mood; the rows of a mouth are sounds.
    // Orig: EvilTwin.exe 0x0042A330 (another picture)
    struct Region {
        std::uint32_t id = 0;
        int width = 0, height = 0, textureWidth = 0, textureHeight = 0;
        int column = 0, row = 0;       // what the model shows in the file
        float stepU = 0, stepV = 0;
        bool talks = false, blinks = false;
        std::vector<std::uint32_t> points;  // in the texture coordinates of the model
        std::vector<int> shapes;            // per sound: in Face::shapes, or -1
        bool has(int c, int r) const { return c >= 0 && r >= 0 && width * (c + 1) <= textureWidth && height * (r + 1) <= textureHeight; }
    };
    struct Point { std::uint32_t index; Vec3 position; };  // of the vertices of the model
    // Orig: 0x0042A5C0
    struct Shape { std::uint32_t id = 0; std::vector<Point> points; };
    // Orig: 0x0042AC00, 0x0042B000
    struct Mood {
        std::uint32_t id = 0;
        std::string name;
        struct Picture { int region, column, row; };
        std::vector<Picture> pictures;
        std::vector<std::pair<int, int>> shapes;  // and in how many frames
    };
    std::uint32_t uid = 0, state = 0;  // `state`: the "CMS\xC8" of its model, see Scene::attachments
    std::vector<Region> regions;
    std::vector<Shape> shapes;
    std::vector<Mood> moods;
    int usual = -1;                              // the mood at the start
    std::vector<std::pair<char, int>> sounds;    // letter in the lip-sync file, row
    int soundOf(char c) const;                   // -1: none
    // Blinking: this picture, every so many seconds; `blinkSpread` is how far the longest and the shortest wait are apart.
    bool canBlink = false, blinks = false;
    int blinkColumn = 0, blinkRow = 0;
    float blinkEvery = 4.05f, blinkSpread = 8, blinkFor = 0.05f;
};
std::vector<Face> parseFaces(const Chunk& root);
}  // namespace et::original
