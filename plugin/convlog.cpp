// See convlog.h.
#include "convlog.h"

#include <windows.h>

#include <cstdio>

#include "json.h"
#include "textfile.h"

namespace convlog {
namespace {

// A file of the log, opened at its first line and then kept open: with an antivirus watching, an open and a close cost
// about 0.6 ms an event, a write and a flush 0.06. Each line is flushed at once, so the launcher sees it and a crash of the
// game loses none. Others may read and write it meanwhile, as before.
struct Sink {
    std::wstring path;  // empty: off
    FILE* f = nullptr;

    void close() {
        if (f) fclose(f), f = nullptr;
    }
    void reset(const std::wstring& p) {
        close();
        path = p;
    }
    void put(const std::string& line) {
        if (path.empty()) return;
        if (!f) f = _wfsopen(path.c_str(), L"ab", _SH_DENYNO);
        if (!f) return;
        if (fwrite(line.data(), 1, line.size(), f) != line.size() || fflush(f) != 0) close();  // opened again for the next line
    }
};

Sink g_conv, g_passes;
std::wstring g_promptPath;
std::string g_session;
std::string g_promptWritten;  // the system prompt last written to VoiceCity.prompt.txt
int g_scene = 0;
constexpr long long kPassesMax = 32LL * 1024 * 1024;

std::wstring sibling(const std::wstring& path, const wchar_t* name) {
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1)) + name;
}

std::string stamp(bool forFile) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[48];
    if (forFile)
        snprintf(b, sizeof(b), "%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    else
        snprintf(b, sizeof(b), "%04d-%02d-%02dT%02d:%02d:%02d.%03d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                 t.wMilliseconds);
    return b;
}

}  // namespace

Event::Event(const char* type) : type_(type) {}

Event& Event::str(const char* key, const std::string& value) {
    body_ += std::string(",") + json::quote(key) + ":" + json::quote(value);
    return *this;
}
Event& Event::num(const char* key, long long value) {
    body_ += std::string(",") + json::quote(key) + ":" + std::to_string(value);
    return *this;
}
Event& Event::real(const char* key, double value) {
    char b[40];
    snprintf(b, sizeof(b), "%.1f", value);
    body_ += std::string(",") + json::quote(key) + ":" + b;
    return *this;
}
Event& Event::flag(const char* key, bool value) {
    body_ += std::string(",") + json::quote(key) + ":" + (value ? "true" : "false");
    return *this;
}
Event& Event::list(const char* key, const std::vector<std::string>& values) {
    std::string a;
    for (size_t i = 0; i < values.size(); i++) a += (i ? "," : "") + json::quote(values[i]);
    body_ += std::string(",") + json::quote(key) + ":[" + a + "]";
    return *this;
}

Event& Event::raw(const char* key, const std::string& value) {
    size_t a = value.find_first_not_of(" \t\r\n"), b = value.find_last_not_of(" \t\r\n");
    const bool shaped = a != std::string::npos && ((value[a] == '{' && value[b] == '}') || (value[a] == '[' && value[b] == ']'));
    if (!shaped) return str(key, value);
    std::string v = value.substr(a, b - a + 1);
    for (char& c : v)
        if (c == '\n' || c == '\r') c = ' ';  // one event a line: a newline between tokens is whitespace, and JSON strings hold none raw
    body_ += std::string(",") + json::quote(key) + ":" + v;
    return *this;
}

std::string Event::json(const std::string& time, const std::string& session) const {
    return "{\"t\":" + json::quote(time) + ",\"session\":" + json::quote(session) + ",\"event\":" + json::quote(type_) + body_ + "}";
}

void open(const std::wstring& path, const std::string& note) {
    g_conv.reset(path);
    g_passes.reset(std::wstring());
    g_scene = 0;
    g_session = stamp(true);
    g_promptPath.clear(), g_promptWritten.clear();
    if (path.empty()) return;
    const std::wstring passes = sibling(path, L"VoiceCity.passes.jsonl");
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(passes.c_str(), GetFileExInfoStandard, &fa) &&
        ((static_cast<long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow) > kPassesMax)
        MoveFileExW(passes.c_str(), sibling(path, L"VoiceCity.passes.old.jsonl").c_str(), MOVEFILE_REPLACE_EXISTING);
    g_passes.reset(passes);
    g_promptPath = sibling(path, L"VoiceCity.prompt.txt");
    write(Event("session").str("note", note));
}

void close() {
    g_conv.reset(std::wstring());
    g_passes.reset(std::wstring());
    g_promptPath.clear();
}

bool on() { return !g_conv.path.empty(); }

void write(const Event& e) {
    if (on()) g_conv.put(e.json(stamp(false), g_session) + "\n");
}

int nextScene() { return ++g_scene; }

void writePass(const Event& e) {
    if (!g_passes.path.empty()) g_passes.put(e.json(stamp(false), g_session) + "\n");
}

void writePrompt(const std::string& system) {
    if (g_promptPath.empty() || system == g_promptWritten) return;
    if (textfile::writeFile(g_promptPath, system)) g_promptWritten = system;
}

}  // namespace convlog
