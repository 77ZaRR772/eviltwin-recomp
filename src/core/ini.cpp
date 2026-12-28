#include "core/ini.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>

namespace et {
namespace {
std::string_view trim(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r");
    if (a == std::string_view::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}
bool parseNumber(std::string s, float& out) {
    std::replace(s.begin(), s.end(), ',', '.');  // accept a decimal comma
    const char* begin = s.data() + (!s.empty() && s[0] == '+');
    const char* end = s.data() + s.size();
    const auto r = std::from_chars(begin, end, out);
    return r.ec == std::errc{} && r.ptr == end && std::isfinite(out);
}
}  // namespace

std::string toLower(std::string_view s) {
    std::string r(s);
    for (char& c : r)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return r;
}

Ini Ini::parse(std::string_view t) {
    Ini ini;
    if (t.substr(0, 3) == "\xEF\xBB\xBF") t.remove_prefix(3);  // Notepad BOM
    std::string section;
    while (!t.empty()) {
        const auto nl = t.find('\n');
        std::string_view line = trim(t.substr(0, nl));
        t = nl == std::string_view::npos ? std::string_view{} : t.substr(nl + 1);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            section = toLower(trim(line.substr(1, line.find(']') - 1)));
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) {
            ini.warnings_.push_back("line without '=': " + std::string(line));
            continue;
        }
        std::string_view value = line.substr(eq + 1);
        for (std::size_t i = 0; i < value.size(); ++i)
            if (value[i] == ';' && (i == 0 || value[i - 1] == ' ' || value[i - 1] == '\t')) {
                value = value.substr(0, i);
                break;
            }
        ini.values_[section + "\n" + toLower(trim(line.substr(0, eq)))] = std::string(trim(value));
    }
    return ini;
}

Ini Ini::load(const std::filesystem::path& file, bool* found) {
    std::ifstream in(file, std::ios::binary);
    if (found) *found = bool(in);
    if (!in) return {};
    return parse(std::string(std::istreambuf_iterator<char>(in), {}));
}

const std::string* Ini::find(std::string_view section, std::string_view key) {
    const std::string k = toLower(section) + "\n" + toLower(key);
    const auto it = values_.find(k);
    if (it == values_.end()) return nullptr;
    used_.insert(k);
    return &it->second;
}

float Ini::number(std::string_view section, std::string_view key, float def, float lo, float hi) {
    const std::string* s = find(section, key);
    if (!s) return def;
    float v = 0;
    const std::string where = std::string(section) + "." + std::string(key);
    if (!parseNumber(*s, v)) {
        warnings_.push_back(where + ": '" + *s + "' is not a number, using default");
        return def;
    }
    if (v < lo || v > hi) {
        warnings_.push_back(where + ": " + *s + " is out of range, clamped");
        v = std::clamp(v, lo, hi);
    }
    return v;
}
int Ini::integer(std::string_view s, std::string_view k, int def, int lo, int hi) {
    return int(std::lround(number(s, k, float(def), float(lo), float(hi))));
}
bool Ini::boolean(std::string_view section, std::string_view key, bool def) {
    const std::string* s = find(section, key);
    if (!s) return def;
    const std::string v = toLower(*s);
    if (v == "1" || v == "true" || v == "yes" || v == "on" || v == "ja") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off" || v == "nee") return false;
    warnings_.push_back(std::string(section) + "." + std::string(key) + ": expected 0 or 1");
    return def;
}
std::string Ini::text(std::string_view section, std::string_view key, std::string_view def) {
    const std::string* s = find(section, key);
    return s ? *s : std::string(def);
}
std::vector<std::string> Ini::sections() const {
    std::set<std::string> r;
    for (const auto& [k, v] : values_) r.insert(k.substr(0, k.find('\n')));
    return {r.begin(), r.end()};
}
std::vector<std::string> Ini::unusedKeys() const {
    std::vector<std::string> r;
    for (const auto& [k, v] : values_)
        if (!used_.count(k)) {
            std::string n = k;
            n[n.find('\n')] = '.';
            r.push_back(n);
        }
    return r;
}
}  // namespace et
