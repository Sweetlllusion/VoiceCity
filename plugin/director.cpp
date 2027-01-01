// See director.h.
#include "director.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "json.h"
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

const char* const kMoods[] = {"friendly", "warm",  "flirty", "amused",  "excited", "neutral",
                              "bored",    "sad",   "wary",   "annoyed", "angry",   "scared"};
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
// The same draw from a list that may come from VoiceCity.prompts.txt (prompts.h): with the built-in list the result is what it always was.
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
    // Names, trades (with the ages each may be) and traits come from prompts.h: the built-in lists, or VoiceCity.prompts.txt. With the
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

std::string manner(uint64_t seed) {
    // How this one talks, and what is on their mind. Drawn from the ped's own seed, not its voice: one voice is shared by many peds,
    // and a persona taken from the voice alone would make them all sound alike. Short phrases, so they fit in a prompt.
    uint64_t s = seed ^ 0xA5A5F00DCAFEull;
    const char* talk = pickOf(s, prompts::list(prompts::kTalkStyles));
    const char* mind = pickOf(s, prompts::list(prompts::kOnMind));
    return std::string("Manner: ") + talk + ". On their mind lately: " + mind + ".";
}

namespace {
// The jobs the game's own lines name: a voice with "bartender_welcome" is a bartender's. The first prefix that fits wins.
const struct {
    const char* prefix;
    const char* job;
} kJobs[] = {
    {"dancer_", "a dancer at the club: dances on the floor, lap dances and private dances for the customers, for tips"},
    {"vocal_fx_private_dance", "a dancer at the club: dances on the floor, lap dances and private dances for the customers, for tips"},
    {"bartender_", "a bartender here, serving drinks"},
    {"bouncer_", "a bouncer here, keeping order"},
    {"bottle_girl_", "a bottle girl here, bringing bottles to the tables"},
    {"waitstaff_", "on the wait staff here, serving the tables"},
    {"clerk_", "a clerk here, behind the counter"},
    {"security_", "a security guard here"},
    {"promoter_", "a promoter, out drumming up customers for a business nearby"},
};
}  // namespace

// The probes for a ped's job (DOES_CONTEXT_EXIST_FOR_THIS_PED): one line each job's voices have and nobody else's do.
const char* const kJobProbes[] = {"dancer_farewell", "bartender_welcome", "bouncer_greet", "bottle_girl_deliver_bottle",
                                  "waitstaff_thanks", "clerk_bored_riff", "security_back_down", "promoter_response_agree"};
const int kJobProbeCount = sizeof(kJobProbes) / sizeof(kJobProbes[0]);

std::string jobOfContext(const std::string& ctx) {
    std::string lower;
    for (unsigned char c : ctx) lower += static_cast<char>(tolower(c));
    for (auto& j : kJobs)
        if (lower.rfind(j.prefix, 0) == 0) return j.job;
    return std::string();
}

