// The LT menu: the lock-on group the game's missions give a ped (0x797C52B2), its two slots carrying the replies the
// player can go on with. It exists only during a conversation that started by talking (the Y button): until then the NPC has
// the game's own menu, untouched, and when the conversation ends the group is removed and the game's menu is back.
// The slots are relabelled in place after each turn, and a used one is granted again, as the game's scripts do.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "game.h"

namespace lt {

constexpr uint32_t kLtGroup = 0x797C52B2u;
constexpr uint32_t kLtGroupFlag = 0x67A1A88Du;                      // as the mission with the most dialogue choices
constexpr uint32_t kLtOptionFlags[] = {0x06AA2329u, 0x3D0F04AFu};  // the same mission's two flags on each slot
constexpr ULONGLONG kRegrantMs = 400;  // a used slot still disabled is granted again this often
constexpr ULONGLONG kKeepMs = 1500;    // the menu outlives its NPC's last sighting by this much

// An interaction's state, as the game reports it: the two slots are interactions like any other.
struct SlotState {
    bool ready = false, inactive = false, disabled = false, started = false, completed = false, active = false;
    int input = 0;
    float hold = 0;
    bool operator!=(const SlotState& o) const {
        return ready != o.ready || inactive != o.inactive || disabled != o.disabled || started != o.started ||
               completed != o.completed || active != o.active || input != o.input ||
               (hold > 0.01f) != (o.hold > 0.01f) || (hold > 0.99f) != (o.hold > 0.99f);
    }
};
SlotState readSlot(int id, uint32_t kind);

struct LtSlot {
    const char* what;
    uint32_t name;           // slot name (GET_PLAYER_GROUP_OPTION_BY_NAME)
    uint32_t label = 0;      // text label
    const char* labelText = "";
    int id = 0;
    SlotState st;
    bool polled = false;
    ULONGLONG grantedAt = 0;  // last GRANT_INTERACTION
};
struct LtMenu {
    int group = 0;
    Entity npc;
    bool ambientOff = false;  // DISABLE_PED_AMBIENT_INTERACTIONS(npc, 1) was called
    LtSlot slots[2] = {{"slot Greet (A)", 0xFA7CD27Fu}, {"slot Taunt (X)", 0x7C4E820Au}};
};
inline LtMenu g_lt;

// The game gets its own menu back.
void dropLt();
// Puts the menu on the NPC (the game's own is replaced) with the NPC's current choices, or relabels it when it is there.
void addLt(const Entity& npc);
// The slots take the NPC's current choices, relabelled in place.
void refreshLt(const Entity& npc);
// Returns the slot that fired this frame (0: A, 1: X), or -1.
int pollLt(ULONGLONG now);

// The game's input name for Y on a lock-on menu (INPUT_INTERACT_LOCKON_Y; A is ..._POS and X ..._NEG, found by hashing the
// names of RDR2's interaction inputs): what GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION says of an option on Y.
constexpr int kInputY = 162081675;
// Does the menu on screen hold an option on Y (one that is ready: LT is held and the NPC the game locked on has one)? Then Y
// is that option's button, not the talk button. The options' ids are found by scanning the interaction ids (scanTick); this
// asks only the ids found, the last whole pass's and the one under way's: a few calls.
bool yOnMenu(ULONGLONG now);
// The scan for yOnMenu, every frame from the script fiber: while `wanted` (a scripted NPC is locked on: only its menu is
// the game's, so only it can have an option on Y), a pass over the interaction ids goes on for 2 ms of the frame, and is
// begun again 8 s after the last one ended. A pass took one frame up to 2026-12-21 (4 ms); on 2026-12-22 the same ids cost
// the game 1.3 s in one frame, so it is spread: a pass then takes some 10 s of lock-on.
void scanTick(ULONGLONG now, bool wanted);
// A whole pass has ended (yOnMenu knows every option on Y there was then).
bool scanWhole();

}  // namespace lt
