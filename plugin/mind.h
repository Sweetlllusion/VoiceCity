// What the language model knows of an NPC and of you: the NPC's persona and mood (kept between scenes), the
// notes of earlier ones, and the lines your character's voice has.
#pragma once

#include <string>

#include "director.h"
#include "npc.h"

namespace mind {

inline dlg::You g_you;      // you, for the model
inline Entity g_youFor;     // the character g_you was made for

// g_you for your character: its name, and the lines of its voice the model may pick.
void makeYou(const Ped& me);
// At the start of a scene (once until endScene): w.mind gets who the NPC is, the moment and what it said before you
// spoke, what it remembers, and the lines its voice has. The scene is numbered and written to the conversation log.
void ensureMind(npc::Watch& w, ULONGLONG now);
// A scene ends when the LT menu leaves the NPC: it goes to the NPC's memory, and the next one starts afresh.
void endScene(const Entity& npc);
// overhear=1: what was said around the NPC (overheard.h) that the talk does not hold yet, to put before a turn's message;
// "" when nobody else was heard.
std::string overheardAround(npc::Watch& w, ULONGLONG now);
// The model's name for a line you said (the line itself when none fits).
std::string youNameOf(const std::string& said);

}  // namespace mind
