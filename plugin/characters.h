// The story's own characters: peds whose voice is a known character's (Jason, Lucia, and any added to
// ViceVersa.characters.txt). The game scripts own their LT menu, so the mod never touches it, but you can talk to them
// with the talk button like anybody: they know their own name, who they are to you, and answer in their own voice.
// Everyone else is a passer-by with an invented name (voices.cpp, personas), and that name is for the model only.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace characters {

struct Character {
    uint32_t voice = 0;     // the repertoire id of its voice (as voices::identify names it)
    std::string model;      // for the cast found by model: its model name ("cs_cal"); "" for those found by voice
    std::string name;       // "Lucia"
    std::string persona;    // who it is, for the model: "Lucia, a woman in her thirties: ..."
    std::string relation;   // what it is to the player's character, "{you}" being that name: "{you}'s partner ..."
};

// The story characters the game files name by model (cs_cal, cs_boobie_ike...), found in the world by the ped's model key:
// who they are in the game's own words and what they are to you, and nothing the files do not say. Their private business is
// theirs: ordinary passers-by do not know it (the system prompt says what is common knowledge).
const Character* ofModel(uint64_t modelKey);
// The protagonists (their voices are those the lines file names) and ViceVersa.characters.txt: one character a line,
// "<voice hex>|<name>|<persona>|<relation>". Call after voices::load().
void load();
// The character this voice is, or null.
const Character* of(uint32_t voice);
// The names the speech-to-text should know: every character's, plus the NPC's own (first name and full).
std::vector<std::string> vocabulary(const std::string& npcName);
// "Jason, Lucia, Quincy Sims" for a recogniser that takes a hint.
std::string hint(const std::string& npcName);

}  // namespace characters
