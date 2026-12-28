#include "original/font.h"

#include <algorithm>
#include <string_view>

namespace et::original {
int glyphOf(char c) {
    using namespace std::string_view_literals;
    // A space marks a cell without a character of its own.
    constexpr std::string_view cells =
        "abcdefghijklmnop"
        "qrstuvwxyzABCDEF"
        "GHIJKLMNOPQRSTUV"
        "WXYZ0123456789% "
        "\xA1!?\xBF:;.,'\xAB\xBB()&/-"
        "\xE0\xE2\xE1\xE4\xE7\xE9\xEA\xE8\xEB\xEF\xEE\xEC \xF1\xF3\xF4"
        "\xF2\xF6\x9C\xFA\xFB\xF9\xFC\xDF\xC1\xC4\xC7 \xC9\xCD \xD1"
        "\xD3\xD6\xDA\xDC \xC8\xF5\xE3\xED \xD7=+ * "sv;
    static_assert(cells.size() == 128);
    if (c == '\x92' || c == '`' || c == '"') c = '\'';
    const std::size_t i = c == ' ' ? cells.npos : cells.find(c);
    return i == cells.npos ? -1 : int(i);
}

std::array<std::array<float, 2>, 128> glyphExtents(const SceneTexture& t) {
    std::array<std::array<float, 2>, 128> out;
    out.fill({0.1f, 0.9f});
    if (t.format != SceneTexture::Format::Bc3 || t.levels.empty() || t.width % 64 || t.height % 32) return out;
    const std::uint32_t cw = t.width / 16, ch = t.height / 8;
    std::array<std::array<std::uint32_t, 2>, 128> range;
    range.fill({cw, 0});
    const std::uint8_t* block = t.pixels.data() + t.levels[0].offset;
    if (t.levels[0].offset + std::size_t(t.width) * t.height > t.pixels.size()) return out;
    for (std::uint32_t by = 0; by < t.height; by += 4)
        for (std::uint32_t bx = 0; bx < t.width; bx += 4, block += 16) {
            const int a0 = block[0], a1 = block[1];
            std::uint64_t bits = 0;
            for (int i = 0; i < 6; ++i) bits |= std::uint64_t(block[2 + i]) << (8 * i);
            for (std::uint32_t i = 0; i < 16; ++i, bits >>= 3) {
                const int k = int(bits & 7);
                const int a = k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7
                              : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5;
                if (a < 96) continue;
                const std::uint32_t x = bx + i % 4, y = by + i / 4;
                auto& r = range[(7 - y / ch) * 16 + x / cw];
                r = {std::min(r[0], x % cw), std::max(r[1], x % cw + 1)};
            }
        }
    for (std::size_t i = 0; i < out.size(); ++i)
        if (range[i][1] > range[i][0]) out[i] = {float(range[i][0]) / float(cw), float(range[i][1]) / float(cw)};
    return out;
}
}  // namespace et::original
