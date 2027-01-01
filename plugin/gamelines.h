// What the game's own conversations say: the words of the subtitles the game shows (a mission's lines, a story
// character's), taken as its subtitle renderer is handed them, each given to its speaker. The model is told what an NPC
// said in such an exchange, and with whom, instead of only that it had one.
//
// Needs ViceHook 0.27 or later (gameFn "uilog.subtitle.add" and hookInstall, looked up so an older ViceHook still loads
// the plugin). Two functions are hooked, the add and the add with a speaker (0x1F0 after it), each only when its first
// bytes are those of the build studied. Lines the mod hands the same renderer itself (subtitle.h) are not taken.
//
// A line of the game's conversations comes with the key of its speaker's name in the game's text tables (not a voice).
// VoiceCity.speakers.txt names the keys of the characters the mod knows (tools/build-data/speaker_names.py): the line goes
// to your character, or to the ped near you that is that character (by the voice a conversation gave it, or its own). A
// key with no name goes to the ped speaking as its line shows, and is that ped's once two of its lines agree. A key is
// free again after two minutes without a line: an unnamed stranger's word ("Local") serves the next encounter's too. A
// line with no speaker goes to the ped speaking as it shows. The words are those of the game's language: a
// French game's subtitles are French, although the characters speak English.
//
// The conversations the game's scripts set up are watched too (nativeWatch): CREATE_NEW_SCRIPTED_CONVERSATION and the
// current line are logged for the research; ADD_PED_TO_CONVERSATION gives a ped a voice (a name, or in build 1.0.2.1 its
// hash), the id of a story voice (voiceGiven), so voices::identify plays a mission's character in the voice the mission
// gives it, and with its brief. They are the "game conversation:" lines of VoiceCity.log, with the voice the game holds for
// each speaker. The missions' start and end are not asked for: ViceHook's check for them stalls the game's frame
// (gamelines.cpp).
//
// Up to 2026-12-22, no subtitle of the game's own conversations was taken in play (no "game line:" in VoiceCity.log), with
// the game's subtitles on and a mission's lines on screen: they go through the renderer's add with a speaker
// (AddSubtitleSpeaker), which is hooked too since then. The first conversation read that way (two story characters on a
// stoop, ten lines) gave each speaker one key throughout; the ped speaking as a line showed was the wrong one for one line
// of ten, where the two voices overlapped.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "game.h"

namespace gamelines {

struct Line {
    std::string text;      // the words, the markup taken out
    std::string name;      // the speaker's name: the subtitle's ("Steve: ..."), else its name key's; else ""
    Entity speaker;        // the ped that said it; none when nobody near was found
    bool you = false;      // the speaker was your character
    ULONGLONG at = 0;
    uint32_t nameKey = 0;  // the key of the speaker's name a line of the game's conversations came with, else 0
};

// The hook and the watchers, from the script fiber at start. `module`: this plugin, for hookInstall.
void start(HMODULE module);
// The lines taken since the last frame, given to their speakers. Every frame, from the script fiber.
void tick(const Entity& me, ULONGLONG now);
// The game's lines of the exchanges `e` took part in during the last `withinMs`, oldest first: its own and the others'
// said around them (within a minute of one of its own).
std::vector<Line> linesWith(const Entity& e, ULONGLONG now, ULONGLONG withinMs = 10 * 60 * 1000);
// Every line of the last `withinMs` whoever was in the exchange, oldest first.
std::vector<Line> linesSince(ULONGLONG now, ULONGLONG withinMs);
// Lines the hook has taken since start (0 while it is not in place).
size_t taken();
// The voice a mission gave this ped in one of the game's conversations (ADD_PED_TO_CONVERSATION's voice: the id of that
// voice among the game's conversations), when it has a clip; else 0. voices::identify puts it first.
uint32_t voiceGiven(const Entity& e);

}  // namespace gamelines
