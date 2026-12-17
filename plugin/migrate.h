// A one-time rename from the mod's old name (SpeechWatch) to Vice Versa: every file and folder beside the plugin called
// "SpeechWatch.<x>" becomes "ViceVersa.<x>" when that name is free, so a player who had the old mod keeps their ini files, memory,
// roster, personas, voice library and log. It runs when the plugin loads, before anything is read. The old plugin file itself
// (SpeechWatch.asi, or a backup of it) is never touched: two copies of the mod must not both be loaded, and removing the old one is
// the installer's job (scripts/migrate-from-speechwatch.ps1); the result says when it is still there. No game calls here.
#pragma once

#include <string>
#include <vector>

namespace migrate {

struct Result {
    std::vector<std::string> moved;  // "SpeechWatch.llm.ini -> ViceVersa.llm.ini"
    std::vector<std::string> kept;   // left where they were: the new name already exists, or the rename failed
    bool oldPlugin = false;          // SpeechWatch.asi is still beside the plugin
};

// Renames what it can in `dir` (the mods folder). Safe to run on every start: with nothing to move it does nothing.
Result legacyFiles(const std::wstring& dir);

}  // namespace migrate
