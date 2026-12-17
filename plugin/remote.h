// A command file for unattended experiments: ViceVersa.cmd.txt in the mods folder is read twice a second, run
// line by line and emptied. Results go to ViceVersa.log. Lines:
//   sub <who>|<text>          a subtitle
//   say <context> [take]      the NPC in front says a line of its voice (take: the variation asked for)
//   you <context> [take]      your character says one
//   near [metres]             the nearest ped around you becomes the target of say/voice (default: the menu's NPC)
//   spawn <model hex>         a ped of that 64-bit model key two metres in front of you becomes the target
//   voice <hex>               the target's ambient voice becomes that voice of the index
//   pick <0|1>                the target gets the A or X reply of the menu (no lock-on, no LT)
//   speak <words>             as if you had said them aloud to the target (no microphone)
//   open [arrival]            the target speaks first
//   endscene                  the conversation ends as if you had walked away
//   live | facts [me] | probe [me] | where | act <act> [mood] | tp x y z | wait <ms>: see remote.cpp
//   log <text>                a marker in the log
// Not a security surface the game can reach: it is a file in the user's own mods folder.
#pragma once

#include <windows.h>

namespace remote {
void poll(ULONGLONG now);
}  // namespace remote
