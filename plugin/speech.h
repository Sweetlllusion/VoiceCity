// The lines: which contexts a voice has, and how one is asked for (plain, then with you as the listener, then
// with each speech params preset). Nothing here knows what a choice is.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include "choices.h"
#include "npc.h"

namespace speech {

// PLAY_PED_AMBIENT_SPEECH_NATIVE's parameters, as the game reads them (offsets from the struct): +0x08 the
// context name as a script string object, or +0x10 its hash; +0x14 a voice hash (0: the ped's own); +0x18 a
// variation (> 0 to choose one); +0x1C a speech params preset hash; +0x20 a mode; +0x2C a listener entity;
// flags from +0x3C. All zero but the context: the ped's own voice, the game's choices.
bool playSpeech(const Entity& ped, uint32_t context, uint32_t params, const Entity& listener, int variation = 0);
// The mod asked `ped` for a line in the last few seconds (playSpeech): what it says now is the mod's, with the mod's subtitle.
bool askedRecently(const Entity& ped, ULONGLONG now);
// The ped says a take of a context only for its mouth (its voice is at volume 0 then, the caller's job): plain, else forced.
bool playForMouth(const Entity& ped, uint32_t context, int take);
// The hash ped's voice knows this line by (the partial one, else the full one), or 0.
uint32_t contextOf(const Entity& ped, const char* line);

struct Said {
    bool ok = false;
    std::string line, how, tried;  // tried: the lines refused before it
    int variation = 0;             // the take asked for (0: the game's choice)
    std::string text;              // what the take says, when its voice and take are known
    int ms = 0;                    // how long it runs
};
// ped says one of `lines`: of those its voice has (and that suit the listener's sex, toMale 1 or 0; -1 any),
// the least recently said, then the first; a refused one gives way to the next. With `unchecked`, lines the
// voice doesn't show are tried too (your character says lines on the game's menu that its repertoire doesn't
// show). Each line tried is marked said at `turn`, so that a refused one goes to the back.
Said sayFrom(const Entity& ped, const choices::Lines& lines, int toMale, const Entity& listener,
             std::unordered_map<uint32_t, int>& saidAt, int turn, bool unchecked);
// ped says a line the model named: the variant for the listener's sex first (toMale 1 or 0; -1: none), then
// the line itself, asked even when the voice's list doesn't show it (as your menu lines).
Said sayNamed(const Entity& ped, const std::string& line, int toMale, const Entity& listener, int variation = 0);

}  // namespace speech
