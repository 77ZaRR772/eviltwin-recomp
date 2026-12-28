#include "assets/disc_install.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <system_error>
#include <vector>

#include "assets/disc_image.h"
#include "assets/find_game.h"

extern "C" {
#include "puff.h"
}

namespace et {
namespace fs = std::filesystem;
namespace {
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
// The file of this name in the folder, whatever its capitals.
fs::path entry(const fs::path& dir, const std::string& name) {
    std::error_code e;
    fs::directory_iterator i(dir, fs::directory_options::skip_permission_denied, e), end;
    for (; !e && i != end; i.increment(e)) try {
            if (lower(i->path().filename().string()) == name) return i->path();
        } catch (const std::exception&) {}
    return {};
}
// Numbers in the list, little endian; outside of it everything is nought.
struct List {
    std::vector<std::uint8_t> bytes;
    std::uint64_t number(std::uint64_t at, int size) const {
        if (at > bytes.size() || bytes.size() - at < std::uint64_t(size)) return 0;
        std::uint64_t v = 0;
        for (int k = 0; k < size; ++k) v |= std::uint64_t(bytes[std::size_t(at) + std::size_t(k)]) << (8 * k);
        return v;
    }
    std::uint32_t u32(std::uint64_t at) const { return std::uint32_t(number(at, 4)); }
    std::string text(std::uint64_t at) const {  // Latin-1, as UTF-8
        std::string out;
        for (; at < bytes.size() && bytes[std::size_t(at)]; ++at) {
            const unsigned char c = bytes[std::size_t(at)];
            if (c < 0x80) out += char(c);
            else out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
        }
        return out;
    }
};
// The contents of one file: a row of [16 bit length][deflate block].
bool unpack(std::ifstream& cab, std::uint64_t at, std::uint64_t packed, std::vector<std::uint8_t>& out) {
    cab.clear();
    cab.seekg(std::streamoff(at));
    std::vector<std::uint8_t> block;
    std::size_t done = 0;
    while (packed > 2) {
        unsigned char head[2];
        if (!cab.read(reinterpret_cast<char*>(head), 2)) return false;
        const std::size_t n = std::size_t(head[0]) | std::size_t(head[1]) << 8;
        if (n + 2 > packed) return false;
        packed -= n + 2;
        block.resize(n);
        if (!cab.read(reinterpret_cast<char*>(block.data()), std::streamsize(n))) return false;
        // The blocks do not say that they are the last: an empty last one behind them does.
        block.insert(block.end(), {0x01, 0x00, 0x00, 0xFF, 0xFF});
        unsigned long got = static_cast<unsigned long>(out.size() - done), used = static_cast<unsigned long>(block.size());
        if (puff(out.data() + done, &got, block.data(), &used) != 0) return false;
        done += got;
    }
    return done == out.size();
}
}  // namespace

std::array<std::uint8_t, 16> md5(std::span<const std::uint8_t> data) {  // RFC 1321
    static constexpr std::uint32_t kAdd[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static constexpr int kTurn[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    std::uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    const auto block = [&](const std::uint8_t* p) {
        std::uint32_t w[16];
        for (int i = 0; i < 16; ++i) w[i] = std::uint32_t(p[4 * i]) | std::uint32_t(p[4 * i + 1]) << 8 | std::uint32_t(p[4 * i + 2]) << 16 | std::uint32_t(p[4 * i + 3]) << 24;
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t f;
            int g;
            if (i < 16) f = (b & c) | (~b & d), g = i;
            else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) & 15;
            else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) & 15;
            else f = c ^ (b | ~d), g = (7 * i) & 15;
            const std::uint32_t x = a + f + kAdd[i] + w[g];
            const int s = kTurn[(i / 16) * 4 + (i & 3)];
            a = d, d = c, c = b, b += (x << s) | (x >> (32 - s));
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d;
    };
    std::size_t at = 0;
    for (; at + 64 <= data.size(); at += 64) block(data.data() + at);
    std::uint8_t tail[128] = {};
    const std::size_t rest = data.size() - at;
    if (rest) std::memcpy(tail, data.data() + at, rest);
    tail[rest] = 0x80;
    const std::size_t end = rest < 56 ? 64 : 128;
    const std::uint64_t bits = std::uint64_t(data.size()) * 8;
    for (int k = 0; k < 8; ++k) tail[end - 8 + std::size_t(k)] = std::uint8_t(bits >> (8 * k));
    for (std::size_t p = 0; p < end; p += 64) block(tail + p);
    std::array<std::uint8_t, 16> out{};
    for (int i = 0; i < 16; ++i) out[std::size_t(i)] = std::uint8_t(h[i / 4] >> (8 * (i % 4)));
    return out;
}

bool safeName(const std::string& folder, const std::string& file) {
    if (file.empty() || file.find_first_of("/\\:") != std::string::npos || file == "." || file == "..") return false;
    if (folder.find(':') != std::string::npos || folder.starts_with('\\') || folder.starts_with('/')) return false;
    for (std::size_t at = 0; at <= folder.size();) {
        const std::size_t next = std::min(folder.find_first_of("/\\", at), folder.size());
        if (folder.substr(at, next - at) == "..") return false;
        at = next + 1;
    }
    return true;
}

fs::path installDisc(const fs::path& dir) {
    const auto holds = [](const fs::path& d) { return !entry(d, "data1.hdr").empty() && !entry(d, "data2.cab").empty(); };
    if (holds(dir)) return dir;
    std::error_code e;
    fs::directory_iterator i(dir, fs::directory_options::skip_permission_denied, e), end;
    for (; !e && i != end; i.increment(e)) {
        std::error_code other;
        if (fs::is_directory(i->path(), other) && holds(i->path())) return i->path();
    }
    return {};
}

InstallResult installGame(const fs::path& disc, const fs::path& dest, const std::function<void(float)>& progress) {
    InstallResult r;
    const auto failed = [&](const char* why) { r.error = why; return r; };
    List h;
    {
        std::ifstream in(entry(disc, "data1.hdr"), std::ios::binary);
        if (!in) return failed("data1.hdr cannot be read");
        h.bytes.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (h.u32(0) != 0x28635349) return failed("data1.hdr is not an InstallShield list");
    const std::uint64_t table = h.u32(12), names = table + h.u32(table + 0x0C), entries = names + h.u32(table + 0x2C);
    const std::uint32_t count = h.u32(table + 0x28);
    if (!count || count > h.bytes.size() / 0x57) return failed("data1.hdr is damaged");
    std::error_code e;
    if (fs::exists(dest, e) && !isGameFolder(dest) && !(fs::is_directory(dest, e) && fs::is_empty(dest, e)))
        return failed("the folder for the game already holds something else");
    fs::path partial = dest;
    partial += ".partial";
    fs::remove_all(partial, e);  // of an attempt that was broken off
    if (!fs::create_directories(partial, e) || e) return failed("the folder for the game cannot be made");
    std::map<int, std::ifstream> cabs;
    std::vector<std::uint8_t> data;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (progress && i % 16 == 0) progress(float(i) / float(count));
        const std::uint64_t at = entries + std::uint64_t(i) * 0x57;
        const int flags = int(h.number(at, 2)), volume = int(h.number(at + 0x55, 2));
        const std::uint64_t size = h.number(at + 2, 8), packed = h.number(at + 10, 8), where = h.number(at + 18, 8);
        if ((flags & 0x0F) != 4 || !size) continue;  // compressed, valid, not split
        if (size > (1u << 29)) continue;
        if (!cabs.contains(volume)) {
            const fs::path cab = entry(disc, "data" + std::to_string(volume) + ".cab");
            cabs[volume] = cab.empty() ? std::ifstream() : std::ifstream(cab, std::ios::binary);
        }
        if (!cabs[volume].is_open()) continue;  // a part that is not for the game
        const std::string folder = h.text(names + h.u32(names + 4 * h.number(at + 0x3E, 2))), name = h.text(names + h.u32(at + 0x3A));
        if (!safeName(folder, name)) return failed("data1.hdr names a file outside the game");
        data.resize(std::size_t(size));
        bool good = unpack(cabs[volume], where, packed, data);
        if (good) {
            const auto sum = md5(data);
            for (int k = 0; k < 16; ++k) good &= sum[std::size_t(k)] == h.number(at + 26 + std::uint64_t(k), 1);
        }
        if (!good) {
            r.damaged.push_back(folder + "\\" + name);
            continue;
        }
        std::string sub = folder;
        std::replace(sub.begin(), sub.end(), '\\', '/');
        const auto utf8 = [](const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); };
        const fs::path to = partial / utf8(sub) / utf8(name);
        fs::create_directories(to.parent_path(), e);
        std::ofstream out(to, std::ios::binary);
        if (!out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()))) return failed("a file cannot be written; is the disk full?");
        ++r.files;
    }
    if (!isGameFolder(partial)) return failed(!r.damaged.empty() ? "the copy of the disc is too damaged" : "these cabinets do not hold the game");
    fs::remove_all(dest, e);  // an earlier build, or an empty folder
    fs::rename(partial, dest, e);
    if (e) return failed("the unpacked game cannot be put in its place");
    if (progress) progress(1);
    return r;
}

