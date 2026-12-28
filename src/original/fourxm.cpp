// GNU LGPL 2.1 or later; see fourxm.h.
#include "original/fourxm.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace et::original {
namespace {
std::uint32_t u32(const std::uint8_t* p) { std::uint32_t v; std::memcpy(&v, p, 4); return v; }
std::uint16_t u16(const std::uint8_t* p) { std::uint16_t v; std::memcpy(&v, p, 2); return v; }
bool is(const std::uint8_t* p, const char* tag) { return std::memcmp(p, tag, 4) == 0; }

const std::int8_t kMove[256][2] = {
    {0,0}, {0,-1}, {-1,0}, {1,0}, {0,1}, {-1,-1}, {1,-1}, {-1,1},
    {1,1}, {0,-2}, {-2,0}, {2,0}, {0,2}, {-1,-2}, {1,-2}, {-2,-1},
    {2,-1}, {-2,1}, {2,1}, {-1,2}, {1,2}, {-2,-2}, {2,-2}, {-2,2},
    {2,2}, {0,-3}, {-3,0}, {3,0}, {0,3}, {-1,-3}, {1,-3}, {-3,-1},
    {3,-1}, {-3,1}, {3,1}, {-1,3}, {1,3}, {-2,-3}, {2,-3}, {-3,-2},
    {3,-2}, {-3,2}, {3,2}, {-2,3}, {2,3}, {0,-4}, {-4,0}, {4,0},
    {0,4}, {-1,-4}, {1,-4}, {-4,-1}, {4,-1}, {4,1}, {-1,4}, {1,4},
    {-3,-3}, {-3,3}, {3,3}, {-2,-4}, {-4,-2}, {4,-2}, {-4,2}, {-2,4},
    {2,4}, {-3,-4}, {3,-4}, {4,-3}, {-5,0}, {-4,3}, {-3,4}, {3,4},
    {-1,-5}, {-5,-1}, {-5,1}, {-1,5}, {-2,-5}, {2,-5}, {5,-2}, {5,2},
    {-4,-4}, {-4,4}, {-3,-5}, {-5,-3}, {-5,3}, {3,5}, {-6,0}, {0,6},
    {-6,-1}, {-6,1}, {1,6}, {2,-6}, {-6,2}, {2,6}, {-5,-4}, {5,4},
    {4,5}, {-6,-3}, {6,3}, {-7,0}, {-1,-7}, {5,-5}, {-7,1}, {-1,7},
    {4,-6}, {6,4}, {-2,-7}, {-7,2}, {-3,-7}, {7,-3}, {3,7}, {6,-5},
    {0,-8}, {-1,-8}, {-7,-4}, {-8,1}, {4,7}, {2,-8}, {-2,8}, {6,6},
    {-8,3}, {5,-7}, {-5,7}, {8,-4}, {0,-9}, {-9,-1}, {1,9}, {7,-6},
    {-7,6}, {-5,-8}, {-5,8}, {-9,3}, {9,-4}, {7,-7}, {8,-6}, {6,8},
    {10,1}, {-10,2}, {9,-5}, {10,-3}, {-8,-7}, {-10,-4}, {6,-9}, {-11,0},
    {11,1}, {-11,-2}, {-2,11}, {7,-9}, {-7,9}, {10,6}, {-4,11}, {8,-9},
    {8,9}, {5,11}, {7,-10}, {12,-3}, {11,6}, {-9,-9}, {8,10}, {5,12},
    {-11,7}, {13,2}, {6,-12}, {10,9}, {-11,8}, {-7,12}, {0,14}, {14,-2},
    {-9,11}, {-6,13}, {-14,-4}, {-5,-14}, {5,14}, {-15,-1}, {-14,-6}, {3,-15},
    {11,-11}, {-7,14}, {-5,15}, {8,-14}, {15,6}, {3,16}, {7,-15}, {-16,5},
    {0,17}, {-16,-6}, {-10,14}, {-16,7}, {12,13}, {-16,8}, {-17,6}, {-18,3},
    {-7,17}, {15,11}, {16,10}, {2,-19}, {3,-19}, {-11,-16}, {-18,8}, {-19,-6},
    {2,-20}, {-17,-11}, {-10,-18}, {8,19}, {-21,-1}, {-20,7}, {-4,21}, {21,5},
    {15,16}, {2,-22}, {-10,-20}, {-22,5}, {20,-11}, {-7,-22}, {-12,20}, {23,-5},
    {13,-20}, {24,-2}, {-15,19}, {-11,22}, {16,19}, {23,-10}, {-18,-18}, {-9,-24},
    {24,-10}, {-3,26}, {-23,13}, {-18,-20}, {17,21}, {-4,27}, {27,6}, {1,-28},
    {-11,26}, {-17,-23}, {7,28}, {11,-27}, {29,5}, {-23,-19}, {-28,-11}, {-21,22},
    {-30,7}, {-17,26}, {-27,16}, {13,29}, {19,-26}, {10,-31}, {-14,-30}, {20,-27},
    {-29,18}, {-16,-31}, {-28,-22}, {21,-30}, {-25,28}, {26,-29}, {25,-32}, {-32,-32},
};
const std::uint8_t kDequant[64] = {
    16, 15, 13, 19, 24, 31, 28, 17, 17, 23, 25, 31, 36, 63, 45, 21, 18, 24, 27, 37, 52, 59, 49, 20, 16, 28, 34, 40, 60, 80, 51, 20,
    18, 31, 48, 66, 68, 86, 56, 21, 19, 38, 56, 59, 64, 64, 48, 20, 27, 48, 55, 55, 56, 51, 35, 15, 20, 35, 34, 32, 31, 22, 15, 8};
const std::uint8_t kZigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// How a block of a changed picture is done, as {code, its length}; [new or old version][shape].
const std::uint8_t kBlockCodes[2][4][7][2] = {
    {{{0, 1}, {2, 2}, {6, 3}, {14, 4}, {30, 5}, {31, 5}, {0, 0}},
     {{0, 1}, {0, 0}, {2, 2}, {6, 3}, {14, 4}, {15, 4}, {0, 0}},
     {{0, 1}, {2, 2}, {0, 0}, {6, 3}, {14, 4}, {15, 4}, {0, 0}},
     {{0, 1}, {0, 0}, {0, 0}, {2, 2}, {6, 3}, {14, 4}, {15, 4}}},
    {{{1, 2}, {4, 3}, {5, 3}, {0, 2}, {6, 3}, {7, 3}, {0, 0}},
     {{1, 2}, {0, 0}, {2, 2}, {0, 2}, {6, 3}, {7, 3}, {0, 0}},
     {{1, 2}, {2, 2}, {0, 0}, {0, 2}, {6, 3}, {7, 3}, {0, 0}},
     {{1, 2}, {0, 0}, {0, 0}, {0, 2}, {2, 2}, {6, 3}, {7, 3}}}};
const int kShape[4][4] = {{-1, 3, 1, 1}, {3, 0, 0, 0}, {2, 0, 0, 0}, {2, 0, 0, 0}};  // [log2h][log2w]

void idct(std::int16_t* b) {
    const auto mul = [](int v, int c) { return int(std::uint32_t(v) * std::uint32_t(c)) >> 16; };
    int temp[64];
    const auto pass = [&](const auto* in, int step, auto&& out) {
        const int t10 = in[0] + in[4 * step], t11 = in[0] - in[4 * step];
        const int t13 = in[2 * step] + in[6 * step], t12 = mul(in[2 * step] - in[6 * step], 92682) - t13;
        const int a0 = t10 + t13, a3 = t10 - t13, a1 = t11 + t12, a2 = t11 - t12;
        const int z13 = in[5 * step] + in[3 * step], z10 = in[5 * step] - in[3 * step];
        const int z11 = in[step] + in[7 * step], z12 = in[step] - in[7 * step];
        const int a7 = z11 + z13, b11 = mul(z11 - z13, 92682), z5 = mul(z10 + z12, 121095);
        const int b10 = mul(z12, 70936) - z5, b12 = mul(z10, -171254) + z5;
        const int a6 = b12 - a7, a5 = b11 - a6, a4 = b10 + a5;
        out(0, a0 + a7); out(7, a0 - a7); out(1, a1 + a6); out(6, a1 - a6);
        out(2, a2 + a5); out(5, a2 - a5); out(4, a3 + a4); out(3, a3 - a4);
    };
    for (int i = 0; i < 8; ++i) pass(b + i, 8, [&](int k, int v) { temp[8 * k + i] = v; });
    for (int i = 0; i < 64; i += 8) pass(temp + i, 1, [&](int k, int v) { b[i + k] = std::int16_t(v >> 6); });
}
}  // namespace

