// The scripted dialogue: the states an NPC moves between, and the choice a slot carries (the model's, else the
// current state's). The tables themselves are in choices.cpp, in one translation unit, so their order is the
// order they are written in: a choice copies its two line lists.
//
// A line list holds context names, or #hex for a context known only by the full hash heard when it played
// (from your character, on the game's own Greet and Taunt). A name ending in _male or _female is said only to
// an NPC of that sex. Which lines a voice has is asked at the moment: a list is a wish list. Yours come from
// your character's repertoire (256 contexts for this one), plus the lines heard from it on the game's own
// menu, which the repertoire check doesn't show.
#pragma once

#include <string>
#include <vector>

#include "npc.h"

namespace choices {

using Lines = std::vector<const char*>;

// A choice on a slot: the model's (a label, and the line it picked for you), else the dialogue state's.
struct Offer {
    const char* label = "";
    uint32_t hash = 0;
    std::string line;              // the model's name for your line ("" for the dialogue state's choice)
    const Lines* say = nullptr;    // your lines tried after it (or instead)
    const Lines* reply = nullptr;  // the NPC's lines, should the model miss the turn
    int next = npc::kStart;        // the dialogue state after it
    bool model = false;
};

// The dialogue state that stands for a mood the model gave, for a turn the model misses.
int stateOfMood(const std::string& mood);
Offer offerOf(const Entity& npc, int slot);
std::string choicesOf(const Entity& npc);  // "the model's" or "state start", for the log
const char* stateName(int state);          // "start", "friendly", "warm", ... for the log

}  // namespace choices
