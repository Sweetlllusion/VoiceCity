// The game side of the roster (roster.h): linking a watched ped to its record, collecting the places people stand, and (with
// respawn_npcs=1) bringing back an NPC you once talked with for a long time. OFF unless VoiceCity.llm.ini says so: with both
// switches at 0 every function here returns at once.
//
// A respawn is rare and polite: only on foot, not wanted, not in a conversation, one at a time, at a spot out of your view between
// respawn_min_distance and respawn_max_distance metres away that the roster has seen an ordinary person stand at (preferring the
// NPC's own street, an hour its kind of person is about). The ped is made with ViceHook's spawnPed from the record's model key,
// given the record's voice and persona, and sent wandering; when you meet it, the model is told it is a chance meeting and what
// it remembers of you. It is let go (to the game) once far away, or after twenty minutes unless you are talking to it.
// Everything that calls the game is unverified in play: look for the `respawn:` and `roster:` log lines.
#pragma once

#include <windows.h>

#include "game.h"
#include "npc.h"

namespace respawn {

// A ped has just been watched: link it to its record (a respawned one, or one standing where a record was made with the same model
// and voice), and remember the place it stands. No-op with long_term_memory=0.
void onWatched(npc::Watch& w, ULONGLONG now);
// Every frame: lets respawned peds go, saves the roster now and then, and now and then brings someone back.
void tick(ULONGLONG now);
// This ped was brought back by the mod.
bool isRespawned(const Entity& e);

}  // namespace respawn