// Bits from the top of each byte, or (`words`) from the top of each little-endian 32-bit word.
struct FourXm::Bits {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0, at = 0;
    bool words = false;
    bool over() const { return at >= size * 8; }
    int bit() {
        if (over()) { ++at; return 0; }
        const std::size_t byte = words ? ((at >> 3) ^ 3) : at >> 3;
        const int v = byte < size ? (data[byte] >> (7 - (at & 7))) & 1 : 0;
        ++at;
        return v;
    }
    int get(int n) {
        int v = 0;
        while (n-- > 0) v = v << 1 | bit();
        return v;
    }
    int signedValue(int n) {  // as in JPEG: a leading 0 means below zero
        const int v = get(n);
        return n > 0 && v < (1 << (n - 1)) ? v - ((1 << n) - 1) : v;
    }
};

bool FourXm::open(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    file_.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (file_.size() < 32 || !is(file_.data(), "RIFF") || !is(file_.data() + 8, "4XMV") || !is(file_.data() + 12, "LIST") ||
        !is(file_.data() + 20, "HEAD"))
        return false;
    const std::size_t head = u32(file_.data() + 16);
    if (head < 4 || 24 + head - 4 > file_.size()) return false;
    for (std::size_t i = 24, end = 24 + head - 4; i + 8 <= end; ++i) {
        const std::uint8_t* p = file_.data() + i;
        const std::size_t size = u32(p + 4), room = end - i - 8;
        if (is(p, "std_") && room >= 8) {
            float f;
            std::memcpy(&f, p + 12, 4);
            if (f > 0 && f < 200) fps = f;
        } else if (is(p, "vtrk") && size == 0x44 && room >= size) {
            version_ = int(u32(p + 16) >> 16);
            width = int(u32(p + 36));
            height = int(u32(p + 40));
            i += 8 + size - 1;
        } else if (is(p, "strk") && size == 0x28 && room >= size) {
            if (u32(p + 8) == 0) {
                adpcm_ = u32(p + 12) != 0;
                channels = int(u32(p + 36));
                rate = int(u32(p + 40));
                if (!adpcm_ && u32(p + 44) != 16) channels = 0;  // only 16-bit sound as it is
            }
            i += 8 + size - 1;
        }
    }
    if (width < 16 || height < 16 || width > 2048 || height > 2048 || width % 16 || height % 16) return false;
    if (channels < 0 || channels > 2) channels = 0;
    now_.assign(std::size_t(width) * std::size_t(height), 0);
    last_ = now_;
    for (int i = 0; i < 256; ++i)
        move_[std::size_t(i)] = version_ > 1 ? kMove[i][0] + kMove[i][1] * width : (i & 15) - 8 + ((i >> 4) - 8) * width;
    // The sound first, all of it; then back to the pictures.
    audio.clear();
    for (std::size_t i = 12 + 8 + head; i + 8 <= file_.size();) {
        const std::uint8_t* p = file_.data() + i;
        const std::size_t size = u32(p + 4);
        if (is(p, "LIST")) { i += 12; continue; }
        if (size > file_.size() - i - 8) break;
        if (is(p, "snd_") && size > 8 && u32(p + 8) == 0 && channels) sound(p + 16, size - 8);
        i += 8 + size;
    }
    at_ = 12 + 8 + head;
    return true;
}

