// The mod's own text files: a whole file at once, and the key = value lines of its ini files (ViceVersa.llm.ini,
// ViceVersa.voice.ini). No game, no network; llmtest checks the ini reader.
#pragma once

#include <fstream>
#include <sstream>
#include <string>

namespace textfile {

// The whole file, bytes as they are; empty when it is missing or cannot be read.
inline std::string readFile(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::string();
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Spaces, tabs and line ends off both ends.
inline std::string trim(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return std::string();
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

// Calls f(key, value) for each `key = value` line of an ini text, in order. Blank lines, lines starting with #, and
// lines with no = or no key are skipped. Key and value are trimmed; a value runs to the end of its line, whatever its
// length, and may hold = and # (a URL, an API key). A UTF-8 byte order mark (Notepad's) is ignored.
template <class F>
void forEachSetting(const std::string& text, F&& f) {
    size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = trim(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        if (!key.empty()) f(key, trim(line.substr(eq + 1)));
    }
}

}  // namespace textfile
