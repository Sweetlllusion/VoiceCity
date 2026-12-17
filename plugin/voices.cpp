// See voices.h.
#include "voices.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>

#include "json.h"
#include "log.h"
#include "natives.h"
#include "npc.h"
#include "text.h"

#pragma intrinsic(__popcnt64)

using namespace game;

namespace voices {

namespace {

struct VoiceMask {
    uint32_t id;
    std::vector<uint64_t> bits;
};
std::vector<uint32_t> g_probes;
std::vector<VoiceMask> g_masks;
std::unordered_map<uint32_t, std::unordered_map<std::string, std::vector<Take>>> g_lines;
std::map<std::pair<uint64_t, uint64_t>, Id> g_cache;
uint32_t g_playerVoice[2];  // female, male
std::unordered_map<std::string, int> g_said;  // "voice/ctx" -> counter, so that takes rotate
// The sex of a voice, learned from peds it matched exactly (ViceVersa.voicegenders.txt keeps it between sessions): a
// female voice on a male ped is the one mistake a wrong-voice guess must never make.
std::unordered_map<uint32_t, bool> g_voiceMale;

void rememberGender(uint32_t voice, bool male) {
    if (!voice) return;
    auto it = g_voiceMale.find(voice);
    if (it != g_voiceMale.end()) return;
    g_voiceMale[voice] = male;
    FILE* f = _wfsopen((g_dir + L"\\ViceVersa.voicegenders.txt").c_str(), L"a", _SH_DENYNO);
    if (!f) return;
    fprintf(f, "%08x %s\n", voice, male ? "male" : "female");
    fclose(f);
    logf("voices: voice %08x is %s (kept in ViceVersa.voicegenders.txt)", voice, male ? "male" : "female");
}

std::string readFile(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// ViceVersa.voiceprofiles.jsonl (tools/voice-profiles.py): what was measured of each voice. The mod uses the sex, the age
// decade and the roles; the rest of a line is for the tools.
struct Profile {
    int sex = -1;  // 1 male, 0 female, -1 undecided
    int age = 0;   // years, from the age-gender model on the voice's own takes (good to a decade)
    std::vector<std::string> roles;
};
std::unordered_map<uint32_t, Profile> g_profiles;
// ViceVersa.voicetwins.txt: groups of voices with an identical repertoire (different people the game's probes cannot tell apart).
std::unordered_map<uint32_t, std::vector<uint32_t>> g_twins;

void loadProfiles() {
    std::istringstream in(readFile(g_dir + L"\\ViceVersa.voiceprofiles.jsonl"));
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() < 8) continue;
        json::Value j;
        std::string err;
        if (!json::parse(line, j, err)) continue;
        uint32_t v = static_cast<uint32_t>(strtoul(j["voice"].str().c_str(), nullptr, 16));
        if (!v) continue;
        Profile p;
        const std::string& sx = j["sex"].str();
        p.sex = sx == "male" ? 1 : sx == "female" ? 0 : -1;
        p.age = static_cast<int>(j["age"].num(0));
        for (const json::Value& r : j["roles"].items)
            if (r.isString()) p.roles.push_back(r.str());
        g_profiles[v] = std::move(p);
    }
    std::istringstream tw(readFile(g_dir + L"\\ViceVersa.voicetwins.txt"));
    while (std::getline(tw, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<uint32_t> group;
        std::istringstream ls(line);
        std::string tok;
        while (ls >> tok) {
            uint32_t v = static_cast<uint32_t>(strtoul(tok.c_str(), nullptr, 16));  // "<voice>:<m|f|?>"
            if (v) group.push_back(v);
        }
        if (group.size() > 1)
            for (uint32_t v : group) g_twins[v] = group;
    }
    logf("voices: %zu voice profiles (ViceVersa.voiceprofiles.jsonl), %zu voices in twin groups (ViceVersa.voicetwins.txt)",
         g_profiles.size(), g_twins.size());
}

// The role the game's own relationship group says a ped has, as the words tools/voice-profile-text.py uses for a voice.
const char* roleOfGroup(uint32_t group) {
    static const struct { uint32_t g; const char* role; } kRoles[] = {
        {text::joaat("COP"), "police officer"},      {text::joaat("SWAT"), "police officer"},
        {text::joaat("GANG_1"), "gang member"},      {text::joaat("GANG_2"), "gang member"},
        {text::joaat("GANG_3"), "gang member"},      {text::joaat("GANG_4"), "gang member"},
        {text::joaat("GANG_5"), "gang member"},      {text::joaat("GANG_6"), "gang member"},
        {text::joaat("GANG_7"), "gang member"},      {text::joaat("GANG_8"), "gang member"},
        {text::joaat("GANG_9"), "gang member"},      {text::joaat("GANG_10"), "gang member"},
        {text::joaat("GANG_11"), "gang member"},     {text::joaat("VAGOS"), "gang member"},
        {text::joaat("LOST"), "gang member"},        {text::joaat("FAMILIES"), "gang member"},
        {text::joaat("BALLAS"), "gang member"},      {text::joaat("DEALER"), "drug dealer"},
        {text::joaat("BOUNCER"), "bouncer"},
    };
    for (const auto& r : kRoles)
        if (r.g == group) return r.role;
    return nullptr;
}

bool hasRole(uint32_t voice, const char* role) {
    auto it = g_profiles.find(voice);
    if (it == g_profiles.end()) return false;
    for (const std::string& r : it->second.roles)
        if (r == role) return true;
    return false;
}

void loadSettings() {
    std::string s = readFile(g_dir + L"\\ViceVersa.voice.ini");
    std::istringstream in(s);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
        if (k == "subtitles") g_settings.subtitles = atoi(v.c_str()) != 0;
        else if (k == "pin_voice") g_settings.pin = atoi(v.c_str()) != 0;
    }
}

}  // namespace

