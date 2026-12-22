// The words of the game's own ambient lines. What a passer-by says by itself (a greeting, a remark, a retort) has no
// subtitle in the game; this module shows one, and tells the model what an NPC said before you spoke to it.
//
// ViceVersa.ambient.txt (tools/build-data/make_lines.py --ambient: the game's own subtitle text for about 60% of the takes,
// which it keeps but never shows, and a transcription for the rest) gives the words of each context whose takes all say the
// same thing, and each take's own words where they differ. The game picks the take of an ambient line itself: when
// pedvoice::line can read which (and the ped's voice with it), that take's words are shown; otherwise only a context whose
// takes agree is, and the ped's voice must be certain (voices::certain): a guessed voice says other words. A line the mod
// asked for itself has its own subtitle (speech.h), a line of a conversation of the game's has the game's, and a scene
// NPC's mouth lines are silent: none of those is shown.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "ambientfile.h"
#include "game.h"

namespace ambient {

struct Settings {
    bool subtitles = true;  // ViceVersa.voice.ini ambient_subtitles: show the words of the game's own ambient lines
    float range = 20.f;     // ambient_range: metres from you; a line said farther off is not shown
};
inline Settings g_settings;

// Starts reading ViceVersa.ambient.txt (ambientfile.h) on a thread of its own (it is large): words() knows nothing until
// it is read.
void load();
// A reload is coming: the reading stops (the thread keeps the module loaded until it has).
void shutdown();
// What a context says in a voice. `ms`: how long its longest take runs.
using Words = ambientfile::Words;
// The words of context `ctx` (the hash the game reports for it) in `voice`, when they are certain; empty otherwise.
// A context the voice has in a version for each sex ("..._male") is found from its plain name. `take`, when the game
// said which one it plays (pedvoice::line), gives that take's own words even when the context's takes differ.
Words words(uint32_t voice, uint32_t ctx, bool male, int take = 0);
// Looks for ambient lines starting around `me` and shows their words. Every frame, from the script fiber.
void tick(const Entity& me, ULONGLONG now);

}  // namespace ambient
