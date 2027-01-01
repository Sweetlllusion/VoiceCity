// Words for what the game files say about a ped, without asking the game anything (so the offline tests can check them):
//   - a model name ("a_m_m_aa_corporate_formal_mixed_high_00": ambient, male, middle-aged, area aa, corporate, formal
//     clothes, high wealth) as the look of the ped and the trade it suggests;
//   - a scenario name ("sit_ground_smoke_pipe") as what the ped is doing.
// The tables that map the game's 64-bit model keys and scenario hashes to those names are the mod's own files
// (VoiceCity.pednames.txt, VoiceCity.scenarios.txt: tools/make-pednames.py); nothing here reads a file.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace describe {

inline std::vector<std::string> split(const std::string& s, char sep = '_') {
    std::vector<std::string> v;
    size_t at = 0;
    for (;;) {
        size_t p = s.find(sep, at);
        v.push_back(s.substr(at, p == std::string::npos ? std::string::npos : p - at));
        if (p == std::string::npos) break;
        at = p + 1;
    }
    return v;
}

inline bool has(const std::vector<std::string>& v, const char* w) {
    for (auto& x : v)
        if (x == w) return true;
    return false;
}

inline std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string s;
    for (auto& x : v) s += (s.empty() ? "" : sep) + x;
    return s;
}

// What a model name says of the ped.
struct Model {
    std::string kind;     // "ambient", "service", "gang", "police", "story", "other"
    std::string age;      // "young", "middle-aged", "older" or ""
    std::string style;    // "a corporate type", "a tourist"... or ""
    std::string clothes;  // "formal clothes" or ""
    std::string wealth;   // "short of money", "comfortable", "well-off" or ""
    std::string role;     // a service worker's job, a gang's name, a story character's file name ("cs_cal" -> "cal")
    std::string build;    // "heavyset", "athletic" (what the model name says of the body) or ""
    std::string trade;    // the trade the style suggests for a persona ("an office worker on the way somewhere"), "" when it suggests none
};

inline std::string styleWords(const std::string& st, std::string& trade) {
    struct S {
        const char* key;
        const char* words;
        const char* trade;
    };
    static const S kStyles[] = {
        {"corporate", "dressed for the office", "an office professional on the way somewhere"},
        {"bigshot", "a big spender", "a wealthy local with money to burn"},
        {"sugardaddy", "an older man with money", "a rich older man out with money to burn"},
        {"touristhigh", "a well-off tourist", "a well-off tourist"},
        {"tourist", "a tourist", "a tourist from up north"},
        {"activewear", "in sports clothes", "someone out for exercise"},
        {"cyclist", "a cyclist", "a cyclist"},
        {"vagrant", "living rough", "someone living on the street"},
        {"trailerpark", "from a trailer park", "a trailer-park local"},
        {"urbanredneck", "country-leaning", "a local with country ways"},
        {"genpopcuban", "an ordinary local", "a local from the Cuban community"},
        {"genpoppoorrural", "an ordinary rural local", "a rural local without much money"},
        {"genpop", "an ordinary local", ""},
        {"localbeachpop", "a beach local", "a beach local"},
        {"localnightlife", "a nightlife local", "a nightlife regular"},
        {"retireebeachlocal", "a retiree by the beach", "a retiree who lives near the beach"},
        {"retiree", "a retiree", "a retiree"},
        {"nudist", "a nudist", ""},
        {"watersportslocals", "a water-sports local", "a local who lives on the water"},
        {"localrevealing", "a local in revealing clothes", ""},
        {"localsexy", "a local dressed to be looked at", ""},
        {"localdaywear", "a local in everyday clothes", ""},
        {"localgeneral", "a local", ""},
        {"vicecityphony", "a local who plays up Vice City", "a local who plays up Vice City"},
        {"local", "a local", ""},
    };
    for (const S& s : kStyles)
        if (st == s.key) return trade = s.trade, s.words;
    for (const S& s : kStyles)  // longest prefix: "localnightlife" when the file says "localnightlifexyz"
        if (st.rfind(s.key, 0) == 0) return trade = s.trade, s.words;
    return std::string();
}

