// The words the mod gives the model that are meant to be tuned by hand: how a passer-by talks, what is on their mind, their traits,
// house rules added to the system prompt, how an NPC opens a conversation, and the filler lines said when the model has failed. They
// are built in (the defaults below), and ViceVersa.prompts.txt beside the plugin replaces any of them, section by section:
//
//   # a comment
//   [talk_styles]
//   blunt, with short clipped sentences
//   dry and deadpan, jokes without smiling
//
// A section with at least one line in the file replaces the built-in one; a section that is missing or empty keeps it. The launcher's
// Prompts tab edits this file; the built-in text is in prompts.defaults.txt (written by llmtest --write-prompt-defaults). No game
// calls here, so the whole thing is tested offline.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace prompts {

// Section names.
inline constexpr const char* kTalkStyles = "talk_styles";    // one line each: "blunt, with short clipped sentences"
inline constexpr const char* kOnMind = "on_mind";            // one line each: "a bet on tonight's game"
inline constexpr const char* kTraits = "traits";             // one line each: "friendly", "grumpy"...
inline constexpr const char* kHouseRules = "house_rules";    // free text added to the end of the system prompt ("" by default)
inline constexpr const char* kOpening = "opening_rules";     // free text told to the model when the NPC speaks first ({you} is the player)
inline constexpr const char* kNamesMale = "names_male";      // one first name per line, for an invented persona
inline constexpr const char* kNamesFemale = "names_female";  // the same, for women
inline constexpr const char* kTrades = "trades";             // "a gym regular | twenties-forties": what an invented persona is, and the ages it may be
inline constexpr const char* kFallback = "fallback_lines";   // "mood|what they say": said when the model has failed (fallback_lines=1)

// What a file may hold: longer lines are cut (at a character), lines past the cap in a section are left out. The prompt
// stays a size the model reads whole.
inline constexpr size_t kMaxLineBytes = 800;
inline constexpr size_t kMaxSectionLines = 200;

// Forgets what a file said, and reads `path` (empty path: just forget). A missing file is fine; a line may be any length,
// and a UTF-8 byte order mark is skipped (textfile.h).
void load(const std::wstring& path);
// The lines of a list section, from the file when it has some, else the built-in ones. Never empty for the list sections.
const std::vector<std::string>& list(const char* section);
// A free-text section: its lines joined with a newline ("" when neither the file nor the built-in text has any).
std::string text(const char* section);
// The file replaced this section.
bool overridden(const char* section);
// All sections, in file order.
const std::vector<std::string>& sectionNames();

// The built-in text as a whole file (comments and sections): what the launcher shows as the defaults.
std::string defaultsText();

// What an invented persona is, and the age bands (0 = twenties ... 5 = seventies) it may be drawn in. A line is "a gym regular", or
// "a gym regular | twenties-forties" or "a retiree | sixties" (one band). A line with no ages, or ages that do not parse, allows all six.
struct Trade {
    std::string what;
    int minAge = 0, maxAge = 5;
};
std::vector<Trade> trades();

// The filler line for this mood and seed (a line for the mood, else one for "any"); "" when there is none.
std::string fallbackLine(const std::string& mood, uint64_t seed);
// The text the model is told when an NPC speaks first, with {you} replaced.
std::string openingRules(const std::string& you);

}  // namespace prompts
