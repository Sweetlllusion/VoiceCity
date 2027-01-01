// See migrate.h.
#include "migrate.h"

#include <windows.h>

namespace migrate {
namespace {

// The newer name first: where both left a file, the Vice Versa one is what the player used last.
const wchar_t* const kOldNames[] = {L"ViceVersa", L"SpeechWatch"};
const wchar_t kNew[] = L"VoiceCity.";

std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

bool containsNoCase(const std::wstring& hay, const wchar_t* needle) {
    std::wstring h = hay;
    for (wchar_t& c : h) c = static_cast<wchar_t>(towlower(c));
    return h.find(needle) != std::wstring::npos;
}

// Renames a file or folder. A folder can be refused while a scanner or another program has a file in it open (error 5): then its
// contents are moved one by one into a new folder, and the emptied old one is removed when it can be.
bool move(const std::wstring& from, const std::wstring& to) {
    for (int attempt = 0; attempt < 3; attempt++) {
        if (MoveFileW(from.c_str(), to.c_str())) return true;
        if (GetLastError() != ERROR_ACCESS_DENIED) return false;
        Sleep(60);
    }
    const DWORD attr = GetFileAttributesW(from.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;
    if (!CreateDirectoryW(to.c_str(), nullptr)) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    bool all = true;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            if (!move(from + L"\\" + n, to + L"\\" + n)) all = false;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (all) RemoveDirectoryW(from.c_str());
    return all;
}

}  // namespace

namespace {

// The files of one old name.
void carryOver(const std::wstring& dir, const std::wstring& old, Result& r) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\" + old + L".*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> names;
    do {
        names.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const std::wstring& name : names) {
        if (containsNoCase(name, L".asi")) {  // the old plugin or a backup of it: not ours to rename
            if (_wcsicmp(name.c_str(), (old + L".asi").c_str()) == 0) r.oldPlugins.push_back(narrow(name));
            continue;
        }
        if (containsNoCase(name, L".tmp") || name.size() <= old.size() + 1) continue;
        const std::wstring to = std::wstring(kNew) + name.substr(old.size() + 1);
        const std::string label = narrow(name) + " -> " + narrow(to);
        if (GetFileAttributesW((dir + L"\\" + to).c_str()) != INVALID_FILE_ATTRIBUTES) {
            r.kept.push_back(label + " (the new name already exists)");
            continue;
        }
        if (move(dir + L"\\" + name, dir + L"\\" + to)) r.moved.push_back(label);
        else r.kept.push_back(label + " (rename failed, error " + std::to_string(GetLastError()) + ")");
    }
}

}  // namespace

Result legacyFiles(const std::wstring& dir) {
    Result r;
    for (const wchar_t* old : kOldNames) carryOver(dir, old, r);
    return r;
}

}  // namespace migrate
