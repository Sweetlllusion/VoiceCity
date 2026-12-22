// A ped's voice as the game holds it. The repertoire probes (voices.h) cannot tell twins apart: voices with the
// same contexts, about a third of the index, are different people with the same lines. The game itself knows which
// one a ped has, and has no native that says it, so it is read: a ped's speech component keeps a voice holder whose
// +0x20 points at the voice's record in the audio metadata, the record SET_AMBIENT_VOICE_NAME and the game's own
// voice choice store there alike. A record is named by the table of its metadata chunk: the voice's name hash, the
// one SET_AMBIENT_VOICE_NAME takes and the index uses.
//
// Reaching the holder calls the three functions DOES_CONTEXT_EXIST_FOR_THIS_PED's handler calls, in its order and
// under its lock; the rest is reads. All of it is for build 1.0.2.1 (Xbox Series) only and checked first: the code it
// relies on must be the code studied, byte for byte, or nothing is called. Measured in that build, in a running game:
// 871 of the index's 1,014 voices had a loaded record; no two shared one (twins included), and each record's table named
// it back with its own name and no other.
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

#include <windows.h>

struct Entity;

namespace pedvoice {

// The audio metadata, as build 1.0.2.1 lays it out (its lookup by name: game+0x4E7E1B0, +0x4E7E3B0, +0x4DD3390).
// The manager holds an array of chunks, one per loaded metadata file; a chunk holds its records and a table of
// {name hash, record offset} pairs (in buckets by the hash's low byte, sorted inside each).
namespace meta {
constexpr uint32_t kChunks = 0x58;      // manager: the chunk array
constexpr uint32_t kChunkCount = 0x60;  // manager: their number, 16 bits
constexpr uint32_t kChunkSize = 0xF8;
constexpr uint32_t kData = 0x10;       // chunk: where its records start
constexpr uint32_t kDataSize = 0x18;   // chunk: their size, 32 bits
constexpr uint32_t kNameCount = 0x1C;  // chunk: the pairs, 32 bits
constexpr uint32_t kNames = 0x28;      // chunk: the pairs
constexpr uint32_t kLoaded = 0xF1;     // chunk: 1 when it is loaded
}  // namespace meta

// Copies n bytes of memory; false (and nothing copied for sure) when it can't be read.
inline bool peek(uint64_t addr, void* out, size_t n) {
    if (!addr) return false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(addr), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The names of the metadata record at `rec`: the chunk whose records hold it (the last first, as the lookup
// searches), then every pair of its table with that offset. Empty when no loaded chunk holds it or no name points
// at it. Reads only.
inline std::vector<uint32_t> namesOf(uint64_t manager, uint64_t rec) {
    std::vector<uint32_t> names;
    uint64_t chunks = 0;
    uint16_t count = 0;
    if (!rec || !peek(manager + meta::kChunks, &chunks, 8) || !peek(manager + meta::kChunkCount, &count, 2)) return names;
    for (uint32_t i = count; i-- > 0;) {
        uint8_t c[meta::kChunkSize];
        if (!peek(chunks + uint64_t(i) * meta::kChunkSize, c, sizeof(c))) return names;
        uint64_t data = 0, table = 0;
        uint32_t size = 0, n = 0;
        memcpy(&data, c + meta::kData, 8);
        memcpy(&size, c + meta::kDataSize, 4);
        memcpy(&n, c + meta::kNameCount, 4);
        memcpy(&table, c + meta::kNames, 8);
        if (c[meta::kLoaded] != 1 || rec < data || rec - data >= size) continue;
        const uint32_t offset = static_cast<uint32_t>(rec - data);
        static uint32_t pairs[2 * 4096];
        for (uint32_t j = 0; j < n; j += 4096) {
            const uint32_t k = n - j < 4096 ? n - j : 4096;
            if (!peek(table + uint64_t(j) * 8, pairs, size_t(k) * 8)) return names;
            for (uint32_t t = 0; t < k; t++)
                if (pairs[2 * t + 1] == offset) names.push_back(pairs[2 * t]);
        }
        return names;  // only this chunk holds it
    }
    return names;
}

// What the game holds for a ped.
struct Held {
    bool asked = false;            // the game was asked: build and code checked, no fault
    uint64_t record = 0;           // the voice record the ped holds; 0: none
    uint32_t type = 0;             // the record's type (0x1F: a voice)
    std::vector<uint32_t> names;   // the names of that record (one, in the build measured)
};

// The ped's voice record and its names. From a script fiber only (it calls into the game). Nothing when this game
// build or its code isn't the one studied, or after a fault: the first call checks and logs why.
Held read(const Entity& ped);
// Whether read() can ask the game (checks on the first call).
bool usable();

// The line a ped is saying, as the game's request for it holds it. Build 1.0.2.1 makes an ambient line's subtitle label
// from that request (game+0x2A9D2E0): voice at +0x118, context at +0x130, take (variation) at +0x154, and keeps the
// label's hash at +0x28, "%X_%02d" of voice ^ joaat(context) and the take. That label is how the game's text tables hold
// the words of each take (tools/build-data/game_text.py). Where the request hangs from the ped was not studied: the first
// lines look for it near the ped's speech component (two pointers deep), check it by its label, and log what they found.
// Not yet seen in a running game.
struct Line {
    bool found = false;
    uint32_t voice = 0;      // the voice the take is said in
    uint32_t variation = 0;  // the take, from 1
    uint32_t label = 0;      // the label hash the request holds (0: not made yet)
    bool labelOk = false;    // it is the one its voice, context and take make
};
// `ctx`: what GET_PLAYING_SPEECH_CONTEXT says the ped is saying. From a script fiber only; reads only, after the calls
// read() makes. Nothing found when read() can't ask the game, or when no request was found the first times.
Line line(const Entity& ped, uint32_t ctx);

}  // namespace pedvoice