inline Model model(const std::string& name) {
    Model m;
    if (name.empty()) return m;
    std::vector<std::string> t = split(name);
    // The trailing variant number ("_00") carries nothing.
    while (!t.empty() && t.back().size() <= 2 && isdigit(static_cast<unsigned char>(t.back()[0]))) t.pop_back();
    auto at = [&](size_t i) { return i < t.size() ? t[i] : std::string(); };
    const std::string p = at(0);
    if (p == "cs") {
        m.kind = "story";
        std::vector<std::string> r(t.begin() + (t.size() > 1 ? 1 : 0), t.end());
        m.role = join(r, " ");
        return m;
    }
    const bool shaped = t.size() >= 4 && (at(1) == "m" || at(1) == "f" || at(1) == "x");
    auto ageOf = [&](const std::string& a) {
        return a == "y" ? "young" : a == "m" ? "middle-aged" : a == "o" ? "older" : "";
    };
    if (p == "a" && shaped) {
        m.kind = "ambient";
        m.age = ageOf(at(2));
        m.style = styleWords(at(4), m.trade);
        std::string cl = at(5);
        if (cl == "formal" || cl == "casual" || cl == "sexy" || cl == "sports" || cl == "swim")
            m.clothes = cl == "swim" ? "swimwear" : cl == "sports" ? "sports clothes" : cl + " clothes";
        std::string w = at(7);
        if (w.empty() || (w != "low" && w != "mid" && w != "high")) w = at(6);
        m.wealth = w == "low" ? "short of money" : w == "mid" ? "comfortable" : w == "high" ? "well-off" : "";
        const std::string b = at(6);
        m.build = b == "athletic" ? "athletic" : b == "heavy" ? "heavyset" : b == "xxl" ? "very heavyset" : "";
        return m;
    }
    if ((p == "s" || p == "g") && shaped) {
        m.kind = p == "s" ? "service" : "gang";
        m.age = ageOf(at(2));
        std::vector<std::string> r;
        const bool areaCode = at(3).size() == 2 && t.size() > 4;  // "aa" (all of Leonida), "pg"...: where the model is used, not a trade
        for (size_t i = areaCode ? 4 : 3; i < t.size(); i++) r.push_back(t[i]);
        m.role = join(r, " ");
        if (m.role.find("cop") != std::string::npos || m.role.find("police") != std::string::npos ||
            m.role.find("sheriff") != std::string::npos || m.role.find("trooper") != std::string::npos)
            m.kind = "police";
        return m;
    }
    if (p == "ci" || name.find("cop") != std::string::npos || name.find("police") != std::string::npos) {
        m.kind = "police";
        return m;
    }
    m.kind = "other";
    return m;
}

