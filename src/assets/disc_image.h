#pragma once
// The files on an image of a CD (ISO 9660, with Joliet names): .iso with 2048 bytes a sector,
// or a raw .img or .bin with 2352. The image is only read; nothing has to be mounted.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace et {
struct DiscFile {
    std::string path;  // UTF-8, folders apart by '/'
    std::uint32_t lba = 0, size = 0;
};
class DiscImage {
public:
    // Empty if it is no image of a data CD.
    static std::optional<DiscImage> open(const std::filesystem::path& file);
    const std::vector<DiscFile>& files() const { return files_; }
    // Copies one file out; `copied` is told how many bytes went out so far.
    bool extract(const DiscFile& f, const std::filesystem::path& to, const std::function<void(std::uint64_t)>& copied = {}) const;

private:
    std::filesystem::path file_;
    int sector_ = 2048, skip_ = 0;  // bytes per sector, and where in it the data begins
    std::vector<DiscFile> files_;
};
}  // namespace et
