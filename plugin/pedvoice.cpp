// See pedvoice.h.
#include "pedvoice.h"

#include <cstring>
#include <iterator>

#include "game.h"  // and ViceHook's main.h: getGameBase, getGameVersion
#include "log.h"

namespace pedvoice {

namespace {

constexpr uint32_t kBuild = 1794606036;  // getGameVersion() of Xbox Series 1.0.2.1

// Game image offsets, build 1.0.2.1.
constexpr uint32_t kNativeLock = 0xAAD44E0;  // the lock natives' handlers hold (re-entrant, by thread)
constexpr uint32_t kLock = 0x4B40;           // takes it (the emulator layer detours this one: it is called, not checked)
constexpr uint32_t kUnlock = 0x4D9DAB0;      // gives it back
constexpr uint32_t kPedOf = 0x526E340;       // (const Entity*) -> the ped, null when the entity is none
constexpr uint32_t kComponent = 0xA60AF0;    // (ped, 8) -> its speech component
constexpr uint32_t kHolderSlot = 0x48;       // speech component's vtable: () -> its voice holder
constexpr uint32_t kVoiceRecord = 0x20;      // voice holder: the voice's metadata record
constexpr uint32_t kManagers = 0x764E3A0;    // metadata managers; the first is the audio's

// The code all of that comes from, as FNV-1a of its bytes in the build studied (handler prologues left out: a
// native trace detours them). If any differs the game is another build or patched there, and nothing is called.
struct Check {
    uint32_t rva, len;
    uint64_t fnv;
    const char* what;
};
const Check kChecks[] = {
    {0x4BF3590, 0x66, 0xD025D42DB92F42BEull, "DOES_CONTEXT_EXIST_FOR_THIS_PED's handler: lock, ped, voice check, unlock"},
    {0x4C0C390, 0x4E, 0x1DC78D7A559A41E1ull, "the voice check: component 8, its holder"},
    {0x4D9DAB0, 0x12, 0x28435B8A3EBBFE57ull, "the unlock"},
    {0x526E340, 0x2D, 0xB00D922F83F7CB81ull, "the ped of an entity"},
    {0xA60AF0, 0x19, 0x6C021520D1976D50ull, "a ped's component"},
    {0x2A94950, 0x64, 0xFC4D87BFABB1E5F7ull, "the voice store: holder +0x20"},
    {0x4DDB100, 0x0F, 0x20F92E3554BF64FEull, "the metadata managers"},
    {0x4DD3390, 0x4D, 0x3752CE87A0C82E05ull, "a metadata chunk's records"},
    {0x4E7E340, 0x31, 0xE3583167DE873BDAull, "a name's record offset"},
    {0x4E7E380, 0x29, 0x46B72014B2961207ull, "a chunk's name table"},
    {0x4E7E3B0, 0x3B, 0x962070287531ABF4ull, "the name table's pairs"},
};

enum class State { Unchecked, On, Off };
State g_state = State::Unchecked;
uint8_t* g_base = nullptr;

uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

void check() {
    g_state = State::Off;
    const uint32_t build = getGameVersion();
    g_base = static_cast<uint8_t*>(getGameBase());
    if (build != kBuild || !g_base) {
        logf("voices: the game's own voice of a ped is not read: game build %u, read for %u only", build, kBuild);
        return;
    }
    for (const Check& c : kChecks) {
        uint8_t buf[0x100];
        if (c.len > sizeof(buf) || !peek(reinterpret_cast<uint64_t>(g_base) + c.rva, buf, c.len) ||
            fnv(buf, c.len) != c.fnv) {
            logf("voices: the game's own voice of a ped is not read: the game's code differs at +0x%X (%s)", c.rva, c.what);
            return;
        }
    }
    g_state = State::On;
    logf("voices: the game's own voice of a ped is read (build 1.0.2.1, %zu code checks passed)", std::size(kChecks));
}

using LockFn = void (*)(void*);
using PedOfFn = void* (*)(const void*);
using ComponentFn = void* (*)(void*, int);
using HolderFn = void* (*)(void*);

// What the handler does before it asks the voice, then the holder's record: 0 when the ped has none.
uint64_t heldRecord(const Entity& ped, DWORD& fault) {
    void* lock = g_base + kNativeLock;
    Entity e = ped;  // the resolver gets a copy, as the handler gives it one
    bool locked = false;
    uint64_t rec = 0;
    __try {
        reinterpret_cast<LockFn>(g_base + kLock)(lock);
        locked = true;
        if (void* p = reinterpret_cast<PedOfFn>(g_base + kPedOf)(&e))
            if (void* comp = reinterpret_cast<ComponentFn>(g_base + kComponent)(p, 8)) {
                void** vtable = *static_cast<void***>(comp);
                if (void* holder = reinterpret_cast<HolderFn>(vtable[kHolderSlot / 8])(comp))
                    rec = *reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(holder) + kVoiceRecord);
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fault = GetExceptionCode();
        rec = 0;
    }
    if (locked) {
        __try {
            reinterpret_cast<LockFn>(g_base + kUnlock)(lock);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (!fault) fault = GetExceptionCode();
        }
    }
    return rec;
}

}  // namespace

bool usable() {
    if (g_state == State::Unchecked) check();
    return g_state == State::On;
}

Held read(const Entity& ped) {
    Held h;
    if (!ped.a || !usable()) return h;  // the handler resolves no entity whose first cell is 0, nor does this
    DWORD fault = 0;
    h.record = heldRecord(ped, fault);
    if (fault) {
        g_state = State::Off;  // once is enough: nothing is called again this session
        logf("voices: reading a ped's voice faulted (0x%08X): not read again this session", static_cast<unsigned>(fault));
        return Held();
    }
    h.asked = true;
    uint64_t manager = 0;
    if (h.record && peek(reinterpret_cast<uint64_t>(g_base) + kManagers, &manager, 8) && manager) {
        peek(h.record, &h.type, 4);
        h.names = namesOf(manager, h.record);
    }
    return h;
}

}  // namespace pedvoice
