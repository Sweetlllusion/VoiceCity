// See convlog.h.
#include "convlog.h"

#include <windows.h>

#include <cstdio>

#include "json.h"

namespace convlog {
namespace {

std::wstring g_path;
std::wstring g_passPath, g_promptPath;
std::string g_session;
std::string g_promptWritten;  // the system prompt last written to ViceVersa.prompt.txt
int g_scene = 0;
constexpr long long kPassesMax = 32LL * 1024 * 1024;

std::wstring sibling(const std::wstring& path, const wchar_t* name) {
    size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1)) + name;
}

void append(const std::wstring& path, const std::string& line) {
    FILE* f = _wfsopen(path.c_str(), L"ab", _SH_DENYNO);
    if (!f) return;
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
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
    g_path = path;
    g_scene = 0;
    g_session = stamp(true);
    g_passPath.clear(), g_promptPath.clear(), g_promptWritten.clear();
    if (g_path.empty()) return;
    g_passPath = sibling(g_path, L"ViceVersa.passes.jsonl");
    g_promptPath = sibling(g_path, L"ViceVersa.prompt.txt");
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(g_passPath.c_str(), GetFileExInfoStandard, &fa) &&
        ((static_cast<long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow) > kPassesMax)
        MoveFileExW(g_passPath.c_str(), sibling(g_path, L"ViceVersa.passes.old.jsonl").c_str(), MOVEFILE_REPLACE_EXISTING);
    write(Event("session").str("note", note));
}

bool on() { return !g_path.empty(); }

void write(const Event& e) {
    if (g_path.empty()) return;
    append(g_path, e.json(stamp(false), g_session) + "\n");
}

int nextScene() { return ++g_scene; }

void writePass(const Event& e) {
    if (g_passPath.empty()) return;
    append(g_passPath, e.json(stamp(false), g_session) + "\n");
}

void writePrompt(const std::string& system) {
    if (g_promptPath.empty() || system == g_promptWritten) return;
    const std::wstring tmp = g_promptPath + L".tmp";
    FILE* f = _wfsopen(tmp.c_str(), L"wb", _SH_DENYWR);
    if (!f) return;
    const bool ok = fwrite(system.data(), 1, system.size(), f) == system.size();
    fclose(f);
    if (ok && MoveFileExW(tmp.c_str(), g_promptPath.c_str(), MOVEFILE_REPLACE_EXISTING)) g_promptWritten = system;
}

}  // namespace convlog
