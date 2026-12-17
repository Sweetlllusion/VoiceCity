// The game side of initiative.h: an NPC that knows you speaks first (speak_first=1), and a respawned NPC that walks up to you
// (arrival=1). Both OFF by default; with both off every function here returns at once. Nothing in here has been run in the game:
// the calls are the ones actor.cpp makes for the `follow` act (TASK_FOLLOW_TO_OFFSET_OF_ENTITY, as ViceNET runs it) and the nearby-ped
// list live.cpp already reads. The log lines to look for start with `initiative:`.
#pragma once

#include <windows.h>

#include "game.h"

namespace approach {

// A respawned ped (respawn.cpp) is to walk up to you and speak: it is sent now, and followed until it opens or gives up.
void arrive(const Entity& ped, uint32_t record, ULONGLONG now);
// Every frame: moves the arriving ones along, and now and then looks at who is near for one that may speak first.
void tick(ULONGLONG now);
// How many NPCs are walking up to you (for the log).
size_t walking();

}  // namespace approach
