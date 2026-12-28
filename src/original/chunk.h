#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace et::original {
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t fourcc(const char (&s)[5]) {
    return std::uint32_t(std::uint8_t(s[0])) | std::uint32_t(std::uint8_t(s[1])) << 8 |
           std::uint32_t(std::uint8_t(s[2])) << 16 | std::uint32_t(std::uint8_t(s[3])) << 24;
}

// Raw deflate whose window survives between calls: every "zip!" chunk in a file
// continues one single deflate stream (flushed at each chunk end).
class Inflater {
public:
    // Decodes until exactly `size` bytes were produced. Throws on corrupt input.
    Bytes decode(std::span<const std::uint8_t> in, std::size_t size);

private:
    Bytes window_;
};

// Bounds-checked little-endian reader.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> d) : d_(d) {}
    template <class T> T get() {
        T v;
        std::memcpy(&v, take(sizeof(T)).data(), sizeof(T));
        return v;
    }
    std::uint32_t u32() { return get<std::uint32_t>(); }
    std::uint16_t u16() { return get<std::uint16_t>(); }
    float f32() { return get<float>(); }
    std::span<const std::uint8_t> take(std::size_t n) {
        if (n > left()) throw std::runtime_error("unexpected end of chunk");
        const auto r = d_.subspan(at_, n);
        at_ += n;
        return r;
    }
    void skip(std::size_t n) { take(n); }
    std::size_t left() const { return d_.size() - at_; }
    // Element count that is known to fit in the remaining data.
    std::uint32_t count(std::size_t elementSize) {
        const std::uint32_t n = u32();
        if (n > left() / elementSize) throw std::runtime_error("bad element count");
        return n;
    }

private:
    std::span<const std::uint8_t> d_;
    std::size_t at_ = 0;
};

// One node of the file. Lists have children, all other chunks have data.
struct Chunk {
    std::uint32_t tag = 0;
    bool list = false;
    Bytes data;
    std::vector<Chunk> children;

    const Chunk* find(std::uint32_t t) const;
    // Object id of a list: "def~" (private) or "def!" (referenced elsewhere); 0 if none.
    std::uint32_t id() const;
    // A 4-byte chunk with an object's tag refers to that object by id.
    std::uint32_t reference() const { return !list && data.size() == 4 ? Reader(data).u32() : 0; }
    std::string name() const;  // "@nam", converted from Windows-1252 to UTF-8
};
std::string tagName(std::uint32_t tag);

// Reads .Scn, .Sco and .4X3 files.
// Orig: fnx_core.dll 0x10005020 FNXC_STORAGE::Next_Chunk (RIFF walk, 2-byte alignment)
// Orig: fnx_core.dll 0x100055B0 FNXC_STORAGE::Dispatch_Chunk ("zip!", "def!")
Chunk parseChunks(std::span<const std::uint8_t> file);
}  // namespace et::original
