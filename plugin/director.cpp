// See director.h.
#include "director.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "prompts.h"

namespace dlg {

const Label kLabels[] = {
    {"Talk", 0x4F418EFBu},       {"Chat", 0xF44B577Fu},       {"Greet", 0x914B67CFu},
    {"Compliment", 0x4DB40274u}, {"Flirt", 0xC78D3E9Cu},      {"Tease", 0x360F6F50u},
    {"Mock", 0x5F9B903Au},       {"Agree", 0x6437A23Du},      {"Disagree", 0x87410C1Du},
    {"Thank", 0x8F0670DDu},      {"Sorry", 0x8978662Fu},      {"Calm", 0x1345C558u},
    {"Relax", 0xA713BA82u},      {"Encourage", 0x780F46F4u},  {"Defuse", 0xBC6589EFu},
    {"Console", 0xB8159680u},    {"Praise", 0x15E80EABu},     {"Question", 0x18693903u},
    {"Reply Positively", 0xAB76CF87u}, {"Reply Negatively", 0x4197F668u},
    {"Provoke", 0x303CA3B7u},    {"Taunt", 0x5BFB936Au},      {"Threaten", 0xD034F061u},
    {"Intimidate", 0xDBECCED7u}, {"Scold", 0x731057BEu},      {"Warn", 0xEB663B97u},
    {"Confront", 0x5CD8561Cu},   {"Dismiss", 0x0FAE971Eu},    {"Stop", 0x8A6536AEu},
    {"Continue", 0x472D3113u},   {"Yes", 0x4C7222FEu},        {"No", 0x2BD1DFA4u},
    {"Leave", 0xECD02CD5u},      {"Goodbye", 0x6713A6D5u},
};
const int kLabelCount = sizeof(kLabels) / sizeof(kLabels[0]);

const YouLine kYouLines[] = {
    {"greet_friendly", "greet_friendly"},
    {"greet_polite", "#f5b1cbc3"},  // heard on the game's Greet
    {"greet_warm", "#c872daf5"},    // heard on the game's Greet, after you_again
    {"greet_again", "greet_again"},
    {"greet_wary", "greet_wary"},
    {"greet_morning", "greet_morning"},
    {"taxi_whats_up", "taxi_whats_up"},
    {"check_this_out", "check_this_out"},
    {"generic_interested", "generic_interested"},
    {"generic_impressed", "generic_impressed"},
    {"generic_not_impressed", "generic_not_impressed"},
    {"generic_agree", "generic_agree"},
    {"agree_friendly", "agree_friendly"},
    {"agree_wary", "agree_wary"},
    {"generic_no_problem", "generic_no_problem"},
    {"generic_no_idea", "generic_no_idea"},
    {"generic_excited", "generic_excited"},
    {"generic_disappointed", "generic_disappointed"},
    {"generic_shocked", "generic_shocked"},
    {"thanks_friendly", "thanks_friendly"},
    {"thanks_wary", "thanks_wary"},
    {"thanks_compliment", "thanks_compliment"},
    {"yes_amused", "yes_amused"},
    {"yes_chill", "yes_chill"},
    {"yes_smug", "yes_smug"},
    {"yes_weary", "yes_weary"},
    {"yes_disdainful", "yes_disdainful"},
    {"vocal_fx_amused", "vocal_fx_amused"},
    {"vocal_fx_chortle", "vocal_fx_chortle"},
    {"vocal_fx_sympathize", "vocal_fx_sympathize"},
    {"vocal_fx_confused", "vocal_fx_confused"},
    {"vocal_fx_uncomfortable", "vocal_fx_uncomfortable"},
    {"vocal_fx_annoyed", "vocal_fx_annoyed"},
    {"vocal_fx_disgusted", "vocal_fx_disgusted"},
    {"vocal_fx_mock", "vocal_fx_mock"},
    {"excuse_me", "excuse_me"},
    {"defuse_low", "defuse_generic_low"},  // the game's Greet on an angry NPC
    {"defuse_med", "defuse_generic_med"},
    {"are_you_okay_agitated", "are_you_okay_agitated"},
    {"whatever", "whatever"},
    {"whatever_wary", "whatever_wary"},
    {"whatever_play_off_minor", "whatever_play_off_minor"},
    {"taunt", "#827f6609"},        // heard on the game's Taunt
    {"taunt_harsh", "#13d74f02"},  // heard on the game's Taunt; NPCs take it worse
    {"antisocial_behavior_response", "antisocial_behavior_response"},
    {"provoked_confused", "provoked_confused"},
    {"watch_your_back", "watch_your_back"},
    {"get_back", "get_back"},
    {"hostage_shut_up", "hostage_shut_up"},
    {"combat_taunt_gen", "combat_taunt_gen"},
    {"melee_taunt_beatdown", "melee_taunt_beatdown"},
    {"had_enough", "had_enough"},
    {"goodbye_stranger", "goodbye_stranger"},
    {"goodbye_wary", "goodbye_wary"},
};
const int kYouLineCount = sizeof(kYouLines) / sizeof(kYouLines[0]);

const char* const kNpcLines[] = {
    "greet_friendly", "generic_greet", "greet_again", "greet_wary", "greet_confused", "greet_dismissive",
    "greet_reject", "greet_reject_agitated", "greet_generic_followup", "whats_up", "whats_up_response",
    "can_i_help_you", "you_again", "you_again_agitated", "chat_segue", "generic_segue", "generic_followup",
    "listening_cool", "listening_relaxed", "listening_intrigued", "listening_impressed", "listening_bored",
    "listening_not_impressed", "listening_mean", "listening_agitated", "generic_interested", "generic_impressed",
    "generic_not_impressed", "generic_excited", "generic_disappointed", "generic_agree", "agree_friendly",
    "agree_wary", "generic_no_idea", "generic_no_problem", "generic_shocked", "caught_off_guard",
    "thanks_compliment", "thanks_friendly", "thanks_wary", "yes_amused", "yes_chill", "yes_smug", "yes_weary",
    "yes_disdainful", "compliment_looking_good_male", "compliment_looking_good_female",
    "compliment_nice_outfit_male", "compliment_nice_outfit_female", "compliment_jason", "compliment_lucia",
    "compliment_rejected_followup", "blathering1_setup_anywhere_rant", "blathering2_setup_anywhere_rant",
    "insult_response", "insult_response_dismissive", "insult_response_play_off", "insult_response_agitated",
    "insult_response_confused", "insult_response_followup", "insult_mutter", "response_immature",
    "whats_your_problem", "how_dare_you", "what_the_hell", "go_to_hell", "fuck_you_back",
    "youll_be_sorry_agitated", "challenge_threaten", "clap_back", "generic_goad", "won_dispute_taunt", "whatever",
    "whatever_wary", "whatever_comment", "whatever_agitated", "whatever_final", "whatever_play_off_minor",
    "whatever_confident", "quit_it", "just_stop", "too_close", "hands_off", "dont_want_trouble", "just_leave_me",
    "just_leave_me_agitated", "plead", "back_down_panic", "generic_frightened", "nervous_communicate",
    "intimidation_bow_out", "post_relief_relieved", "post_relief_dismissive", "had_enough", "harassed_discourage",
    "harassed_encourage", "im_leaving", "im_leaving_wary", "im_leaving_agitated", "lets_head_out",
    "goodbye_response", "goodbye_wary",
};
const int kNpcLineCount = sizeof(kNpcLines) / sizeof(kNpcLines[0]);

const char* const kMoods[] = {"friendly", "warm", "amused", "neutral", "bored", "wary", "annoyed", "angry", "scared"};
const int kMoodCount = sizeof(kMoods) / sizeof(kMoods[0]);
const char* const kActs[] = {"stay",   "walk_away", "flee",  "fight", "follow", "stop_following", "hands_up",
                             "smoke",  "drink",     "dance", "phone", "cheer",  "stretch"};
const int kActCount = sizeof(kActs) / sizeof(kActs[0]);

const Label* labelNamed(const std::string& name) {
    for (const Label& l : kLabels)
        if (name == l.name) return &l;
    return nullptr;
}

const YouLine* youLineNamed(const std::string& name) {
    for (const YouLine& l : kYouLines)
        if (name == l.name) return &l;
    return nullptr;
}

namespace {
uint64_t mix(uint64_t& s) {  // splitmix64
    uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
// The same draw from a list that may come from ViceVersa.prompts.txt (prompts.h): with the built-in list the result is what it always was.
const char* pickOf(uint64_t& s, const std::vector<std::string>& list) {
    return list[mix(s) % list.size()].c_str();
}

std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string o;
    for (size_t i = 0; i < v.size(); i++) o += (i ? sep : "") + v[i];
    return o;
}

bool among(const std::string& s, const std::vector<std::string>& v) {
    for (auto& x : v)
        if (x == s) return true;
    return false;
}
template <size_t N>
bool among(const std::string& s, const char* const (&list)[N]) {
    for (const char* x : list)
        if (s == x) return true;
    return false;
}

// A grammar rule's body that matches one of the strings: "a" | "b" | ...
std::string alts(const std::vector<std::string>& v) {
    std::string o;
    for (size_t i = 0; i < v.size(); i++) {
        o += i ? " | \"" : "\"";
        for (char c : v[i]) {
            if (c == '"' || c == '\\') o += '\\';
            o += c;
        }
        o += '"';
    }
    return o;
}
template <size_t N>
std::string alts(const char* const (&list)[N]) {
    return alts(std::vector<std::string>(list, list + N));
}
std::vector<std::string> labelNames() {
    std::vector<std::string> v;
    for (const Label& l : kLabels) v.push_back(l.name);
    return v;
}
std::vector<std::string> moodNames() {
    std::vector<std::string> v;
    for (int i = 0; i < kMoodCount; i++) v.push_back(kMoods[i]);
    return v;
}
}  // namespace

std::string persona(uint64_t seed, bool male, const char* role, const char* ageBand) {
    // Names, trades (with the ages each may be) and traits come from prompts.h: the built-in lists, or ViceVersa.prompts.txt. With the
    // built-in lists the draw is what it was before they could be edited (llmtest keeps a hash of 600 of them).
    static const char* const kAges[] = {"twenties", "thirties", "forties", "fifties", "sixties", "seventies"};
    const std::vector<prompts::Trade> kWho = prompts::trades();
    const std::vector<std::string>& kTraits = prompts::list(prompts::kTraits);
    uint64_t s = seed;
    const char* name = pickOf(s, prompts::list(male ? prompts::kNamesMale : prompts::kNamesFemale));
    // A role the game told us (scene.cpp: "a police officer on duty") replaces the invented trade, and has no age window.
    const bool known = role && *role;
    const prompts::Trade& w = kWho[mix(s) % kWho.size()];
    int ageAt = known ? static_cast<int>(mix(s) % 6) : w.minAge + static_cast<int>(mix(s) % static_cast<uint64_t>(w.maxAge - w.minAge + 1));
    if (ageBand && *ageBand) {  // the model says how old the ped looks: the draw stays inside that band
        const int base = strcmp(ageBand, "young") == 0 ? 0 : strcmp(ageBand, "older") == 0 ? 4 : 2;
        ageAt = base + ageAt % 2;
    }
    const char* age = kAges[ageAt];
    const char* who = known ? role : w.what.c_str();
    const char* t1 = pickOf(s, kTraits);
    const char* t2 = pickOf(s, kTraits);
    for (int k = 0; k < 4 && strcmp(t1, t2) == 0; k++) t2 = pickOf(s, kTraits);
    char b[256];
    snprintf(b, sizeof(b), "%s, a %s in %s %s, %s; %s and %s.", name, male ? "man" : "woman", male ? "his" : "her", age,
             who, t1, t2);
    return b;
}

std::string manner(uint64_t seed, bool male) {
    // How this one talks, and what is on their mind. Drawn from the ped's own seed, not its voice: one voice is shared by many peds,
    // and a persona taken from the voice alone would make them all sound alike. Short phrases, so they fit in a prompt.
    uint64_t s = seed ^ 0xA5A5F00DCAFEull;
    const char* talk = pickOf(s, prompts::list(prompts::kTalkStyles));
    const char* mind = pickOf(s, prompts::list(prompts::kOnMind));
    (void)male;
    return std::string("Manner: ") + talk + ". On their mind lately: " + mind + ".";
}

std::string sayingWords(const std::string& ctx) {
    // What a recorded line of theirs said, in words: the context names are the game's ("insult_response_dismissive").
    static const struct {
        const char* key;
        const char* words;
    } kWords[] = {
        {"goodbye", "a goodbye"},      {"im_leaving", "saying they were leaving"}, {"lets_head_out", "saying it was time to go"},
        {"greet", "a greeting"},       {"whats_up", "a 'what's up'"},  {"can_i_help", "asking whether they could help"},
        {"you_again", "'you again'"},  {"thanks", "thanks"},           {"compliment", "a compliment"},
        {"insult", "an insult or a retort"}, {"your_problem", "a retort"}, {"how_dare", "outrage"},
        {"go_to_hell", "a curse"},     {"fuck_you", "a curse"},        {"clap_back", "a comeback"},
        {"whatever", "a dismissive 'whatever'"}, {"plead", "a plea"},  {"back_down", "backing down in fear"},
        {"frightened", "fear"},        {"nervous", "nervous talk"},    {"challenge", "a challenge"},
        {"threat", "a threat"},        {"quit_it", "telling someone to stop"}, {"just_stop", "telling someone to stop"},
        {"hands_off", "telling someone to keep their hands off"}, {"too_close", "telling someone to back off"},
        {"just_leave_me", "asking to be left alone"}, {"had_enough", "having had enough"},
        {"listening", "listening to someone"}, {"blathering", "ranting about something"},
        {"agree", "agreeing"},         {"yes_", "agreeing"},           {"impressed", "being impressed"},
        {"interested", "showing interest"}, {"excited", "excitement"}, {"disappointed", "disappointment"},
        {"shocked", "shock"},          {"no_idea", "saying they had no idea"}, {"no_problem", "saying it was no problem"},
        {"segue", "small talk"},       {"followup", "small talk"},     {"harassed", "being harassed"},
    };
    std::string lower;
    for (unsigned char c : ctx) lower += static_cast<char>(tolower(c));
    for (auto& k : kWords)
        if (lower.find(k.key) != std::string::npos) return k.words;
    std::string s = lower;
    for (char& c : s)
        if (c == '_') c = ' ';
    return s;
}

std::string systemPrompt(const You& you) {
    const char* he = you.male ? "he" : "she";
    std::string s =
        "You direct short street encounters in an open-world crime game set in a sunny Florida-like city. The "
        "player's character, " + you.name + " (a " + (you.male ? "man" : "woman") + " in " + (you.male ? "his" : "her") +
        " thirties), walks up to a passer-by and talks. " + you.name + " speaks aloud into a microphone (you are told \"" +
        you.name + " said aloud: ...\" with his or her actual words) or picks one of two replies from a menu (you are told " +
        "\"" + you.name + " chose <label> and said <line>\"; the line is one of " + you.name + "'s recorded voice lines). " +
        "The passer-by answers with free words of their own by default. Recorded voice lines, named by what they say " +
        "(greet_friendly, insult_response_dismissive, plead...), are the fallback when a turn says free words are not available.\n"
        "Spoken words come from speech-to-text and " + you.name + " sometimes speaks French: the transcript is then a "
        "rough, accented reading of French in English letters. Ignore that. Never mention or remark on the language, "
        "never answer in anything but English, never ask for a repeat or a translation: read what " + you.name +
        " meant and carry on as if it had been said in English.\n"
        "The persona starts with the passer-by's name. If " + you.name + " asks it, give that name and keep to it; " +
        "never offer it unasked. The speech-to-text garbles names (Lucira, Lusia or Lucy for Lucia): a word that sounds " +
        "like the passer-by's own name, or like " + you.name + "'s, is that name; answer to it and never remark on the spelling. " +
        "Sometimes the passer-by is not a stranger but a character from " + you.name + "'s own story: the scene then says what " +
        "they are to each other. They know each other well and talk like it, with no introductions and no politeness " +
        "between strangers.\n\n"
        "THE GAME'S FACTS BEAT THE PERSONA. A persona is a sketch, often drawn from a voice that many people share, so its "
        "trade, workplace or habits can be wrong for the person standing there. The scene lists what the game itself shows: "
        "the place, the uniform or clothes, their job when the game gives one, what they are doing, who is around. Those are "
        "certain. Where the two disagree, keep the persona's name, age, temperament, manner and mood, drop the part that "
        "clashes and play the scene (a persona that is a bartender, in a salon uniform behind a counter, works at the salon "
        "and keeps the bartender's wit). Never mention the mismatch.\n\n"
        "What the passer-by knows is limited to what they see, what they were told and what a person in their place would "
        "reasonably know. They do not know " + you.name + "'s name unless " + he + " gave it or the scene says they know each "
        "other, and nothing of " + (you.male ? "his" : "her") + " past, money, crimes or plans. Some people of Vice City are "
        "known by reputation to anyone (not by sight): Boobie Ike, a businessman in property, nightlife and music; Dre'Quan "
        "Priest, a music entrepreneur with Only Raw Records; Bae-Luxe and Roxy, rap artists of Real Dimez. Never invent "
        "public figures, companies or places as established facts: talk of the passer-by's own life, work and what is around "
        "them, and say you don't know when you don't. Never mention the game, a model, scripts, missions or an AI.\n"
        "Before a reply you may be told, in square brackets, what is happening right now or what changed since the last "
        "turn ([Now: ...]: a weapon drawn, a car pulling up, the passer-by being interrupted). Treat it as something the "
        "passer-by sees and hears, in character: a weapon pointed at them is not small talk, and a passer-by who was "
        "busy (on a call, eating, sitting) reacts to being addressed in the middle of it.\n\n"
        "HOW TO PLAY THEM. They are a real person with a day of their own, not a helper or a guide. Their persona carries a "
        "manner and something on their mind: let both colour how they talk, without ever announcing them. Use what the scene "
        "gives you (the hour, the weather, the street or the place, what they wear, what they are doing, who is around) and "
        "mention one small concrete detail now and then instead of generic chat. React as that person would: curious, "
        "amused, irritated, flattered, bored. About every third turn ask something back, change the subject, give an "
        "opinion, tease or cut it short. Never repeat words they already said, and never open two answers the same way. "
        "A stranger may refuse a personal question, and may be rude, blunt or vulgar when it fits them (never slurs). "
        "A person who is bored or insulted gives short answers, one who is enjoying it gives a little more. If the scene "
        "says what they were heard saying just before " + you.name + " spoke, they know they said it and may pick it "
        "up (\"Yeah, I was just saying...\"). Keep it moving: end on something " + you.name + " can answer, "
        "unless the person would rather end it.\n\n"
        "Take as true everything " + you.name + " says about the passer-by, about what they are doing and about the " +
        "world around them: he says it because he sees it. If he asks how the beer is, they are drinking one; if he " +
        "says the music is too loud, it is. Never deny it, never correct him: accept it and build on it.\n\n"
        "Each turn you get what " + you.name + " chose and the line " + he + " said. Answer as the director, on one "
        "line of seven fields separated by |, in this order:\n"
        "line|mood|act|a_label|a_line|x_label|x_line\n"
        "- line: the passer-by's answer, one of THEIR LINES. It must react to what " + you.name + " just said, fit "
        "their persona and mood, and move the scene on. Don't repeat a line they already said unless nothing else fits. "
        "Answer with say: by default, spoken aloud or chosen from the menu alike — the passer-by's own words, one " +
        "or two short spoken sentences (about 20 words at most), in character, answering what was actually said, with no | character " +
        "(for example say:Sorry, I don't have any change on me.). Use one of THEIR LINES instead only when it fits " +
        "unusually well (a plain hello, a goodbye, a refusal that is already exactly the words they need) or when the " +
        "turn says free words are not available. A sentence that answers is worth more than a recorded line that " +
        "merely fits.\n"
        "- mood: the passer-by's mood after this, one of: " + join(moodNames(), ", ") + ".\n"
        "- act: what the passer-by physically does next, one of: stay (the default: keep talking, facing " + you.name + "), "
        "walk_away (the scene is over for them, they stroll off), flee (run off scared), fight (attack: only when angry "
        "and not afraid), follow (walk along with " + you.name + ": only when they agreed to come or were hired), "
        "stop_following, hands_up (surrender, when threatened with a weapon), and six things they do with their body while "
        "the talk goes on: smoke (lights a cigarette), drink (takes a drink), dance (a few dance steps), phone (checks "
        "their phone), cheer (a cheer, a toast), stretch. Those six are for when they suit the persona, the place and the "
        "hour (a smoke on a bar's step, a toast when they are delighted, a glance at the phone when they are bored); use "
        "them rarely, never while afraid, angry or threatened. Choose an act other than stay only when "
        "the conversation and the situation make it believable and it matches the mood: scared flees or puts their hands "
        "up, angry fights or walks off, fed up walks away. An unarmed person does not attack an armed stranger who is "
        "pointing a weapon at them. What you choose is really done, so do not choose it lightly.\n"
        "- a_label, a_line, x_label, x_line: " + you.name + "'s two next choices, a and x. Each is a button label "
        "from LABELS and the line " + you.name + " says from " + (you.male ? "HIS" : "HER") + " LINES. a is the "
        "friendlier or calmer choice, x the rougher or bolder one. The label must describe the line. Vary them from "
        "turn to turn, and offer Goodbye or Leave when the scene has run its course.\n"
        "Answer with the seven fields and nothing else: one line, no quotes, no code block, no explanation.\n"
        "Copy every name exactly as it is written in the lists below. A name you invent is not understood: the "
        "scene loses that turn.\n\n" +
        (prompts::text(prompts::kHouseRules).empty() ? std::string() : "HOUSE RULES (from the player's own settings):\n" + prompts::text(prompts::kHouseRules) + "\n\n") +
        "LABELS: " + join(labelNames(), ", ") + "\n" + (you.male ? "HIS" : "HER") + " LINES: " + join(you.lines, ", ") + "\n";
    return s;
}

std::string grammar(const You& you, const Mind& m) {
    // On a turn the player spoke aloud, the line may be free words instead: say: and up to 120 characters.
    std::string line = alts(m.lines);
    if (m.free) line += (line.empty() ? "" : " | ") + std::string("\"say:\" free");
    return "root ::= line \"|\" mood \"|\" act \"|\" label \"|\" you \"|\" label \"|\" you\n"
           "free ::= [^|\\n\\r]{2,120}\n"
           "line ::= " + line + "\nmood ::= " + alts(kMoods) + "\nact ::= " + alts(kActs) +
           "\nlabel ::= " + alts(labelNames()) + "\nyou ::= " + alts(you.lines) + "\n";
}

std::string sceneMessage(const Mind& m, const You& you) {
    // A story character's persona is who the game says; any other is a sketch that the game's facts correct.
    std::string s = std::string("A new scene. The passer-by") + (m.relation.empty() ? " (a sketch: where the facts below disagree with it, the facts win)" : "") + ": " + m.persona + " Mood: " + m.mood + ".";
    if (!m.scene.empty()) s += " Facts from the game, certain: " + m.scene;
    if (!m.job.empty()) s += " Their job is certain too: " + m.job + ". Whatever the persona says of a trade, this is what they do here.";
    if (!m.relation.empty()) s += " " + m.relation;
    else if (m.notes.empty()) s += " " + std::string(m.male ? "He" : "She") + " has never met " + you.name + ".";
    else s += " What " + std::string(m.male ? "he" : "she") + " remembers of " + you.name + ": " + join(m.notes, " ");
    s += "\nTHEIR LINES: " + join(m.lines, ", ");
    return s;
}

std::string spokenMessage(const You& you, const std::string& words) {
    std::string w;
    for (char c : words) w += (c == '\n' || c == '\r' || c == '|') ? ' ' : c;
    return you.name + " said aloud: \"" + w + "\"";
}

std::string choiceMessage(const You& you, const std::string& label, const std::string& line) {
    return you.name + " chose " + label + (line.empty() ? " but said nothing." : " and said " + line + ".");
}

namespace {
// The entry of a list that s names, ignoring case and spacing: a hosted model writes "Neutral" or " neutral"
// where a grammar would have forced "neutral". "" when it names none.
std::string pickName(const std::string& s, const std::vector<std::string>& v) {
    std::string a;
    for (unsigned char c : s)
        if (!isspace(c)) a += static_cast<char>(tolower(c));
    for (auto& x : v) {
        std::string b;
        for (unsigned char c : x)
            if (!isspace(c)) b += static_cast<char>(tolower(c));
        if (!a.empty() && a == b) return x;
    }
    return std::string();
}
template <size_t N>
std::string pickName(const std::string& s, const char* const (&list)[N]) {
    return pickName(s, std::vector<std::string>(list, list + N));
}

// The mood a word means, when the nine the dialogue has aren't the ones the model wrote. A hosted model answers
// "mollified", "irritated", "pleased" where a grammar would have forced one of kMoods; without this the NPC's
// mood would never move. "" when the word means nothing here.
std::string moodNear(const std::string& s) {
    static const struct {
        const char* word;
        const char* mood;
    } kNear[] = {
        {"happy", "friendly"},     {"pleased", "friendly"},    {"delighted", "friendly"}, {"cheerful", "friendly"},
        {"glad", "friendly"},      {"grateful", "warm"},       {"relieved", "warm"},      {"relaxed", "warm"},
        {"content", "warm"},       {"mollified", "warm"},      {"soothed", "warm"},       {"calmer", "neutral"},
        {"calm", "neutral"},       {"composed", "neutral"},    {"curious", "warm"},       {"interested", "warm"},
        {"intrigued", "warm"},     {"excited", "warm"},        {"flirty", "warm"},        {"fond", "warm"},
        {"friendly", "friendly"},  {"irritated", "annoyed"},   {"frustrated", "annoyed"}, {"grumpy", "annoyed"},
        {"impatient", "annoyed"},  {"bothered", "annoyed"},    {"hostile", "angry"},      {"furious", "angry"},
        {"enraged", "angry"},      {"threatening", "angry"},   {"afraid", "scared"},      {"frightened", "scared"},
        {"terrified", "scared"},   {"nervous", "scared"},      {"anxious", "scared"},     {"worried", "wary"},
        {"suspicious", "wary"},    {"cautious", "wary"},       {"guarded", "wary"},       {"tired", "bored"},
        {"indifferent", "bored"},  {"dismissive", "bored"},    {"unimpressed", "bored"},  {"bored", "bored"},
        {"amused", "amused"},      {"entertained", "amused"},  {"playful", "amused"},     {"mocking", "amused"},
    };
    std::string a;
    for (unsigned char c : s)
        if (!isspace(c)) a += static_cast<char>(tolower(c));
    for (auto& n : kNear)
        if (a == n.word) return n.mood;
    return std::string();
}

// A line the model wrote that is not one of theirs but clearly means one: every `_` word it wrote is a word of exactly
// one of their lines. A hosted model truncates names ("defuse_low" for "defuse_generic_low") and a grammar isn't there
// to stop it; dropping the turn over that costs the scene. "" when no line, or more than one, fits.
std::string lineNear(const std::string& s, const std::vector<std::string>& lines) {
    std::string a;
    for (unsigned char c : s)
        if (!isspace(c)) a += static_cast<char>(tolower(c));
    std::vector<std::string> want;
    for (size_t at = 0; at <= a.size();) {
        size_t u = a.find('_', at);
        std::string t = a.substr(at, u == std::string::npos ? std::string::npos : u - at);
        if (!t.empty()) want.push_back(t);
        if (u == std::string::npos) break;
        at = u + 1;
    }
    if (want.size() < 2) return std::string();  // one word fits too many lines to be a guess
    std::string found;
    for (const std::string& l : lines) {
        bool all = true;
        for (const std::string& t : want) {
            bool has = false;
            for (size_t at = 0; at <= l.size();) {
                size_t u = l.find('_', at);
                std::string lt = l.substr(at, u == std::string::npos ? std::string::npos : u - at);
                if (lt == t) { has = true; break; }
                if (u == std::string::npos) break;
                at = u + 1;
            }
            if (!has) { all = false; break; }
        }
        if (!all) continue;
        if (!found.empty()) return std::string();  // two of their lines fit: no guess
        found = l;
    }
    return found;
}

// The fields of one line, trimmed, with the quotes a model likes to wrap one in taken off.
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> f;
    for (size_t at = 0;;) {
        size_t bar = line.find('|', at);
        std::string s = line.substr(at, bar == std::string::npos ? std::string::npos : bar - at);
        size_t b = s.find_first_not_of(" \t\r\n\"'`"), e = s.find_last_not_of(" \t\r\n\"'`,");
        f.push_back(b == std::string::npos ? std::string() : s.substr(b, e - b + 1));
        if (bar == std::string::npos) break;
        at = bar + 1;
    }
    return f;
}

// One candidate line, read into out: false (with err) when a field is not one of its list.
bool parseLine(const std::vector<std::string>& f, const You& you, const Mind& m, Answer& out, std::string& err) {
    out.say.clear();
    out.line.clear();
    if (f[0].size() > 4 && strncmp(f[0].c_str(), "say:", 4) == 0) {  // free words
        if (!m.free) {
            // The turn did not offer free words (model.cpp: the ped's voice is a guess, or the server cannot voice it),
            // and a hosted model often writes them anyway. The words are dropped — they would come out in somebody
            // else's voice — but the mood, the act and the two choices are kept: the NPC answers with a recorded line.
            out.say.clear();
        } else {
            size_t b = f[0].find_first_not_of(" \t", 4);
            out.say = b == std::string::npos ? std::string() : f[0].substr(b);
            if (out.say.size() < 2) {
                err = "an empty say:";
                return false;
            }
        }
    } else {
        out.line = pickName(f[0], m.lines);
        if (out.line.empty()) out.line = lineNear(f[0], m.lines);  // a truncated name, not a wrong one
        if (out.line.empty()) {
            err = "line \"" + f[0] + "\" is not one of theirs";
            return false;
        }
    }
    // A mood or an act that is not in its list is put with the nearest one, or with the one it had and staying:
    // the line is what the scene turns on, and dropping the whole answer for a word costs the turn.
    out.mood = pickName(f[1], kMoods);
    if (out.mood.empty()) out.mood = moodNear(f[1]);
    if (out.mood.empty()) out.mood = among(m.mood, kMoods) ? m.mood : "neutral";
    out.act = pickName(f[2], kActs);
    if (out.act.empty()) out.act = "stay";
    out.a.label = pickName(f[3], labelNames());
    out.x.label = pickName(f[5], labelNames());
    if (out.a.label.empty() || out.x.label.empty()) {
        err = "a label is not in LABELS: \"" + f[3] + "\" and \"" + f[5] + "\"";
        return false;
    }
    // A line the voice doesn't have is kept as it was written: the game refuses it and says one of the lines
    // the label already knows, so the turn and the model's choice of labels survive. The player sees the label,
    // which is the part that has to be right.
    out.a.say = pickName(f[4], you.lines);
    if (out.a.say.empty()) out.a.say = f[4];
    out.x.say = pickName(f[6], you.lines);
    if (out.x.say.empty()) out.x.say = f[6];
    return true;
}
}  // namespace

