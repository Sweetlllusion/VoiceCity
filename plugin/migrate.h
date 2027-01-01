// A one-time rename from the mod's old names (Vice Versa, and SpeechWatch before it) to Voice City: every file and folder beside
// the plugin called "ViceVersa.<x>" or "SpeechWatch.<x>" becomes "VoiceCity.<x>" when that name is free, so a player who had the
// old mod keeps their ini files, memory, roster, personas, voice library and log. It runs when the plugin loads, before anything
// is read. An old plugin file itself (ViceVersa.asi, SpeechWatch.asi, or a backup) is never touched: two copies of the mod must
// not both be loaded, and removing the old one is the installer's job (scripts/migrate-from-old-name.ps1); the result says which
// are still there. No game calls here.
#pragma once

#include <string>
#include <vector>

namespace migrate {

struct Result {
    std::vector<std::string> moved;  // "ViceVersa.llm.ini -> VoiceCity.llm.ini"
    std::vector<std::string> kept;   // left where they were: the new name already exists, or the rename failed
    std::vector<std::string> oldPlugins;  // "ViceVersa.asi", "SpeechWatch.asi": still beside the plugin
};

// Renames what it can in `dir` (the mods folder). Safe to run on every start: with nothing to move it does nothing.
Result legacyFiles(const std::wstring& dir);

}  // namespace migrate
