// A dialogue turn: you spoke (LT+RT) or fired a reply of the LT menu, and the NPC answers once you are done speaking and
// the model has answered (or had its time). The model's replies then carry the LT menu's two slots.
#pragma once

#include <windows.h>

#include <string>

#include "choices.h"
#include "llm.h"
#include "npc.h"
#include "speech.h"

namespace turn {

inline constexpr ULONGLONG kReplyMinMs = 350, kYouStartMs = 1200, kReplyMaxMs = 6000;
inline constexpr ULONGLONG kSceneKeepMs = 6000;  // a conversation outlives the sight of its NPC by this much

struct Turn {
    bool active = false;
    Entity npc;
    int number = 0, from = 0, slot = 0;
    choices::Offer offer;
    speech::Said you;
    std::string youName;  // your line as the model knows it
    std::string spoken;   // what you said aloud, when this turn is a spoken one (the microphone), as the model is told it
    std::string original;     // your words as heard, when `spoken` is their translation (translate_speech)
    bool translating = false;  // the translation is awaited: the model has not been asked about the turn yet
    ULONGLONG at = 0, youDoneAt = 0;
    bool youHeard = false;  // your speech was seen playing
    uint64_t llmId = 0;     // the model's request for this turn (0: not asked)
    bool llmDone = false;
    llm::Result llm;
    std::string request;        // the body sent to the model (kept while the conversation log is on: the pass log has it)
    bool streaming = false;    // the model's answer is read as it comes, its free words spoken in pieces
    size_t sayAt = 0;           // how far into those words the pieces have gone
    int pieces = 0;             // spoken so far
    std::string streamedPrefix; // the words of the pieces
    std::string overheard;      // what the model was told was said around the NPC (overhear=1), told again after a miss
    std::string news;           // what the model was told had changed ("[Now: ...]"), for the conversation log
    bool opening = false;       // the NPC speaks first (initiative.h): nothing was said by you, and a miss of the model says nothing
};
inline Turn g_turn;
// The NPC of the conversation in progress (the last one you spoke to or answered), or none. The scene ends, and the LT menu
// with it, when it is no longer the one you face.
inline Entity g_sceneNpc;

// A reply from the LT menu fired: you say your line to the NPC (the model's pick, else one of the label's lines) and the
// model is asked.
void choose(npc::Watch& w, int slot, ULONGLONG now);
// You spoke into the microphone and the server understood `words`: the NPC you face answers, the model deciding (a
// recorded line, or words of its own).
void spoke(npc::Watch& w, const std::string& words, ULONGLONG now);
// The NPC speaks first (speak_first, arrival): it faces you and the model writes its opening line. False (nothing done) when a turn or a
// scene is on, or the model cannot be asked. `arrival`: it walked up to you; else it noticed you.
bool open(npc::Watch& w, bool arrival, ULONGLONG now);
// Every frame: the model's answers are collected, free words spoken as they stream in, a pending act done once the NPC
// is quiet, and the turn answered when it is due (the model's answer, else the script's), then logged.
void stepTurn(ULONGLONG now);

}  // namespace turn
