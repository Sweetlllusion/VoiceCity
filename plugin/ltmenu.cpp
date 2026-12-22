// The LT menu: the group, its two slots, and who fires them.
#include "ltmenu.h"

#include <algorithm>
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

namespace {

// The scan for the options on Y, a pass over ids 1 to kScanTo, as many as 2 ms of a frame allow. What
// GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION costs varies a thousandfold (more interactions about, it seems; ViceHook's own
// part of a call is a few lookups): 200,000 ids took 4 ms in the sessions up to 2026-12-21, and 358 and 1,277 ms on
// 2026-12-22, in one frame (the game froze that long on a press of Y at a mission's character). The log says what a pass
// cost (once in five minutes) and which ids it found, to narrow the range later.
constexpr int kScanTo = 200000;
constexpr double kBudgetMs = 2.0;      // of each frame, while a scan is wanted
constexpr ULONGLONG kRescanMs = 8000;  // a pass older than this is begun again while wanted
struct Scan {
    int next = 0;                  // the next id to ask; 0: no pass under way
    std::vector<int> found;        // the pass under way's options on Y so far
    std::vector<int> last;         // the last whole pass's
    ULONGLONG begunAt = 0, lastAt = 0;
    double callMs = 0;             // the pass under way's time in calls
    int frames = 0, passes = 0;
    ULONGLONG loggedAt = 0;
};
Scan g_scan;

double msSince(const LARGE_INTEGER& t0) {
    LARGE_INTEGER t1, hz;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&hz);
    return 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(hz.QuadPart);
}

bool ready(int id) {
    return vh::invoke<bool>(N::IS_INTERACTION_READY, id, false) && !vh::invoke<bool>(N::IS_INTERACTION_INACTIVE, id) &&
           !vh::invoke<bool>(N::IS_INTERACTION_DISABLED, id);
}

}  // namespace

void scanTick(ULONGLONG now, bool wanted) {
    Scan& s = g_scan;
    if (!wanted) return;  // a pass under way waits, and goes on when it is wanted again
    if (!s.next) {
        if (s.lastAt && now - s.lastAt < kRescanMs) return;
        s.next = 1, s.found.clear(), s.begunAt = now, s.callMs = 0, s.frames = 0;
    }
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    s.frames++;
    while (s.next < kScanTo) {
        const int end = (std::min)(s.next + 64, kScanTo);  // the clock is read every 64 ids
        for (; s.next < end; s.next++)
            if (vh::invoke<int>(N::GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION, s.next) == kInputY) s.found.push_back(s.next);
        if (msSince(t0) >= kBudgetMs) break;
    }
    s.callMs += msSince(t0);
    if (s.next < kScanTo) return;
    s.last.swap(s.found), s.found.clear(), s.lastAt = now, s.next = 0, s.passes++;
    if (!s.loggedAt || now - s.loggedAt >= 5 * 60 * 1000) {  // the first pass, then one in five minutes at most
        s.loggedAt = now;
        std::string ids;
        for (size_t i = 0; i < s.last.size() && i < 8; i++) ids += (i ? ", " : " (") + std::to_string(s.last[i]);
        if (!s.last.empty()) ids += s.last.size() > 8 ? ", ...)" : ")";
        logf("menu: %zu options on Y among %d interaction ids%s: %.0f ms of calls over %d frames, %.0f s (%.2f us an id; pass %d)",
             s.last.size(), kScanTo, ids.c_str(), s.callMs, s.frames, static_cast<double>(now - s.begunAt) / 1000.0,
             1000.0 * s.callMs / kScanTo, s.passes);
    }
}

bool yOnMenu(ULONGLONG) {
    for (int id : g_scan.last)
        if (ready(id)) return true;
    for (int id : g_scan.found)
        if (ready(id)) return true;
    return false;
}

bool scanWhole() { return g_scan.lastAt != 0; }

}  // namespace lt
