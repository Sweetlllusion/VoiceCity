// What the language model knows of an NPC and of you: the NPC's persona and mood (kept between scenes), the
// notes of earlier ones, and the lines your character's voice has.
#pragma once

#include <string>

#include "director.h"
#include "npc.h"

namespace mind {

inline dlg::You g_you;      // you, for the model
inline Entity g_youFor;     // the character g_you was made for

void makeYou(const Ped& me);
void ensureMind(npc::Watch& w, ULONGLONG now);
// A scene ends when the LT menu leaves the NPC: it goes to the NPC's memory, and the next one starts afresh.
void endScene(const Entity& npc);
// The model's name for a line you said (the line itself when none fits).
std::string youNameOf(const std::string& said);

}  // namespace mind
