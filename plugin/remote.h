// A command file for unattended experiments: VoiceCity.cmd.txt in the mods folder is read twice a second, emptied,
// and run line by line (blank lines and lines starting with # are skipped; `wait <ms>` holds back the lines after it).
// Results go to VoiceCity.log, each line starting "remote:". The commands, their arguments and what they do are the
// table kCommands at the end of remote.cpp: a line such as
//   near 8
//   say greet_friendly 2
//   wait 4000
//   speak hi, are you from around here?
// Not a security surface the game can reach: it is a file in the user's own mods folder.
#pragma once

#include <windows.h>

namespace remote {
void poll(ULONGLONG now);
}  // namespace remote