// A role as the game spells it, words run together ("hotelstafffrontdeskmid", "pearlhousesalon"), read as words: "hotel staff front desk
// (mid-range)", "pearl house salon". The game's 300 or so service roles are built from a few hundred words; the table has most of them, and a
// word it lacks stays as it is. A tier word (high, mid, low, hip) says how upscale the place is, and goes last, in brackets.
inline std::string roleWords(const std::string& role) {
    struct W {
        const char* w;
        const char* shown;  // null: as written; "(...)": a tier
    };
    static const W kVocab[] = {
        {"air", nullptr}, {"airline", nullptr}, {"airplane", nullptr}, {"airfield", nullptr}, {"airport", nullptr}, {"alderney", nullptr},
        {"joes", "Joe's"}, {"ammunation", "Ammu-Nation"}, {"city", nullptr}, {"rural", nullptr}, {"phils", "Phil's"}, {"armored", nullptr},
        {"swat", "SWAT"}, {"truck", nullptr}, {"driver", nullptr}, {"artisanal", nullptr}, {"art", nullptr}, {"museum", nullptr},
        {"attendant", nullptr}, {"attractions", nullptr}, {"attraction", nullptr}, {"staff", nullptr}, {"maintenance", nullptr},
        {"zookeeper", "zookeeper"}, {"zoo", nullptr}, {"bank", nullptr}, {"teller", nullptr}, {"bar", nullptr}, {"hipster", nullptr},
        {"barista", nullptr}, {"cuban", nullptr}, {"franchise", nullptr}, {"hip", "(trendy)"}, {"bartender", nullptr}, {"dive", nullptr},
        {"general", nullptr}, {"sexy", nullptr}, {"bouncer", nullptr}, {"bridge", nullptr}, {"burger", nullptr}, {"shot", nullptr},
        {"car", nullptr}, {"rental", nullptr}, {"wash", nullptr}, {"bikini", nullptr}, {"cattle", nullptr}, {"rancher", nullptr},
        {"cemetery", nullptr}, {"caretaker", nullptr}, {"cleaner", nullptr}, {"clothing", nullptr}, {"shop", nullptr}, {"store", nullptr},
        {"club", nullptr}, {"dj", "DJ"}, {"coast", nullptr}, {"guard", nullptr}, {"elite", nullptr}, {"tactical", nullptr},
        {"heavy", nullptr}, {"light", nullptr}, {"concession", nullptr}, {"construction", nullptr}, {"worker", nullptr},
        {"supervisor", nullptr}, {"contractor", nullptr}, {"country", nullptr}, {"restaurant", nullptr}, {"kitchen", nullptr},
        {"dock", nullptr}, {"delivery", nullptr}, {"food", nullptr}, {"independent", nullptr}, {"corporate", nullptr}, {"deli", nullptr},
        {"cafe", nullptr}, {"healthy", nullptr}, {"ethnic", nullptr}, {"bus", nullptr}, {"coach", nullptr}, {"ferry", nullptr},
        {"private", nullptr}, {"train", nullptr}, {"equestrian", nullptr}, {"factory", nullptr}, {"skilled", nullptr}, {"farm", nullptr},
        {"dairy", nullptr}, {"migrant", nullptr}, {"firefighter", nullptr}, {"station", nullptr}, {"uniform", nullptr},
        {"flight", nullptr}, {"school", nullptr}, {"fast", nullptr}, {"marbles", nullptr}, {"gas", nullptr}, {"mech", "mechanic"},
        {"mechanic", nullptr}, {"golfer", nullptr}, {"caddy", nullptr}, {"golf", nullptr}, {"marshal", nullptr}, {"gym", nullptr},
        {"high", "(upscale)"}, {"mid", "(mid-range)"}, {"low", "(low-end)"}, {"hotel", nullptr}, {"bell", nullptr}, {"front", nullptr},
        {"desk", nullptr}, {"valet", nullptr}, {"casual", nullptr}, {"formal", nullptr}, {"housekeeper", nullptr}, {"mansion", nullptr},
        {"marina", nullptr}, {"helipad", nullptr}, {"operator", nullptr}, {"home", nullptr}, {"slice", nullptr}, {"industrial", nullptr},
        {"jewelry", nullptr}, {"junkyard", nullptr}, {"landscaper", nullptr}, {"logging", nullptr}, {"security", nullptr},
        {"lab", nullptr}, {"researcher", nullptr}, {"medical", nullptr}, {"milk", nullptr}, {"king", nullptr}, {"municipal", nullptr},
        {"service", nullptr}, {"musician", nullptr}, {"rock", nullptr}, {"navy", nullptr}, {"combat", nullptr}, {"dress", nullptr},
        {"pilot", nullptr}, {"oceanarium", nullptr}, {"wetsuit", nullptr}, {"office", nullptr}, {"reception", nullptr},
        {"parking", nullptr}, {"park", nullptr}, {"ranger", nullptr}, {"pawnshop", nullptr}, {"police", nullptr}, {"beach", nullptr},
        {"bike", nullptr}, {"boat", nullptr}, {"dispatch", nullptr}, {"helicopter", nullptr}, {"ambient", nullptr}, {"pollo", nullptr},
        {"diablo", nullptr}, {"postal", nullptr}, {"prison", nullptr}, {"prisoner", nullptr}, {"psychic", nullptr}, {"salon", nullptr},
        {"belle", nullptr}, {"sara", nullptr}, {"unisex", nullptr}, {"parez", nullptr}, {"perez", nullptr}, {"san", nullptr},
        {"sanitation", nullptr}, {"scooter", nullptr}, {"bros", nullptr}, {"scrap", nullptr}, {"yard", nullptr}, {"shooting", nullptr},
        {"lodge", nullptr}, {"range", nullptr}, {"shopkeeper", nullptr}, {"electronics", nullptr}, {"bodega", nullptr},
        {"sales", nullptr}, {"fashion", nullptr}, {"convenience", nullptr}, {"market", nullptr}, {"eris", nullptr}, {"flea", nullptr},
        {"seafood", nullptr}, {"vendor", nullptr}, {"shoe", nullptr}, {"mall", nullptr}, {"thrift", nullptr}, {"liquor", nullptr},
        {"spa", nullptr}, {"speedway", nullptr}, {"highvis", "high-vis"}, {"strip", nullptr}, {"dancer", nullptr}, {"dancers", nullptr},
        {"delights", nullptr}, {"taco", nullptr}, {"bomb", nullptr}, {"tattoo", nullptr}, {"parlour", nullptr}, {"patron", nullptr},
        {"taxi", nullptr}, {"toll", nullptr}, {"booth", nullptr}, {"tow", nullptr}, {"utilities", nullptr}, {"warehouse", nullptr},
        {"wilderness", nullptr}, {"winery", nullptr}, {"yacht", nullptr}, {"captain", nullptr}, {"crew", nullptr}, {"concierge", nullptr},
        {"waiting", nullptr}, {"wait", nullptr}, {"host", nullptr}, {"ice", nullptr}, {"cream", nullptr}, {"dinner", nullptr},
        {"fancy", nullptr}, {"penthouse", nullptr}, {"pearl", nullptr}, {"house", nullptr}, {"crosstown", nullptr}, {"cutz", nullptr},
        {"hanks", "Hank's"}, {"franks", "Frank's"}, {"waffles", nullptr}, {"chaceys", "Chacey's"}, {"peewees", "Pee Wee's"},
        {"cb", nullptr}, {"stripclub", "strip club"}, {"vault", nullptr}, {"nine", nullptr}, {"one", nullptr}, {"events", nullptr},
        {"highend", "(upscale)"}, {"techno", nullptr}, {"hiphop", "hip hop"}, {"grd", "guard"}, {"ldr", "leader"},
        {"cellerica", nullptr}, {"tenders", nullptr}, {"expensive", nullptr}, {"retail", nullptr}, {"cook", nullptr}, {"cooks", nullptr},
    };
    constexpr size_t kN = sizeof(kVocab) / sizeof(kVocab[0]);
    std::vector<std::string> words, tiers;
    for (const std::string& tok : split(role, ' ')) {
        const size_t n = tok.size();
        // The segmentation with the fewest unmatched letters, then the fewest pieces (so "barstaff" is bar + staff, not b + a + rstaff).
        std::vector<int> cost(n + 1, 1 << 28), from(n + 1, -1), pick(n + 1, -1);
        cost[0] = 0;
        for (size_t i = 0; i < n; i++) {
            if (cost[i] >= (1 << 28)) continue;
            if (cost[i] + 10 < cost[i + 1]) cost[i + 1] = cost[i] + 10, from[i + 1] = static_cast<int>(i), pick[i + 1] = -1;  // one unmatched letter
            for (size_t k = 0; k < kN; k++) {
                const size_t len = strlen(kVocab[k].w);
                if (i + len <= n && tok.compare(i, len, kVocab[k].w) == 0 && cost[i] + 1 < cost[i + len])
                    cost[i + len] = cost[i] + 1, from[i + len] = static_cast<int>(i), pick[i + len] = static_cast<int>(k);
            }
        }
        std::vector<std::string> piece;  // read back to front
        std::string unknown;
        size_t run = 0, longest = 0;  // the longest stretch of letters no word of the table covers
        for (size_t at = n; at > 0; at = static_cast<size_t>(from[at])) {
            run = pick[at] < 0 ? run + 1 : 0;
            if (run > longest) longest = run;
        }
        if (longest >= 2) {  // a name the table does not know ("kingfishers", "guardia"): left whole, not cut at the words it happens to contain
            words.push_back(tok);
            continue;
        }
        for (size_t at = n; at > 0; at = static_cast<size_t>(from[at])) {
            const size_t i = static_cast<size_t>(from[at]);
            if (pick[at] < 0) {
                unknown.insert(unknown.begin(), tok[i]);
                continue;
            }
            if (!unknown.empty()) piece.push_back(unknown.size() > 1 ? unknown : std::string()), unknown.clear();
            const W& w = kVocab[pick[at]];
            piece.push_back(w.shown ? w.shown : w.w);
        }
        if (!unknown.empty()) piece.push_back(unknown.size() > 1 ? unknown : std::string());
        for (size_t i = piece.size(); i-- > 0;) {
            if (piece[i].empty()) continue;
            if (piece[i][0] == '(') tiers.push_back(piece[i]);
            else words.push_back(piece[i]);
        }
    }
    std::string s;
    for (size_t i = 0; i < words.size(); i++) s += (i ? " " : "") + words[i];
    if (!tiers.empty()) s += std::string(s.empty() ? "" : " ") + tiers.back();
    return s;
}

