// One live copy of the plugin per game.
//
// ViceHook loads its plugins from copies (%TEMP%\ViceHook\<pid>-<n>\), so the .asi in the mods folder stays free to rebuild.
// A loader that also loads every .asi of the mods folder itself (larp-more-better, unless LARP_PLUGIN_HOST=ViceHook.dll) maps the
// original as well: Windows sees two different DLLs, both register a script, and every NPC is asked, voiced and logged twice.
// Each copy states its claim in DllMain (one at a time: the loader lock); the copy ViceHook made beats one loaded in place
// (Insert reloads it), and between two of the same kind the first one stays. The others stand aside: their script ends at once.
// The claim lives in the process's environment, with the process id, so a variable a child process inherits means nothing.
#pragma once

#include <windows.h>

#include <string>

namespace instance {

constexpr int kInPlace = 1;       // loaded straight from the mods folder (by the game's loader, or by ViceHook without copies)
constexpr int kViceHookCopy = 2;  // the copy ViceHook loads

// Is `module` a copy ViceHook made: the file mapped is not the one GetModuleFileName names (ViceHook answers with the mods
// folder path for its copies).
bool isViceHookCopy(HMODULE module);
// The claim of the copy `self` with that rank, made when no copy has a better one. In DllMain (DLL_PROCESS_ATTACH).
void claim(const void* self, int rank);
// This copy holds the claim: it is the one that runs.
bool live(const void* self);
// The claim given up (DLL_PROCESS_DETACH: a reload's next copy claims again).
void release(const void* self);
// What holds the claim now, for the log: "a copy ViceHook made", "a copy loaded in place", or "nothing".
std::string holder();

}  // namespace instance
