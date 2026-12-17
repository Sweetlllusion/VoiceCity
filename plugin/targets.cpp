// The lock-on target, and the closest NPC in front of you on foot.
#include "targets.h"

#include <cstring>

using namespace game;

namespace targets {

Sources readSources(int player) {
    Sources s;
    uint64_t buf[16] = {};
    s.e[kLockSource] = outEntity(
        vh::invoke<bool>(N::GET_PLAYER_INTERACTION_TARGET_ENTITY, player, reinterpret_cast<uint64_t>(buf), false, false),
        buf);
    return s;
}

// The closest living human within kNearRadius of a point kNearAhead in front of you: up to about 4 m ahead.
// You stand just outside the circle, so you are never the answer.
Entity inFront(const Ped& me) {
    if (!g_nativesOk || !vh::invoke<bool>(N::IS_PED_ON_FOOT, me)) return Entity();
    Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    Vector3 f = vh::invoke<Vector3>(N::GET_ENTITY_FORWARD_VECTOR, me);
    Vector3 c;
    c.x = p.x + f.x * kNearAhead, c.y = p.y + f.y * kNearAhead, c.z = p.z;
    uint64_t buf[8] = {};
    Entity e = outEntity(vh::invoke<bool>(N::GET_CLOSEST_PED, c, kNearRadius, true, true, reinterpret_cast<uint64_t>(buf),
                                          true, true, true, true),
                         buf);
    if (!e.valid() || e == me || !vh::invoke<bool>(N::IS_PED_HUMAN, e) || vh::invoke<bool>(N::IS_PED_DEAD_OR_DYING, e, true))
        return Entity();
    return e;
}

}  // namespace targets
