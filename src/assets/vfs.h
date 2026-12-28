#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace et {
// Read-only, case-insensitive view on the original game directory. The original
// refers to files Windows-style; nothing here ever writes to that directory.
// Decoders for the game's own containers plug in on top of read() once the
// formats have been identified (see docs/FORMATS.md).
class Vfs {
public:
    // Later mounts override earlier ones (e.g. patch directory over CD data).
    std::size_t mount(const std::filesystem::path& dir);
    // Files of another directory as if they were in the folder `under`; what is there already stays.
    std::size_t add(const std::filesystem::path& dir, std::string_view under);
    bool exists(std::string_view path) const;
    std::optional<std::vector<std::uint8_t>> read(std::string_view path) const;
    std::size_t fileCount() const { return files_.size(); }
    std::map<std::string, std::size_t> countByExtension() const;
    template <class F> void forEach(F&& f) const {
        for (const auto& [name, path] : files_) f(name, path);
    }
    static std::string normalize(std::string_view path);

private:
    std::map<std::string, std::filesystem::path> files_;
};
std::filesystem::path pathFromUtf8(std::string_view s);
std::string pathToUtf8(const std::filesystem::path& p);
}  // namespace et
