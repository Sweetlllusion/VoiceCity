// See initiative.h.
#include "initiative.h"

namespace initiative {

const char* name(Verdict v) {
    switch (v) {
        case Verdict::Yes: return "yes";
        case Verdict::TooFar: return "too far";
        case Verdict::NotNow: return "not now";
        case Verdict::Cooldown: return "recently considered";
        case Verdict::Chance: return "not this time";
        case Verdict::Off: return "off";
    }
    return "?";
}

Verdict mayOpen(const Settings& s, Ledger& l, uint32_t record, const Situation& sit, ULONGLONG now, int roll) {
    if (!s.speakFirst || record == 0) return Verdict::Off;
    if (sit.dist > static_cast<float>(s.maxDistance)) return Verdict::TooFar;
    // The situation first: none of these uses up the NPC's turn, it will be considered again when things are calmer.
    if (!sit.youOnFoot || sit.youWanted || sit.youAiming || sit.youBusy || !sit.npcOnFoot || sit.npcSpecial || sit.npcBusy) return Verdict::NotNow;
    if (l.lastOpen && now - l.lastOpen < static_cast<ULONGLONG>(s.globalCooldownMinutes) * 60000) return Verdict::NotNow;
    auto it = l.rolled.find(record);
    if (it != l.rolled.end() && now - it->second < static_cast<ULONGLONG>(s.cooldownMinutes) * 60000) return Verdict::Cooldown;
    l.rolled[record] = now;  // considered: the chance is drawn once per cooldown
    if (roll < 0 || roll >= s.chancePercent) return Verdict::Chance;
    return Verdict::Yes;
}

void opened(Ledger& l, uint32_t record, ULONGLONG now) {
    l.lastOpen = now;
    l.rolled[record] = now;
}

Walk arrivalStep(const Settings& s, float dist, ULONGLONG elapsedMs, bool youBusy) {
    if (youBusy) return Walk::Keep;  // you are in a scene with someone else: it waits where it is
    if (dist <= static_cast<float>(s.openDistance)) return Walk::Open;
    if (elapsedMs > static_cast<ULONGLONG>(s.arrivalMaxSeconds) * 1000 || dist > 400.f) return Walk::GiveUp;
    return Walk::Keep;
}

std::string openingMessage(const std::string& you, bool youMale, bool arrival, const std::string& rules) {
    const char* him = youMale ? "him" : "her";
    std::string s = "[Now: ";
    if (arrival) s += "the passer-by has come all the way over to " + you + " on purpose and stands in front of " + him + ".] ";
    else s += "the passer-by has just noticed " + you + " nearby and recognises " + him + ".] ";
    s += rules;
    return s;
}

}  // namespace initiative
