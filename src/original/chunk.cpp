#include "original/chunk.h"

#include <algorithm>
#include <array>

namespace et::original {
namespace {
constexpr std::size_t kWindow = 32768;
constexpr int kMaxDepth = 512;

struct Bits {
    std::span<const std::uint8_t> d;
    std::size_t at = 0;
    std::uint32_t hold = 0;
    int n = 0;
    std::uint32_t get(int count) {
        while (n < count) {
            if (at >= d.size()) throw std::runtime_error("deflate: out of input");
            hold |= std::uint32_t(d[at++]) << n;
            n += 8;
        }
        const std::uint32_t r = hold & ((1u << count) - 1);
        hold >>= count;
        n -= count;
        return r;
    }
};

struct Huffman {
    std::array<std::uint16_t, 16> count{};
    std::array<std::uint16_t, 320> symbol{};
    Huffman(const std::uint8_t* lengths, int n) {
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        std::array<std::uint16_t, 17> offset{};
        for (int i = 1; i < 16; ++i) offset[std::size_t(i) + 1] = std::uint16_t(offset[std::size_t(i)] + count[std::size_t(i)]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offset[lengths[i]]++] = std::uint16_t(i);
    }
    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (std::size_t len = 1; len < 16; ++len) {
            code |= int(b.get(1));
            const int c = count[len];
            if (code - c < first) return symbol[std::size_t(index + (code - first))];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        throw std::runtime_error("deflate: bad code");
    }
};

void codes(Bits& b, Bytes& out, std::size_t limit, const Huffman& lit, const Huffman& dist) {
    static constexpr std::uint16_t lb[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                           35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr std::uint8_t le[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                          3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr std::uint16_t db[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
                                           769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static constexpr std::uint8_t de[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
                                          9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        int s = lit.decode(b);
        if (s == 256) return;
        if (s < 256) {
            if (out.size() >= limit) throw std::runtime_error("deflate: output too large");
            out.push_back(std::uint8_t(s));
            continue;
        }
        s -= 257;
        if (s >= 29) throw std::runtime_error("deflate: bad length");
        const std::size_t len = lb[s] + b.get(le[s]);
        const int ds = dist.decode(b);
        if (ds >= 30) throw std::runtime_error("deflate: bad distance");
        const std::size_t distance = db[ds] + b.get(de[ds]);
        if (distance > out.size() || len > limit - out.size()) throw std::runtime_error("deflate: bad match");
        for (std::size_t i = 0; i < len; ++i) out.push_back(out[out.size() - distance]);
    }
}

std::vector<Chunk> parseList(std::span<const std::uint8_t> d, Inflater& z, int depth) {
    if (depth > kMaxDepth) throw std::runtime_error("chunks nested too deep");
    std::vector<Chunk> out;
    std::size_t at = 0;
    while (d.size() - at >= 8) {
        Reader r(d.subspan(at));
        Chunk c;
        c.tag = r.u32();
        const std::uint32_t size = r.u32();
        if (size > r.left()) throw std::runtime_error("chunk '" + tagName(c.tag) + "' exceeds its parent");
        const auto body = r.take(size);
        if (c.tag == fourcc("LIST") || c.tag == fourcc("RIFF")) {
            c.tag = Reader(body).u32();
            c.list = true;
            c.children = parseList(body.subspan(4), z, depth + 1);
        } else if (c.tag == fourcc("zip!")) {
            Reader h(body);
            c.tag = h.u32();
            const std::uint32_t unpacked = h.u32();  // includes the 4 bytes of the tag
            if (unpacked < 4 || unpacked > (256u << 20)) throw std::runtime_error("bad unpacked size");
            c.list = true;
            const Bytes b = z.decode(body.subspan(8), unpacked - 4);
            c.children = parseList(b, z, depth + 1);
        } else {
            c.data.assign(body.begin(), body.end());
        }
        out.push_back(std::move(c));
        at = std::min(d.size(), at + 8 + size + (size & 1));
    }
    return out;
}
}  // namespace

Bytes Inflater::decode(std::span<const std::uint8_t> in, std::size_t size) {
    Bytes out = std::move(window_);
    const std::size_t start = out.size(), limit = start + size;
    out.reserve(limit);
    Bits b{in};
    while (out.size() < limit) {
        const bool last = b.get(1) != 0;
        const std::uint32_t type = b.get(2);
        if (type == 0) {
            b.hold = 0;  // stored blocks start at a byte boundary
            b.n = 0;
            const std::uint32_t len = b.get(16), inverse = b.get(16);
            if ((len ^ 0xFFFFu) != inverse || len > in.size() - b.at || len > limit - out.size())
                throw std::runtime_error("deflate: bad stored block");
            out.insert(out.end(), in.begin() + std::ptrdiff_t(b.at), in.begin() + std::ptrdiff_t(b.at + len));
            b.at += len;
        } else if (type == 1) {
            std::array<std::uint8_t, 288> l{};
            std::array<std::uint8_t, 30> d{};
            for (std::size_t i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            d.fill(5);
            codes(b, out, limit, Huffman(l.data(), 288), Huffman(d.data(), 30));
        } else if (type == 2) {
            static constexpr std::uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            const int nl = int(b.get(5)) + 257, nd = int(b.get(5)) + 1, nc = int(b.get(4)) + 4;
            if (nl > 286 || nd > 30) throw std::runtime_error("deflate: bad table");
            std::array<std::uint8_t, 320> l{};
            for (int i = 0; i < nc; ++i) l[order[i]] = std::uint8_t(b.get(3));
            const Huffman lengths(l.data(), 19);
            l.fill(0);
            for (int i = 0; i < nl + nd;) {
                const int s = lengths.decode(b);
                if (s < 16) { l[std::size_t(i++)] = std::uint8_t(s); continue; }
                std::uint8_t value = 0;
                int repeat = 0;
                if (s == 16) {
                    if (i == 0) throw std::runtime_error("deflate: bad table");
                    value = l[std::size_t(i - 1)];
                    repeat = 3 + int(b.get(2));
                } else {
                    repeat = s == 17 ? 3 + int(b.get(3)) : 11 + int(b.get(7));
                }
                if (i + repeat > nl + nd) throw std::runtime_error("deflate: bad table");
                while (repeat-- > 0) l[std::size_t(i++)] = value;
            }
            codes(b, out, limit, Huffman(l.data(), nl), Huffman(l.data() + nl, nd));
        } else {
            throw std::runtime_error("deflate: bad block type");
        }
        if (last && out.size() < limit) throw std::runtime_error("deflate: stream too short");
    }
    window_.assign(out.end() - std::ptrdiff_t(std::min(out.size(), kWindow)), out.end());
    out.erase(out.begin(), out.begin() + std::ptrdiff_t(start));
    return out;
}

const Chunk* Chunk::find(std::uint32_t t) const {
    for (const Chunk& c : children)
        if (c.tag == t) return &c;
    return nullptr;
}
std::uint32_t Chunk::id() const {
    const Chunk* c = find(fourcc("def!"));
    if (!c) c = find(fourcc("def~"));
    return c ? c->reference() : 0;
}
std::string Chunk::name() const {
    std::string s;
    if (const Chunk* c = find(fourcc("@nam")))
        for (const std::uint8_t b : c->data) {
            if (b == 0) break;
            if (b < 0x80) s += char(b);
            else { s += char(0xC0 | b >> 6); s += char(0x80 | (b & 0x3F)); }
        }
    return s;
}
std::string tagName(std::uint32_t tag) {
    std::string s;
    for (int i = 0; i < 4; ++i) {
        const char c = char(tag >> (8 * i) & 0x7F);
        s += c >= 32 ? c : '.';
    }
    return s;
}

Chunk parseChunks(std::span<const std::uint8_t> file) {
    Inflater z;
    std::vector<Chunk> top = parseList(file, z, 0);
    if (top.empty() || !top[0].list) throw std::runtime_error("not a 4X scene file");
    return std::move(top[0]);
}
}  // namespace et::original
