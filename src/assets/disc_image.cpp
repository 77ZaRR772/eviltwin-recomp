#include "assets/disc_image.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

namespace et {
namespace fs = std::filesystem;
namespace {
std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}
bool sectors(std::ifstream& in, int sector, int skip, std::uint64_t lba, std::uint8_t* out, std::size_t bytes) {
    in.clear();
    for (; bytes; ++lba) {
        const std::size_t n = std::min<std::size_t>(bytes, 2048);
        in.seekg(std::streamoff(lba * std::uint64_t(sector) + std::uint64_t(skip)));
        if (!in.read(reinterpret_cast<char*>(out), std::streamsize(n))) return false;
        out += n, bytes -= n;
    }
    return true;
}
void utf8(std::string& out, std::uint32_t c) {
    if (c < 0x80) out += char(c);
    else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 63));
    else out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
}
// The name out of a directory record, without the version behind ';'. Empty if it may not be used.
std::string recordName(const std::uint8_t* p, std::size_t n, bool joliet) {
    std::string name;
    if (joliet)
        for (std::size_t i = 0; i + 1 < n; i += 2) {
            const std::uint32_t c = std::uint32_t(p[i]) << 8 | p[i + 1];
            utf8(name, c >= 0xD800 && c < 0xE000 ? '_' : c);
        }
    else
        for (std::size_t i = 0; i < n; ++i) utf8(name, p[i]);
    name = name.substr(0, name.find(';'));
    while (!name.empty() && name.back() == '.') name.pop_back();
    if (name.find_first_of(std::string("/\\:\0", 4)) != std::string::npos || name == "." || name == "..") return {};
    return name;
}
}  // namespace

std::optional<DiscImage> DiscImage::open(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    DiscImage disc;
    disc.file_ = file;
    std::uint8_t d[2048];
    bool found = false;
    for (const auto [sector, skip] : {std::pair{2048, 0}, std::pair{2352, 16}, std::pair{2352, 24}})
        if (sectors(in, sector, skip, 16, d, sizeof d) && std::memcmp(d + 1, "CD001", 5) == 0) {
            disc.sector_ = sector, disc.skip_ = skip, found = true;
            break;
        }
    if (!found) return std::nullopt;
    std::uint32_t root = 0, rootSize = 0;
    bool joliet = false;
    for (std::uint64_t lba = 16; lba < 64; ++lba) {
        if (!sectors(in, disc.sector_, disc.skip_, lba, d, sizeof d) || std::memcmp(d + 1, "CD001", 5) != 0 || d[0] == 255) break;
        const bool longNames = d[0] == 2 && d[88] == 0x25 && d[89] == 0x2F;
        if (longNames || (d[0] == 1 && !joliet)) root = le32(d + 158), rootSize = le32(d + 166), joliet = longNames;
    }
    struct Folder { std::uint32_t lba, size; std::string path; int depth; };
    std::vector<Folder> todo{{root, rootSize, "", 0}};
    std::set<std::uint32_t> seen;  // a damaged disc may name a folder inside itself
    std::vector<std::uint8_t> data;
    while (!todo.empty()) {
        const Folder folder = todo.back();
        todo.pop_back();
        if (folder.size == 0 || folder.size > (4u << 20) || folder.depth > 16 || !seen.insert(folder.lba).second) continue;
        data.resize(folder.size);
        if (!sectors(in, disc.sector_, disc.skip_, folder.lba, data.data(), data.size())) continue;
        for (std::size_t p = 0; p + 34 <= data.size();) {
            const std::size_t len = data[p];
            if (len == 0) { p = (p / 2048 + 1) * 2048; continue; }  // the rest of the sector is empty
            if (len < 34 || p + len > data.size()) break;
            const std::uint8_t* r = data.data() + p;
            const std::size_t n = r[32];
            p += len;
            if (33 + n > len || (n == 1 && r[33] <= 1)) continue;  // "." and ".."
            const std::string name = recordName(r + 33, n, joliet);
            if (name.empty()) continue;
            if (r[25] & 2) todo.push_back({le32(r + 2), le32(r + 10), folder.path + name + "/", folder.depth + 1});
            else if (disc.files_.size() < 100000) disc.files_.push_back({folder.path + name, le32(r + 2), le32(r + 10)});
        }
    }
    if (disc.files_.empty()) return std::nullopt;
    return disc;
}

bool DiscImage::extract(const DiscFile& f, const fs::path& to, const std::function<void(std::uint64_t)>& copied) const {
    std::ifstream in(file_, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    if (!in || !out) return false;
    std::vector<std::uint8_t> data(1 << 20);
    for (std::uint64_t done = 0; done < f.size;) {
        const std::size_t n = std::size_t(std::min<std::uint64_t>(data.size(), f.size - done));
        if (!sectors(in, sector_, skip_, f.lba + done / 2048, data.data(), n)) return false;
        if (!out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(n))) return false;
        done += n;
        if (copied) copied(done);
    }
    return true;
}
}  // namespace et
