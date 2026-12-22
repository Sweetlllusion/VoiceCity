// The watched NPCs: who is one, what its speech is doing, and what the game remembers of you.
#include "npc.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <algorithm>

#include "config.h"
#include "log.h"
#include "respawn.h"
#include "voices.h"

using namespace game;
using namespace npc;

namespace npc {

constexpr DWORD kPriorMs = 600000;  // the memories reported when an NPC starts being watched

static int g_nextNumber = 1;  // the number in "NPC #N"

Watch* find(const Entity& e) {
    for (auto& w : g_watched)
        if (w.e == e) return &w;
    return nullptr;
}

std::string tag(const Entity& e) {
    for (auto& w : g_watched)
        if (w.e == e) return "NPC #" + std::to_string(w.number);
    char b[48];
    snprintf(b, sizeof(b), "entity %llx", static_cast<unsigned long long>(e.b));
    return b;
}

Memory& memoryOf(const Entity& e) {
    for (auto& m : g_memories)
        if (m.e == e) return m;
    if (g_memories.size() >= kMaxMemories) g_memories.erase(g_memories.begin());
    g_memories.push_back(Memory());
    g_memories.back().e = e;
    return g_memories.back();
}

static std::vector<std::pair<Entity, uint32_t>> g_recordOf;

uint32_t recordIdOf(const Entity& e) {
    for (auto& p : g_recordOf)
        if (p.first == e) return p.second;
    return 0;
}

void linkRecord(const Entity& e, uint32_t id) {
    for (auto& p : g_recordOf)
        if (p.first == e) {
            p.second = id;
            return;
        }
    g_recordOf.push_back({e, id});
    if (g_recordOf.size() > 300) g_recordOf.erase(g_recordOf.begin());
}

void watch(const Entity& e, const char*, ULONGLONG now) {
    if (Watch* w = find(e)) {
        w->seen = now;
        return;
    }
    if (g_watched.size() >= kMaxWatched) {  // drop the least recently seen
        size_t oldest = 0;
        for (size_t i = 1; i < g_watched.size(); i++)
            if (g_watched[i].seen < g_watched[oldest].seen) oldest = i;
        g_watched.erase(g_watched.begin() + static_cast<long>(oldest));
    }
    Watch w;
    w.e = e;
    w.number = g_nextNumber++;
    w.seen = now;
    w.personality = vh::invoke<uint32_t>(N::GET_PED_PERSONALITY, e);
    w.male = g_nativesOk && vh::invoke<bool>(N::IS_PED_MALE, e);
    w.model = vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, e);
    const voices::Id vid = voices::identify(e, false);
    w.voice = vid.voice;  // its own voice, if the index knows it: the persona is keyed by it
    w.voiceOtherSex = vid.genderWrong;
    w.speaker = voices::speaker(w.voice);  // the key a long-term record of this person is found by
    // A scripted ped (a mission's, a shop's, a story character: the game's scripts own it) is not an ambient one: it may carry
    // LT options of its own, which our menu must not replace (it can still be talked to). Measured: an ambient bar NPC is no mission entity and has no script;
    // a ped a script spawned is both. Peds this mod spawned for tests do not count.
    bool mine = std::find(g_spawned.begin(), g_spawned.end(), e) != g_spawned.end();
    bool mission = vh::invoke<bool>(N::IS_ENTITY_A_MISSION_ENTITY, e);
    uint32_t script = vh::invoke<uint32_t>(N::GET_ENTITY_SCRIPT, e);
    if (!mine && (mission || script)) w.special = true, w.specialWhy = mission ? "a mission entity" : "owned by a script";
    for (uint64_t m : g_llmCfg.specialModels)
        if (m == w.model) w.special = true, w.specialWhy = "its model is in special_models";
    for (int t = 0; t < kMemoryTypes; t++)
        if (vh::invoke<bool>(N::GET_PED_HAS_INTERACTED_WITH_PLAYER, e, 0, t, kPriorMs)) {
            if (auto it = g_mem.find(t); it != g_mem.end()) w.prior.push_back(it->second);
        }
    // What it was saying just before it was watched: the game remembers a ped's last played line, so the model opens
    // with that even when the ped has not spoken since ("you were heard saying: listening_bored").
    {
        uint32_t last = vh::invoke<uint32_t>(N::GET_LAST_PLAYED_SPEECH_FOR_PED, e);
        uint32_t playing = vh::invoke<uint32_t>(N::GET_PLAYING_SPEECH_CONTEXT, e);
        if (playing) w.heard.push_back(playing);
        if (last && last != playing) w.heard.push_back(last);
    }
    // The moment: the clock, whether it is a cop or a gang member, what it holds, in a car or indoors.
    w.facts = scene::of(e);
    logf("NPC #%d watched: %s, voice %08x (speaker %08x)%s", w.number, w.male ? "male" : "female", w.voice, w.speaker,
         w.special ? (std::string(", its LT menu is the game's: ") + w.specialWhy).c_str() : "");
    g_watched.push_back(w);
    respawn::onWatched(g_watched.back(), now);  // its roster record, if long-term memory is on
}

void revoice(const Entity& e) {
    Watch* w = find(e);
    if (!w) return;
    const voices::Id vid = voices::identify(e, false);
    if (vid.voice == w->voice) return;
    logf("voices: NPC #%d now has voice %08x (was %08x)", w->number, vid.voice, w->voice);
    w->voice = vid.voice, w->voiceOtherSex = vid.genderWrong, w->speaker = voices::speaker(w->voice);
    // A persona drawn from the old voice, before anything was said under it, gives way to the new voice's.
    Memory& mem = memoryOf(e);
    if (mem.scenes.empty() && !w->mindReady) mem.persona.clear();
}

void speechOf(const Entity& e, Speech& s, const std::string&, std::vector<uint32_t>* heard) {
    uint32_t playing = vh::invoke<uint32_t>(N::GET_PLAYING_SPEECH_CONTEXT, e);
    // What it said on its own, for the model: the last few contexts, most recent last.
    if (heard && playing != s.playing && playing && (heard->empty() || heard->back() != playing)) {
        heard->push_back(playing);
        if (heard->size() > 5) heard->erase(heard->begin());
    }
    s.playing = playing;
}

std::string nameOf(const Entity& e) {
    std::string p;
    for (auto& m : g_memories)
        if (m.e == e) p = m.persona;
    size_t comma = p.find(',');
    if (comma == std::string::npos || comma > 36 || p.empty() || !isupper(static_cast<unsigned char>(p[0]))) return std::string();
    return p.substr(0, comma);
}

}  // namespace npc
