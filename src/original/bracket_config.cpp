#include "original/bracket_config.h"

namespace et::original {
std::map<std::string, std::string> parseBracketConfig(std::string_view t) {
    std::map<std::string, std::string> out;
    std::size_t i = 0;
    while ((i = t.find('[', i)) != std::string_view::npos) {
        const std::size_t close = t.find(']', ++i);
        if (close == std::string_view::npos) break;
        if (close == i) continue;
        const std::string key(t.substr(i, close - i));
        i = close;
        std::string& value = out[key];
        if (close + 1 < t.size() && t[close + 1] == '=') {
            std::size_t end = t.find_first_of("\r\n", close + 2);
            if (end == std::string_view::npos) end = t.size();
            value = std::string(t.substr(close + 2, end - close - 2));
            i = end;
        }
    }
    return out;
}
}  // namespace et::original