void load() {
    loadSettings();
    loadProfiles();
    for (const auto& p : g_profiles)
        if (p.second.sex >= 0) g_voiceMale[p.first] = p.second.sex == 1;  // the two files below, which can only agree, still win
    // The sex of a voice, from two files, the measured one last so it wins: ViceVersa.voicegenders.txt is learned in
    // game from exact matches (sparse, certain), ViceVersa.voicegenders.audio.txt is measured on the voice's own
    // recordings by tools/voice-profiles.py (an age-gender classifier on the reference clip and on every take; the
    // game's own table wins there). Clone pitch, the first method, disagreed with it on 32% of voices and was dropped.
    auto loadGenders = [](const std::wstring& path, const char* label) {
        size_t n = 0;
        std::string s = readFile(path);
        std::istringstream in(s);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            char hexs[16] = "";
            char sex[16] = "";
            if (sscanf_s(line.c_str(), "%15s %15s", hexs, unsigned(sizeof(hexs)), sex, unsigned(sizeof(sex))) != 2) continue;
            uint32_t voice = static_cast<uint32_t>(strtoul(hexs, nullptr, 16));
            if (voice) g_voiceMale[voice] = strncmp(sex, "male", 4) == 0, n++;
        }
        if (n) logf("voices: %zu voices whose sex is %s", n, label);
    };
    loadGenders(g_dir + L"\\ViceVersa.voicegenders.txt", "known from an exact match in game");
    loadGenders(g_dir + L"\\ViceVersa.voicegenders.audio.txt", "measured on the voice's own recordings");
    {
        std::string s = readFile(g_dir + L"\\ViceVersa.voices.txt");
        std::istringstream in(s);
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("probe ", 0) == 0) {
                g_probes.push_back(static_cast<uint32_t>(strtoul(line.c_str() + 6, nullptr, 16)));
            } else if (line.rfind("voice ", 0) == 0) {
                size_t sp = line.find(' ', 6);
                if (sp == std::string::npos) continue;
                VoiceMask m;
                m.id = static_cast<uint32_t>(strtoul(line.c_str() + 6, nullptr, 16));
                m.bits.assign((g_probes.size() + 63) / 64, 0);
                std::string hexs = line.substr(sp + 1);
                while (!hexs.empty() && (hexs.back() == '\r' || hexs.back() == ' ')) hexs.pop_back();
                // The mask is one big hex number, bit 0 last.
                for (size_t i = 0; i < hexs.size(); i++) {
                    char c = hexs[hexs.size() - 1 - i];
                    unsigned d = c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0';
                    for (int b = 0; b < 4; b++)
                        if (d >> b & 1) {
                            size_t bit = i * 4 + static_cast<size_t>(b);
                            if (bit / 64 < m.bits.size()) m.bits[bit / 64] |= 1ull << (bit % 64);
                        }
                }
                g_masks.push_back(std::move(m));
            }
        }
    }
    size_t takesN = 0;
    {
        std::string s = readFile(g_dir + L"\\ViceVersa.lines.txt");
        std::istringstream in(s);
        std::string line;
        std::unordered_map<std::string, std::vector<Take>>* cur = nullptr;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("player ", 0) == 0) {  // player male|female <voice hex>
                bool male = line.compare(7, 4, "male") == 0;
                size_t sp = line.find(' ', 7);
                if (sp != std::string::npos) g_playerVoice[male ? 1 : 0] = static_cast<uint32_t>(strtoul(line.c_str() + sp + 1, nullptr, 16));
            } else if (line.rfind("v ", 0) == 0) {
                cur = &g_lines[static_cast<uint32_t>(strtoul(line.c_str() + 2, nullptr, 16))];
            } else if (cur && !line.empty()) {
                size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1),
                       c = b == std::string::npos ? b : line.find('\t', b + 1);
                if (c == std::string::npos) continue;
                (*cur)[line.substr(0, a)].push_back(
                    {atoi(line.c_str() + a + 1), atoi(line.c_str() + b + 1), line.substr(c + 1)});
                takesN++;
            }
        }
    }
    logf("voices: %zu probes, %zu voices with a repertoire, %zu with lines (%zu takes); subtitles %s, voice pinning %s",
         g_probes.size(), g_masks.size(), g_lines.size(), takesN, g_settings.subtitles ? "on" : "off",
         g_settings.pin ? "on" : "off");
}

