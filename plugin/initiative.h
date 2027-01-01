// An NPC that speaks first. Two features, both OFF by default (VoiceCity.llm.ini), both only for an NPC the mod already knows:
//
//   speak_first=1   a passer-by with a roster record (long_term_memory=1) who stands where it was met, or a respawned one, may open the
//                   conversation when you come near: it turns to you and says an opening line (the model writes it, with what it
//                   remembers of you). Rare: a chance (speak_first_chance_percent) once per NPC per speak_first_cooldown_minutes.
//   arrival=1       a respawned NPC (respawn_npcs=1) does not just wander: it walks up to you and opens the conversation.
//
// This file is the rules, with no game calls (tested offline in llmtest): who may speak first and when, how an arriving NPC's walk ends,
// and the words the model is told. The game side is approach.cpp.
#pragma once

#include <windows.h>

#include <cstdint>
#include <map>
#include <string>

namespace initiative {

struct Settings {
    bool arrival = false;
    bool speakFirst = false;
    int chancePercent = 15;       // the chance, once per cooldown, that a known NPC in range speaks first
    int cooldownMinutes = 10;     // per NPC (record): it is not considered again before this
    int globalCooldownMinutes = 3;  // between any two openings
    int maxDistance = 14;         // metres: a known NPC farther than this is not considered
    int openDistance = 6;         // an arriving NPC opens once this close
    int arrivalMaxSeconds = 150;  // an arriving NPC that has not reached you by then gives up and wanders
};
inline Settings g_settings;

// What is known of the world when an NPC might speak first (the game side fills it in).
struct Situation {
    bool youOnFoot = true, youWanted = false, youAiming = false, youBusy = false;  // youBusy: talking, in a menu, a scene going on
    bool npcOnFoot = true, npcSpecial = false, npcBusy = false;                      // npcBusy: in a fight, fleeing, on a call, seated
    float dist = 0;               // metres
};

// When each NPC was last considered, and when anyone last spoke first (GetTickCount64 milliseconds).
struct Ledger {
    std::map<uint32_t, ULONGLONG> rolled;
    ULONGLONG lastOpen = 0;
};

enum class Verdict { Yes, TooFar, NotNow, Cooldown, Chance, Off };
const char* name(Verdict v);

// May this NPC (roster record `record`) speak first now? `roll` is a number 0..99 drawn by the caller. A "no" because of the cooldown
// or the chance counts as the NPC having been considered (it is not asked again for the cooldown); a "no" because of the situation does not.
Verdict mayOpen(const Settings& s, Ledger& l, uint32_t record, const Situation& sit, ULONGLONG now, int roll);
// The NPC opened: the global cooldown starts.
void opened(Ledger& l, uint32_t record, ULONGLONG now);

// How an arriving NPC's walk to you goes on.
enum class Walk { Keep, Open, GiveUp };
Walk arrivalStep(const Settings& s, float dist, ULONGLONG elapsedMs, bool youBusy);

// What the model is told when the NPC speaks first: "[Now: ...] <the opening rules>". `arrival`: it came to you; else it noticed you.
std::string openingMessage(const std::string& you, bool youMale, bool arrival, const std::string& rules);

}  // namespace initiative
