// The key of the interior you are in, read from the game's own list of interiors. The native that gives it
// (GET_INTERIOR_LOCATION_AND_NAMEHASH) faults inside the game's native lock on an id the list no longer holds, and may
// hang the game, so it is never called: this reads the same list through ViceHook's memRead, which cannot crash, and
// gives nothing when anything does not add up. The list's pattern and layout are those ViceMenu reads
// (menu/pages/teleport.cpp in https://github.com/0x000NULL/vicehook, MIT). No game, no network: the memory is read
// through a function the caller gives.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>

namespace interiorpool {

// The code that finds an interior by its id: the rel32 at +6 of the match leads to the pointer to the list.
constexpr const char* kPattern = "C1 E8 08 4C 8B 0D ? ? ? ? 4D 8B 51 28 45 8B 14 82";

struct Interior {
    uint64_t key = 0;   // archetype hash << 32 | float bits of its Z: what VoiceCity.places.txt is keyed by
    uint64_t name = 0;  // the name64 of its engine name (nm04_clt_3_gf)
};

// Where the pointer to the list is, from the pattern's match; 0 when the match cannot be read.
template <class Read>
uintptr_t listPointer(uintptr_t match, Read read) {
    int32_t rel = 0;
    if (!match || !read(match + 6, &rel, sizeof(rel))) return 0;
    return match + 10 + static_cast<intptr_t>(rel);
}

// The interior `id` names: (index << 8) | generation. False when the list cannot be read, or no longer holds that id.
// `read(address, out, size)` answers false for memory that is not there.
template <class Read>
bool find(uintptr_t listPtr, int id, Read read, Interior& out) {
    struct {
        uintptr_t entries;
        uint32_t entrySize, count;
    } head{};
    uintptr_t list = 0, words = 0;
    uint32_t mask = 0, word = 0;
    if (!listPtr || id <= 0 || !read(listPtr, &list, sizeof(list)) || !list) return false;
    if (!read(list, &head, sizeof(head)) || !read(list + 0x28, &words, sizeof(words)) ||
        !read(list + 0x30, &mask, sizeof(mask)))
        return false;
    const uint32_t index = static_cast<uint32_t>(id) >> 8;
    if (!head.entries || !words || head.entrySize < 0x118 || head.count > 65536 || index >= head.count) return false;
    // in use, and still the interior that id was made for
    if (!read(words + index * sizeof(word), &word, sizeof(word)) || (~word & mask) ||
        ((word >> 24) & 0x7F) != (static_cast<uint32_t>(id) & 0xFF))
        return false;
    const uintptr_t entry = head.entries + static_cast<size_t>(index) * head.entrySize;
    Interior in;
    if (!read(entry + 0x28, &in.key, sizeof(in.key)) || !read(entry + 0x110, &in.name, sizeof(in.name))) return false;
    out = in;
    return true;
}

// What VoiceCity.places.txt says of `key`. Without a line of that very key: of the lines with the same height (the
// key's low half), when they all say the same; else nothing.
inline std::string placeFor(const std::unordered_map<uint64_t, std::string>& places, uint64_t key) {
    const auto exact = places.find(key);
    if (exact != places.end()) return exact->second;
    const uint32_t z = static_cast<uint32_t>(key);
    if (!z) return "";
    std::string words;
    for (const auto& [k, v] : places) {
        if (static_cast<uint32_t>(k) != z) continue;
        if (!words.empty() && words != v) return "";
        words = v;
    }
    return words;
}

}  // namespace interiorpool