bool ready() { return !g_probes.empty() && !g_masks.empty(); }

Id identify(const Entity& ped, bool pin) {
    Id none;
    if (!ready() || !ped.valid()) return none;
    auto key = std::make_pair(ped.a, ped.b);
    auto it = g_cache.find(key);
    if (it != g_cache.end()) {
        // The first look is a plain one (npc.cpp asks without pinning, for the persona); a later one that wants the pin gives
        // it now, or the clone of an ambiguous voice would never be the ped's own.
        Id& c = it->second;
        if (pin && g_settings.pin && !c.pinned && !c.genderWrong && c.voice && (c.candidates > 1 || c.distance > 0)) {
            vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, ped, static_cast<int>(c.voice));
            c.pinned = true;
            logf("voices: %s given voice %08x", npc::tag(ped).c_str(), c.voice);
        }
        return c;
    }

    std::vector<uint64_t> seen((g_probes.size() + 63) / 64, 0);
    for (size_t i = 0; i < g_probes.size(); i++)
        if (vh::invoke<bool>(N::DOES_CONTEXT_EXIST_FOR_THIS_PED, ped, g_probes[i], false)) seen[i / 64] |= 1ull << (i % 64);
    int best = 1 << 30;
    std::vector<uint32_t> cands;
    for (const VoiceMask& m : g_masks) {
        int d = 0;
        for (size_t w = 0; w < seen.size(); w++) d += static_cast<int>(__popcnt64(seen[w] ^ m.bits[w]));
        if (d < best) best = d, cands.clear();
        if (d == best) cands.push_back(m.id);
    }
    std::sort(cands.begin(), cands.end());
    const bool male = vh::invoke<bool>(N::IS_PED_MALE, ped);
    Id id;
    id.distance = best;
    // An exact match ties that voice to this ped, so its sex becomes known.
    if (cands.size() == 1 && best == 0) rememberGender(cands[0], male);
    // A clone must not cross sexes. Keep the candidates whose sex is unknown or this ped's; when every one of them is a
    // known voice of the other sex, say so and pin nothing: the ped keeps its own voice and the turn uses a recorded
    // line (the gate in model.cpp reads genderWrong), rather than speaking a man's words in a woman's voice.
    std::vector<uint32_t> fitting;
    for (uint32_t v : cands) {
        auto g = g_voiceMale.find(v);
        if (g == g_voiceMale.end() || g->second == male) fitting.push_back(v);
    }
    if (fitting.empty()) {
        id.genderWrong = true;
    } else {
        cands = fitting;
    }
    // Several voices share this repertoire (twins: different people). Prefer the ones that fit the ped: its relationship group
    // says a trade (a cop, a gang member) that the voice's own words show, and a civilian should not be given a cop's voice.
    if (cands.size() > 1) {
        const uint32_t group = vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, ped);
        const char* role = roleOfGroup(group);
        std::vector<uint32_t> best2;
        int bestScore = -(1 << 30);
        for (uint32_t v : cands) {
            int score = 0;
            if (role && hasRole(v, role)) score += 2;
            if (!role && hasRole(v, "police officer")) score -= 2;
            if (score > bestScore) bestScore = score, best2.clear();
            if (score == bestScore) best2.push_back(v);
        }
        if (best2.size() < cands.size()) {
            logf("voices: %s: %zu of %zu twins fit its group (%s)", npc::tag(ped).c_str(), best2.size(), cands.size(),
                 role ? role : "a civilian");
            cands = best2;
        }
    }
    id.candidates = static_cast<int>(cands.size());
    // Several voices with this repertoire: one of them, the same one every time for this ped.
    id.voice = cands[(ped.a ^ (ped.b * 0x9E3779B97F4A7C15ull)) % cands.size()];
    if (pin && g_settings.pin && !id.genderWrong && (id.candidates > 1 || id.distance > 0)) {
        vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, ped, static_cast<int>(id.voice));
        id.pinned = true;
    }
    logf("voices: %s is voice %08x (%d candidate%s, %d probe%s differ%s%s)", npc::tag(ped).c_str(), id.voice, id.candidates,
         id.candidates == 1 ? "" : "s", id.distance, id.distance == 1 ? "" : "s", id.pinned ? ", given to it" : "",
         id.genderWrong ? ", every match is the other sex" : "");
    if (g_cache.size() > 400) g_cache.clear();
    g_cache[key] = id;
    return id;
}