namespace {
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::vector<fs::path> listed(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code e;
    fs::directory_iterator i(dir, fs::directory_options::skip_permission_denied, e), end;
    for (; !e && i != end; i.increment(e)) out.push_back(i->path());
    std::sort(out.begin(), out.end());
    return out;
}
// The folder "cines" with voices_* right in `dir`.
fs::path voiceFolder(const fs::path& dir) {
    const fs::path cines = entry(dir, "cines");
    if (cines.empty()) return {};
    std::error_code e;
    for (const fs::path& p : listed(cines)) try {
            if (lower(p.filename().string()).starts_with("voices_") && fs::is_directory(p, e)) return cines;
        } catch (const std::exception&) {}
    return {};
}
// Where on an image the cabinets lie ("" is the root), and is there a voice on it?
std::optional<std::string> cabinetsOn(const DiscImage& disc) {
    for (const DiscFile& f : disc.files())
        if (const std::string p = lower(f.path); p.ends_with("data1.hdr") && (p.size() == 9 || p[p.size() - 10] == '/'))
            for (const DiscFile& g : disc.files())
                if (lower(g.path) == p.substr(0, p.size() - 9) + "data2.cab") return p.substr(0, p.size() - 9);
    return std::nullopt;
}
// An installed game, file by file, into `dest`, which appears only when it is complete.
InstallResult copyGame(const fs::path& from, const fs::path& dest, const std::function<void(float)>& progress) {
    InstallResult r;
    const auto failed = [&](const char* why) { r.error = why; return r; };
    std::error_code e;
    const fs::path source = fs::weakly_canonical(from, e), into = fs::weakly_canonical(dest, e);
    if (const fs::path below = into.lexically_relative(source); !below.empty() && *below.begin() != "..")
        return failed("the game cannot be built inside the folder it is copied from");
    if (fs::exists(dest, e) && !(fs::is_directory(dest, e) && fs::is_empty(dest, e)))
        return failed("the folder for the game already holds something else");
    fs::path partial = dest;
    partial += ".partial";
    fs::remove_all(partial, e);
    if (!fs::create_directories(partial, e) || e) return failed("the folder for the game cannot be made");
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator i(from, fs::directory_options::skip_permission_denied, e), end; !e && i != end; i.increment(e))
        if (std::error_code other; i->is_regular_file(other)) files.push_back(i->path());
        else if (i->is_directory(other)) fs::create_directories(partial / i->path().lexically_relative(from), other);
    for (const fs::path& file : files) {
        if (r.files % 64 == 0) progress(float(r.files) / float(files.size()));
        const fs::path to = partial / file.lexically_relative(from);
        fs::create_directories(to.parent_path(), e);
        if (!fs::copy_file(file, to, e)) return failed("a file cannot be copied; is the disk full?");
        ++r.files;
    }
    if (!isGameFolder(partial)) return failed("the installed game could not be copied");
    fs::remove_all(dest, e);
    fs::rename(partial, dest, e);
    if (e) return failed("the copied game cannot be put in its place");
    return r;
}
// "voices_en/…" for a spoken line, else empty.
std::string voicePath(const std::string& path) {
    const std::string p = lower(path);
    const std::size_t at = p.find("cines/voices_");
    return at == 0 || (at != std::string::npos && p[at - 1] == '/') ? path.substr(at + 6) : std::string();
}
}  // namespace