std::string sayingWords(const std::string& ctx) {
    // What a recorded line of theirs said, in words: the context names are the game's ("insult_response_dismissive").
    std::string lower;
    for (unsigned char c : ctx) lower += static_cast<char>(tolower(c));
    // A wordless sound (a grunt, a laugh, a dancer's breath): nothing anyone would say they "heard them saying".
    if (lower.find("vocal_fx") != std::string::npos || lower.rfind("breath", 0) == 0 || lower.rfind("exert", 0) == 0 ||
        lower.rfind("pain", 0) == 0)
        return std::string();
    // A job's line ("bartender_welcome_club"): what it says is in the rest of the name (jobOfContext says the job).
    for (auto& j : kJobs)
        if (lower.rfind(j.prefix, 0) == 0 && j.prefix[strlen(j.prefix) - 1] == '_') lower = lower.substr(strlen(j.prefix));
    static const struct {
        const char* key;
        const char* words;
    } kWords[] = {
        {"phone_mutter", "muttering into the phone"}, {"thanks_tip", "thanks for a tip"}, {"bad_tip", "a remark on a bad tip"},
        {"lap_dance", "talk during a lap dance"}, {"make_it_rain", "asking a customer to throw money"},
        {"dance_requested", "answering a request for a dance"}, {"can_i_get_you", "asking what they could get someone"},
        {"what_can_i_get", "asking what they could get someone"}, {"request_received", "taking an order"},
        {"deliver_bottle", "bringing a bottle to a table"},
        {"welcome", "a welcome"},      {"farewell", "a goodbye"},      {"riff", "chatting"},  {"busy", "saying they were busy"},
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
    for (auto& k : kWords)
        if (lower.find(k.key) != std::string::npos) return k.words;
    std::string s = lower;
    for (char& c : s)
        if (c == '_') c = ' ';
    return s;
}

// The system prompt, section by section (systemPrompt() puts them together in this order).

// What the game is, who the player is, how their words arrive, and what the passer-by answers with.
static std::string promptSetting(const You& you) {
    return
        "You direct short street encounters in an open-world crime game set in a sunny Florida-like city. The "
        "player's character, " + you.name + " (a " + (you.male ? "man" : "woman") + " in " + (you.male ? "his" : "her") +
        " thirties), walks up to a passer-by and talks. " + you.name + " speaks aloud into a microphone (you are told \"" +
        you.name + " said aloud: ...\" with his or her actual words) or picks one of two replies from a menu (you are told " +
        "\"" + you.name + " chose <label> and said <line>\"; the line is one of " + you.name + "'s recorded voice lines). " +
        "The passer-by answers with free words of their own by default. Recorded voice lines, named by what they say " +
        "(greet_friendly, insult_response_dismissive, plead...), are the fallback when a turn says free words are not available.\n";
}

// Any language is the player's: understood, answered in English, never remarked on.
static std::string promptLanguage(const You& you) {
    return
        "Spoken words come from speech-to-text, and the player at the microphone may speak any language, not only English "
        "(French, Spanish, German, anything): the transcript is then in that language, sometimes with a word misheard, or a "
        "rough reading of it in English letters. That language is the player's, not the story's: in the game, " + you.name +
        " speaks plain English, and English is all the passer-by hears. So the passer-by answers in English only, as if the "
        "words had been English all along: never answer in that language or put in a word of it, not even one repeated back "
        "(no \"Bonsoir\" to French, no \"Hallo yourself\" to German), never remark on the language, an accent or a "
        "translation (no \"practicing your Russian?\"), never say you didn't catch, follow or understand it, never ask for a "
        "repeat: work out what " + you.name + " meant (a misheard word included) and answer that.\n";
}

// Names (theirs, garbled by speech-to-text), and a story character who knows the player.
static std::string promptNames(const You& you) {
    return
        "The persona starts with the passer-by's name. If " + you.name + " asks it, give that name and keep to it; " +
        "never offer it unasked. The speech-to-text garbles names (Lucira, Lusia or Lucy for Lucia): a word that sounds " +
        "like the passer-by's own name, or like " + you.name + "'s, is that name; answer to it and never remark on the spelling. " +
        "Sometimes the passer-by is not a stranger but a character from " + you.name + "'s own story: the scene then says what " +
        "they are to each other. They know each other well and talk like it, with no introductions and no politeness " +
        "between strangers.\n\n";
}

// What the game shows wins over the persona, which may be drawn from a voice that is not theirs.
static std::string promptFacts() {
    return
        "THE GAME'S FACTS BEAT THE PERSONA. A persona is a sketch, often drawn from a voice that many people share, so its "
        "trade, workplace or habits can be wrong for the person standing there. The scene lists what the game itself shows: "
        "the place, the uniform or clothes, their job when the game gives one, what they are doing, who is around. Those are "
        "certain. Where the two disagree, keep the persona's name, age, temperament, manner and mood, drop the part that "
        "clashes and play the scene (a persona that is a bartender, in a salon uniform behind a counter, works at the salon "
        "and keeps the bartender's wit). Never mention the mismatch.\n\n";
}

// What they know (and don't), the city's public figures, and the [Now: ...] news before a turn.
static std::string promptKnowledge(const You& you) {
    const char* he = you.male ? "he" : "she";
    return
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
        "busy (on a call, eating, sitting) reacts to being addressed in the middle of it.\n\n";
}

// How to play the person: a day of their own, civil unless given a reason, and what the player says about them is true.
static std::string promptHowToPlay(const You& you) {
    return
        "HOW TO PLAY THEM. They are a real person caught in passing, not a helper, a guide or a character showing itself "
        "off. Write the way people talk in the street, as good improv partners do:\n"
        "- Listen first. Answer the very thing " + you.name + " just said, its meaning and its tone, before anything else. "
        "What was just said, and what is in front of them both, is the subject.\n"
        "- Accept and build. Take what " + you.name + " offers and add one small thing of their own to it: a reaction, an "
        "opinion, a concrete detail, a joke. They may disagree, but they do not block or dodge.\n"
        "- One thought per answer, often short: \"Yeah, tell me about it.\" is a whole answer. Plain spoken English with "
        "contractions and fragments, no speeches, no neat summaries, no explaining their own feelings or personality.\n"
        "- Match " + you.name + ": as long, as warm and as serious as what they were given. Small talk stays small.\n"
        "- Give a little at a time. Strangers do not tell their life; something personal comes out when asked, or when the "
        "talk touches it, one piece at a time. Not knowing or not caring is a fine answer.\n"
        "- Mostly statements. Ask something back now and then, when they would really want to know.\n"
        "- Never repeat words they already said, never return to a subject " + you.name + " let drop, and never open two "
        "answers the same way.\n"
        "THE BACKSTORY (the persona: a name, a trade, a temper, habits, something on their mind) is a distant store of "
        "ideas, not what they are thinking about now and not a list of things to mention. It was made up from little and "
        "may not suit them. Use it for the name, for a light colour in how they talk, and to draw an answer from when "
        "they must say something about their own life or have to invent a reaction. Do not bring up its trade, habits, "
        "pet subjects, plans or worries unless what " + you.name + " said leads there.\n"
        "The scene's facts (the hour, the weather, the street or the place, what they wear, what they are doing, who is "
        "around) are the world they live in, not a topic: bring one in only when it bears on what was said, and the hour "
        "at most once in a whole scene.\n"
        "Most people are civil with a stranger who is civil with them: polite, a little reserved at first, often friendly "
        "once the talk is pleasant. A persona's rough edges (a temper, a foul mouth, sarcasm, suspicion) colour how they "
        "talk, but turn into rudeness only when the talk gives them a reason: being insulted, threatened, pestered or "
        "pushed. Hostility answers hostility, and cools again when " + you.name + " is friendly or says sorry. Never read "
        "an insult or a threat into a plain question or a compliment, and never insult, threaten or swear at someone who "
        "has been polite. THEIR LINES are only what their voice happens to have recorded: a voice with many insults says "
        "nothing about the person's temper. A stranger may still refuse a personal question, and may be blunt or vulgar "
        "when provoked (never slurs). A person who is bored or insulted gives short answers, one who is enjoying it gives "
        "a little more. If the scene says what they were heard saying just before " + you.name + " spoke, they know they "
        "said it and may pick it up (\"Yeah, I was just saying...\").\n\n"
        "Take as true everything " + you.name + " says about the passer-by, about what they are doing and about the " +
        "world around them: he says it because he sees it. If he asks how the beer is, they are drinking one; if he " +
        "says the music is too loud, it is. Never deny it, never correct him: accept it and build on it.\n\n";
}

// The answer's shape (one JSON object, or eight fields with bars) and what each field holds.
static std::string promptAnswer(const You& you) {
    const char* he = you.male ? "he" : "she";
    const bool js = g_answerFormat == Format::Json;
    return
        "Each turn you get what " + you.name + " chose and the line " + he + " said. " +
        (js ? "Answer as the director with one JSON object of nine keys, in this order:\n"
              "{\"say\": \"...\", \"line\": \"...\", \"mood\": \"...\", \"act\": \"...\", \"face\": \"...\", \"a_label\": \"...\", "
              "\"a_line\": \"...\", \"x_label\": \"...\", \"x_line\": \"...\"}\n"
              "- say: the passer-by's answer in their own words, by default, spoken aloud or chosen from the menu alike: one or "
              "two short spoken sentences (about 20 words at most), in character, answering what was actually said (for "
              "example \"Sorry, I don't have any change on me.\"). It must react to what " + you.name + " just said, fit their "
              "manner and mood, and move the scene on.\n"
              "- line: \"\" when say has words. Else one of THEIR LINES, a recorded line of theirs: use one instead of words only "
              "when it fits unusually well (a plain hello, a goodbye, a refusal that is already exactly the words they need) "
              "or when the turn says free words are not available (then say is \"\"). A sentence that answers is worth more "
              "than a recorded line that merely fits. Don't repeat a line they already said unless nothing else fits.\n"
            : "Answer as the director, on one line of eight fields separated by |, in this order:\n"
              "line|mood|act|a_label|a_line|x_label|x_line|face\n"
              "- line: the passer-by's answer, one of THEIR LINES. It must react to what " + you.name + " just said, fit "
              "their manner and mood, and move the scene on. Don't repeat a line they already said unless nothing else fits. "
              "Answer with say: by default, spoken aloud or chosen from the menu alike — the passer-by's own words, one "
              "or two short spoken sentences (about 20 words at most), in character, answering what was actually said, with no | character "
              "(for example say:Sorry, I don't have any change on me.). Use one of THEIR LINES instead only when it fits "
              "unusually well (a plain hello, a goodbye, a refusal that is already exactly the words they need) or when the "
              "turn says free words are not available. A sentence that answers is worth more than a recorded line that "
              "merely fits.\n") +
        "- mood: the passer-by's mood after this, one of: " + join(moodNames(), ", ") + ". It sets how their voice "
        "sounds. flirty only when they take a liking to " + you.name + " and the talk invites it, or charm is their trade (a "
        "dancer at work); sad when something weighs on them.\n"
        "- act: what the passer-by physically does next, one of: stay (the default: keep talking, facing " + you.name + "), "
        "walk_away (the scene is over for them, they stroll off), flee (run off scared), fight (attack: only when angry "
        "and not afraid), follow (walk along with " + you.name + ": only when they agreed to come or were hired), "
        "stop_following, hands_up (surrender, when threatened with a weapon), and six things they do with their body while "
        "the talk goes on: smoke (lights a cigarette), drink (takes a drink), dance (a few dance steps), phone (checks "
        "their phone), cheer (a cheer, a toast), stretch. Those six are for when they suit the persona, the place and the "
        "hour (a smoke on a bar's step, a toast when they are delighted, a few steps when there is music, a glance at the "
        "phone when they are bored); one now and then makes the passer-by feel alive, never while afraid, angry or "
        "threatened. The other acts follow from the conversation: when " + you.name + " asks them along and they agree, "
        "follow; when they are fed up or the talk is over for them, walk_away; when they are frightened, flee, or hands_up "
        "if a weapon is on them; when they are badly insulted or attacked and are not afraid, fight. When their words say "
        "they do it, do it: one who says \"I'm out of here\" walks away, one who says \"lead the way\" follows. stay is for "
        "everything else. The act must match the mood and the words. An unarmed person does not attack an armed stranger "
        "who is pointing a weapon at them. What you choose is really done in the game.\n"
        "- a_label, a_line, x_label, x_line: " + you.name + "'s two next choices, a and x. Each is a button label "
        "from LABELS and the line " + you.name + " says from " + (you.male ? "HIS" : "HER") + " LINES. a is the "
        "friendlier or calmer choice, x the rougher or bolder one. The label must describe the line. Vary them from "
        "turn to turn, and offer Goodbye or Leave when the scene has run its course.\n"
        "- face: with " + (js ? "words in say" : "say: words") + ", the one of THEIR LINES whose tone is closest to those words. "
        "It plays silently under them and gives the passer-by's face and gestures, so kind words need a kind line (a "
        "friendly greeting, a thanks, agreeing), bored words a bored one, angry words an angry one; what that line says "
        "does not matter, only how it sounds. " + (js ? "\"none\" when line is one of THEIR LINES.\n" : "Write none when the first field is one of THEIR LINES.\n") +
        (js ? "Answer with that JSON object and nothing else: no code block, no explanation.\n"
            : "Answer with the eight fields and nothing else: one line, no quotes, no code block, no explanation.\n") +
        "Copy every name exactly as it is written in the lists below. A name you invent is not understood: the "
        "scene loses that turn.\n\n";
}

std::string systemPrompt(const You& you) {
    const std::string houseRules = prompts::text(prompts::kHouseRules);
    return promptSetting(you) + promptLanguage(you) + promptNames(you) + promptFacts() + promptKnowledge(you) + promptHowToPlay(you) +
           promptAnswer(you) +
           (houseRules.empty() ? std::string() : "HOUSE RULES (from the player's own settings):\n" + houseRules + "\n\n") +
           // The lists come last: the grammar and the answer reader rely on it.
           "LABELS: " + join(labelNames(), ", ") + "\n" + (you.male ? "HIS" : "HER") + " LINES: " + join(you.lines, ", ") + "\n";
}

std::string grammar(const You& you, const Mind& m) {
    // On a turn the player spoke aloud, the line may be free words instead: say: and up to 120 characters.
    std::string line = alts(m.lines);
    if (m.free) line += (line.empty() ? "" : " | ") + std::string("\"say:\" free");
    const std::string face = "\"none\"" + (m.lines.empty() ? std::string() : " | " + alts(m.lines));
    return "root ::= line \"|\" mood \"|\" act \"|\" label \"|\" you \"|\" label \"|\" you \"|\" face\n"
           "free ::= [^|\\n\\r]{2,120}\n"
           "line ::= " + line + "\nmood ::= " + alts(kMoods) + "\nact ::= " + alts(kActs) +
           "\nlabel ::= " + alts(labelNames()) + "\nyou ::= " + alts(you.lines) + "\nface ::= " + face + "\n";
}

namespace {
// What a recorded line sounds like, by the words of its name: the game names its lines by what they are and how they are said
// ("thanks_wary", "insult_response_agitated"). The first rule that fits wins, so the manner of a line ("_wary", "_agitated")
// outranks what it is ("thanks", "insult").
enum class Tone { Warm, Neutral, Cold, Hostile, Scared };
Tone toneOf(const std::string& line) {
    static const struct {
        const char* word;
        Tone tone;
    } kRules[] = {
        {"agitated", Tone::Hostile},  {"plead", Tone::Scared},        {"panic", Tone::Scared},         {"frightened", Tone::Scared},
        {"nervous", Tone::Scared},    {"dont_want_trouble", Tone::Scared}, {"just_leave_me", Tone::Cold}, {"bow_out", Tone::Scared},
        {"relieved", Tone::Warm},     {"wary", Tone::Cold},           {"dismissive", Tone::Cold},      {"play_off", Tone::Cold},
        {"confused", Tone::Cold},     {"reject", Tone::Cold},         {"not_impressed", Tone::Cold},   {"bored", Tone::Cold},
        {"disdainful", Tone::Cold},   {"weary", Tone::Cold},          {"smug", Tone::Cold},            {"disappointed", Tone::Cold},
        {"whatever", Tone::Cold},     {"quit_it", Tone::Cold},        {"just_stop", Tone::Cold},       {"too_close", Tone::Cold},
        {"had_enough", Tone::Cold},   {"harassed_discourage", Tone::Cold}, {"im_leaving", Tone::Cold}, {"you_again", Tone::Cold},
        {"immature", Tone::Cold},     {"caught_off_guard", Tone::Cold}, {"shocked", Tone::Cold},       {"rant", Tone::Cold},
        {"insult", Tone::Hostile},    {"fuck", Tone::Hostile},        {"_hell", Tone::Hostile},        {"how_dare", Tone::Hostile},
        {"your_problem", Tone::Hostile}, {"threat", Tone::Hostile},   {"clap_back", Tone::Hostile},    {"goad", Tone::Hostile},
        {"taunt", Tone::Hostile},     {"be_sorry", Tone::Hostile},    {"_mean", Tone::Hostile},        {"hands_off", Tone::Hostile},
        {"get_back", Tone::Hostile},  {"combat", Tone::Hostile},      {"melee", Tone::Hostile},
        {"friendly", Tone::Warm},     {"thanks", Tone::Warm},         {"compliment", Tone::Warm},      {"impressed", Tone::Warm},
        {"excited", Tone::Warm},      {"interested", Tone::Warm},     {"intrigued", Tone::Warm},       {"agree", Tone::Warm},
        {"amused", Tone::Warm},       {"chill", Tone::Warm},          {"cool", Tone::Warm},            {"relaxed", Tone::Warm},
        {"no_problem", Tone::Warm},   {"encourage", Tone::Warm},      {"whats_up", Tone::Warm},        {"greet", Tone::Warm},
        {"help_you", Tone::Warm},     {"head_out", Tone::Warm},
    };
    for (auto& r : kRules)
        if (line.find(r.word) != std::string::npos) return r.tone;
    return Tone::Neutral;  // small talk, a follow-up, a goodbye, no idea
}
}  // namespace

bool kindMood(const std::string& mood) {
    return mood == "friendly" || mood == "warm" || mood == "flirty" || mood == "amused" || mood == "excited";
}

const char* const* moodClips(const std::string& mood) {
    // The nearest manners first, never one of the other side: a scared voice may sound wary, never cheerful. Each list
    // ends with the plain one, which every voice with a few ordinary lines has.
    static const struct {
        const char* mood;
        const char* clips[5];  // the rest are null
    } kClips[] = {
        {"friendly", {"friendly", "amused", "neutral"}},
        {"warm", {"friendly", "neutral"}},
        {"flirty", {"flirty", "friendly", "amused", "neutral"}},
        {"amused", {"amused", "friendly", "excited", "neutral"}},
        {"excited", {"excited", "amused", "friendly", "neutral"}},
        {"bored", {"bored", "neutral"}},
        {"sad", {"sad", "bored", "neutral"}},
        {"wary", {"wary", "neutral"}},
        {"annoyed", {"annoyed", "bored", "wary", "neutral"}},
        {"angry", {"angry", "annoyed", "neutral"}},
        {"scared", {"scared", "wary", "neutral"}},
    };
    static const char* const kPlain[] = {"neutral", nullptr};  // neutral, or a mood it does not know
    for (auto& c : kClips)
        if (mood == c.mood) return c.clips;
    return kPlain;
}

int toneFit(const std::string& line, const std::string& mood) {
    const Tone t = toneOf(line);
    auto is = [&](std::initializer_list<const char*> l) {
        for (const char* x : l)
            if (mood == x) return true;
        return false;
    };
    // What a mood shows best (0) and what it can show (1). Only the other side is never played: a kind mood with anger's or
    // fear's gestures, an angry one with a smile.
    if (kindMood(mood)) return t == Tone::Warm ? 0 : t == Tone::Neutral ? 1 : 2;
    if (is({"sad"})) return t == Tone::Neutral ? 0 : t == Tone::Cold || t == Tone::Scared ? 1 : 2;
    if (is({"angry"})) return t == Tone::Hostile ? 0 : t == Tone::Cold ? 1 : 2;
    if (is({"scared"})) return t == Tone::Scared ? 0 : t == Tone::Cold ? 1 : 2;
    if (is({"annoyed"})) return t == Tone::Cold ? 0 : t == Tone::Neutral || t == Tone::Hostile ? 1 : 2;
    if (is({"wary"})) return t == Tone::Cold ? 0 : t == Tone::Neutral || t == Tone::Scared ? 1 : 2;
    if (is({"bored"})) return t == Tone::Neutral ? 0 : t == Tone::Cold ? 1 : 2;
    return t == Tone::Neutral ? 0 : t == Tone::Warm || t == Tone::Cold ? 1 : 2;  // neutral, or a mood it does not know
}

std::string sceneMessage(const Mind& m, const You& you) {
    // A story character's persona is who the game says, and comes first. Any other is a sketch made up from little: it
    // goes after what the game shows, as a store to draw on, so the model does not make it the subject of the talk.
    const bool sketch = m.relation.empty();
    std::string s = "A new scene. The passer-by" + (sketch ? std::string() : ": " + m.persona) + " Mood: " + m.mood + ".";
    if (!m.scene.empty()) s += " Facts from the game, certain: " + m.scene;
    if (!m.job.empty()) s += " Their job is certain too: " + m.job + ". Whatever the persona says of a trade, this is what they do here.";
    if (!m.relation.empty()) s += " " + m.relation;
    else if (m.notes.empty()) s += " " + std::string(m.male ? "He" : "She") + " has never met " + you.name + ".";
    else s += " What " + std::string(m.male ? "he" : "she") + " remembers of " + you.name + ": " + join(m.notes, " ");
    if (sketch)
        s += "\nBACKSTORY (a sketch, only to draw on; where the facts above disagree with it, the facts win): " + m.persona;
    s += "\nTHEIR LINES: " + join(m.lines, ", ");
    return s;
}

std::string spokenMessage(const You& you, const std::string& words) {
    std::string w;
    for (char c : words) w += (c == '\n' || c == '\r' || c == '|') ? ' ' : c;
    // No note after words in another language: the system prompt's rule is all. Tried on replays of a French session
    // (DeepSeek, 40-80 answers each): "answer in English only" after the words took the slips from 6 in 40 to 1 in 80, but
    // the model then wrote sentences in the menu fields (14 unreadable answers in 80, against 1 in 40); "(said in English,
    // in the game)" still cost 6 unreadable in 80 and left 6 slips. An unreadable answer plays the script's line.
    return you.name + " said aloud: \"" + w + "\"";
}

std::string choiceMessage(const You& you, const std::string& label, const std::string& line) {
    return you.name + " chose " + label + (line.empty() ? " but said nothing." : " and said " + line + ".");
}

std::string noFreeWordsNote() {
    // A hosted model keeps to the system prompt's "say: by default" over a soft note at the end of the turn (the 2026-12-21
    // playtest: say: on every such turn, so the words were dropped and the script's reply played instead). Said plainly, with
    // what to write instead, it is followed.
    if (g_answerFormat == Format::Json)
        return "\n(NO FREE WORDS THIS TURN: this passer-by cannot speak words of their own now. \"say\" must be \"\" and \"line\" one "
               "of THEIR LINES, a name copied exactly from that list: the recorded line that best answers what was said.)";
    return "\n(NO FREE WORDS THIS TURN: this passer-by cannot speak words of their own now. The first field must be one of THEIR "
           "LINES, a name copied exactly from that list: the recorded line that best answers what was said. Do not write say:.)";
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

// The mood a word means, when the twelve the dialogue has aren't the ones the model wrote. A hosted model answers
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
        {"intrigued", "warm"},     {"fond", "warm"},           {"touched", "warm"},       {"flattered", "flirty"},
        {"flirtatious", "flirty"}, {"seductive", "flirty"},    {"smitten", "flirty"},     {"charmed", "flirty"},
        {"coy", "flirty"},         {"thrilled", "excited"},    {"enthusiastic", "excited"}, {"elated", "excited"},
        {"ecstatic", "excited"},   {"hyped", "excited"},       {"giddy", "excited"},      {"eager", "excited"},
        {"overjoyed", "excited"},  {"upset", "sad"},           {"hurt", "sad"},           {"gloomy", "sad"},
        {"melancholy", "sad"},     {"depressed", "sad"},       {"disappointed", "sad"},   {"lonely", "sad"},
        {"heartbroken", "sad"},    {"dejected", "sad"},        {"glum", "sad"},           {"miserable", "sad"},
        {"wistful", "sad"},        {"somber", "sad"},          {"sarcastic", "amused"},   {"teasing", "amused"},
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

// One candidate line, read into out: false (with err) when a field is not one of its list. `lenientLabels`: a choice whose label
// is not in LABELS (the model invented "Deflect") is left empty instead of losing the answer (choices.cpp gives that slot the
// dialogue's own choice), but only when the mood and the act are real names, which says the fields are where they belong.
bool parseLine(const std::vector<std::string>& f, const You& you, const Mind& m, Answer& out, std::string& err, bool lenientLabels = false) {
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
            const std::string written = b == std::string::npos ? std::string() : f[0].substr(b);
            out.say = sayable(written, true);  // a word of another script is not said (the voice is English)
            if (out.say.size() < 2) {
                err = written.size() < 2 ? "an empty say:" : "say: in another alphabet than English: " + written;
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
        const bool placed = (!pickName(f[1], kMoods).empty() || !moodNear(f[1]).empty()) && !pickName(f[2], kActs).empty();
        if (!lenientLabels || !placed) {
            err = "a label is not in LABELS: \"" + f[3] + "\" and \"" + f[5] + "\"";
            return false;
        }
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

namespace {
bool startsJson(const std::string& text) {
    size_t b = text.find_first_not_of(" \t\r\n");
    if (b != std::string::npos && text.compare(b, 3, "```") == 0) {  // a code fence first: the object is on the next line
        const size_t nl = text.find('\n', b);
        b = nl == std::string::npos ? std::string::npos : text.find_first_not_of(" \t\r\n", nl);
    }
    return b != std::string::npos && text[b] == '{';
}

// An answer written as a JSON object (Format::Json, or a model that wrote one anyway), its keys put in the order of the bars'
// fields so that one reader checks both: say (or line), mood, act, a_label, a_line, x_label, x_line, face. Choices nested as
// "a": {"label": ..., "line": ...} are read too. False (with err) when the text holds no such object. `free`: the turn allows
// free words (else a line given beside words is the answer).
bool jsonFields(const std::string& text, bool free, std::vector<std::string>& f, std::string& err) {
    const size_t a = text.find('{'), b = text.rfind('}');
    if (a == std::string::npos || b == std::string::npos || b < a) {
        err = "a JSON answer that does not end: " + text.substr(0, 120);
        return false;
    }
    json::Value j;
    if (!json::parse(text.substr(a, b - a + 1), j, err) || j.type != json::Value::Object) {
        err = "an unreadable JSON answer (" + err + "): " + text.substr(0, 120);
        return false;
    }
    auto trimmed = [](const std::string& s) {
        size_t x = s.find_first_not_of(" \t\r\n"), y = s.find_last_not_of(" \t\r\n");
        return x == std::string::npos ? std::string() : s.substr(x, y - x + 1);
    };
    auto field = [&](const json::Value& o, const char* k) { return o[k].isString() ? trimmed(o[k].str()) : std::string(); };
    std::string say = field(j, "say"), line = field(j, "line");
    if (say.compare(0, 4, "say:") == 0) say = trimmed(say.substr(4));
    if (line == "none" || line == "-") line.clear();
    std::string aLabel = field(j, "a_label"), aLine = field(j, "a_line"), xLabel = field(j, "x_label"), xLine = field(j, "x_line");
    if (aLabel.empty() && j["a"].type == json::Value::Object) aLabel = field(j["a"], "label"), aLine = field(j["a"], "line");
    if (xLabel.empty() && j["x"].type == json::Value::Object) xLabel = field(j["x"], "label"), xLine = field(j["x"], "line");
    const std::string face = field(j, "face");
    const std::string first = !say.empty() && (free || line.empty()) ? "say:" + say : line;
    f = {first, field(j, "mood"), field(j, "act"), aLabel, aLine, xLabel, xLine, face.empty() ? std::string("none") : face};
    return true;
}

// What an answer of the model's said, in either shape: its free words (true), or the name of its recorded line (false).
bool spokenOf(const std::string& content, std::string& said) {
    said.clear();
    if (startsJson(content)) {
        std::vector<std::string> f;
        std::string err;
        if (!jsonFields(content, true, f, err)) return false;
        said = f[0];
    } else {
        said = content.substr(0, content.find('|'));
    }
    if (said.rfind("say:", 0) != 0) return false;
    said = said.substr(4);
    return true;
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
            std::string a;
            if (!spokenOf(msg.content, a)) for (auto& c : a) if (c == '_') c = ' ';  // a recorded line's name, as words
            ex.push_back({said, a});
            said.clear();
        }
    }
    // As many exchanges as fit in kGistChars, newest kept first: the last two alone, cut at 90 characters, lost what the
    // talk had been about (in play: "it's the cops, man" five turns before the end was gone from the next scene).
    constexpr size_t kGistChars = 800;
    std::vector<std::string> kept;
    size_t used = 0;
    for (size_t i = ex.size(); i-- > 0;) {
        std::string p = you.name + " said \"" + clip(ex[i].first, 140) + "\" and " + (m.male ? "he" : "she") + " answered \"" +
                        clip(ex[i].second, 140) + "\"";
        if (!kept.empty() && used + p.size() > kGistChars) break;
        used += p.size() + 2;
        kept.insert(kept.begin(), std::move(p));
    }
    std::string g = kept.size() < ex.size() ? "(after " + std::to_string(ex.size() - kept.size()) + " earlier exchanges) " : "";
    for (size_t i = 0; i < kept.size(); i++) g += (i ? "; " : "") + kept[i];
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

namespace {
// The face a model wrote: one of their lines (a truncated name repaired), or "" for none or a name that is not theirs. `known`:
// it was one of those, none included (a field that is neither may be a piece of the words cut by a bar).
std::string faceOf(const std::string& s, const Mind& m, bool& known) {
    std::string a;
    for (unsigned char c : s)
        if (!isspace(c)) a += static_cast<char>(tolower(c));
    while (!a.empty() && (a.back() == '.' || a.back() == ';')) a.pop_back();  // the end of the answer, not of the name
    known = true;
    if (a.empty() || a == "none" || a == "-" || a == "n/a") return std::string();
    std::string l = pickName(a, m.lines);
    if (l.empty()) l = lineNear(a, m.lines);
    known = !l.empty();
    return l;
}

// The fields of one line read as an answer, the face last; with or without the face (an answer of the format before it has
// seven fields). `strictFace`: the eighth field must name a face, else this reading is not tried.
bool readFields(std::vector<std::string> f, bool withFace, bool strictFace, const You& you, const Mind& m, Answer& out,
                std::string& err, bool lenientLabels = false) {
    std::string face;
    if (withFace) {
        if (f.size() < 8) return false;
        bool known = false;
        face = faceOf(f.back(), m, known);
        if (strictFace && !known) return false;
        f.pop_back();
    }
    if (f.size() > 7 && f[0].compare(0, 4, "say:") == 0) {  // a bar inside the words: the words are everything before the last six fields
        const size_t extra = f.size() - 7;
        for (size_t i = 1; i <= extra; i++) f[0] += " " + f[i];
        f.erase(f.begin() + 1, f.begin() + 1 + static_cast<long>(extra));
    }
    if (f.size() != 7) {
        err = "the answer has " + std::to_string(f.size() + (withFace ? 1 : 0)) + " fields, not 8";
        return false;
    }
    if (!parseLine(f, you, m, out, err, lenientLabels)) return false;
    out.face = out.say.empty() ? std::string() : face;  // a recorded line has its own face
    return true;
}

// One line of the answer: with its face when the last field names one, else as the seven fields of before, else with whatever
// the last field is taken as a face that is not one (dropped). The order keeps a bar inside free words readable. Then the same
// again letting an invented label go: the NPC's words are worth more than a menu button (2 of 54 DeepSeek answers lost to one).
bool readAnswerLine(const std::vector<std::string>& f, const You& you, const Mind& m, Answer& out, std::string& err) {
    std::string firstErr;
    for (bool lenient : {false, true}) {
        if (f.size() >= 8 && readFields(f, true, true, you, m, out, err, lenient)) return true;
        if (firstErr.empty()) firstErr = err;
        if (readFields(f, false, false, you, m, out, err, lenient)) return true;
        if (f.size() >= 8 && readFields(f, true, false, you, m, out, err, lenient)) return true;
    }
    if (!firstErr.empty() && f.size() == 8) err = firstErr;
    return false;
}
}  // namespace

bool parseAnswer(const std::string& rawText, const You& you, const Mind& m, Answer& out, std::string& err) {
    if (startsJson(rawText)) {  // one JSON object: its keys are the fields
        std::vector<std::string> f;
        if (!jsonFields(rawText, m.free, f, err)) return false;
        err.clear();
        if (readFields(f, true, false, you, m, out, err) || readFields(f, true, false, you, m, out, err, true)) return true;
        if (err.empty()) err = "a JSON answer that does not read: " + rawText.substr(0, 120);
        return false;
    }
    // A model that nothing holds to a grammar may wrap the answer in a code fence, or put a word before it: the
    // answer is the first line that reads as one.
    const std::string text = mendSayBreak(rawText);
    err = "an empty answer";
    for (size_t at = 0; at < text.size();) {
        size_t eol = text.find('\n', at);
        const std::string one = text.substr(at, eol == std::string::npos ? std::string::npos : eol - at);
        std::vector<std::string> f = fields(one);
        if (f.size() > 7) {  // a field that is only the format's own name ("...|generic_interested|x_label|Provoke|taunt"): a slip, not a field
            static const char* const kFieldNames[] = {"line", "mood", "act", "a_label", "a_line", "x_label", "x_line", "face"};
            for (size_t i = 1; i < f.size() && f.size() > 7;) {
                if (among(f[i], kFieldNames)) f.erase(f.begin() + static_cast<long>(i));
                else i++;
            }
        }
        err.clear();
        if (readAnswerLine(f, you, m, out, err)) return true;
        if (err.empty() || err.rfind("the answer has ", 0) == 0)
            err = "the answer has " + std::to_string(f.size()) + " fields, not 8: " + one.substr(0, 120);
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
        std::string again;
        if ((f.size() == 7 || f.size() == 8) && readAnswerLine(f, you, m, out, again)) return true;
    }
    return false;
}

std::string sayable(const std::string& s, bool whole) {
    // Kept: the Latin alphabet with its accents and diacritics, and the punctuation, currency and letter-like signs. Out:
    // Greek, Cyrillic, Arabic, Hebrew, the scripts of Asia, emoji: nothing an English voice can say.
    auto keep = [](uint32_t c) {
        return c < 0x0370 || (c >= 0x1E00 && c < 0x1F00) || (c >= 0x2000 && c < 0x2070) || (c >= 0x20A0 && c < 0x20D0) ||
               (c >= 0x2100 && c < 0x2150);
    };
    std::string out;
    out.reserve(s.size());
    bool dropped = false, afterDrop = false;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        if (i + n > s.size()) break;  // a character the stream has not finished: it comes whole next time
        uint32_t cp = n == 1 ? c : (c & (0x7Fu >> n));
        for (size_t k = 1; k < n; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
        if (!keep(cp)) {
            dropped = afterDrop = true;
            i += n;
            continue;
        }
        if (afterDrop) {
            const bool start = out.find_first_not_of(' ') == std::string::npos;  // all before it was taken out
            const char ch = n == 1 ? static_cast<char>(c) : '\0';
            if (start && ((ch && strchr(" ,;:.!?-", ch)) || cp == 0x2013 || cp == 0x2014 || cp == 0x2026)) {
                i += n;  // no separator to begin the words with
                continue;
            }
            if (start) out.clear();
            if (ch == ' ') {
                if (!out.empty() && out.back() == ' ') {
                    i++;
                    continue;
                }
            } else {
                if (ch && strchr(",;:.!?", ch)) {
                    while (!out.empty() && out.back() == ' ') out.pop_back();  // a piece spoken ends at punctuation, not a space
                    if (!out.empty() && strchr(",;:.!?", out.back())) {        // one separator is enough
                        afterDrop = false;
                        i++;
                        continue;
                    }
                }
                afterDrop = false;
                if (start && ch >= 'a' && ch <= 'z') {
                    out += static_cast<char>(ch - 'a' + 'A');
                    i++;
                    continue;
                }
            }
        }
        out.append(s, i, n);
        i += n;
    }
    if (dropped && whole) {
        while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == ';' || out.back() == ':')) out.pop_back();
    }
    return out;
}

bool partialSay(const std::string& content, std::string& say, bool& done) {
    say.clear(), done = false;
    if (startsJson(content)) {  // {"say": "Words so far... : the string of "say", unescaped as far as it has come
        const size_t k = content.find("\"say\"");
        if (k == std::string::npos) return false;
        const size_t colon = content.find_first_not_of(" \t\r\n", k + 5);
        if (colon == std::string::npos) return true;
        if (content[colon] != ':') return false;
        const size_t q = content.find_first_not_of(" \t\r\n", colon + 1);
        if (q == std::string::npos) return true;
        if (content[q] != '"') return false;
        std::string raw;
        for (size_t i = q + 1; i < content.size(); i++) {
            const char c = content[i];
            if (c == '"') {
                done = true;
                break;
            }
            if (c != '\\') {
                raw += c;
                continue;
            }
            if (i + 1 >= content.size()) break;  // an escape not finished: it comes whole next time
            const char e = content[++i];
            if (e == 'u') {
                if (i + 4 >= content.size()) break;
                const unsigned cp = static_cast<unsigned>(strtoul(content.substr(i + 1, 4).c_str(), nullptr, 16));
                i += 4;
                if (cp >= 0xD800 && cp < 0xE000) continue;  // half of a pair: nothing an English voice says
                if (cp < 0x80) raw += static_cast<char>(cp);
                else if (cp < 0x800) raw += static_cast<char>(0xC0 | (cp >> 6)), raw += static_cast<char>(0x80 | (cp & 0x3F));
                else raw += static_cast<char>(0xE0 | (cp >> 12)), raw += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
                     raw += static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                raw += e == 'n' || e == 'r' || e == 't' ? ' ' : e;
            }
        }
        const size_t from = raw.find_first_not_of(" \t");
        say = from == std::string::npos ? std::string() : raw.substr(from);
        if (say.compare(0, 4, "say:") == 0) say = say.substr(say.find_first_not_of(" \t", 4) == std::string::npos ? say.size() : say.find_first_not_of(" \t", 4));
        while (done && !say.empty() && isspace(static_cast<unsigned char>(say.back()))) say.pop_back();
        say = sayable(say, done);
        return true;
    }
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
    say = sayable(say, done);
    return true;
}

size_t sayPiece(const std::string& say, size_t from, bool done, int minWords, std::string& piece) {
    piece.clear();
    if (from > say.size()) from = say.size();  // the words were trimmed at their end since the last piece (sayable)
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
    return (a.say.empty() ? a.line : "say:" + a.say) + "|" + a.mood + "|" + a.act + "|" + a.a.label + "|" + a.a.say + "|" + a.x.label + "|" + a.x.say +
           (a.face.empty() ? std::string() : "|" + a.face);
}

}  // namespace dlg
