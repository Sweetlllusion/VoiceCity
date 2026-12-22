// See instance.h.
#include "instance.h"

#include <psapi.h>

#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace instance {
namespace {

constexpr wchar_t kVar[] = L"VICEVERSA_LIVE_COPY";  // "<process id>:<rank>:<module address>"

struct Claim {
    unsigned long pid = 0;
    int rank = 0;
    unsigned long long self = 0;
};

// The claim made in this process, if any (one inherited from another process is none).
Claim current() {
    wchar_t v[64] = {};
    const DWORD n = GetEnvironmentVariableW(kVar, v, 64);
    Claim c;
    if (n == 0 || n >= 64 || swscanf(v, L"%lu:%d:%llx", &c.pid, &c.rank, &c.self) != 3 || c.pid != GetCurrentProcessId()) return Claim();
    return c;
}

std::wstring parentFolder(std::wstring path) {
    const size_t file = path.find_last_of(L"\\/");
    if (file == std::wstring::npos) return std::wstring();
    path.resize(file);
    const size_t dir = path.find_last_of(L"\\/");
    return dir == std::wstring::npos ? path : path.substr(dir + 1);
}

}  // namespace

bool isViceHookCopy(HMODULE module) {
    wchar_t mapped[1024], named[1024];
    if (!GetMappedFileNameW(GetCurrentProcess(), module, mapped, 1024)) return false;  // "\Device\HarddiskVolume3\...\ViceHook\123-1\x.asi"
    const DWORD n = GetModuleFileNameW(module, named, 1024);
    if (n == 0 || n >= 1024) return false;
    return _wcsicmp(parentFolder(mapped).c_str(), parentFolder(named).c_str()) != 0;
}

void claim(const void* self, int rank) {
    const Claim c = current();
    if (c.rank >= rank) return;  // a copy as good or better is there first
    wchar_t v[64];
    swprintf(v, 64, L"%lu:%d:%llx", GetCurrentProcessId(), rank, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self)));
    SetEnvironmentVariableW(kVar, v);
}

bool live(const void* self) {
    const Claim c = current();
    return c.rank > 0 && c.self == static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self));
}

void release(const void* self) {
    if (live(self)) SetEnvironmentVariableW(kVar, nullptr);
}

std::string holder() {
    const Claim c = current();
    return c.rank == kViceHookCopy ? "a copy ViceHook made" : c.rank == kInPlace ? "a copy loaded in place" : "nothing";
}

}  // namespace instance
