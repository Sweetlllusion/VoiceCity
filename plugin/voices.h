// Whose voice an NPC has, and what its takes say. The game plays a context's take N when asked for variation N
// (measured: the recordings of takes 1, 2 and 3 came back in that order), so once the NPC's voice is known and
// the take is chosen here, the words of the line are known: that is what the subtitles show.
//
// The voice is found by its repertoire: VoiceCity.voices.txt names ~290 probe contexts and, for each of the
// 1,014 voices, which of them it has; asking the ped DOES_CONTEXT_EXIST_FOR_THIS_PED for the probes tells which
// voice it is (the game gives the voice no getter). Voices with the same repertoire (twins) cannot be told apart
// that way: the game's own record of the ped's voice, read from its memory (pedvoice.h, build 1.0.2.1 only), says
// which twin it is; without it such an NPC is given one of them (SET_AMBIENT_VOICE_NAME) so that its words are
// known. VoiceCity.lines.txt holds the text of every take of the contexts the dialogue uses, made by
// speech-to-text from the game's own audio.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "game.h"

namespace voices {

struct Take {
    int take;         // the variation to ask for (1...)
    int ms;           // how long the recording runs
    std::string text;
};

struct Id {
    uint32_t voice = 0;   // the voice of the index; 0: unknown
    int candidates = 0;   // voices with this repertoire (1: certain)
    int distance = 0;     // probes the best voice differs in (0: an exact match)
    bool pinned = false;  // the ped was given `voice`
    bool genderWrong = false;  // every candidate is a known voice of the other sex: the clone would cross genders
    // Known, not guessed from the probes: the game's own record of the ped's voice named `voice` (pedvoice.h), or
    // `voice` is a story voice found by one of identify()'s routes (it has a clip, and no repertoire to probe).
    bool read = false;
};

// Certainly this ped's own voice: read from the game, or one candidate and not one probe off. A pin (an ambiguous or
// inexact match) is a guess, and a clone of a guess is another person's voice — free words need certainty, a recorded
// line does not.
inline bool certain(const Id& id) { return id.voice != 0 && (id.read || (id.candidates == 1 && id.distance == 0)); }

struct Settings {
    bool subtitles = true;  // show the words of the lines the mod plays
    bool pin = true;        // give an NPC whose voice is ambiguous one of the candidates, so its words are known
    bool readVoice = true;  // read the ped's voice from the game's memory to tell twins apart (pedvoice.h)
};
inline Settings g_settings;

// Once, at startup, from the mods folder: the settings (VoiceCity.voice.ini), the voice profiles and twins, the voices'
// sexes, the index of repertoires (VoiceCity.voices.txt), the lines (VoiceCity.lines.txt) and the story voices with a clip.
void load();
bool ready();  // the index was found: identify() can answer

// The ped's voice (asked once, then remembered while the ped exists). `pin`: set the voice of an ambiguous ped.
// A story character's voice (one of the game's conversations, with a clip) is found by what the game's memory holds,
// else by the voice name a mission gave the ped (gamelines::voiceGiven), else by its model (characters::voiceOfModel).
Id identify(const Entity& ped, bool pin);
// Forgets what identify() found for this ped, so that the next call looks again (a mission has just named its voice).
void forget(const Entity& ped);
// The label of a voice of the game's conversations that has a clip ("cal"), or "". A voice the game files leave unnamed
// (its clip labelled by its hash) gives the name VoiceCity.characters.txt gives it instead.
std::string storyLabel(uint32_t voice);
// Who a voice is, as a key that stays the same for one person from ped to ped: the lowest of the voices the probes
// cannot tell from it (same repertoire mask). identify() gives an ambiguous ped one of those twins by its handle, so
// the same NPC met again as a new ped may come back as another twin when the game's record can't be read; this key
// does not change. The voice itself when the index does not know it, 0 for 0. (The game has no native getter for a
// ped's voice: the native named GET_AMBIENT_VOICE_NAME_HASH in the native tables makes a new engine object for the
// ped at every call and returns its address, a different number each time; natives.h.)
uint32_t speaker(uint32_t voice);
// What is already known of the ped's voice (never asks the game, never gives the ped a voice): for the player, whose
// voice is set by `assume` from the protagonists' voices that VoiceCity.lines.txt names.
Id known(const Entity& ped);
// VoiceCity.personas.txt: a persona written for a voice ("Ray, a bartender in his fifties: dry, watchful"), "" when
// the file has none. The takes a voice was recorded for say who it is, so it is written once per voice and every ped
// that voice is given to shares it.
std::string personaOf(uint32_t voice);
// What VoiceCity.voiceprofiles.jsonl measured of a voice, as words ("in their forties, gang member, drug dealer"), "" when it
// has no profile. The age is good to a decade, so only the decade is given.
std::string factsOf(uint32_t voice);
// The protagonists' story voices as VoiceCity.lines.txt names them ("player male|female <voice hex>"), or 0.
uint32_t playerVoice(bool male);
// Tells the module which voice a ped has (an experiment gave it one by hand).
void assume(const Entity& ped, uint32_t voice);
// The takes of `ctx` (a context name) in `voice`, or null.
const std::vector<Take>* takes(uint32_t voice, const std::string& ctx);
// One of the takes: the one least recently said by this voice.
const Take* pick(uint32_t voice, const std::string& ctx);

}  // namespace voices
