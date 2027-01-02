// The model's part of a turn: the request that carries the scene so far, and the answers that come back (kept for the
// turn, dropped when late).
#pragma once

#include <windows.h>

#include <string>

#include "choices.h"
#include "llm.h"
#include "npc.h"

namespace model {

inline ULONGLONG g_llmDownUntil;  // no server: don't ask before then

// Sends the turn to the model: the scene so far, then the reply you picked from the menu. The answer is awaited in
// turn::stepTurn. The NPC answers in free words unless its voice cannot be spoken (then a recorded line).
void askModel(npc::Watch& w, const choices::Offer& o, ULONGLONG now);
// The same for words you said aloud.
void askSpoken(npc::Watch& w, const std::string& words, ULONGLONG now);
// The NPC speaks first: `message` (initiative::openingMessage) is what the model is told instead of a line of yours. False when the model
// cannot be asked (off, down, too few lines). The answer is awaited in turn::stepTurn as for any turn.
bool askOpening(npc::Watch& w, const std::string& message, ULONGLONG now);
// True when NPCs speak free words in a generic voice (or as subtitles): the mod has no voice data of the game (no
// VoiceCity.voices.txt: nobody can be told from anybody else) and generic_voices=1. The old rule (the NPC's own voice or a
// recorded line) applies as soon as that data exists.
bool genericVoices();
// translate_speech: asks for `words` in English (translate.h), on a queue of its own so that neither request drops the
// other. False when the model cannot be asked (off, or down).
bool askTranslation(const std::string& words, ULONGLONG now);
// True once that request is over, with its English in `english` ("": none came, `why` says why) and how long it took.
bool takeTranslation(std::string& english, std::string& why, double& ms);
// Takes the model's finished requests.
void drainModel();

}  // namespace model
