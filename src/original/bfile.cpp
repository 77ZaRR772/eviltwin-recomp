#include "original/bfile.h"

#include <algorithm>

#include <cstring>

namespace et::original {
namespace {
// Bounds-checked reader; the original trusts its files, we don't.
struct Reader {
    const std::vector<std::uint8_t>& b;
    std::size_t pos = 0;
    bool ok = true;
    bool take(void* out, std::size_t n) {
        if (!ok || pos > b.size() || n > b.size() - pos) return ok = false;
        if (n) std::memcpy(out, b.data() + pos, n);
        pos += n;
        return true;
    }
    template <class T> T value() {
        T v{};
        take(&v, sizeof v);
        return v;
    }
    std::string text(std::int32_t n) {
        if (n < 0 || !ok || pos > b.size() || std::size_t(n) > b.size() - pos) { ok = false; return {}; }
        std::string s(std::size_t(n), '\0');
        take(s.data(), s.size());
        return s;
    }
};
}  // namespace

int bfileHash(const char* key, int keySize, int buckets) {
    int sum = 0;
    for (int i = 0; i < keySize; ++i) sum += static_cast<signed char>(key[i]);
    return sum % buckets;
}

std::optional<BFile> BFile::parse(std::vector<std::uint8_t> bytes) {
    BFile f;
    f.bytes_ = std::move(bytes);
    Reader r{f.bytes_};
    char magic[6] = {};
    r.take(magic, 6);
    if (!r.ok || std::memcmp(magic, "BFILE", 6) != 0) return std::nullopt;
    if (r.value<std::int32_t>() > 0) return std::nullopt;
    const auto count = r.value<std::int32_t>();
    const auto extra = r.value<std::int32_t>();
    if (!r.ok || count < 1) return std::nullopt;
    if (extra > 0) r.pos += std::size_t(extra);
    for (std::int32_t i = 0; i < count; ++i) {
        std::array<char, kBFileKeySize> key;
        r.take(key.data(), key.size());
        const auto offset = r.value<std::int32_t>();
        if (!r.ok || offset < 0) return std::nullopt;
        f.index_.emplace(key, std::size_t(offset));  // first duplicate wins, as in the original
    }
    return f;
}

std::optional<std::size_t> BFile::find(std::string_view key) const {
    if (key.size() > kBFileKeySize) key = key.substr(0, kBFileKeySize);
    std::array<char, kBFileKeySize> k{};
    std::memcpy(k.data(), key.data(), key.size());
    const auto it = index_.find(k);
    if (it == index_.end()) return std::nullopt;
    return it->second;
}

std::optional<ReplicaRecord> readReplica(const BFile& f, std::string_view key) {
    const auto at = f.find(key);
    if (!at) return std::nullopt;
    Reader r{f.bytes(), *at};
    ReplicaRecord rec;
    rec.text = r.text(r.value<std::int32_t>());
    const auto pages = r.value<std::int32_t>();
    rec.field2C = r.value<float>();
    for (std::int32_t i = 0; r.ok && i < pages; ++i) rec.pageTimes.push_back(r.value<float>());
    if (!r.ok) return std::nullopt;
    return rec;
}

std::vector<std::pair<std::string, float>> subtitlePages(const ReplicaRecord& r) {
    std::vector<std::pair<std::string, float>> out;
    float total = 0, passed = 0;
    for (const float t : r.pageTimes) total += std::max(t, 0.0f);
    std::size_t at = 0;
    for (std::size_t i = 0; i < r.pageTimes.size() && at < r.text.size(); ++i) {
        passed += std::max(r.pageTimes[i], 0.0f);
        std::size_t end = r.text.size();
        if (i + 1 < r.pageTimes.size() && total > 0) {
            end = std::max(at, std::size_t(float(r.text.size()) * passed / total));
            const std::size_t space = r.text.find(' ', end);
            end = space == std::string::npos ? r.text.size() : space;
        }
        // At least 1.2 s: some sentences are said faster than they can be read.
        if (end > at) out.push_back({r.text.substr(at, end - at), std::max(r.pageTimes[i], 1.2f)});
        at = std::min(end + 1, r.text.size());
    }
    return out;
}

std::optional<LipRecord> readLip(const BFile& f, std::string_view key) {
    const auto at = f.find(key);
    if (!at) return std::nullopt;
    Reader r{f.bytes(), *at};
    LipRecord rec;
    rec.framesPerSecond = r.value<std::int32_t>();
    const auto total = r.value<std::int32_t>();
    rec.pictures = r.text(total);
    rec.shapes = r.text(total);
    if (!r.ok) return std::nullopt;
    return rec;
}
}  // namespace et::original
