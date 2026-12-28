// BFILE: the original's keyed container for lip-sync (lips_*) and subtitle
// timing (texts_*) data. Little endian:
//   char  magic[6] = "BFILE\0"
//   int32 reserved   (must be <= 0)
//   int32 count      (must be >= 1)
//   int32 extraSize, followed by extraSize bytes
//   count * { char key[12]; int32 absoluteOffset; }
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace et::original {
inline constexpr std::size_t kBFileKeySize = 12;  // Orig: EvilTwin.exe 0x0040D8E0 passes 0xC

// Orig: EvilTwin.exe 0x004CD3A0. Not needed for lookups here; kept because the
// bucket count (0x100) and signed-char sum define the original's lookup order.
int bfileHash(const char* key, int keySize, int buckets);

class BFile {
public:
    // Orig: EvilTwin.exe 0x004CD060
    static std::optional<BFile> parse(std::vector<std::uint8_t> bytes);
    // Orig: EvilTwin.exe 0x004CD2E0 / 0x004CD360. Returns the absolute offset.
    std::optional<std::size_t> find(std::string_view key) const;
    std::size_t size() const { return index_.size(); }
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<std::uint8_t> bytes_;
    std::map<std::array<char, kBFileKeySize>, std::size_t> index_;
};

// Subtitle text with the display time of each page.
struct ReplicaRecord {
    std::string text;  // Windows code page of the language, not UTF-8
    float field2C = 0;  // meaning unconfirmed ("Manually Tuned" in the editor?)
    std::vector<float> pageTimes;
};
// The text cut into its pages, each with its time. Assumption: evenly over the times,
// between two words; the original cuts where its rows are full.
std::vector<std::pair<std::string, float>> subtitlePages(const ReplicaRecord& r);
// Two tracks of one letter per frame, see Face::sounds: the picture of the mouth (' ': the same)
// and the shape that the points around it reach at that frame ('_': still on the way).
struct LipRecord {
    int framesPerSecond = 0;
    std::string pictures, shapes;
};
std::optional<ReplicaRecord> readReplica(const BFile& f, std::string_view key);  // Orig: 0x004C1550
std::optional<LipRecord> readLip(const BFile& f, std::string_view key);          // Orig: 0x00429370
}  // namespace et::original