void FourXm::sound(const std::uint8_t* d, std::size_t n) {
    if (!adpcm_) {
        const std::size_t old = audio.size();
        audio.resize(old + n / 2);
        std::memcpy(audio.data() + old, d, n / 2 * 2);
        return;
    }
    static const int steps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
        130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
        1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
        7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    static const int moves[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    const std::size_t c = std::size_t(channels);
    if (n <= 4 * c) return;
    const std::size_t each = (n - 4 * c) / c, old = audio.size();
    audio.resize(old + each * 2 * c);
    for (std::size_t ch = 0; ch < c; ++ch) {
        int value = std::int16_t(u16(d + 2 * ch)), index = std::clamp(int(std::int16_t(u16(d + 2 * c + 2 * ch))), 0, 88);
        const std::uint8_t* p = d + 4 * c + ch * each;
        for (std::size_t i = 0; i < each * 2; ++i) {
            const int nibble = i & 1 ? p[i / 2] >> 4 : p[i / 2] & 15;
            const int diff = ((2 * (nibble & 7) + 1) * steps[index]) >> 4;
            value = std::clamp(value + (nibble & 8 ? -diff : diff), -32768, 32767);
            index = std::clamp(index + moves[nibble & 7], 0, 88);
            audio[old + i * c + ch] = std::int16_t(value);
        }
    }
}

bool FourXm::next(std::vector<std::uint32_t>& pixels) {
    while (at_ + 8 <= file_.size()) {
        const std::uint8_t* p = file_.data() + at_;
        const std::size_t size = u32(p + 4);
        if (is(p, "LIST")) { at_ += 12; continue; }
        if (size > file_.size() - at_ - 8) return false;
        at_ += 8 + size;
        const std::uint8_t* d = p + 8;
        bool done = false;
        if (is(p, "ifrm") && size > 4) {
            if (!intra(d + 4, size - 4)) return false;
            done = true;
        } else if ((is(p, "pfrm") || is(p, "pfr2")) && size > 4) {
            if (!inter(d + 4, size - 4, u16(d), u16(d + 2))) return false;
            done = true;
        } else if (is(p, "cfrm") && size > 12) {
            const std::uint32_t id = u32(d + 4), whole = u32(d + 8);
            auto& part = split_[id];
            part.insert(part.end(), d + 12, d + size);
            if (part.size() >= whole) {
                if (!inter(part.data(), part.size(), 0, 0)) return false;
                split_.erase(id);
                done = true;
            }
        }
        if (!done) continue;
        pixels.resize(now_.size());
        for (std::size_t i = 0; i < now_.size(); ++i) {
            const std::uint32_t v = now_[i];
            const std::uint32_t r = version_ > 2 ? v >> 11 & 31 : v >> 10 & 31;
            const std::uint32_t g = version_ > 2 ? (v >> 5 & 63) * 255 / 63 : (v >> 5 & 31) * 255 / 31;
            pixels[i] = 0xFF000000u | ((v & 31) * 255 / 31) << 16 | g << 8 | r * 255 / 31;
        }
        now_.swap(last_);
        return true;
    }
    return false;
}

// A whole picture: 16x16 blocks, much like JPEG.
bool FourXm::intra(const std::uint8_t* d, std::size_t n) {
    if (n < 16) return false;
    const std::size_t bitsSize = u32(d);
    if (bitsSize > n - 12) return false;
    const std::size_t preSize = std::size_t(u32(d + bitsSize + 4)) * 4;
    if (preSize > n - bitsSize - 12) return false;
    const std::uint8_t *pre = d + bitsSize + 12, *end = pre + preSize, *p = pre;
    // The Huffman code of the run lengths, from how often each symbol occurs.
    int often[514] = {}, child[514][2] = {};
    if (end - p < 3) return false;
    int first = *p++, last = *p++;
    for (;;) {
        if (end - p < std::max(last - first + 1, 0) + 1) return false;
        for (int i = first; i <= last; ++i) often[i] = *p++;
        first = *p++;
        if (first == 0) break;
        if (p >= end) return false;
        last = *p++;
    }
    often[256] = 1;
    while ((p - pre) & 3) ++p;
    if (p > end) return false;
    int root = 256;
    for (int j = 257; j < 513; ++j) {
        int low[2] = {65536, 65536}, which[2] = {0, 0};
        for (int i = 0; i < j; ++i) {
            if (often[i] == 0 || often[i] >= low[1]) continue;
            if (often[i] < low[0]) {
                low[1] = low[0], which[1] = which[0];
                low[0] = often[i], which[0] = i;
            } else {
                low[1] = often[i], which[1] = i;
            }
        }
        if (low[1] == 65536) break;
        often[j] = low[0] + low[1];
        child[j][0] = which[0];
        child[j][1] = which[1];
        often[which[0]] = often[which[1]] = 0;
        root = j;
    }
    Bits values{d + 4, bitsSize, 0, false}, codes{p, std::size_t(end - p), 0, true};
    const auto symbol = [&] {
        int node = root;
        while (node > 256) node = child[node][codes.bit()];
        return node;
    };
    int dc = 0;
    std::int16_t blocks[6][64];
    for (int y = 0; y < height; y += 16)
        for (int x = 0; x < width; x += 16) {
            std::memset(blocks, 0, sizeof blocks);
            for (auto& b : blocks) {
                if (codes.over()) return false;
                int s = symbol();
                if (s >> 4) return false;
                const int value = s ? values.signedValue(s) : 0;
                dc = value * kDequant[0] + dc;
                b[0] = std::int16_t(dc);
                for (int i = 1; i < 64;) {
                    s = symbol();
                    if (s == 0) break;
                    if (s == 0xF0) {
                        i += 16;
                        continue;
                    }
                    if (s > 255 || !(s & 15)) return false;
                    const int level = values.signedValue(s & 15);
                    i += s >> 4;
                    if (i >= 64) break;
                    b[kZigzag[i]] = std::int16_t(level * kDequant[kZigzag[i]]);
                    ++i;
                }
            }
            for (int i = 0; i < 4; ++i) blocks[i][0] = std::int16_t(blocks[i][0] + 0x80 * 8 * 8);
            for (auto& b : blocks) idct(b);
            for (int cy = 0; cy < 8; ++cy)
                for (int cx = 0; cx < 8; ++cx) {
                    const std::int16_t* luma = blocks[(cx >> 2) + 2 * (cy >> 2)] + 2 * (cx & 3) + 16 * (cy & 3);
                    int cb = blocks[4][cx + 8 * cy];
                    const int cr = blocks[5][cx + 8 * cy], cg = (cb + cr) >> 1;
                    cb += cb;
                    for (int k = 0; k < 4; ++k) {
                        const int l = luma[(k & 1) + 8 * (k >> 1)];
                        now_[std::size_t((y + 2 * cy + (k >> 1)) * width + x + 2 * cx + (k & 1))] =
                            std::uint16_t(((l + cb) >> 3) + (((l - cg) & 0xFC) << 3) + (((l + cr) & 0xF8) << 8));
                    }
                }
        }
    return true;
}

// What changed: blocks moved or brightened from the picture before.
bool FourXm::inter(const std::uint8_t* d, std::size_t n, int before0, int before1) {
    std::size_t extra = 0, bitsSize = std::size_t(before0), wordsSize = std::size_t(before1), bytesSize = 0;
    if (version_ > 1) {
        extra = 20;
        if (n < extra) return false;
        bitsSize = u32(d + 8);
        wordsSize = u32(d + 12);
        bytesSize = u32(d + 16);
    } else if (bitsSize + wordsSize <= n) {
        bytesSize = n - bitsSize - wordsSize;
    }
    if (bitsSize > n - extra || wordsSize > n - extra - bitsSize || bytesSize > n - extra - bitsSize - wordsSize) return false;
    Bits bits{d + extra, bitsSize, 0, true};
    words_ = d + extra + bitsSize;
    bytes_ = words_ + wordsSize;
    wordsEnd_ = bytesEnd_ = d + n;
    for (int y = 0; y < height; y += 8)
        for (int x = 0; x < width; x += 8) {
            const std::size_t at = std::size_t(y * width + x);
            if (!block(at, at, 3, 3, bits)) return false;
        }
    return true;
}

bool FourXm::block(std::size_t at, std::size_t from, int log2w, int log2h, Bits& bits) {
    const int shape = kShape[log2h][log2w];
    if (shape < 0 || bits.over()) return false;
    const auto& table = kBlockCodes[version_ > 1 ? 0 : 1][shape];
    int code = -1, read = 0;
    for (int length = 1; length <= 5 && code < 0; ++length) {
        read = read << 1 | bits.bit();
        for (int i = 0; i < 7; ++i)
            if (table[i][1] == length && table[i][0] == read) code = i;
    }
    const std::size_t stride = std::size_t(width);
    if (code < 0) return false;
    if (code == 1) {  // two halves, above each other
        --log2h;
        return block(at, from, log2w, log2h, bits) && block(at + (stride << log2h), from + (stride << log2h), log2w, log2h, bits);
    }
    if (code == 2) {  // two halves, side by side
        --log2w;
        return block(at, from, log2w, log2h, bits) && block(at + (std::size_t(1) << log2w), from + (std::size_t(1) << log2w), log2w, log2h, bits);
    }
    const auto word = [&]() -> std::uint16_t {
        if (wordsEnd_ - words_ < 2) return 0;
        const std::uint16_t v = u16(words_);
        words_ += 2;
        return v;
    };
    if (code == 6) {  // the two pixels themselves
        now_[at] = word();
        now_[at + (log2w ? 1 : stride)] = word();
        return true;
    }
    if (code == 3 && version_ >= 2) return true;
    std::int64_t source = std::int64_t(from);
    std::uint32_t scale = 1, add = 0;
    if (code == 0 || code == 4) {
        if (bytes_ >= bytesEnd_) return false;
        source += move_[*bytes_++];
        if (code == 4) add = word();
    } else if (code == 5) {
        scale = 0;
        add = word();
    }
    const int w = 1 << log2w, h = 1 << log2h;
    if (source < 0 || source + std::int64_t(h - 1) * width + w > std::int64_t(last_.size())) return false;
    for (int row = 0; row < h; ++row) {
        std::uint16_t* out = now_.data() + at + std::size_t(row) * stride;
        const std::uint16_t* in = last_.data() + std::size_t(source) + (scale ? std::size_t(row) * stride : 0);
        if (w == 1) {
            out[0] = std::uint16_t(scale * in[0] + add);
            continue;
        }
        for (int k = 0; k < w; k += 2) {  // two pixels at a time, as the original: one may carry into the other
            std::uint32_t v;
            std::memcpy(&v, in + k, 4);
            v = v * scale + add * 0x10001u;
            std::memcpy(out + k, &v, 4);
        }
    }
    return true;
}
}  // namespace et::original