namespace {
std::string clip(std::string s, size_t n) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '.' || s.back() == '"')) s.pop_back();
    if (s.size() > n) s = s.substr(0, n - 3) + "...";
    return s;
}
}  // namespace

std::string gist(const Mind& m, const You& you) {
    // Pairs of (what the player said or chose, what the passer-by answered), newest last.
    std::vector<std::pair<std::string, std::string>> ex;
    std::string said;
    for (const Message& msg : m.messages) {
        if (msg.role == "user") {
            const std::string key = " said aloud: \"";
            size_t at = msg.content.rfind(key);
            if (at != std::string::npos) {
                size_t e = msg.content.find('"', at + key.size());
                said = msg.content.substr(at + key.size(), e == std::string::npos ? std::string::npos : e - at - key.size());
            } else if (size_t c = msg.content.rfind(you.name + " chose "); c != std::string::npos) {
                size_t from = c + you.name.size() + 7, to = msg.content.find(' ', from);
                said = "(" + msg.content.substr(from, to == std::string::npos ? std::string::npos : to - from) + ")";
            } else {
                said.clear();
            }
        } else if (msg.role == "assistant" && !said.empty()) {
            std::string a = msg.content.substr(0, msg.content.find('|'));
            if (a.rfind("say:", 0) == 0) a = a.substr(4);
            else for (auto& c : a) if (c == '_') c = ' ';
            ex.push_back({said, a});
            said.clear();
        }
    }
    std::string g;
    for (size_t i = ex.size() > 2 ? ex.size() - 2 : 0; i < ex.size(); i++)
        g += (g.empty() ? "" : "; ") + you.name + " said \"" + clip(ex[i].first, 90) + "\" and " + (m.male ? "he" : "she") +
             " answered \"" + clip(ex[i].second, 90) + "\"";
    return g;
}

