// See roster.h.
#include "roster.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "json.h"

namespace roster {
namespace {

std::vector<Record> g_records;
std::vector<Spot> g_spots;
std::wstring g_path;
uint32_t g_nextId = 1;

uint64_t mix(uint64_t& s) {  // splitmix64
    uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

double flat(float ax, float ay, float bx, float by) {
    const double dx = static_cast<double>(ax) - bx, dy = static_cast<double>(ay) - by;
    return std::sqrt(dx * dx + dy * dy);
}

bool hasTag(const Record& r, const char* t) { return std::find(r.tags.begin(), r.tags.end(), t) != r.tags.end(); }
void addTag(Record& r, const char* t) {
    if (!hasTag(r, t)) r.tags.push_back(t);
}
void dropTag(Record& r, const char* t) { r.tags.erase(std::remove(r.tags.begin(), r.tags.end(), t), r.tags.end()); }
// A mood on the kind side (dlg::kindMood: the roster is built without the dialogue's code).
bool kind(const std::string& m) { return m == "friendly" || m == "warm" || m == "flirty" || m == "amused" || m == "excited"; }

std::string hex(uint64_t v, int digits) {
    char b[24];
    snprintf(b, sizeof(b), "%0*llx", digits, static_cast<unsigned long long>(v));
    return b;
}

std::string cap(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(toupper(static_cast<unsigned char>(s[0])));
    return s;
}

int hourGap(int a, int b) {
    int d = std::abs(a - b) % 24;
    return d > 12 ? 24 - d : d;
}

bool inHours(int h, int from, int to) { return from <= to ? (h >= from && h < to) : (h >= from || h < to); }

std::string pointText(const char* kind, const Anchor& a) {
    char b[160];
    snprintf(b, sizeof(b), ",\"%s\":1,\"x\":%.1f,\"y\":%.1f,\"z\":%.1f,\"h\":%d,\"in\":%s", kind, static_cast<double>(a.x),
             static_cast<double>(a.y), static_cast<double>(a.z), a.hour, a.indoors ? "true" : "false");
    return b;
}

std::string recordLine(const Record& r) {
    std::string s = "{\"k\":\"npc\",\"id\":" + std::to_string(r.id) + ",\"created\":" + std::to_string(r.created) +
                    ",\"seen\":" + std::to_string(r.lastSeen) + ",\"respawned\":" + std::to_string(r.lastRespawn) +
                    ",\"respawns\":" + std::to_string(r.respawns) + ",\"model\":\"" + hex(r.model, 16) + "\",\"speaker\":\"" +
                    hex(r.speaker, 8) + "\",\"voice\":\"" + hex(r.voice, 8) + "\",\"male\":" + (r.male ? "true" : "false") +
                    ",\"persona\":" + json::quote(r.persona) + ",\"mood\":" + json::quote(r.mood) +
                    ",\"scenes\":" + std::to_string(r.scenes) + ",\"turns\":" + std::to_string(r.turns) +
                    ",\"talk\":" + std::to_string(r.talkSeconds) + ",\"tags\":[";
    for (size_t i = 0; i < r.tags.size(); i++) s += (i ? "," : "") + json::quote(r.tags[i]);
    s += "]";
    if (r.anchor.set) {
        char b[160];
        snprintf(b, sizeof(b), ",\"ax\":%.1f,\"ay\":%.1f,\"az\":%.1f,\"ah\":%d,\"ain\":%s", static_cast<double>(r.anchor.x),
                 static_cast<double>(r.anchor.y), static_cast<double>(r.anchor.z), r.anchor.hour, r.anchor.indoors ? "true" : "false");
        s += b;
        s += ",\"street\":" + json::quote(r.anchor.street) + ",\"place\":" + json::quote(r.anchor.place);
    }
    s += ",\"notes\":[";
    for (size_t i = 0; i < r.notes.size(); i++)
        s += (i ? "," : "") + std::string("{\"at\":") + std::to_string(r.notes[i].at) + ",\"w\":" + std::to_string(r.notes[i].weight) +
             ",\"text\":" + json::quote(r.notes[i].text) + "}";
    return s + "]}";
}

std::string spotLine(const Spot& p) {
    char b[200];
    snprintf(b, sizeof(b), "{\"k\":\"spot\",\"x\":%.1f,\"y\":%.1f,\"z\":%.1f,\"h\":%d,\"in\":%s,\"at\":%lld", static_cast<double>(p.x),
             static_cast<double>(p.y), static_cast<double>(p.z), p.hour, p.indoors ? "true" : "false", p.at);
    return std::string(b) + ",\"street\":" + json::quote(p.street) + ",\"place\":" + json::quote(p.place) + "}";
}

}  // namespace

std::string ago(long long s) {
    if (s < 90) return "a moment ago";
    if (s < 3600) return std::to_string(s / 60) + " minutes ago";
    if (s < 5400) return "an hour ago";
    if (s < 22 * 3600) return std::to_string((s + 1800) / 3600) + " hours ago";
    if (s < 36 * 3600) return "yesterday";
    return std::to_string((s + 43200) / 86400) + " days ago";
}

void clear() {
    g_records.clear();
    g_spots.clear();
    g_nextId = 1;
}

void load(const std::wstring& path) {
    clear();
    g_path = path;
    if (path.empty()) return;
    FILE* f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    if (!f) return;
    std::string text;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, n);
    fclose(f);
    for (size_t at = 0; at < text.size();) {
        size_t eol = text.find('\n', at);
        std::string line = text.substr(at, eol == std::string::npos ? std::string::npos : eol - at);
        at = eol == std::string::npos ? text.size() : eol + 1;
        json::Value v;
        std::string err;
        if (line.empty() || !json::parse(line, v, err)) continue;
        if (v["k"].str() == "spot") {
            Spot p;
            p.x = static_cast<float>(v["x"].num()), p.y = static_cast<float>(v["y"].num()), p.z = static_cast<float>(v["z"].num());
            p.hour = static_cast<int>(v["h"].num(12)), p.indoors = v["in"].type == json::Value::Bool && v["in"].b;
            p.street = v["street"].str(), p.place = v["place"].str(), p.at = static_cast<long long>(v["at"].num());
            g_spots.push_back(p);
        } else if (v["k"].str() == "npc") {
            Record r;
            r.id = static_cast<uint32_t>(v["id"].num());
            if (!r.id) continue;
            r.created = static_cast<long long>(v["created"].num()), r.lastSeen = static_cast<long long>(v["seen"].num());
            r.lastRespawn = static_cast<long long>(v["respawned"].num()), r.respawns = static_cast<int>(v["respawns"].num());
            r.model = strtoull(v["model"].str().c_str(), nullptr, 16);
            r.speaker = static_cast<uint32_t>(strtoul(v["speaker"].str().c_str(), nullptr, 16));  // rekey() makes it again
            r.voice = static_cast<uint32_t>(strtoul(v["voice"].str().c_str(), nullptr, 16));
            r.male = v["male"].type == json::Value::Bool && v["male"].b;
            r.persona = v["persona"].str(), r.mood = v["mood"].str().empty() ? "neutral" : v["mood"].str();
            r.scenes = static_cast<int>(v["scenes"].num()), r.turns = static_cast<int>(v["turns"].num());
            r.talkSeconds = static_cast<long long>(v["talk"].num());
            for (const json::Value& t : v["tags"].items) r.tags.push_back(t.str());
            if (v["ax"].type == json::Value::Number) {
                r.anchor.set = true;
                r.anchor.x = static_cast<float>(v["ax"].num()), r.anchor.y = static_cast<float>(v["ay"].num());
                r.anchor.z = static_cast<float>(v["az"].num()), r.anchor.hour = static_cast<int>(v["ah"].num(12));
                r.anchor.indoors = v["ain"].type == json::Value::Bool && v["ain"].b;
                r.anchor.street = v["street"].str(), r.anchor.place = v["place"].str();
            }
            for (const json::Value& n : v["notes"].items) {
                Note note;
                note.at = static_cast<long long>(n["at"].num()), note.text = n["text"].str(), note.weight = static_cast<int>(n["w"].num(1));
                if (!note.text.empty()) r.notes.push_back(note);
            }
            g_nextId = std::max(g_nextId, r.id + 1);
            g_records.push_back(r);
        }
    }
}

void save() {
    if (g_path.empty()) return;
    const std::wstring tmp = g_path + L".tmp";
    FILE* f = _wfsopen(tmp.c_str(), L"wb", _SH_DENYWR);
    if (!f) return;
    for (const Record& r : g_records) {
        std::string l = recordLine(r) + "\n";
        fwrite(l.data(), 1, l.size(), f);
    }
    for (const Spot& p : g_spots) {
        std::string l = spotLine(p) + "\n";
        fwrite(l.data(), 1, l.size(), f);
    }
    fclose(f);
    MoveFileExW(tmp.c_str(), g_path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

const std::vector<Record>& records() { return g_records; }

Record* find(uint32_t id) {
    if (!id) return nullptr;
    for (Record& r : g_records)
        if (r.id == id) return &r;
    return nullptr;
}

Record& open(uint64_t model, uint32_t speaker, uint32_t voice, bool male, const std::string& persona, long long now) {
    if (g_records.size() >= g_settings.maxRecords) {  // the one seen longest ago goes
        size_t oldest = g_records.size();
        for (size_t i = 0; i < g_records.size(); i++)
            if (!g_records[i].outInWorld && (oldest == g_records.size() || g_records[i].lastSeen < g_records[oldest].lastSeen)) oldest = i;
        if (oldest < g_records.size()) g_records.erase(g_records.begin() + static_cast<long>(oldest));
    }
    Record r;
    r.id = g_nextId++;
    r.created = r.lastSeen = now;
    r.model = model, r.speaker = speaker, r.voice = voice, r.male = male, r.persona = persona;
    g_records.push_back(r);
    return g_records.back();
}

void rekey(uint32_t (*speakerOf)(uint32_t voice)) {
    for (Record& r : g_records) r.speaker = r.voice ? speakerOf(r.voice) : 0;
}

bool anyNear(uint64_t model, float x, float y, float z) {
    if (!model) return false;
    for (const Record& r : g_records) {
        if (r.outInWorld || !r.anchor.set || r.model != model) continue;
        if (flat(r.anchor.x, r.anchor.y, x, y) <= g_settings.matchRadius && std::fabs(static_cast<double>(r.anchor.z) - z) < 6.0) return true;
    }
    return false;
}

uint32_t match(uint64_t model, uint32_t speaker, float x, float y, float z) {
    if (!model || !speaker) return 0;
    uint32_t best = 0;
    double bestD = 1e9;
    for (const Record& r : g_records) {
        if (r.outInWorld || !r.anchor.set || r.model != model || r.speaker != speaker) continue;
        const double d = flat(r.anchor.x, r.anchor.y, x, y);
        if (d <= g_settings.matchRadius && std::fabs(static_cast<double>(r.anchor.z) - z) < 6.0 && d < bestD) best = r.id, bestD = d;
    }
    return best;
}

void closeScene(Record& r, const SceneSummary& s) {
    r.scenes++;
    r.turns += s.turns;
    r.talkSeconds += s.seconds;
    r.lastSeen = s.now;
    if (!s.mood.empty()) r.mood = s.mood;
    if (s.where.set) r.anchor = s.where;
    for (const char* t : {"friendly", "hostile", "wary"}) dropTag(r, t);
    if (kind(r.mood)) addTag(r, "friendly");
    else if (r.mood == "annoyed" || r.mood == "angry") addTag(r, "hostile");
    else if (r.mood == "wary" || r.mood == "scared") addTag(r, "wary");
    if (s.act == "flee") addTag(r, "fled");
    if (s.act == "fight") addTag(r, "fought");
    const char* it = s.male ? "him" : "her";
    const char* he = s.male ? "He" : "She";
    std::string what;
    if (s.act == "flee") what = " and then ran off";
    else if (s.act == "walk_away") what = " and then walked off";
    else if (s.act == "fight") what = " and then went for " + std::string(s.you.empty() ? "you" : s.you);
    else if (s.act == "hands_up") what = " and put " + std::string(s.male ? "his" : "her") + " hands up";
    Note n;
    n.at = s.now;
    n.text = (s.you.empty() ? std::string("You") : s.you) + " talked with " + it + (s.gist.empty() ? std::string() : ": " + s.gist) + ". " +
             he + " ended " + (s.mood.empty() ? "neutral" : s.mood) + what + ".";
    n.weight = 1 + (s.act == "flee" || s.act == "fight" || s.act == "hands_up" ? 2 : 0) + (s.turns >= 5 ? 1 : 0);
    r.notes.push_back(n);
    while (r.notes.size() > g_settings.maxNotes) {  // the lightest of the old ones goes (the newest three are kept whatever they weigh)
        size_t drop = 0, limit = r.notes.size() > 3 ? r.notes.size() - 3 : 1;
        for (size_t i = 1; i < limit; i++)
            if (r.notes[i].weight < r.notes[drop].weight) drop = i;
        r.notes.erase(r.notes.begin() + static_cast<long>(drop));
    }
}

void markOut(uint32_t id, bool out) {
    if (Record* r = find(id)) r->outInWorld = out;
}

std::string relationship(const Record& r, long long now, const std::string& you, bool male) {
    if (r.scenes <= 0) return std::string();
    const char* it = male ? "him" : "her";
    const long long mins = r.talkSeconds / 60;
    std::string s = (you.empty() ? std::string("You") : you) + " has talked with " + it + " " + (r.scenes == 1 ? std::string("once") : std::to_string(r.scenes) + " times") +
                    " (" + (mins < 1 ? std::string("less than a minute") : "about " + std::to_string(mins) + " minutes") + " in all); they first met " +
                    ago(now - r.created) + ".";
    if (hasTag(r, "friendly")) s += " They usually part on good terms.";
    if (hasTag(r, "hostile")) s += " They last parted on bad terms.";
    if (hasTag(r, "fled")) s += std::string(" ") + (male ? "He" : "She") + " once ran from " + (you.empty() ? "you" : you) + ".";
    if (hasTag(r, "fought")) s += std::string(" ") + (male ? "He" : "She") + " once went for " + (you.empty() ? "you" : you) + ".";
    return s;
}

std::vector<std::string> memoryLines(const Record& r, long long now, const std::string& you, const std::vector<long long>& known) {
    std::vector<std::string> out;
    std::string rel = relationship(r, now, you, r.male);
    if (!rel.empty()) out.push_back(rel);
    for (const Note& n : r.notes) {
        bool have = false;
        for (long long k : known)
            if (std::llabs(k - n.at) <= 2) have = true;
        if (have) continue;
        out.push_back(cap(ago(now - n.at)) + ", " + n.text);
    }
    return out;
}

std::string reunionLine(const Record& r, long long now, const std::string& street, const std::string& you, bool male) {
    (void)you, (void)male;
    std::string s = "It is a chance meeting: you last saw each other " + ago(now - r.lastSeen);
    if (!r.anchor.street.empty()) s += " on " + r.anchor.street;
    else if (!r.anchor.place.empty()) s += " in " + r.anchor.place;
    s += street.empty() ? "." : "; this is " + street + ".";
    return s;
}

double respawnWeight(const Record& r, long long now) {
    const Settings& c = g_settings;
    if (!c.longTerm || !c.respawn || !r.model || r.outInWorld) return 0;
    if (r.talkSeconds < c.minTalkSeconds || r.turns < c.minTurns || r.respawns >= c.maxRespawns) return 0;
    const long long gap = static_cast<long long>(c.minAbsenceMinutes) * 60;
    if (now - r.lastSeen < gap || (r.lastRespawn && now - r.lastRespawn < gap)) return 0;
    double w = 1.0 + std::min(r.turns, 40) / 20.0;
    if (kind(r.mood)) w *= 1.5;
    else if (r.mood == "wary" || r.mood == "annoyed") w *= 0.5;
    else if (r.mood == "angry" || r.mood == "scared") w *= 0.2;
    if (hasTag(r, "friendly")) w *= 1.3;
    if (hasTag(r, "hostile")) w *= 0.4;
    if (hasTag(r, "fled")) w *= 0.2;
    if (hasTag(r, "fought")) w *= 0.3;
    return w;
}

uint32_t pickRecord(long long now, uint64_t seed) {
    double total = 0;
    for (const Record& r : g_records) total += respawnWeight(r, now);
    if (total <= 0) return 0;
    uint64_t s = seed;
    double at = static_cast<double>(mix(s) % 1000000) / 1000000.0 * total;
    for (const Record& r : g_records) {
        const double w = respawnWeight(r, now);
        if (w <= 0) continue;
        if (at < w) return r.id;
        at -= w;
    }
    return 0;
}

const std::vector<Spot>& spots() { return g_spots; }

void noteSpot(const Spot& p) {
    for (Spot& q : g_spots)
        if (flat(q.x, q.y, p.x, p.y) < 8.0 && hourGap(q.hour, p.hour) <= 2) {
            q.at = p.at, q.hour = p.hour, q.z = p.z;
            return;
        }
    g_spots.push_back(p);
    if (g_spots.size() > g_settings.maxSpots) {
        size_t oldest = 0;
        for (size_t i = 1; i < g_spots.size(); i++)
            if (g_spots[i].at < g_spots[oldest].at) oldest = i;
        g_spots.erase(g_spots.begin() + static_cast<long>(oldest));
    }
}

void hoursOf(const std::string& persona, int& from, int& to) {
    static const struct {
        const char* key;
        int from, to;
    } kKinds[] = {
        {"bartender", 17, 5},  {"waiter", 11, 23},   {"bouncer", 20, 5},       {"nightlife", 19, 5},    {"influencer", 11, 23},
        {"office", 8, 18},     {"real-estate", 9, 18}, {"nurse", 6, 20},        {"security guard", 8, 22}, {"church", 7, 17},
        {"retiree", 7, 17},    {"construction", 6, 17}, {"student", 10, 23},    {"skater", 10, 23},      {"gym", 6, 21},
        {"beach vendor", 9, 19}, {"tourist", 9, 22},  {"delivery", 8, 20},     {"hustler", 14, 4},
    };
    std::string lower;
    for (unsigned char c : persona) lower += static_cast<char>(tolower(c));
    for (auto& k : kKinds)
        if (lower.find(k.key) != std::string::npos) {
            from = k.from, to = k.to;
            return;
        }
    from = to = 0;
}

int pickSpot(const Record& r, float px, float py, float pz, int hour, uint64_t seed, const std::function<bool(const Spot&)>& blocked) {
    (void)pz;
    int from = 0, to = 0;
    hoursOf(r.persona, from, to);
    uint64_t s = seed;
    int best = -1;
    double bestScore = -1e9;
    for (size_t i = 0; i < g_spots.size(); i++) {
        const Spot& sp = g_spots[i];
        if (sp.indoors) continue;  // an interior far from you may not be loaded: only streets
        const double d = flat(sp.x, sp.y, px, py);
        if (d < g_settings.minDistance || d > g_settings.maxDistance) continue;
        if (blocked && blocked(sp)) continue;
        double score = 0;
        if (!r.anchor.street.empty() && sp.street == r.anchor.street) score += 3;
        if (r.anchor.set) {
            const double home = flat(sp.x, sp.y, r.anchor.x, r.anchor.y);
            score += home < 400 ? 2 : (home < 1200 ? 1 : 0);
        }
        const int gap = hourGap(sp.hour, hour);
        score += gap <= 2 ? 2 : (gap <= 4 ? 1 : 0);
        if (from != to) score += inHours(hour, from, to) ? 2 : -1;
        score += static_cast<double>(mix(s) % 1000) / 1000.0 * 1.5;  // so that it is not always the same one
        if (score > bestScore) bestScore = score, best = static_cast<int>(i);
    }
    return best;
}

}  // namespace roster