Id known(const Entity& ped) {
    auto it = g_cache.find(std::make_pair(ped.a, ped.b));
    return it == g_cache.end() ? Id() : it->second;
}

uint32_t playerVoice(bool male) { return g_playerVoice[male ? 1 : 0]; }

void assume(const Entity& ped, uint32_t voice) {
    Id id;
    id.voice = voice, id.candidates = 1;
    g_cache[std::make_pair(ped.a, ped.b)] = id;
}

const std::vector<Take>* takes(uint32_t voice, const std::string& ctx) {
    auto v = g_lines.find(voice);
    if (v == g_lines.end()) return nullptr;
    auto c = v->second.find(ctx);
    return c == v->second.end() || c->second.empty() ? nullptr : &c->second;
}

const Take* pick(uint32_t voice, const std::string& ctx) {
    const std::vector<Take>* t = takes(voice, ctx);
    if (!t) return nullptr;
    int& n = g_said[std::to_string(voice) + "/" + ctx];
    const Take* r = &(*t)[static_cast<size_t>(n + (voice & 3)) % t->size()];
    n++;
    return r;
}

// ViceVersa.personas.txt: "<voice 8 hex> <persona>", one per line, written by tools/voice-personas.py from the
// subtitles of the voice's own takes. Read once, lazily; a missing file just means the persona is invented as before.
std::string personaOf(uint32_t voice) {
    static std::unordered_map<uint32_t, std::string> personas;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        std::istringstream in(readFile(g_dir + L"\\ViceVersa.personas.txt"));
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            size_t tab = line.find('\t');
            if (tab == std::string::npos) tab = line.find(' ');
            if (tab == std::string::npos) continue;
            uint32_t v = static_cast<uint32_t>(strtoul(line.substr(0, tab).c_str(), nullptr, 16));
            std::string what = line.substr(tab + 1);
            while (!what.empty() && (what.back() == '\r' || what.back() == ' ' || what.back() == '\t')) what.pop_back();
            if (v && !what.empty()) personas[v] = what;
        }
        logf("personas: %zu voices with a persona in ViceVersa.personas.txt", personas.size());
    }
    auto it = personas.find(voice);
    return it == personas.end() ? std::string() : it->second;
}

std::string factsOf(uint32_t voice) {
    auto it = g_profiles.find(voice);
    if (it == g_profiles.end()) return std::string();
    const Profile& p = it->second;
    std::string out;
    if (p.age >= 18) out = "in their " + std::to_string(std::min(p.age, 79) / 10 * 10) + "s";
    for (const std::string& r : p.roles) out += (out.empty() ? "" : ", ") + r;
    return out;
}

}  // namespace voices
