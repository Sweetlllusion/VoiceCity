// Extra context for the model (extra_context=1 in VoiceCity.llm.ini, OFF by default): the day and month, how hurt the player and the
// NPC look, a fistfight, an explosion nearby. live.cpp reads the numbers from the game (natives of the ViceHook SDK, not yet run in game);
// everything that turns them into sentences is here, with no game calls, and is tested offline (llmtest).
#pragma once

#include <string>
#include <vector>

namespace context {

struct Extra {
    bool read = false;       // the numbers below were read from the game
    int weekday = -1;        // 0 = Sunday ... 6 = Saturday; -1 unknown
    int month = -1;          // 0 = January ... 11; -1 unknown
    int hour = 12;
    int youHealthPct = 100;  // of the maximum
    int npcHealthPct = 100;
    bool youMelee = false;   // the player is in a fistfight
    bool explosionNear = false;
};

struct Sentence {
    std::string key, text, gone;  // as live::Fact: a changed text under the same key is news; `gone` says it ended ("" for none)
};

// "Friday evening", "a Sunday night": the part of the day with the weekday. "" when the weekday is unknown.
std::string whenWords(int weekday, int hour);
// "It is a Friday night in July." ("" when nothing is known)
std::string dateSentence(int weekday, int month, int hour);
// The sentences for what was read (none when `x.read` is false). `you`: the player's name; `youMale`, `npcMale`: for the pronouns.
std::vector<Sentence> sentences(const Extra& x, const std::string& you, bool youMale, bool npcMale);

}  // namespace context