// What the game itself says the ped does for a living, or "": a uniform or a gang colour is not a guess, unlike a persona made from a voice
// that many peds share. Said to the model as certain (director.cpp sceneMessage).
inline std::string jobText(const Model& m) {
    if (m.role.empty()) return std::string();
    if (m.kind == "service") return "they work as or at: " + roleWords(m.role) + " (the uniform they wear says so)";
    if (m.kind == "gang") return "they run with: " + roleWords(m.role) + " (the colours they wear say so)";
    return std::string();
}

// "a well-off, middle-aged ... who looks dressed for the office" as one clause for the scene, or "" when the name says nothing.
inline std::string lookText(const Model& m) {
    std::vector<std::string> bits;
    if (!m.age.empty()) bits.push_back(m.age);
    if (!m.build.empty()) bits.push_back(m.build);
    if (!m.wealth.empty()) bits.push_back(m.wealth);
    if (!m.style.empty()) bits.push_back(m.style);
    if (!m.clothes.empty()) bits.push_back("in " + m.clothes);
    if (m.kind == "service" && !m.role.empty()) bits.push_back("wearing the uniform of: " + roleWords(m.role));
    if (m.kind == "gang" && !m.role.empty()) bits.push_back("dressed as part of: " + roleWords(m.role));
    return join(bits, ", ");
}

