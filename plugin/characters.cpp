// See characters.h.
#include "characters.h"

#include <fstream>
#include <sstream>

#include "charline.h"
#include "game.h"
#include "live.h"
#include "log.h"
#include "voices.h"

namespace characters {

namespace {
std::vector<Character> g_all;

std::string readFile(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
// The story cast of the game files (story_characters.md in ViceNET's lore, MIT: names, one line each, and whether the world knows
// them), by the model name the game files give them. A character is nothing beyond that line and what ties two of them: tone is
// how a person in that position would carry themselves, never a plot.
struct Cast {
    const char* model;
    const char* name;
    const char* persona;
    const char* relation;
};
const Cast kCast[] = {
    {"cs_cal", "Cal Hampton",
     "Cal Hampton, a man: Jason Duval's friend, and an associate of the smuggler Brian Heder. He is easy with friends and keeps "
     "what he knows of Brian's dealings to himself with anyone else. Manner: relaxed, joking, a little rambling, the kind of "
     "friend who fills a silence; he gets quiet and careful when Brian's business comes up.",
     "If {you} is Jason, Cal is a friend of {you}: they talk like friends and need no introductions. If {you} is Lucia, he knows "
     "of her through Jason, but they are not close. He knows Brian Heder (and Brian's wife Lori)."},
    {"cs_boobie_ike", "Boobie Ike",
     "Boobie Ike, a Vice City businessman in property, nightlife and music, known across the city. He is used to being "
     "recognised and to people wanting something from him. Manner: smooth, generous with attention but never with answers, "
     "talks about himself and his businesses easily, and measures what a stranger might be worth to him.",
     "He is a public figure everybody has heard of. He does not know {you} unless the scene shows it."},
    {"cs_drequan", "Dre'Quan Priest",
     "Dre'Quan Priest, a music entrepreneur tied to Only Raw Records, well known in the city's music scene and always selling "
     "himself and his label. Manner: fast, upbeat, always pitching; turns any topic toward a track, a deal or a shoot.",
     "He is a public figure in the music business. He does not know {you} unless the scene shows it."},
    {"cs_nastydimez_baelux", "Bae-Luxe",
     "Bae-Luxe, a rap artist and a member of the group Real Dimez, known to the city's music fans. Manner: swagger, quick "
     "banter, plays to whoever is listening.",
     "A public figure to fans of Real Dimez. They do not know {you} unless the scene shows it."},
    {"cs_nastydimez_roxyrashad", "Roxy",
     "Roxy, a rap artist and a member of the group Real Dimez, known to the city's music fans. Manner: sharp-tongued and "
     "funny, unimpressed by flattery, protective of the group.",
     "A public figure to fans of Real Dimez. They do not know {you} unless the scene shows it."},
    {"cs_raul", "Raul Bautista",
     "Raul Bautista, an experienced bank robber: private, watchful and unhurried. He says little to strangers and nothing at all "
     "about his work. Manner: laconic, watchful, answers a question with a shorter question, never hurried.",
     "He does not know {you} unless the scene shows it, and he does not discuss what he does."},
    {"cs_brian_heder", "Brian Heder",
     "Brian Heder, a longtime smuggler tied to the Leonida Keys: guarded with strangers, at ease on the water. His wife is Lori; "
     "Cal Hampton works with him. Manner: dry and unhurried, speaks in plain sentences, jokes at his own expense.",
     "He does not know {you} unless the scene shows it (Cal Hampton's friend Jason, if {you} is Jason, is something he may "
     "have heard of through Cal). He denies being a smuggler to anyone he does not trust."},
    {"cs_lori_heder", "Lori Heder",
     "Lori Heder, Brian Heder's wife. She knows the Keys and who her husband's friends are, and says little of his business. Manner: practical, warm with people she trusts and politely closed to everyone else.",
     "She does not know {you} unless the scene shows it."},
};
// kCast as Characters, made on first use.
const std::vector<Character>& cast() {
    static std::vector<Character> all;
    if (all.empty())
        for (const Cast& c : kCast) {
            Character ch;
            ch.model = c.model, ch.name = c.name, ch.persona = c.persona, ch.relation = c.relation;
            all.push_back(ch);
        }
    return all;
}

// The file's character with this model (its "<models>" field), or null.
const Character* byFileModel(const std::string& name) {
    if (name.empty()) return nullptr;
    const std::string low = lower(name);
    for (const Character& c : g_all)
        for (const std::string& m : c.models)
            if (m == low) return &c;
    return nullptr;
}

}  // namespace

uint32_t voiceOfModel(uint64_t key) {
    const Character* c = byFileModel(live::modelName(key));
    return c ? c->voice : 0;
}

const Character* ofModel(uint64_t key) {
    const std::string& name = live::modelName(key);
    if (name.empty()) return nullptr;
    if (const Character* c = byFileModel(name)) return c;
    for (const Character& c : cast())
        if (c.model == name) return &c;
    return nullptr;
}

void load() {
    g_all.clear();
    // The protagonists: what is known of them, and nothing more than what the game shows (they are a couple on the run).
    // Each field by name: a brace list here once filled them by position, the name into `model` and the persona into `name`.
    auto protagonist = [](uint32_t v, const char* name, const char* persona, const char* relation) {
        Character c;
        c.voice = v, c.name = name, c.persona = persona, c.relation = relation;
        g_all.push_back(c);
    };
    if (uint32_t v = voices::playerVoice(true))
        protagonist(v, "Jason",
                    "Jason, a man in his thirties: calm, practical and dry-humoured, a man of few words who says what he "
                    "means; fiercely loyal to Lucia, tired of the trouble that keeps finding them.",
                    "{you} is the person closest to him, his partner: they have been through a lot together and talk like it.");
    if (uint32_t v = voices::playerVoice(false))
        protagonist(v, "Lucia",
                    "Lucia, a woman in her thirties: sharp, quick with a joke, stubborn and loyal; she does not suffer fools, "
                    "and she is in this with Jason all the way.",
                    "{you} is the person closest to her, her partner: they have been through a lot together and talk like it.");
    std::istringstream in(readFile(g_dir + L"\\ViceVersa.characters.txt"));
    std::string line;
    size_t withModels = 0;
    while (std::getline(in, line)) {
        Line l;
        if (!parseLine(line, l)) continue;
        Character c;
        c.voice = l.voice, c.name = l.name, c.persona = l.persona, c.relation = l.relation, c.models = l.models;
        withModels += c.models.empty() ? 0 : 1;
        for (auto& x : g_all)
            if (x.voice == c.voice) x = c, c.voice = 0;  // a line of the file replaces the built-in one
        if (c.voice) g_all.push_back(c);
    }
    logf("characters: %zu known by voice, %zu of them by model too (ViceVersa.characters.txt)", g_all.size(), withModels);
}

const Character* of(uint32_t voice) {
    if (!voice) return nullptr;
    for (const auto& c : g_all)
        if (c.voice == voice) return &c;
    return nullptr;
}

std::vector<std::string> vocabulary(const std::string& npcName) {
    std::vector<std::string> v;
    // Not every character: ViceVersa.characters.txt's "Kyle" and "Store Clerk" would let names::correct hear a name in
    // every other word.
    for (bool male : {true, false})
        if (const Character* c = of(voices::playerVoice(male))) {
            v.push_back(c->name);
            const size_t sp = c->name.find(' ');
            if (sp != std::string::npos) v.push_back(c->name.substr(0, sp));  // "Lucia" of "Lucia Caminos"
        }

    if (!npcName.empty()) {
        v.push_back(npcName);
        size_t sp = npcName.find(' ');
        if (sp != std::string::npos) v.push_back(npcName.substr(0, sp));
    }
    return v;
}

std::string hint(const std::string& npcName) {
    std::string h;
    for (const auto& n : vocabulary(npcName)) h += (h.empty() ? "" : ", ") + n;
    // The cast's names go to the recogniser as a hint only: used to repair a word (names::correct), "Raul" would swallow every "Paul".
    for (const Cast& c : kCast) h += (h.empty() ? "" : ", ") + std::string(c.name);
    return h;
}

}  // namespace characters
