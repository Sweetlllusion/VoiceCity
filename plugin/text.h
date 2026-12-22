// The game's string hash, and the shape of a line's name: a context name, or #hex for a line whose name is
// unknown (one heard from a voice on the game's own menu); a speaker's name matched to a character's. Nothing here
// calls the game.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace text {

// The game's one-at-a-time hash of a lower-case name, without the final mix (`joaatPartial`) and with it
// (`joaat`). Speech contexts are asked for and played by the partial hash; a playing line is reported by
// the full one. A few contexts also answer to the full hash.
constexpr uint32_t joaatPartial(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10;
        h ^= h >> 6;
    }
    return h;
}
constexpr uint32_t joaat(const char* s) {
    uint32_t h = joaatPartial(s);
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
// The final mix undone: the partial hash of a full one (each of its three steps is invertible).
constexpr uint32_t unmix(uint32_t h) {
    h *= 0x3FFF8001u;  // the inverse of * 32769 (h += h << 15)
    h ^= (h >> 11) ^ (h >> 22);
    return h * 0x38E38E39u;  // the inverse of * 9 (h += h << 3)
}
static_assert(unmix(joaat("greet_friendly_male")) == joaatPartial("greet_friendly_male"), "unmix");

// The full hash of a line, and the hash it is asked for by.
inline uint32_t fullHash(const char* line) {
    return line[0] == '#' ? static_cast<uint32_t>(strtoul(line + 1, nullptr, 16)) : joaat(line);
}
inline uint32_t speechHash(const char* line) { return line[0] == '#' ? unmix(fullHash(line)) : joaatPartial(line); }

// True when s ends with tail ("greet_friendly_male" and "_male").
inline bool endsWith(const char* s, const char* tail) {
    size_t n = strlen(s), t = strlen(tail);
    return n >= t && strcmp(s + n - t, tail) == 0;
}

// True when `shown`, a name a subtitle shows a speaker by, is this character's `name`: the whole name, or its first word
// ("Ann" for "Ann Smith"), whatever the case. Empty names match nothing.
inline bool isNameOf(const std::string& shown, const std::string& name) {
    auto same = [&shown](const std::string& s, size_t n) {
        if (shown.size() != n) return false;
        for (size_t i = 0; i < n; i++)
            if (tolower(static_cast<unsigned char>(shown[i])) != tolower(static_cast<unsigned char>(s[i]))) return false;
        return true;
    };
    if (shown.empty() || name.empty()) return false;
    const size_t sp = name.find(' ');
    return same(name, name.size()) || (sp != std::string::npos && same(name, sp));
}

}  // namespace text
