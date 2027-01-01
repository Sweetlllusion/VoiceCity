// The game as Voice City sees it: the natives it is allowed to call, and the two shapes it reads their
// results into. Everything else here is about the mod, not the game.
#pragma once

#include <cstdint>
#include <cstring>

#include "nativecaller.h"
#include "natives.h"

namespace game {

// Every native Voice City calls is in this game build (checked once at start: a native that is not faults
// inside the game, where a plugin's exception handling never sees it).
inline bool g_nativesOk = true;

inline bool exists(const Entity& e) { return e.valid() && vh::invoke<bool>(N::DOES_ENTITY_EXIST, e); }

// An out parameter gets a generous zeroed buffer: what these natives write is not known for sure.
inline Entity outEntity(bool ok, const uint64_t* buf) {
    Entity e;
    if (ok) e.a = buf[0], e.b = buf[1];
    return e;
}

}  // namespace game
