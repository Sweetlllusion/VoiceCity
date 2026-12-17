// Which NPC the game names as your target: the lock-on target, and the closest NPC in front of you on foot.
// Only these two ever named a ped in play; other natives that were tried named nobody in play.
#pragma once

#include <windows.h>

#include "game.h"

namespace targets {

struct Sources {
    static constexpr int kCount = 2;
    Entity e[kCount];
};
inline const char* const kSourceNames[Sources::kCount] = {"interaction-target", "in front"};
constexpr int kLockSource = 0;  // interaction-target: follows the lock-on
constexpr int kNearSource = 1;  // the closest NPC in front of you, on foot
constexpr float kNearAhead = 2.0f, kNearRadius = 1.9f;  // the search circle: you are just outside it
constexpr ULONGLONG kNearSettleMs = 250;  // the NPC in front must stay so long before it counts

Sources readSources(int player);
Entity inFront(const Ped& me);

}  // namespace targets
