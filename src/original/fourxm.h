#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <vector>

namespace et::original {
// The "4X Movie" films of the two logos (inutero.4xm, ubisoft.4xm).
// The format as FFmpeg reads it (libavformat/4xm.c, libavcodec/4xm.c, ADPCM of adpcm.c,
// by Michael Niedermayer and others); this reader follows those files and is under their
// licence, the GNU LGPL 2.1 or later.
class FourXm {
public:
    int width = 0, height = 0, channels = 0, rate = 0;
    double fps = 15;
    std::vector<std::int16_t> audio;  // all of it, interleaved

    bool open(const std::filesystem::path& file);  // false: not there or not such a film
    // The next picture as RGBA bytes, width x height. False at the end or at a broken one.
    bool next(std::vector<std::uint32_t>& pixels);

private:
    struct Bits;
    void sound(const std::uint8_t* d, std::size_t n);
    bool intra(const std::uint8_t* d, std::size_t n);
    bool inter(const std::uint8_t* d, std::size_t n, int before0, int before1);
    bool block(std::size_t at, std::size_t from, int log2w, int log2h, Bits& bits);
    std::vector<std::uint8_t> file_;
    std::size_t at_ = 0;
    int version_ = 0;
    bool adpcm_ = false;
    std::vector<std::uint16_t> now_, last_;
    std::map<std::uint32_t, std::vector<std::uint8_t>> split_;  // "cfrm": pictures in pieces
    std::array<int, 256> move_{};
    const std::uint8_t *words_ = nullptr, *wordsEnd_ = nullptr, *bytes_ = nullptr, *bytesEnd_ = nullptr;
};
}  // namespace et::original
