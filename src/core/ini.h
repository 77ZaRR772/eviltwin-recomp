#pragma once
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace et {
// Case-insensitive INI reader. Typed getters clamp and record warnings, so a
// typo in a config never turns into broken physics.
class Ini {
public:
    static Ini parse(std::string_view text);
    static Ini load(const std::filesystem::path& file, bool* found = nullptr);

    float number(std::string_view section, std::string_view key, float def, float lo, float hi);
    int integer(std::string_view section, std::string_view key, int def, int lo, int hi);
    bool boolean(std::string_view section, std::string_view key, bool def);
    std::string text(std::string_view section, std::string_view key, std::string_view def);

    std::vector<std::string> sections() const;
    // Keys present in the file that no getter asked for (usually typos).
    std::vector<std::string> unusedKeys() const;
    const std::vector<std::string>& warnings() const { return warnings_; }

private:
    const std::string* find(std::string_view section, std::string_view key);
    std::map<std::string, std::string> values_;  // "section\nkey" -> value
    std::set<std::string> used_;
    std::vector<std::string> warnings_;
};
std::string toLower(std::string_view s);
}  // namespace et