fs::path buildSpot(const fs::path& dir) {
    for (int n = 1;; ++n) {
        const fs::path spot = dir / (n == 1 ? std::string("Evil Twin") : "Evil Twin " + std::to_string(n));
        std::error_code e;
        if (n >= 100 || !fs::exists(spot, e) || isGameFolder(spot) || (fs::is_directory(spot, e) && fs::is_empty(spot, e))) return spot;
    }
}

bool hasVoices(const fs::path& gameDir) { return !voiceFolder(gameDir).empty(); }

Discs findDiscs(const fs::path& chosen) {
    Discs found;
    std::vector<std::pair<fs::path, int>> folders{{chosen, 0}};
    const auto image = [&](const fs::path& p) {
        const std::string kind = lower(p.extension().string());
        if (kind != ".iso" && kind != ".img" && kind != ".bin") return;
        const auto disc = DiscImage::open(p);
        if (!disc) return;
        if (found.game.empty() && cabinetsOn(*disc)) found.game = p;
        if (found.voices.empty() && std::any_of(disc->files().begin(), disc->files().end(), [](const DiscFile& f) { return !voicePath(f.path).empty(); }))
            found.voices = p;
    };
    if (std::error_code e; fs::is_regular_file(chosen, e)) {  // one image was pointed out
        image(chosen);
        return found;
    }
    for (std::size_t k = 0; k < folders.size() && k < 500 && (found.game.empty() || found.voices.empty()); ++k) try {
            const auto [dir, depth] = folders[k];
            if (found.game.empty() && !entry(dir, "data1.hdr").empty() && !entry(dir, "data2.cab").empty()) found.game = dir;
            if (found.voices.empty()) found.voices = voiceFolder(dir);
            for (const fs::path& p : listed(dir)) {
                std::error_code e;
                if (fs::is_directory(p, e)) {
                    if (depth < 2) folders.emplace_back(p, depth + 1);
                    continue;
                }
                image(p);
            }
        } catch (const std::exception&) {}  // a name that cannot be read
    if (std::error_code e; found.game.empty() && isGameFolder(chosen)) found.game = chosen;
    return found;
}

