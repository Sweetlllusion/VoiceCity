// See pedvoice.h.
#include "pedvoice.h"

#include <cctype>
#include <cstdio>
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

// The ped's speech component and its voice holder, reached as heldRecord() does: false after a fault.
bool reach(const Entity& ped, uint64_t& compOut, uint64_t& holderOut, DWORD& fault) {
    void* lock = g_base + kNativeLock;
    Entity e = ped;
    bool locked = false;
    compOut = holderOut = 0;
    __try {
        reinterpret_cast<LockFn>(g_base + kLock)(lock);
        locked = true;
        if (void* p = reinterpret_cast<PedOfFn>(g_base + kPedOf)(&e))
            if (void* comp = reinterpret_cast<ComponentFn>(g_base + kComponent)(p, 8)) {
                compOut = reinterpret_cast<uint64_t>(comp);
                void** vtable = *static_cast<void***>(comp);
                holderOut = reinterpret_cast<uint64_t>(reinterpret_cast<HolderFn>(vtable[kHolderSlot / 8])(comp));
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fault = GetExceptionCode();
    }
    if (locked) {
        __try {
            reinterpret_cast<LockFn>(g_base + kUnlock)(lock);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (!fault) fault = GetExceptionCode();
        }
    }
    return !fault;
}

// The request of a line, build 1.0.2.1 (game+0x2A9D2E0).
constexpr uint32_t kReqLabel = 0x28, kReqVoice = 0x118, kReqCtx = 0x130, kReqVariation = 0x154;

uint32_t finish(uint32_t h) {  // the end of joaat: a partial hash made whole
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}
uint32_t labelOf(uint32_t voice, uint32_t ctxFull, uint32_t variation) {  // as the game makes it, with "%X_%02d"
    char s[24];
    const int n = snprintf(s, sizeof(s), "%X_%02u", voice == ctxFull ? voice : voice ^ ctxFull, variation);
    uint32_t h = 0;
    for (int i = 0; i < n; i++) {
        h += static_cast<unsigned char>(tolower(static_cast<unsigned char>(s[i])));
        h += h << 10;
        h ^= h >> 6;
    }
    return finish(h);
}

// Whether `p` is the request of a line of context `ctx` (partial hash, as the natives give it); `out` then says what it holds.
bool looksLine(uint64_t p, uint32_t ctx, Line& out) {
    if (p < 0x10000 || p > 0x7FFFFFFFFFFFull || (p & 7)) return false;
    uint32_t c = 0, v = 0, var = 0, lab = 0;
    if (!peek(p + kReqCtx, &c, 4) || (c != ctx && c != finish(ctx))) return false;
    if (!peek(p + kReqVoice, &v, 4) || !v) return false;
    if (!peek(p + kReqVariation, &var, 4) || var < 1 || var > 99) return false;
    peek(p + kReqLabel, &lab, 4);
    out.found = true;
    out.voice = v;
    out.variation = var;
    out.label = lab;
    out.labelOk = lab && lab == labelOf(v, c == ctx ? finish(ctx) : c, var);
    return true;
}

// Where the request was found: from the component (0) or the holder (1), at +off1, then +off2 (-1: not followed).
struct Path {
    int base = -1, off1 = -1, off2 = -1;
};
Path g_linePath;
int g_lineLooks = 0, g_lineMisses = 0;
constexpr int kLooks = 12;  // lines looked through before giving up for the session

uint64_t at(uint64_t p, int off) {
    uint64_t q = 0;
    return off < 0 ? p : (peek(p + off, &q, 8) ? q : 0);
}

// A label made of other values than the request's: the game played another voice's or context's take in its place (a
// redirect), whose words the request's own don't give. Not used.
int g_redirects = 0;
Line trusted(const Line& l) {
    if (!l.found || l.labelOk || !l.label) return l;
    if (++g_redirects <= 5 || g_redirects % 100 == 0)
        logf("ambient: a line's label is not its request's voice, context and take (%d times): its words are not shown", g_redirects);
    return Line();
}

bool search(uint64_t base, uint32_t ctx, Path& path, Line& out) {
    if (looksLine(base, ctx, out)) return path.off1 = -1, true;
    for (int o1 = 0; o1 < 0x1000; o1 += 8) {
        const uint64_t q = at(base, o1);
        if (q < 0x10000 || q > 0x7FFFFFFFFFFFull || (q & 7)) continue;
        if (looksLine(q, ctx, out)) return path.off1 = o1, path.off2 = -1, true;
        for (int o2 = 0; o2 < 0x200; o2 += 8) {
            const uint64_t r = at(q, o2);
            if (r && looksLine(r, ctx, out)) return path.off1 = o1, path.off2 = o2, true;
        }
    }
    return false;
}

}  // namespace

Line line(const Entity& ped, uint32_t ctx) {
    Line out;
    if (!ctx || !ped.a || !usable()) return out;
    if (g_linePath.base < 0 && g_lineLooks >= kLooks) return out;
    uint64_t comp = 0, holder = 0;
    DWORD fault = 0;
    if (!reach(ped, comp, holder, fault)) {
        g_state = State::Off;
        logf("voices: reaching a ped's speech component faulted (0x%08X): not read again this session", static_cast<unsigned>(fault));
        return out;
    }
    if (!comp) return out;
    if (g_linePath.base >= 0) {  // known: follow it
        const uint64_t base = g_linePath.base ? holder : comp;
        if (looksLine(at(at(base, g_linePath.off1), g_linePath.off2), ctx, out)) return trusted(out);
        if (++g_lineMisses <= 5 || g_lineMisses % 100 == 0)
            logf("ambient: the line's request was not where it was found before (%d times)", g_lineMisses);
        return Line();
    }
    g_lineLooks++;
    const ULONGLONG t0 = GetTickCount64();
    Path p;
    for (int b = 0; b < 2 && !out.found; b++) {
        const uint64_t base = b ? holder : comp;
        if (base && search(base, ctx, p, out)) p.base = b;
    }
    if (out.found) {
        // The context matched, 32 bits, and the take is plausible: the path is kept, and checked so again at each line.
        g_linePath = p;
        char where[64];
        snprintf(where, sizeof(where), "%s+0x%X", p.base ? "the voice holder" : "the speech component", p.off1 < 0 ? 0 : p.off1);
        if (p.off2 >= 0) snprintf(where + strlen(where), sizeof(where) - strlen(where), " then +0x%X", p.off2);
        logf("ambient: the game's request of a line found at %s: voice %08x, take %u, label %08x (%s), %llu ms", where, out.voice,
             out.variation, out.label, out.labelOk ? "the one they make" : (out.label ? "not the one they make" : "not made yet"),
             static_cast<unsigned long long>(GetTickCount64() - t0));
    } else {
        logf("ambient: the game's request of a line (context %08x) not found near the ped's speech component (look %d of %d, %llu ms)",
             ctx, g_lineLooks, kLooks, static_cast<unsigned long long>(GetTickCount64() - t0));
    }
    return trusted(out);
}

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