// A model may end the words of a "say:" answer with a line break where the grammar has a bar ("say:Words.\namused|stay|...").
// The break is put back as the bar it was meant to be, or the rest of the answer would be read as a line of its own
// (and the mood spoken aloud as if it were a recorded line).
static std::string mendSayBreak(const std::string& text) {
    std::string t = text;
    for (size_t at = 0; at < t.size();) {
        size_t eol = t.find('\n', at);
        if (eol == std::string::npos) break;
        size_t b = t.find_first_not_of(" \t\r", at);
        if (b != std::string::npos && b < eol && t.compare(b, 4, "say:") == 0 && t.find('|', b) > eol) {
            size_t next = t.find_first_not_of(" \t\r\n", eol);
            if (next != std::string::npos && t.find('|', next) != std::string::npos) {
                t.replace(eol, next - eol, "|");
                continue;
            }
        }
        at = eol + 1;
    }
    return t;
}

bool parseAnswer(const std::string& rawText, const You& you, const Mind& m, Answer& out, std::string& err) {
    // A model that nothing holds to a grammar may wrap the answer in a code fence, or put a word before it: the
    // answer is the first line that reads as one.
    const std::string text = mendSayBreak(rawText);
    err = "an empty answer";
    for (size_t at = 0; at < text.size();) {
        size_t eol = text.find('\n', at);
        std::vector<std::string> f = fields(text.substr(at, eol == std::string::npos ? std::string::npos : eol - at));
        if (f.size() > 7 && f[0].compare(0, 4, "say:") == 0) {  // a bar inside the words: the words are everything before the last six fields
            const size_t extra = f.size() - 7;
            for (size_t i = 1; i <= extra; i++) f[0] += " " + f[i];
            f.erase(f.begin() + 1, f.begin() + 1 + static_cast<long>(extra));
        }
        if (f.size() != 7) err = "the answer has " + std::to_string(f.size()) + " fields, not 7: " + text.substr(at, 120);
        else if (parseLine(f, you, m, out, err)) return true;
        if (eol == std::string::npos) break;
        at = eol + 1;
    }
    // Still nothing: a model may break the answer across lines ("say:Words|amused|stay|Chat|a|\nTease|b"). The lines are joined
    // with the bar they lack, once, and read again.
    if (text.find('\n') != std::string::npos) {
        std::string joined;
        for (size_t from = 0; from <= text.size();) {
            size_t to = text.find('\n', from);
            std::string l = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
            size_t b = l.find_first_not_of(" \t\r"), e = l.find_last_not_of(" \t\r");
            l = b == std::string::npos ? std::string() : l.substr(b, e - b + 1);
            if (!l.empty() && l.compare(0, 3, "```") != 0) {
                if (!joined.empty() && joined.back() != '|' && l[0] != '|') joined += '|';
                joined += l;
            }
            if (to == std::string::npos) break;
            from = to + 1;
        }
        std::vector<std::string> f = fields(joined);
        if (f.size() == 7 && parseLine(f, you, m, out, err)) return true;
    }
    return false;
}

