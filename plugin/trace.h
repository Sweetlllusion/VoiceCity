// ViceHook's own trace, through ViceConsole.run: started from the chat key, it runs a while and writes to
// ViceTrace.log. The file is only written when it is absent or Vice Versa's own.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace trace {

inline ULONGLONG g_traceUntil;  // when the trace started by startTrace ends

bool runFileIsOurs();
bool writeRunFile(const std::vector<std::string>& lines);
void startTrace(const char* why, ULONGLONG now);

}  // namespace trace
