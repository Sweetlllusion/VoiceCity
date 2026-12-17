// See log.h.
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>

std::wstring g_dir;
FILE* g_log;
std::unordered_map<uint32_t, std::string> g_ctx;
std::unordered_map<int, std::string> g_mem;
std::vector<std::string> g_traceLines;               // from ViceVersa.trace.txt

void logf(const char* fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

void loadNames() {
    FILE* f = _wfsopen((g_dir + L"\\ViceVersa.names.txt").c_str(), L"r", _SH_DENYNO);
    if (!f) {
        logf("no ViceVersa.names.txt: hashes and numbers only");
        return;
    }
    char line[512], kind[8], key[32], rest[400];
    while (fgets(line, sizeof(line), f)) {
        rest[0] = 0;
        if (sscanf_s(line, "%7s %31s %399[^\r\n]", kind, unsigned(sizeof(kind)), key, unsigned(sizeof(key)), rest,
                     unsigned(sizeof(rest))) < 2)
            continue;
        std::string k = kind;
        if (k == "ctx") g_ctx.emplace(static_cast<uint32_t>(strtoul(key, nullptr, 16)), rest);
        else if (k == "mem") g_mem.emplace(atoi(key), rest);
    }
    fclose(f);
    logf("names: %zu speech, %zu memory types", g_ctx.size(), g_mem.size());
}

void loadTrace() {
    FILE* f = _wfsopen((g_dir + L"\\ViceVersa.trace.txt").c_str(), L"r", _SH_DENYNO);
    if (!f) {
        logf("no ViceVersa.trace.txt: Chat starts no trace");
        return;
    }
    char b[4096];
    while (fgets(b, sizeof(b), f)) {
        std::string l = b;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        if (!l.empty() && l[0] != '#') g_traceLines.push_back(l);
    }
    fclose(f);
    logf("trace: %zu lines", g_traceLines.size());
}

std::string hex(uint32_t h) {
    char b[16];
    snprintf(b, sizeof(b), "%08x", h);
    return b;
}
std::string ctxName(uint32_t h) {
    if (!h) return "-";
    auto it = g_ctx.find(h);
    return it == g_ctx.end() ? hex(h) : it->second + " (" + hex(h) + ")";
}
std::string memName(int t) {
    auto it = g_mem.find(t);
    return it == g_mem.end() ? "memory " + std::to_string(t) : it->second + " (" + std::to_string(t) + ")";
}
