// See context.h.
#include "context.h"

namespace context {
namespace {

const char* const kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char* const kMonths[] = {"January", "February", "March",     "April",   "May",      "June",
                               "July",    "August",   "September", "October", "November", "December"};

const char* partOfDay(int hour) {
    if (hour >= 5 && hour < 12) return "morning";
    if (hour >= 12 && hour < 17) return "afternoon";
    if (hour >= 17 && hour < 21) return "evening";
    return "night";
}

}  // namespace

std::string whenWords(int weekday, int hour) {
    if (weekday < 0 || weekday > 6) return std::string();
    return std::string(kDays[weekday]) + " " + partOfDay(hour);
}

std::string dateSentence(int weekday, int month, int hour) {
    if (weekday < 0 || weekday > 6) return std::string();
    std::string s = "It is a " + whenWords(weekday, hour);
    if (month >= 0 && month < 12) s += std::string(" in ") + kMonths[month];
    s += ".";
    if (weekday == 0 || weekday == 6) s += " It is the weekend.";
    return s;
}

std::vector<Sentence> sentences(const Extra& x, const std::string& you, bool youMale, bool npcMale) {
    std::vector<Sentence> v;
    if (!x.read) return v;
    const char* He = npcMale ? "He" : "She";
    const char* Youhe = youMale ? "He" : "She";
    std::string when = dateSentence(x.weekday, x.month, x.hour);
    if (!when.empty()) v.push_back({"around.when", when, std::string()});
    if (x.youHealthPct >= 0 && x.youHealthPct < 35)
        v.push_back({"you.hurt", you + " looks badly hurt: bleeding, pale and unsteady on " + (youMale ? "his" : "her") + " feet.",
                     you + " looks a little better now."});
    else if (x.youHealthPct >= 35 && x.youHealthPct < 70)
        v.push_back({"you.hurt", you + " looks roughed up, with cuts and bruises.", you + " looks a little better now."});
    (void)Youhe;
    if (x.npcHealthPct >= 0 && x.npcHealthPct < 50)
        v.push_back({"npc.hurt", std::string(He) + " is hurt: " + (npcMale ? "he" : "she") + " has been hit, and shows it.", std::string()});
    if (x.youMelee) v.push_back({"you.melee", you + " is in a fistfight.", "The fistfight is over."});
    if (x.explosionNear) v.push_back({"around.boom", "There has just been an explosion close by.", std::string()});
    return v;
}

}  // namespace context
