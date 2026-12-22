// See instance.h.
#include "instance.h"

#include <psapi.h>

#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace instance {
namespace {

constexpr wchar_t kVar[] = L"VICEVERSA_LIVE_COPY";  // "<process id>:<rank>:<module address>:<ViceHook load>"

struct Claim {
    unsigned long pid = 0;
    int rank = 0;
    unsigned long long self = 0;
    unsigned load = 0;  // 0 in a claim written before 2026-12-22 (three fields)
};

// The claim made in this process, if any (one inherited from another process is none).
Claim current() {
    wchar_t v[80] = {};
    const DWORD n = GetEnvironmentVariableW(kVar, v, 80);
    Claim c;
    if (n == 0 || n >= 80 || swscanf(v, L"%lu:%d:%llx:%u", &c.pid, &c.rank, &c.self, &c.load) < 3 || c.pid != GetCurrentProcessId())
        return Claim();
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

unsigned viceHookLoad(HMODULE module) {
    wchar_t mapped[1024];
    if (!GetMappedFileNameW(GetCurrentProcess(), module, mapped, 1024)) return 0;
    const std::wstring folder = parentFolder(mapped);  // "<pid>-<n>"
    const size_t dash = folder.find_last_of(L'-');
    if (dash == std::wstring::npos || dash + 1 >= folder.size()) return 0;
    wchar_t* end = nullptr;
    const unsigned long n = wcstoul(folder.c_str() + dash + 1, &end, 10);
    return end && *end == 0 && n <= 0xFFFFFFFFul ? static_cast<unsigned>(n) : 0;
}

bool beats(int rank, unsigned load, int heldRank, unsigned heldLoad) {
    if (rank != heldRank) return rank > heldRank;
    return rank == kViceHookCopy && load > heldLoad;  // a reload's copy beats one of an earlier load; else the first stays
}

void claim(const void* self, int rank, unsigned load) {
    const Claim c = current();
    if (!beats(rank, load, c.rank, c.load)) return;  // a copy as good or better is there first
    wchar_t v[80];
    swprintf(v, 80, L"%lu:%d:%llx:%u", GetCurrentProcessId(), rank, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(self)),
             load);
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

HMODULE hold() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&hold), &self)) return nullptr;
    return self == GetModuleHandleW(nullptr) ? nullptr : self;  // the program itself is never unloaded
}

void letGo(HMODULE held) {
    if (held) FreeLibraryAndExitThread(held, 0);
}

}  // namespace instance
