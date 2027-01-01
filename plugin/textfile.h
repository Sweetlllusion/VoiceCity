// The mod's own text files: a whole file at once (read, or written all or nothing), its lines, the key = value lines of
// its ini files (VoiceCity.llm.ini, VoiceCity.voice.ini), and the "<hex key> <words>" lines of its tables (names of
// models, scenarios and streets; the player's own looks and places). Every reader here takes a line of any length and
// skips a UTF-8 byte order mark (Notepad's "UTF-8 with BOM"). No game, no network; llmtest checks them (testIniReader).
#pragma once

#include <windows.h>

#include <share.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unordered_map>

namespace textfile {

// Writes `bytes` as the whole file, all or nothing: to "<path>.tmp" first, moved over the file only once every byte is
// written and the file is closed, so a full disk or a crash in the middle leaves the old file whole. False when it could
// not (the old file is untouched and the temporary one removed).
inline bool writeFile(const std::wstring& path, const std::string& bytes) {
    const std::wstring tmp = path + L".tmp";
    FILE* f = _wfsopen(tmp.c_str(), L"wb", _SH_DENYWR);
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    ok = fflush(f) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}

// The whole file, bytes as they are, in one read into one buffer; empty when it is missing or cannot be read. A file
// that shrinks while it is read gives what could be read.
inline std::string readFile(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return std::string();
    const std::streamoff size = f.tellg();
    if (size <= 0) return std::string();
    std::string s(static_cast<size_t>(size), '\0');
    f.seekg(0);
    f.read(s.data(), size);
    s.resize(static_cast<size_t>(f.gcount()));
    return s;
}

// Spaces, tabs and line ends off both ends.
inline std::string trim(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return std::string();
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

// Calls f(line) for each line of `text`, in order, without its line break (\n or \r\n). Empty lines are passed too.
template <class F>
void forEachLine(const std::string& text, F&& f) {
    size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        size_t len = end - at;
        if (len && text[at + len - 1] == '\r') len--;
        f(text.substr(at, len));
        at = end + 1;
    }
}

// Calls f(key, value) for each `key = value` line of an ini text, in order. Blank lines, lines starting with #, and
// lines with no = or no key are skipped. Key and value are trimmed; a value runs to the end of its line, whatever its
// length, and may hold = and # (a URL, an API key).
template <class F>
void forEachSetting(const std::string& text, F&& f) {
    forEachLine(text, [&f](const std::string& raw) {
        const std::string line = trim(raw);
        if (line.empty() || line[0] == '#') return;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return;
        const std::string key = trim(line.substr(0, eq));
        if (!key.empty()) f(key, trim(line.substr(eq + 1)));
    });
}

// Calls f(key, words) for each "<hex key> <words>" line of a table, in order. Lines starting with #, and lines with no
// words or a key of 0, are skipped; the words are trimmed.
template <class F>
void forEachKeyed(const std::string& text, F&& f) {
    forEachLine(text, [&f](const std::string& raw) {
        const std::string line = trim(raw);
        if (line.empty() || line[0] == '#') return;
        const size_t sp = line.find_first_of(" \t");
        if (sp == std::string::npos) return;
        const unsigned long long key = strtoull(line.c_str(), nullptr, 16);
        const std::string words = trim(line.substr(sp));
        if (key && !words.empty()) f(key, words);
    });
}

// A table file (forEachKeyed) as a map, keys cast to K (uint32_t for 8 hex digits, uint64_t for 16); a later line wins.
// Empty when the file is missing.
template <class K>
std::unordered_map<K, std::string> readKeyed(const std::wstring& path) {
    std::unordered_map<K, std::string> m;
    forEachKeyed(readFile(path), [&m](unsigned long long k, const std::string& words) { m[static_cast<K>(k)] = words; });
    return m;
}

}  // namespace textfile