InstallResult assembleGame(const Discs& discs, const fs::path& dest, const AssembleProgress& progress) {
    InstallResult r;
    std::error_code e;
    const auto say = [&](float done, const char* what) { if (progress) progress(done, what); };
    if (!isGameFolder(dest) && !discs.game.empty() && isGameFolder(discs.game)) {
        r = copyGame(discs.game, dest, [&](float done) { say(0.85f * done, "Copying the installed game"); });
        if (!r.error.empty()) return r;
    }
    if (!isGameFolder(dest)) {
        if (discs.game.empty()) return r.error = "disc 1 was not found", r;
        fs::path cabinets = discs.game, work = dest;
        work += ".disc1";
        float start = 0;
        if (fs::is_regular_file(discs.game, e)) {  // an image: take the cabinets off it first
            const auto disc = DiscImage::open(discs.game);
            const auto where = disc ? cabinetsOn(*disc) : std::nullopt;
            if (!where) return r.error = "the image of disc 1 cannot be read", r;
            std::vector<const DiscFile*> wanted;
            std::uint64_t total = 1, done = 0;
            for (const DiscFile& f : disc->files()) {
                const std::string p = lower(f.path);
                if (!p.starts_with(*where)) continue;
                const std::string name = p.substr(where->size());
                if (name.find('/') == std::string::npos && name.starts_with("data") && (name.ends_with(".cab") || name == "data1.hdr"))
                    wanted.push_back(&f), total += f.size;
            }
            fs::remove_all(work, e);
            if (!fs::create_directories(work, e) || e) return r.error = "the folder for the game cannot be made", r;
            for (const DiscFile* f : wanted) {
                const std::string name = lower(f->path).substr(where->size());
                if (!disc->extract(*f, work / name, [&](std::uint64_t n) { say(0.35f * float(done + n) / float(total), "Reading disc 1"); })) {
                    fs::remove_all(work, e);
                    return r.error = "disc 1 cannot be read, or the disk is full", r;
                }
                done += f->size;
            }
            cabinets = work, start = 0.35f;
        }
        r = installGame(cabinets, dest, [&](float done) { say(start + (0.85f - start) * done, "Unpacking the game"); });
        fs::remove_all(work, e);
        if (!r.error.empty()) return r;
    }
    if (!discs.voices.empty() && !hasVoices(dest)) {
        const fs::path cines = entry(dest, "cines").empty() ? dest / "cines" : entry(dest, "cines");
        const fs::path work = cines / "voices.partial";
        fs::remove_all(work, e);
        std::vector<std::pair<const DiscFile*, std::string>> onImage;
        std::vector<std::pair<fs::path, fs::path>> loose;  // from, and where below "cines"
        std::optional<DiscImage> disc;
        if (fs::is_regular_file(discs.voices, e)) {
            disc = DiscImage::open(discs.voices);
            if (disc)
                for (const DiscFile& f : disc->files())
                    if (std::string p = voicePath(f.path); !p.empty()) onImage.emplace_back(&f, std::move(p));
        } else {
            for (const fs::path& folder : listed(discs.voices)) try {
                    if (!lower(folder.filename().string()).starts_with("voices_")) continue;
                    for (const auto& f : fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, e))
                        if (f.is_regular_file(e)) loose.emplace_back(f.path(), f.path().lexically_relative(discs.voices));
                } catch (const std::exception&) {}
        }
        const std::size_t total = onImage.size() + loose.size();
        std::size_t done = 0, good = 0;
        const auto step = [&] { if (done++ % 32 == 0) say(0.85f + 0.15f * float(done) / float(total + 1), "Copying the voices from disc 2"); };
        for (const auto& [f, path] : onImage) {
            step();
            const fs::path to = work / fromUtf8(path);
            fs::create_directories(to.parent_path(), e);
            good += disc->extract(*f, to);
        }
        for (const auto& [from, path] : loose) {
            step();
            const fs::path to = work / path;
            fs::create_directories(to.parent_path(), e);
            good += fs::copy_file(from, to, e);
        }
        // Half a set of voices is not put in place: then a next start tries again.
        if (total && good == total)
            for (const fs::path& folder : listed(work)) fs::rename(folder, cines / folder.filename(), e);
        fs::remove_all(work, e);
    }
    say(1, "Ready");
    return r;
}
}  // namespace et
