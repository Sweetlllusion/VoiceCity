// See prompts.h.
#include "prompts.h"

#include <cstdio>
#include <cstdlib>
#include <map>

#include "textfile.h"

namespace prompts {
namespace {

struct Builtin {
    const char* section;
    const char* comment;
    std::vector<std::string> lines;
};

const std::vector<Builtin>& builtins() {
    static const std::vector<Builtin> b = {
        {kTalkStyles,
         "How a passer-by talks. One is drawn for each ped from the ped itself, so peds that share a voice do not sound alike.",
         {
             "blunt, with short clipped sentences",
             "easy-going and wordy, drifts into a little story before the point",
             "dry and deadpan, jokes without smiling",
             "warm and a bit nosy, asks about you",
             "guarded, answers a question with a shorter answer",
             "loud and expressive, exaggerates everything",
             "polite to a fault, almost formal",
             "slangy, local, swallows the ends of words",
             "sarcastic, the first answer is usually a jab",
             "distracted, half-listening, loses the thread",
             "nervous, hedges, trails off",
             "confident and teasing, enjoys a little banter",
             "world-weary, has seen it all and says so",
             "enthusiastic, easily delighted, repeats the fun word",
             "suspicious, wants to know why you are asking",
             "gossipy, lowers the voice for anything juicy",
         }},
        {kOnMind,
         "What a passer-by has on their mind lately (\"On their mind lately: ...\"). One is drawn for each ped.",
         {
             "a sore foot that has bothered them all day",
             "being a little late for something",
             "money, and how little is left until payday",
             "a bet on tonight's game",
             "an ex who keeps texting",
             "the heat, and needing a cold drink",
             "a landlord who wants more rent",
             "a job they are fed up with",
             "wanting a cigarette",
             "a new plan to get out of town one day",
             "a friend who owes them money",
             "being hungry and not sure what to eat",
             "the noise and the tourists in this neighborhood",
             "a rumor they heard this morning",
             "nothing in particular, just killing time",
             "a car that has been making a strange noise",
         }},
        {kTraits,
         "Two of these are drawn for an invented persona (\"...; friendly and chatty.\").",
         {"friendly", "grumpy", "shy", "cocky", "nervous", "laid-back", "impatient", "flirty", "suspicious", "chatty", "sarcastic",
          "hot-headed", "polite", "gossipy", "easily impressed"}},
        {kNamesMale, "First names for an invented man (the persona of a ped the mod knows nothing else about). One is drawn for each ped.",
         {"Carlos", "Mike", "Darnell", "Tyler", "Luis", "Kevin", "Andre", "Brandon", "Jorge", "Steve", "Marcus", "Danny", "Hector",
          "Chris", "Tony", "Ray"}},
        {kNamesFemale, "First names for an invented woman.",
         {"Maria", "Ashley", "Keisha", "Jessica", "Carmen", "Brittany", "Tanya", "Linda", "Gabriela", "Nicole", "Destiny", "Rosa", "Megan",
          "Yolanda", "Kim", "Sandra"}},
        {kTrades,
         "What an invented passer-by is (\"a gym regular\"), and optionally the ages it may be: \"| twenties-forties\" or \"| sixties\". Bands: "
         "twenties thirties forties fifties sixties seventies. No ages means any.",
         {"a tourist from up north | twenties-seventies", "a local who knows everybody | thirties-seventies",
          "an office worker on a lunch break | twenties-fifties", "a college student | twenties",
          "a retiree out for a walk | sixties-seventies", "a gym regular | twenties-fifties", "a small-time hustler | twenties-forties",
          "a waiter just off shift | twenties-forties", "a would-be influencer | twenties-thirties",
          "a construction worker | twenties-fifties", "a nurse heading home | twenties-fifties",
          "a real-estate agent | thirties-sixties", "a skater | twenties-thirties", "a bartender on the way to work | twenties-forties",
          "a beach vendor | twenties-sixties", "a delivery driver on a break | twenties-fifties", "a church volunteer | forties-seventies",
          "a bored security guard | twenties-sixties"}},
        {kHouseRules,
         "Free text added to the end of the system prompt, for rules of your own (a tone, a taboo, a running joke). Empty by default.",
         {}},
        {kOpening,
         "What the model is told when an NPC speaks first (speak_first, arrival). {you} is the player's name.",
         {"The passer-by speaks first, unprompted: {you} has not said anything yet. Give a short opening line, about 15 words at most, "
          "in character: a greeting, a remark about the moment, or (if the passer-by knows {you} from before) a pick-up of what you "
          "remember of each other. Never explain why they started talking. Answer in the same format as always."}},
        {kFallback,
         "Said in the NPC's voice when the model has failed and the scripted lines have run out (fallback_lines=1): \"mood|words\", or "
         "\"any|words\" for every mood.",
         {"any|Hm.", "any|Yeah... I don't know.", "any|Sorry, what was that?", "friendly|Ha, yeah, fair enough.",
          "warm|Mm, I hear you.", "flirty|Well, aren't you sweet.", "amused|Ha! Okay, okay.", "excited|Oh, yes! Totally!",
          "neutral|Hm. If you say so.", "bored|Yeah. Sure.", "sad|Yeah... it's been a long day.",
          "wary|I don't know about that.", "annoyed|Look, whatever.", "angry|Back off.", "scared|Please, just leave me alone."}},
    };
    return b;
}

std::map<std::string, std::vector<std::string>> g_file;  // what the file gave, by section (only sections with lines)

using textfile::trim;

// `s` cut to at most n bytes, at the start of a character (a cut inside one would send the model broken UTF-8).
std::string cutAt(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

}  // namespace

void load(const std::wstring& path) {
    g_file.clear();
    if (path.empty()) return;
    std::string section;
    textfile::forEachLine(textfile::readFile(path), [&section](const std::string& raw) {
        const std::string line = trim(raw);
        if (line.size() >= 3 && line[0] == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            return;
        }
        if (section.empty() || line.empty() || line[0] == '#') return;
        auto& v = g_file[section];
        if (v.size() < kMaxSectionLines) v.push_back(cutAt(line, kMaxLineBytes));
    });
}

const std::vector<std::string>& list(const char* section) {
    auto it = g_file.find(section);
    if (it != g_file.end() && !it->second.empty()) return it->second;
    for (const Builtin& b : builtins())
        if (std::string(b.section) == section) return b.lines;
    static const std::vector<std::string> none;
    return none;
}

std::string text(const char* section) {
    std::string out;
    for (const std::string& l : list(section)) out += (out.empty() ? "" : "\n") + l;
    return out;
}

bool overridden(const char* section) {
    auto it = g_file.find(section);
    return it != g_file.end() && !it->second.empty();
}

const std::vector<std::string>& sectionNames() {
    static std::vector<std::string> names;
    if (names.empty())
        for (const Builtin& b : builtins()) names.push_back(b.section);
    return names;
}

std::string defaultsText() {
    std::string o =
        "# VoiceCity.prompts.txt: the words of the prompts that are meant to be tuned. Copy a section into VoiceCity.prompts.txt\n"
        "# (beside the plugin) and edit it; a section with at least one line there replaces the built-in one below. The launcher's\n"
        "# Prompts tab does this for you. A change applies at the game's next start or after a reload (Insert).\n";
    for (const Builtin& b : builtins()) {
        o += std::string("\n# ") + b.comment + "\n[" + b.section + "]\n";
        for (const std::string& l : b.lines) o += l + "\n";
    }
    return o;
}

namespace {
int ageBand(const std::string& w) {
    static const char* const kBands[] = {"twenties", "thirties", "forties", "fifties", "sixties", "seventies"};
    const std::string s = trim(w);
    for (int i = 0; i < 6; i++)
        if (s == kBands[i]) return i;
    const int n = atoi(s.c_str());  // "40", "40s"
    return n >= 20 && n < 80 ? n / 10 - 2 : -1;
}
}  // namespace

std::vector<Trade> trades() {
    std::vector<Trade> out;
    for (const std::string& l : list(kTrades)) {
        Trade t;
        const size_t bar = l.rfind('|');
        t.what = trim(bar == std::string::npos ? l : l.substr(0, bar));
        if (t.what.empty()) continue;
        if (bar != std::string::npos) {
            const std::string ages = l.substr(bar + 1);
            const size_t dash = ages.find('-');
            const int a = ageBand(dash == std::string::npos ? ages : ages.substr(0, dash));
            const int b = dash == std::string::npos ? a : ageBand(ages.substr(dash + 1));
            if (a >= 0 && b >= 0) t.minAge = a < b ? a : b, t.maxAge = a < b ? b : a;
        }
        out.push_back(t);
    }
    if (out.empty()) out.push_back(Trade{"a passer-by", 0, 5});
    return out;
}

std::string fallbackLine(const std::string& mood, uint64_t seed) {
    std::vector<std::string> mine, any;
    for (const std::string& l : list(kFallback)) {
        size_t bar = l.find('|');
        if (bar == std::string::npos) continue;
        const std::string m = trim(l.substr(0, bar)), words = trim(l.substr(bar + 1));
        if (words.empty()) continue;
        if (m == mood) mine.push_back(words);
        else if (m == "any") any.push_back(words);
    }
    const std::vector<std::string>& from = mine.empty() ? any : mine;
    if (from.empty()) return std::string();
    seed ^= seed >> 33, seed *= 0xFF51AFD7ED558CCDull, seed ^= seed >> 33;
    return from[seed % from.size()];
}

std::string openingRules(const std::string& you) {
    std::string t = text(kOpening);
    for (size_t p; (p = t.find("{you}")) != std::string::npos;) t.replace(p, 5, you);
    return t;
}

}  // namespace prompts
