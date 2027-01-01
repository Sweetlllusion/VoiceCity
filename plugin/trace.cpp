// ViceHook's own trace, through ViceConsole.run.
#include "trace.h"

#include <cstdio>
#include <cstring>

#include "log.h"

using namespace trace;

namespace trace {

constexpr ULONGLONG kTraceMs = 30000;  // how long a trace started by Chat runs

// ViceConsole.run beside ViceHook runs whenever it changes, and at each launch: Voice City only writes it
// when it is absent or its own (first line "# Voice City", or "# Vice Versa" or "# SpeechWatch" from before the mod was renamed).
bool runFileIsOurs() {
    FILE* f = _wfsopen((g_dir + L"\\ViceConsole.run").c_str(), L"r", _SH_DENYNO);
    if (!f) return true;
    char b[64] = "";
    bool ours = fgets(b, sizeof(b), f) && (strncmp(b, "# Voice City", 12) == 0 || strncmp(b, "# Vice Versa", 12) == 0 || strncmp(b, "# SpeechWatch", 13) == 0);
    fclose(f);
    return ours;
}

bool writeRunFile(const std::vector<std::string>& lines) {
    if (!runFileIsOurs()) {
        logf("ViceConsole.run is not Voice City's: left alone");
        return false;
    }
    FILE* f = _wfsopen((g_dir + L"\\ViceConsole.run").c_str(), L"w", _SH_DENYWR);
    if (!f) return false;
    for (auto& l : lines) fprintf(f, "%s\n", l.c_str());
    fclose(f);
    return true;
}

void startTrace(const char* why, ULONGLONG now) {
    if (g_traceLines.empty()) return;
    std::vector<std::string> run = {"# Voice City trace: " + std::string(why), "untrace"};
    run.insert(run.end(), g_traceLines.begin(), g_traceLines.end());
    run.push_back("wait " + std::to_string(kTraceMs));
    run.push_back("untrace");
    if (writeRunFile(run)) {
        g_traceUntil = now + kTraceMs;
        logf("trace started (%s): %llu s, in ViceTrace.log", why, static_cast<unsigned long long>(kTraceMs / 1000));
    }
}

}  // namespace trace