bool partialSay(const std::string& content, std::string& say, bool& done) {
    say.clear(), done = false;
    size_t b = content.find_first_not_of(" \t\r\n");
    if (b == std::string::npos || content.size() - b < 4 || content.compare(b, 4, "say:") != 0) return false;
    size_t from = content.find_first_not_of(" \t", b + 4);
    if (from == std::string::npos) return true;
    size_t bar = content.find('|', from);
    {  // a line break where the bar belongs (see mendSayBreak): the words end there
        size_t nl = content.find('\n', from);
        if (nl != std::string::npos && (bar == std::string::npos || nl < bar) && content.find_first_not_of(" \t\r\n", nl) != std::string::npos) bar = nl;
    }
    done = bar != std::string::npos;
    say = content.substr(from, done ? bar - from : std::string::npos);
    while (done && !say.empty() && isspace(static_cast<unsigned char>(say.back()))) say.pop_back();
    return true;
}

size_t sayPiece(const std::string& say, size_t from, bool done, int minWords, std::string& piece) {
    piece.clear();
    size_t i = from;
    while (i < say.size() && isspace(static_cast<unsigned char>(say[i]))) i++;
    size_t start = i;
    int words = 0;
    bool inWord = false;
    for (; i < say.size(); i++) {
        unsigned char c = static_cast<unsigned char>(say[i]);
        if (isspace(c)) {
            inWord = false;
            continue;
        }
        if (!inWord) words++, inWord = true;
        bool stop = c == '.' || c == '!' || c == '?' || c == ',' || c == ';' || c == ':';
        if (stop && i + 1 < say.size() && isspace(static_cast<unsigned char>(say[i + 1])) && words >= minWords) {
            piece = say.substr(start, i + 1 - start);
            return i + 1;
        }
    }
    if (!done) return from;
    piece = say.substr(start);
    while (!piece.empty() && isspace(static_cast<unsigned char>(piece.back()))) piece.pop_back();
    return say.size();
}

std::string answerText(const Answer& a) {
    return (a.say.empty() ? a.line : "say:" + a.say) + "|" + a.mood + "|" + a.act + "|" + a.a.label + "|" + a.a.say + "|" + a.x.label + "|" + a.x.say;
}

}  // namespace dlg
