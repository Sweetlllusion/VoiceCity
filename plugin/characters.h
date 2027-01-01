// The story's own characters: peds whose voice is a known character's. Jason and Lucia are built in; the rest are the
// lines of VoiceCity.characters.txt (some 1,600, one for each voice of the game's conversations that has a clip, written
// by tools/build-data/story_dossiers.py; docs/data-files.md). The game scripts own their LT menu, so the mod never
// touches it, but you can talk to them with the talk button like anybody: they know their own name, who they are to
// you, and answer in their own voice. Everyone else is a passer-by with an invented name (voices.cpp, personas), and
// that name is for the model only.
//
// A character is found by its voice (of(), once voices::identify has named it), else by its model (ofModel()): the
// file's "<models>" field, then a small built-in cast (kCast in characters.cpp) for the models the file does not name.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace characters {

struct Character {
    uint32_t voice = 0;     // its voice as voices::identify names it: for a story voice, joaat of its voice name ("cal")
    std::string model;      // for the built-in cast found by model: its model name ("cs_cal"); "" for those found by voice
    std::vector<std::string> models;  // VoiceCity.characters.txt's: the models it is found by when its voice is not read
    std::string name;       // "Lucia"
    std::string persona;    // who it is, for the model: "Lucia, a woman in her thirties: ..."
    std::string relation;   // what it is to the player's character, "{you}" being that name: "{you}'s partner ..."
};

// The story characters the game files name by model (cs_cal, cs_boobie_ike...), found in the world by the ped's model key:
// who they are in the game's own words and what they are to you, and nothing the files do not say. Their private business is
// theirs: ordinary passers-by do not know it (the system prompt says what is common knowledge).
// VoiceCity.characters.txt's own models come first (charline.h), then the built-in cast.
const Character* ofModel(uint64_t modelKey);
// The voice of the VoiceCity.characters.txt character this model is (its "<models>" field), or 0: how a story character is
// known by when the game's memory says nothing of its voice (voices::identify).
uint32_t voiceOfModel(uint64_t modelKey);
// The protagonists (their voices are those the lines file names) and VoiceCity.characters.txt: one character a line,
// "<voice hex>|<name>|<persona>|<relation>|<models>" (charline.h). Call after voices::load().
void load();
// The character this voice is, or null.
const Character* of(uint32_t voice);
// The character a ped is: by its voice, else by its model; or null (a passer-by).
inline const Character* find(uint32_t voice, uint64_t modelKey) {
    const Character* c = of(voice);
    return c ? c : ofModel(modelKey);
}
// The names the speech-to-text should know, and names::correct may repair a word into: the protagonists' and the
// NPC's own (full, and first name). Not every character of the file: some 1,600 names would bury the hint and turn
// every other word into a name.
std::vector<std::string> vocabulary(const std::string& npcName);
// vocabulary() and the built-in cast's names, "Jason, Lucia, Quincy Sims, Cal Hampton, ...", for a recogniser that
// takes a hint (a hint only: a name there is never forced on a word).
std::string hint(const std::string& npcName);

}  // namespace characters
