// The words of the game's own ambient lines. What a passer-by says by itself (a greeting, a remark, a retort) has no
// subtitle in the game; this module shows one, and tells the model what an NPC said before you spoke to it.
//
// VoiceCity.ambient.txt (tools/build-data/make_lines.py --ambient: the game's own subtitle text for about 60% of the takes,
// which it keeps but never shows, and a transcription for the rest) gives the words of each context whose takes all say the
// same thing, and each take's own words where they differ. The game picks the take of an ambient line itself. Its natives
// do not say which, so by default only a context whose takes agree is shown, and the ped's voice must be certain
// (voices::certain): a guessed voice says other words. With exact_lines=1 and ViceHook's pedSpeech (0.39 or later), the
// recording's name tells the take (ambientfile::recordedTake) and the recording's voice, so contexts whose takes differ
// are shown too. A line the mod asked for itself has its own subtitle (speech.h), a line of a conversation of the game's
// has the game's, and a scene NPC's mouth lines are silent: none of those is shown.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "ambientfile.h"
#include "game.h"

namespace ambient {

struct Settings {
    // ambient_subtitles: show the words of the game's own ambient lines, in grey. Off, they are not shown, and the model is
    // told them all the same. VoiceCity.llm.ini's (the launcher's Settings tab) comes first; VoiceCity.voice.ini's, where
    // it was before, is read only when llm.ini does not set it (`subtitlesSet`).
    bool subtitles = true;
    bool subtitlesSet = false;
    float range = 20.f;     // VoiceCity.voice.ini ambient_range: metres from you; a line said farther off is not heard
    // ambient_subtitle_range: only lines said this near you get a subtitle; the model still hears up to `range`. 0: as far
    // as `range`.
    float subtitleRange = 0.f;
    // VoiceCity.voice.ini speech_probe: log what ViceHook's pedSpeech says of each line started near you (ViceHook 0.39
    // or later), beside what the mod itself knows, and the take its recording is. It changes nothing.
    bool probe = false;
    // VoiceCity.voice.ini exact_lines: ask ViceHook's pedSpeech which recording each line plays, for that take's own
    // words. Without pedSpeech it changes nothing.
    bool exactLines = false;
};
inline Settings g_settings;

// Starts reading VoiceCity.ambient.txt (ambientfile.h) on a thread of its own (it is large): words() knows nothing until
// it is read. Read whether the subtitles are shown or not: the model is told the words either way.
void load();
// A reload is coming: the reading stops (the thread keeps the module loaded until it has).
void shutdown();
// What a context says in a voice. `ms`: how long its longest take runs.
using Words = ambientfile::Words;
// The words of context `ctx` (the hash the game reports for it) in `voice`, when they are certain; empty otherwise.
// A context the voice has in a version for each sex ("..._male") is found from its plain name. `take`, when it is known
// which one plays, gives that take's own words even when the context's takes differ.
Words words(uint32_t voice, uint32_t ctx, bool male, int take = 0);
// Looks for ambient lines starting around `me` and shows their words. Every frame, from the script fiber.
void tick(const Entity& me, ULONGLONG now);
// The speech probe (speech_probe): the "ped speech:" lines of the log. Every frame, from the script fiber.
void probe(const Entity& me, ULONGLONG now);


// A line of the game's a ped near you was heard saying, for the model to know what is being said around an NPC.
struct Said {
    Entity ped;
    std::string words;  // certain words only
    bool male = false;
    ULONGLONG at = 0;  // when it started
};
// The lines of the last `withinMs`, oldest first. Kept whether the subtitles are shown or not.
std::vector<Said> recent(ULONGLONG now, ULONGLONG withinMs);

}  // namespace ambient
