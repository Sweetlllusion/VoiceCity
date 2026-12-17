// See convlog.h.
#include "convlog.h"

#include <windows.h>

#include <cstdio>

#include "json.h"

namespace convlog {
namespace {

std::wstring g_path;
std::string g_session;
int g_scene = 0;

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

std::string Event::json(const std::string& time, const std::string& session) const {
    return "{\"t\":" + json::quote(time) + ",\"session\":" + json::quote(session) + ",\"event\":" + json::quote(type_) + body_ + "}";
}

void open(const std::wstring& path, const std::string& note) {
    g_path = path;
    g_scene = 0;
    g_session = stamp(true);
    if (g_path.empty()) return;
    write(Event("session").str("note", note));
}

bool on() { return !g_path.empty(); }

void write(const Event& e) {
    if (g_path.empty()) return;
    FILE* f = _wfsopen(g_path.c_str(), L"ab", _SH_DENYNO);
    if (!f) return;
    std::string line = e.json(stamp(false), g_session) + "\n";
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
}

int nextScene() { return ++g_scene; }

}  // namespace convlog
