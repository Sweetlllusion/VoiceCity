// The scripted dialogue's tables: what each state offers, what a label falls back on, and the choice a slot
// carries (the model's, else the state's).
#include "choices.h"

#include "director.h"

using namespace npc;

namespace choices {

namespace {

struct Choice {
    const char* label;  // as the game shows it (English); every one is in the text block always loaded
    uint32_t labelHash;
    Lines say;    // you: of the lines your voice has, the least recently said (the first, on a tie)
    Lines reply;  // the NPC: the same, of its voice
    int next;     // the state it leads to
};
struct DState {
    const char* name;
    Choice a, x;  // the A slot (Greet's) and the X slot (Taunt's)
};

const Lines kSayGreet = {"greet_friendly_male", "greet_friendly_female", "greet_friendly", "#f5b1cbc3",
                         "#c872daf5"};
const Lines kSayTaunt = {"#827f6609", "#13d74f02", "vocal_fx_mock", "whatever_play_off_minor"};
const Lines kSayChat = {"generic_interested", "taxi_whats_up", "yes_chill", "check_this_out"};
const Lines kSayTease = {"vocal_fx_mock", "whatever_play_off_minor", "yes_smug", "#827f6609"};
const Lines kSayCompliment = {"generic_impressed", "vocal_fx_amused", "yes_amused"};
const Lines kSayGoodbye = {"goodbye_stranger", "goodbye_wary"};
const Lines kSaySorry = {"defuse_generic_low", "defuse_generic_med", "defuse_defuse_reject",
                         "vocal_fx_sympathize", "excuse_me"};
const Lines kSayProvoke = {"#13d74f02", "combat_taunt_gen", "watch_your_back",
                           "antisocial_behavior_response_male", "antisocial_behavior_response_female",
                           "antisocial_behavior_response"};
const Lines kSayCalm = {"defuse_generic_med", "defuse_generic_low", "vocal_fx_sympathize", "are_you_okay_agitated"};
const Lines kSayThreaten = {"watch_your_back", "hostage_shut_up", "get_back"};
const Lines kSayDismiss = {"whatever", "whatever_wary", "goodbye_wary"};
const Lines kSayIntimidate = {"hostage_shut_up", "combat_taunt_gen", "melee_taunt_beatdown", "get_back"};

const Lines kReplyGreet = {"greet_friendly", "generic_greet", "whats_up",   "greet_again",   "can_i_help_you",
                           "greet_wary"};
const Lines kReplyChat = {"whats_up_response", "listening_cool",   "listening_intrigued", "listening_relaxed",
                          "generic_interested", "chat_segue",       "generic_segue",       "listening_bored"};
const Lines kReplyCompliment = {"thanks_compliment", "thanks_friendly", "listening_impressed", "generic_impressed",
                                "yes_amused", "thanks_wary"};
const Lines kReplyGoodbye = {"goodbye_response", "goodbye_wary", "im_leaving", "lets_head_out"};
const Lines kReplyMock = {"insult_response", "insult_response_dismissive", "insult_response_play_off",
                          "response_immature", "whats_your_problem"};
const Lines kReplyTease = {"insult_response_play_off", "response_immature", "yes_amused",
                           "insult_response_dismissive", "whatever_comment"};
const Lines kReplySorry = {"post_relief_dismissive", "whatever", "generic_no_problem", "whatever_comment",
                           "post_relief_relieved"};
const Lines kReplyProvoke = {"how_dare_you", "whats_your_problem", "go_to_hell", "insult_response_agitated",
                             "generic_outrage_insult", "fuck_you_back", "youll_be_sorry_agitated"};
const Lines kReplyCalm = {"post_relief_dismissive", "had_enough", "whatever_final", "post_relief_relieved",
                          "whatever"};
const Lines kReplyThreaten = {"dont_want_trouble", "just_leave_me", "back_down_panic", "plead", "generic_frightened",
                              "hands_off"};
const Lines kReplyLeave = {"whatever_final", "goodbye_wary", "had_enough", "im_leaving"};
const Lines kReplyDismiss = {"post_relief_relieved", "just_leave_me", "im_leaving", "whatever_final"};
const Lines kReplyIntimidate = {"plead", "dont_want_trouble", "back_down_panic", "generic_frightened", "hands_off"};

const DState kDialogue[kStates] = {
    {"start", {"Talk", 0x4F418EFBu, kSayGreet, kReplyGreet, kFriendly},
     {"Mock", 0x5F9B903Au, kSayTaunt, kReplyMock, kTense}},
    {"friendly", {"Chat", 0xF44B577Fu, kSayChat, kReplyChat, kWarm},
     {"Tease", 0x360F6F50u, kSayTease, kReplyTease, kTense}},
    {"warm", {"Compliment", 0x4DB40274u, kSayCompliment, kReplyCompliment, kFriendly},
     {"Goodbye", 0x6713A6D5u, kSayGoodbye, kReplyGoodbye, kStart}},
    {"tense", {"Sorry", 0x8978662Fu, kSaySorry, kReplySorry, kCalmed},
     {"Provoke", 0x303CA3B7u, kSayProvoke, kReplyProvoke, kHostile}},
    {"hostile", {"Calm", 0x1345C558u, kSayCalm, kReplyCalm, kCalmed},
     {"Threaten", 0xD034F061u, kSayThreaten, kReplyThreaten, kScared}},
    {"calmed", {"Chat", 0xF44B577Fu, kSayChat, kReplyChat, kWarm},
     {"Leave", 0xECD02CD5u, kSayGoodbye, kReplyLeave, kStart}},
    {"scared", {"Dismiss", 0x0FAE971Eu, kSayDismiss, kReplyDismiss, kStart},
     {"Intimidate", 0xDBECCED7u, kSayIntimidate, kReplyIntimidate, kScared}},
};

// The language model's choices: each label it may use falls back on these lists, should the line it picked be
// refused (yours) or should it miss the next turn (the NPC's).
const Lines kSayAgree = {"generic_agree", "agree_friendly", "yes_chill"};
const Lines kSayDisagree = {"generic_not_impressed", "yes_disdainful", "whatever"};
struct LabelLines {
    const char* label;
    const Lines* say;
    const Lines* reply;
};
const LabelLines kLabelLines[] = {
    {"Talk", &kSayGreet, &kReplyGreet},           {"Greet", &kSayGreet, &kReplyGreet},
    {"Chat", &kSayChat, &kReplyChat},             {"Question", &kSayChat, &kReplyChat},
    {"Continue", &kSayChat, &kReplyChat},         {"Compliment", &kSayCompliment, &kReplyCompliment},
    {"Praise", &kSayCompliment, &kReplyCompliment}, {"Flirt", &kSayCompliment, &kReplyCompliment},
    {"Encourage", &kSayCompliment, &kReplyCompliment}, {"Agree", &kSayAgree, &kReplyChat},
    {"Yes", &kSayAgree, &kReplyChat},             {"Reply Positively", &kSayAgree, &kReplyChat},
    {"Thank", &kSayAgree, &kReplyChat},           {"Disagree", &kSayDisagree, &kReplyTease},
    {"No", &kSayDisagree, &kReplyTease},          {"Reply Negatively", &kSayDisagree, &kReplyTease},
    {"Tease", &kSayTease, &kReplyTease},          {"Mock", &kSayTaunt, &kReplyMock},
    {"Taunt", &kSayTaunt, &kReplyMock},           {"Sorry", &kSaySorry, &kReplySorry},
    {"Defuse", &kSaySorry, &kReplySorry},         {"Calm", &kSayCalm, &kReplyCalm},
    {"Relax", &kSayCalm, &kReplyCalm},            {"Console", &kSayCalm, &kReplyCalm},
    {"Provoke", &kSayProvoke, &kReplyProvoke},    {"Confront", &kSayProvoke, &kReplyProvoke},
    {"Scold", &kSayProvoke, &kReplyProvoke},      {"Warn", &kSayThreaten, &kReplyThreaten},
    {"Threaten", &kSayThreaten, &kReplyThreaten}, {"Intimidate", &kSayIntimidate, &kReplyIntimidate},
    {"Dismiss", &kSayDismiss, &kReplyDismiss},    {"Stop", &kSayDismiss, &kReplyDismiss},
    {"Leave", &kSayGoodbye, &kReplyLeave},        {"Goodbye", &kSayGoodbye, &kReplyGoodbye},
};

const LabelLines& labelLines(const std::string& label) {
    for (const LabelLines& l : kLabelLines)
        if (label == l.label) return l;
    return kLabelLines[2];  // Chat
}

}  // namespace

int stateOfMood(const std::string& mood) {
    if (mood == "warm" || mood == "flirty") return kWarm;
    if (mood == "wary" || mood == "annoyed") return kTense;
    if (mood == "angry") return kHostile;
    if (mood == "scared") return kScared;
    if (mood == "sad") return kCalmed;  // talk on, or leave them be
    return kFriendly;  // friendly, amused, excited, neutral, bored
}

const char* stateName(int state) { return kDialogue[state >= 0 && state < kStates ? state : kStart].name; }

Offer offerOf(const Entity& npc, int slot) {
    Offer o;
    Watch* w = find(npc);
    if (w && w->modelChoices) {
        const dlg::Choice& c = slot ? w->answer.x : w->answer.a;
        // A label the model invented ("Deflect", "Plead": parseAnswer keeps the answer and leaves it empty) gives this slot to the
        // dialogue state's own choice below; the other slot keeps the model's.
        if (const dlg::Label* l = dlg::labelNamed(c.label)) {
            const LabelLines& ll = labelLines(c.label);
            o.label = l->name;
            o.hash = l->hash;
            o.line = c.say;
            o.say = ll.say, o.reply = ll.reply;
            o.next = w->dstate;
            o.model = true;
            return o;
        }
    }
    const DState& st = kDialogue[w ? w->dstate : kStart];
    const Choice& c = slot ? st.x : st.a;
    o.label = c.label, o.hash = c.labelHash, o.say = &c.say, o.reply = &c.reply, o.next = c.next;
    return o;
}

std::string choicesOf(const Entity& npc) {
    Watch* w = find(npc);
    return w && w->modelChoices ? std::string("the model's")
                                : std::string("state ") + kDialogue[w ? w->dstate : kStart].name;
}

}  // namespace choices
