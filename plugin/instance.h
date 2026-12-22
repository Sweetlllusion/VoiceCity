// One live copy of the plugin per game.
//
// ViceHook loads its plugins from copies (%TEMP%\ViceHook\<pid>-<n>\), so the .asi in the mods folder stays free to rebuild.
// A loader that also loads every .asi of the mods folder itself (larp-more-better, unless LARP_PLUGIN_HOST=ViceHook.dll) maps the
// original as well: Windows sees two different DLLs, both register a script, and every NPC is asked, voiced and logged twice.
// Each copy states its claim in DllMain (one at a time: the loader lock); the copy ViceHook made beats one loaded in place
// (Insert reloads it). Between two copies ViceHook made, one of a later load (a reload) beats one of an earlier load; else,
// between two of the same kind, the first one stays. The others stand aside: their script ends at once.
// The claim lives in the process's environment, with the process id, so a variable a child process inherits means nothing.
//
// A reload (Insert) ends every plugin's script, frees the plugins, then loads them all again as a new load. The running copy
// gives its claim up in ViceHook's unload handler (viceversa.cpp), not in DLL_PROCESS_DETACH: its threads hold the DLL (hold)
// until they end, so the detach may come seconds after the next copy has loaded. Insert itself never reaches a plugin's
// keyboard handler: ViceHook keeps its own keys. Up to 2026-12-22 the audio thread waited for a stop that only the detach
// sent, so a reload left the old copy mapped with its script ended and its claim kept, and every new copy stood aside: no
// mod at all until the game was restarted. A claim of an earlier load now loses to the reload's copy whatever kept it.
#pragma once

#include <windows.h>

#include <string>

namespace instance {

constexpr int kInPlace = 1;       // loaded straight from the mods folder (by the game's loader, or by ViceHook without copies)
constexpr int kViceHookCopy = 2;  // the copy ViceHook loads

// Is `module` a copy ViceHook made: the file mapped is not the one GetModuleFileName names (ViceHook answers with the mods
// folder path for its copies).
bool isViceHookCopy(HMODULE module);
// Which of ViceHook's loads made the copy `module`: the n of its folder, %TEMP%\ViceHook\<pid>-<n>\, one more at each
// reload. 0 when the folder isn't named so (a copy loaded in place).
unsigned viceHookLoad(HMODULE module);
// Does a copy of `rank` from ViceHook's load `load` beat the one that holds the claim? (claim's rule, for the tests)
bool beats(int rank, unsigned load, int heldRank, unsigned heldLoad);
// The claim of the copy `self` with that rank, from that load of ViceHook's, made when it beats the copy that holds the
// claim (or none does). In DllMain (DLL_PROCESS_ATTACH).
void claim(const void* self, int rank, unsigned load = 0);
// This copy holds the claim: it is the one that runs.
bool live(const void* self);
// The claim given up (ViceHook's unload handler, and DLL_PROCESS_DETACH: a reload's next copy claims again).
void release(const void* self);
// What holds the claim now, for the log: "a copy ViceHook made", "a copy loaded in place", or "nothing".
std::string holder();

// A thread of ours that may still run when ViceHook frees this copy holds the DLL: hold() as the thread is made, letGo()
// as its last call. The DLL is then unmapped only once no thread of ours runs its code. hold() gives null in a program
// (llmtest: nothing to hold); letGo(null) returns, so the thread ends as usual. letGo(a DLL) frees it and ends the thread
// at once (FreeLibraryAndExitThread): nothing of ours runs after.
HMODULE hold();
void letGo(HMODULE held);

}  // namespace instance
