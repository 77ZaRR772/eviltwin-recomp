#include "assets/vfs.h"

#include <fstream>

#include "core/ini.h"

namespace et {
std::filesystem::path pathFromUtf8(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
std::string pathToUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
std::string Vfs::normalize(std::string_view path) {
    std::string out;
    std::size_t i = 0;
    while (i <= path.size()) {
        std::size_t e = path.find_first_of("/\\", i);
        if (e == std::string_view::npos) e = path.size();
        const std::string_view part = path.substr(i, e - i);
        i = e + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            const auto slash = out.rfind('/');
            out.resize(slash == std::string::npos ? 0 : slash);
            continue;
        }
        if (!out.empty()) out += '/';
        out += toLower(part);
    }
    return out;
}
std::size_t Vfs::mount(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::size_t n = 0;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    for (const fs::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
        std::error_code fileEc;
        if (!it->is_regular_file(fileEc)) continue;
        files_[normalize(pathToUtf8(it->path().lexically_relative(dir)))] = it->path();
        ++n;
    }
    return n;
}
std::size_t Vfs::add(const std::filesystem::path& dir, std::string_view under) {
    Vfs other;
    other.mount(dir);
    std::size_t n = 0;
    for (auto& [name, path] : other.files_) n += files_.emplace(normalize(under) + "/" + name, std::move(path)).second;
    return n;
}
bool Vfs::exists(std::string_view path) const { return files_.count(normalize(path)) != 0; }
std::optional<std::vector<std::uint8_t>> Vfs::read(std::string_view path) const {
    const auto it = files_.find(normalize(path));
    if (it == files_.end()) return std::nullopt;
    std::ifstream in(it->second, std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    std::vector<std::uint8_t> data(std::size_t(in.tellg()));
    in.seekg(0);
    if (!data.empty() && !in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())))
        return std::nullopt;
    return data;
}
std::map<std::string, std::size_t> Vfs::countByExtension() const {
    std::map<std::string, std::size_t> r;
    for (const auto& [name, p] : files_) {
        const auto slash = name.rfind('/');
        const auto dot = name.rfind('.');
        const bool hasExt = dot != std::string::npos && (slash == std::string::npos || dot > slash);
        ++r[hasExt ? name.substr(dot) : "(none)"];
    }
    return r;
}
}  // namespace et