// The scenario words say "their" (a ped of either sex): `his` ("his", "her") in its place once the sex is known, so
// "He is doing their makeup" doesn't read. A word on its own only: "theirs" stays.
inline std::string possessive(std::string s, const std::string& his) {
    size_t at = 0;
    while ((at = s.find("their", at)) != std::string::npos) {
        const bool word = (at == 0 || s[at - 1] == ' ') && (at + 5 == s.size() || s[at + 5] == ' ' || s[at + 5] == ',');
        if (word) s.replace(at, 5, his);
        at += word ? his.size() : 5;
    }
    return s;
}

// What a scenario name says the ped is doing: "sit_ground_smoke_pipe" -> "sitting on the ground, smoking a pipe".
inline std::string scenarioText(const std::string& name) {
    if (name.empty()) return std::string();
    std::vector<std::string> t = split(name);
    static const char* const kNoise[] = {"onright", "onleft", "left", "right", "lite", "med", "high", "low", "max", "joh", "near",
                                          "far", "front", "back", "shared", "noback", "withproprhand", "rightside", "leftside",
                                          "rside", "lside", "dps", "generic", "base", "flat", "prop", "noarmrest", "middle",
                                          "withback", "onback", "feettogether", "handsofftable", "interested", "exterior",
                                          "interior", "wproprh", "rsp", "vertical"};
    struct Map {
        const char* tok;
        const char* words;
    };
    static const Map kWords[] = {
        {"sit", "sitting"}, {"stand", "standing"}, {"lean", "leaning"}, {"lying", "lying down"}, {"walk", "walking"},
        {"dance", "dancing"}, {"carry", "carrying something"}, {"swim", "swimming"}, {"cower", "cowering"},
        {"kneel", "kneeling"}, {"itemuse", "using something"}, {"vehicle", "working on a vehicle"},
        {"cellphone", "with their phone out"}, {"smoke", "smoking"}, {"drink", "with a drink"}, {"eat", "eating"},
        {"read", "reading"}, {"ground", "on the ground"}, {"bench", "on a bench"}, {"chair", "in a chair"},
        {"armchair", "in an armchair"}, {"barstool", "on a bar stool"}, {"atbar", "at the bar"}, {"bar", "at the bar"},
        {"sofa", "on a sofa"}, {"wall", "against a wall"}, {"railing", "on a railing"}, {"curb", "on the curb"},
        {"steps", "on steps"}, {"beachchair", "on a beach chair"}, {"cabanabed", "on a cabana bed"},
        {"sunbathe", "sunbathing"}, {"drunk", "drunk"}, {"passedout", "passed out"}, {"ondrugs", "high on something"},
        {"intoxicateddrugunresponsive", "out of it on drugs"}, {"hiphop", "to hip hop"}, {"techno", "to techno"},
        {"latin", "to Latin music"}, {"sexy", "provocatively"}, {"tablet", "on a tablet"}, {"laptop", "on a laptop"},
        {"book", "with a book"}, {"magazine", "with a magazine"}, {"camera", "taking pictures"}, {"selfie", "taking selfies"},
        {"clean", "cleaning"}, {"cook", "cooking"}, {"fishing", "fishing"}, {"browse", "browsing"}, {"pipe", "a pipe"},
        {"waiting", "waiting"}, {"bored", "bored"}, {"depressed", "low"}, {"stressed", "stressed"}, {"exhausted", "exhausted"},
        {"guard", "on guard"}, {"patrol", "on patrol"}, {"military", "like a soldier"}, {"sleep", "asleep"},
        {"vomit", "being sick"}, {"checkmap", "checking a map"}, {"buff", "buffing"}, {"hood", "at the hood"},
        {"counter", "at a counter"}, {"table", "at a table"}, {"attable", "at a table"}, {"atdesk", "at a desk"},
        {"officechair", "in an office chair"}, {"vendingmachine", "at a vending machine"}, {"payterminal", "at a payment terminal"},
        {"picnictable", "at a picnic table"}, {"onpicnictable", "on a picnic table"}, {"ledge", "on a ledge"},
        {"hottub", "in a hot tub"}, {"edge", "at the edge"}, {"atedgeofpool", "at the edge of a pool"},
        {"deepend", "in the deep end"}, {"shallowend", "in the shallow end"}, {"facedown", "face down"}, {"faceup", "face up"},
        {"golf", "golf"}, {"golfclub", "with a golf club"}, {"hammer", "with a hammer"}, {"rake", "with a rake"},
        {"jackhammer", "with a jackhammer"}, {"weedwacker", "with a weed trimmer"}, {"leafblower", "with a leaf blower"},
        {"hedgetrimmer", "with a hedge trimmer"}, {"wateringcan", "with a watering can"}, {"weld", "welding"},
        {"drill", "drilling"}, {"sweep", "sweeping"}, {"tinker", "tinkering"}, {"inspect", "inspecting something"},
        {"clipboard", "with a clipboard"}, {"rummage", "rummaging"}, {"stretch", "stretching"}, {"crouch", "crouching"},
        {"handsinair", "hands in the air"}, {"cheer", "cheering"}, {"twerk", "twerking"}, {"makeitrain", "throwing money"},
        {"rock", "rocking"}, {"gangvibe", "with a tough air"}, {"homeless", "homeless"}, {"slumped", "slumped over"},
        // A club, a shop, a gym: what the strip club and the bars of the city have their people do.
        {"dancer", "for a customer (a dancer at work)"}, {"shopkeeper", "behind the counter, minding the shop"},
        {"djbooth", "at the DJ booth"}, {"stage", "on the stage"}, {"hostessbooth", "at the hostess stand"},
        {"flirty", "flirtatiously"}, {"cringe", "awkwardly"}, {"booth", "in a booth"}, {"onbar", "on the bar"},
        {"cocktailglass", "with a cocktail"}, {"weed", "weed"}, {"blunt", "a blunt"}, {"makeup", "doing their makeup"},
        {"mirror", "at a mirror"}, {"handheldfood", "with something to eat"}, {"backonwall", "with their back to the wall"},
        {"armscrossed", "arms crossed"}, {"feetup", "feet up"}, {"leanback", "leaning back"}, {"leanforward", "leaning forward"},
        {"watchtv", "watching TV"}, {"computer", "at a computer"}, {"pickup", "picking something up"},
        {"putdown", "putting something down"}, {"workoutbench", "on a workout bench"},
        {"pullup", "doing pull-ups"}, {"squat", "doing squats"}, {"squats", "doing squats"}, {"dumbbell", "with dumbbells"},
        {"barbell", "with a barbell"}, {"filenails", "filing their nails"}, {"applysuntanlotion", "putting on sun lotion"},
    };
    // "stand_dance_...": the dancing says it, "standing dancing" does not read.
    const bool moving = std::find(t.begin(), t.end(), "dance") != t.end() || std::find(t.begin(), t.end(), "twerk") != t.end();
    std::vector<std::string> out;
    for (auto& tok : t) {
        bool noise = false;
        for (const char* n : kNoise) noise = noise || tok == n;
        if (noise || (moving && tok == "stand")) continue;
        const char* words = nullptr;
        for (const Map& m : kWords)
            if (tok == m.tok) words = m.words;
        if (words) out.push_back(words);
        else if (tok.size() > 2) out.push_back(tok);  // a word the table lacks: the name's own word says it
    }
    // "pipe" follows "smoking": "smoking a pipe".
    std::string s;
    for (size_t i = 0; i < out.size(); i++) s += (i ? " " : "") + out[i];
    return s;
}

// Does the scenario keep the ped in place (sitting, lying, swimming): it is not walked up to and stopped, it is talked to from there.
inline bool scenarioSeated(const std::string& name) {
    std::vector<std::string> t = split(name);
    for (auto& x : t)
        if (x == "sit" || x == "lying" || x == "swim" || x == "cower" || x == "kneel" || x == "sleep" || x == "passedout") return true;
    return false;
}

}  // namespace describe
