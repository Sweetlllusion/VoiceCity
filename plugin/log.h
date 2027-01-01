// What Voice City writes, and the names it knows: the log file beside the plugin, VoiceCity.names.txt (hashes
// and numbers the game doesn't give names to) and VoiceCity.trace.txt. Nothing here calls the game.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

extern std::wstring g_dir;  // the mod's folder
extern FILE* g_log;         // VoiceCity.log

// A line in VoiceCity.log, time-stamped. Does nothing when the log could not be opened.
void logf(const char* fmt, ...);

void loadNames();  // VoiceCity.names.txt
void loadTrace();  // VoiceCity.trace.txt

extern std::unordered_map<uint32_t, std::string> g_ctx;
extern std::unordered_map<int, std::string> g_mem;
extern std::vector<std::string> g_traceLines;

std::string hex(uint32_t h);
std::string ctxName(uint32_t h);  // "name (hash)", the hash alone when the name is unknown
std::string memName(int t);
