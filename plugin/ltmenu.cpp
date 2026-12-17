// The LT menu: the group, its two slots, and who fires them.
#include "ltmenu.h"

#include <string>
#include <vector>

#include "choices.h"
#include "config.h"
#include "log.h"
#include "mind.h"
#include "npc.h"

using namespace game;
using namespace npc;

namespace lt {

SlotState readSlot(int id, uint32_t kind) {
    SlotState s;
    s.ready = vh::invoke<bool>(N::IS_INTERACTION_READY, id, false);
    s.inactive = vh::invoke<bool>(N::IS_INTERACTION_INACTIVE, id);
    s.disabled = vh::invoke<bool>(N::IS_INTERACTION_DISABLED, id);
    s.started = vh::invoke<bool>(N::HAS_INTERACTION_TASK_STARTED, id);
    s.completed = vh::invoke<bool>(N::GET_HAS_INTERACTION_BEEN_COMPLETED, id);
    s.active = vh::invoke<bool>(N::GET_LOCAL_PLAYER_INTERACTION_ACTIVE, kind);
    s.input = vh::invoke<int>(N::GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION, id);
    s.hold = vh::invoke<float>(N::GET_LOCAL_PLAYER_HOLD_INTERACTION_PROGRESS, id);
    return s;
}

void dropLt() {
    if (!g_lt.npc.valid()) return;
    if (g_lt.group && vh::invoke<bool>(N::IS_INTERACTION_GROUP_VALID, g_lt.group))
        vh::invoke<void>(N::UNREGISTER_INTERACTION_GROUP, g_lt.group);
    if (g_lt.ambientOff && exists(g_lt.npc)) vh::invoke<void>(N::DISABLE_PED_AMBIENT_INTERACTIONS, g_lt.npc, 0);
    g_lt = LtMenu();
}

void addLt(const Entity& npc) {
    if (g_lt.npc == npc && g_lt.group > 0) {
        refreshLt(npc);
        return;
    }
    dropLt();
    g_lt.npc = npc;  // tried for this NPC, even when refused: no retry every frame
    vh::invoke<void>(N::DISABLE_PED_AMBIENT_INTERACTIONS, npc, 1);
    g_lt.ambientOff = true;
    Vector3 zero;
    g_lt.group = vh::invoke<int>(N::REGISTER_INTERACTION_GROUP, kLtGroup, zero, npc, zero, true, false, 0, false, false);
    if (g_lt.group <= 0) {
        logf("LT menu: the game refused the group for %s", tag(npc).c_str());
        return;
    }
    vh::invoke<void>(N::ADD_INTERACTION_GROUP_FLAG, g_lt.group, kLtGroupFlag);
    for (int i = 0; i < 2; i++) {
        LtSlot& sl = g_lt.slots[i];
        choices::Offer c = choices::offerOf(npc, i);
        sl.label = c.hash, sl.labelText = c.label;
        sl.id = vh::invoke<int>(N::GET_PLAYER_GROUP_OPTION_BY_NAME, g_lt.group, sl.name);
        if (sl.id > 0) {
            for (uint32_t f : kLtOptionFlags) vh::invoke<void>(N::ADD_INTERACTION_OPTION_FLAG, sl.id, f);
            vh::invoke<void>(N::SET_PLAYER_ACTION_PROMPT_LABEL, sl.id, sl.label);
        }
    }
}

void refreshLt(const Entity& npc) {
    if (g_lt.npc != npc || g_lt.group <= 0) return;
    for (int i = 0; i < 2; i++) {
        LtSlot& sl = g_lt.slots[i];
        choices::Offer c = choices::offerOf(npc, i);
        sl.label = c.hash, sl.labelText = c.label;
        if (sl.id > 0) vh::invoke<void>(N::SET_PLAYER_ACTION_PROMPT_LABEL, sl.id, sl.label);
    }
}

// A used slot is disabled by the game: it is granted again, as the game's scripts do (IS_INTERACTION_DISABLED, then
// GRANT_INTERACTION). A fire just after a grant is ignored, should granting itself fire it.
int pollLt(ULONGLONG now) {
    int fired = -1;
    for (int i = 0; i < 2; i++) {
        LtSlot& sl = g_lt.slots[i];
        if (sl.id <= 0) continue;
        SlotState s = readSlot(sl.id, sl.name);
        if (sl.polled && ((s.completed && !sl.st.completed) || (s.started && !sl.st.started) ||
                          (s.hold > 0.99f && sl.st.hold <= 0.99f)) &&
            !(sl.grantedAt && now - sl.grantedAt < 250))
            fired = i;
        if (s.disabled && now - sl.grantedAt >= kRegrantMs) {
            vh::invoke<void>(N::GRANT_INTERACTION, sl.id);
            sl.grantedAt = now;
        }
        sl.st = s;
        sl.polled = true;
    }
    return fired;
}

bool yOnMenu(ULONGLONG now) {
    constexpr int kScanTo = 200000;
    static std::vector<int> ids;
    static ULONGLONG scannedAt = 0;
    static bool logged = false;
    if (!scannedAt || now - scannedAt >= 2000) {
        scannedAt = now;
        LARGE_INTEGER t0, t1, hz;
        QueryPerformanceCounter(&t0);
        ids.clear();
        for (int id = 1; id < kScanTo; id++)
            if (vh::invoke<int>(N::GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION, id) == kInputY) ids.push_back(id);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&hz);
        if (!logged) logged = true, logf("menu: %zu options on Y found among %d interaction ids in %.1f ms", ids.size(), kScanTo,
                                         1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(hz.QuadPart));
    }
    for (int id : ids)
        if (vh::invoke<bool>(N::IS_INTERACTION_READY, id, false) && !vh::invoke<bool>(N::IS_INTERACTION_INACTIVE, id) &&
            !vh::invoke<bool>(N::IS_INTERACTION_DISABLED, id))
            return true;
    return false;
}

}  // namespace lt
