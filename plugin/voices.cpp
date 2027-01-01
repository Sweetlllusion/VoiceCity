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

#include "ambient.h"
#include "characters.h"
#include "gamelines.h"
#include "json.h"
#include "log.h"
#include "natives.h"
#include "npc.h"
#include "pedvoice.h"
#include "subtitle.h"
#include "text.h"
#include "textfile.h"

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
std::unordered_map<uint32_t, uint32_t> g_speaker;  // voice -> the lowest voice with the same mask (speaker())
std::unordered_map<uint32_t, std::unordered_map<std::string, std::vector<Take>>> g_lines;
std::map<std::pair<uint64_t, uint64_t>, Id> g_cache;
uint32_t g_playerVoice[2];  // female, male
std::unordered_map<std::string, int> g_said;  // "voice/ctx" -> counter, so that takes rotate
// The sex of a voice, learned from peds it matched exactly (VoiceCity.voicegenders.txt keeps it between sessions): a
// female voice on a male ped is the one mistake a wrong-voice guess must never make.
std::unordered_map<uint32_t, bool> g_voiceMale;
// The voices of the game's own conversations that have a clip (VoiceCity.refs\story\story.idx, from
// tools/build-data/make_story_refs.py): voice -> the game's name for the character, or its hash when it has none.
std::unordered_map<uint32_t, std::string> g_story;

void rememberGender(uint32_t voice, bool male) {
    if (!voice) return;
    auto it = g_voiceMale.find(voice);
    if (it != g_voiceMale.end()) return;
    g_voiceMale[voice] = male;
    FILE* f = _wfsopen((g_dir + L"\\VoiceCity.voicegenders.txt").c_str(), L"a", _SH_DENYNO);
    if (!f) return;
    fprintf(f, "%08x %s\n", voice, male ? "male" : "female");
    fclose(f);
    logf("voices: voice %08x is %s (kept in VoiceCity.voicegenders.txt)", voice, male ? "male" : "female");
}

using textfile::readFile;

// VoiceCity.voiceprofiles.jsonl (tools/voice-profiles.py): what was measured of each voice. The mod uses the sex, the age
// decade and the roles; the rest of a line is for the tools.
struct Profile {
    int sex = -1;  // 1 male, 0 female, -1 undecided
    int age = 0;   // years, from the age-gender model on the voice's own takes (good to a decade)
    std::vector<std::string> roles;
};
std::unordered_map<uint32_t, Profile> g_profiles;
// VoiceCity.voicetwins.txt: groups of voices with an identical repertoire (different people the game's probes cannot tell apart).
std::unordered_map<uint32_t, std::vector<uint32_t>> g_twins;

void loadProfiles() {
    std::istringstream in(readFile(g_dir + L"\\VoiceCity.voiceprofiles.jsonl"));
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
    std::istringstream tw(readFile(g_dir + L"\\VoiceCity.voicetwins.txt"));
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
    logf("voices: %zu voice profiles (VoiceCity.voiceprofiles.jsonl), %zu voices in twin groups (VoiceCity.voicetwins.txt)",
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
    textfile::forEachSetting(readFile(g_dir + L"\\VoiceCity.voice.ini"), [](const std::string& k, const std::string& v) {
        if (k == "subtitles") g_settings.subtitles = atoi(v.c_str()) != 0;
        else if (k == "game_subtitles") subtitle::g_useGame = atoi(v.c_str()) != 0;
        else if (k == "split_subtitles") subtitle::g_split = atoi(v.c_str()) != 0;
        else if (k == "ambient_subtitles" && !ambient::g_settings.subtitlesSet)  // VoiceCity.llm.ini's comes first
            ambient::g_settings.subtitles = atoi(v.c_str()) != 0;
        else if (k == "ambient_range") ambient::g_settings.range = static_cast<float>(atof(v.c_str()));
        else if (k == "ambient_subtitle_range") ambient::g_settings.subtitleRange = static_cast<float>(atof(v.c_str()));
        else if (k == "speech_probe") ambient::g_settings.probe = atoi(v.c_str()) != 0;
        else if (k == "exact_lines") ambient::g_settings.exactLines = atoi(v.c_str()) != 0;
        else if (k == "pin_voice") g_settings.pin = atoi(v.c_str()) != 0;
        else if (k == "read_voice") g_settings.readVoice = atoi(v.c_str()) != 0;
    });
}

// --- The steps of identify(), in its order.

using PedKey = std::pair<uint64_t, uint64_t>;

const Id& keep(const PedKey& key, const Id& id) {
    if (g_cache.size() > 400) g_cache.clear();
    return g_cache[key] = id;
}

const VoiceMask* maskOf(uint32_t voice) {
    for (const VoiceMask& m : g_masks)
        if (m.id == voice) return &m;
    return nullptr;
}

// 1. A voice of the game's own conversations (a mission's, a street encounter's), when the ped has one with a clip
// (g_story): no ambient lines, but a clip of its own recordings (VoiceCity.refs\story, tools/build-data/make_story_refs.py),
// so its free words are its own voice, and VoiceCity.characters.txt may say who it is. Returns the voice and how it is
// known, or 0. First the voice a mission gave the ped in one of its conversations (gamelines.cpp): the game speaks the
// mission's lines in it, whatever the ped holds besides (in play, a mission's man held an ambient voice of the index and
// was given a story voice in twenty conversations: played as the ambient one, he had a stranger's voice and persona). Then
// the game's memory, unless it holds a voice of the index (indexVoiceHeld: the ambient lines win). When the memory holds
// no name (another game build, read_voice=0, a ped not given a voice yet): the model of a story character (characters.cpp).
std::pair<uint32_t, std::string> storyVoice(const Entity& ped, const pedvoice::Held& held, bool indexVoiceHeld) {
    if (const uint32_t v = gamelines::voiceGiven(ped); v && g_story.count(v))
        return {v, "was given voice " + hex(v) + " in one of the game's conversations"};
    if (!indexVoiceHeld)
        for (uint32_t v : held.names)
            if (g_story.count(v)) return {v, "holds voice " + hex(v)};
    if (held.names.empty())
        if (const uint32_t v = characters::voiceOfModel(vh::invoke<uint64_t>(N::GET_ENTITY_MODEL, ped)); v && g_story.count(v))
            return {v, "has a story character's model (voice " + hex(v) + ")"};
    return {0, std::string()};
}

// 2. The ped's repertoire: bit i set when it has lines for probe i.
std::vector<uint64_t> repertoire(const Entity& ped) {
    std::vector<uint64_t> seen((g_probes.size() + 63) / 64, 0);
    for (size_t i = 0; i < g_probes.size(); i++)
        if (vh::invoke<bool>(N::DOES_CONTEXT_EXIST_FOR_THIS_PED, ped, g_probes[i], false)) seen[i / 64] |= 1ull << (i % 64);
    return seen;
}

// The probes a repertoire and a voice's mask differ in.
int distance(const std::vector<uint64_t>& seen, const VoiceMask& m) {
    int d = 0;
    for (size_t w = 0; w < seen.size(); w++) d += static_cast<int>(__popcnt64(seen[w] ^ m.bits[w]));
    return d;
}

// The voices of the index nearest a repertoire, sorted; `best` is how many probes they differ from it in.
std::vector<uint32_t> nearestVoices(const std::vector<uint64_t>& seen, int& best) {
    best = 1 << 30;
    std::vector<uint32_t> cands;
    for (const VoiceMask& m : g_masks) {
        const int d = distance(seen, m);
        if (d < best) best = d, cands.clear();
        if (d == best) cands.push_back(m.id);
    }
    std::sort(cands.begin(), cands.end());
    return cands;
}

// 3. The game's own record of the ped's voice settles twins, and wins over the probes whenever it names a voice of the
// index (`named`): the candidates become that one voice, read from the game. First session with it (12 NPCs): it named
// the probes' voice in all 8 exact matches; where the probes' exact match was a woman's voice on a man, it named a man's
// voice 2 probes from it. A voice the index lacks (a mission character's without a clip) or no record (a ped not given a
// voice yet) leaves the probes' answer: the model needs the lines of an indexed voice. Returns whether the record
// overruled the probes (it named a voice they did not).
bool trustMemory(const Entity& ped, const VoiceMask* named, const pedvoice::Held& held, const std::vector<uint64_t>& seen,
                 std::vector<uint32_t>& cands, Id& id) {
    const size_t twins = cands.size();
    if (named) {
        const int d = distance(seen, *named);
        const bool overProbes = !std::binary_search(cands.begin(), cands.end(), named->id);
        if (overProbes)
            logf("voices: %s: the game holds voice %08x, %d probe%s from its repertoire; the probes alone said %08x%s",
                 npc::tag(ped).c_str(), named->id, d, d == 1 ? "" : "s", cands[0], twins > 1 ? " and its twins" : "");
        cands.assign(1, named->id);
        id.read = true;
        id.distance = d;
        return overProbes;
    }
    if (held.asked) {
        const int best = id.distance;
        std::string what = !held.record ? "no voice record"
                           : held.names.empty() ? "a record with no name (type " + hex(held.type) + ")"
                                                : "voice " + hex(held.names[0]) + ", not one of the index";
        logf("voices: %s: the game holds %s; the probes' answer stays (%zu voice%s, %d probe%s off)",
             npc::tag(ped).c_str(), what.c_str(), twins, twins == 1 ? "" : "s", best, best == 1 ? "" : "s");
    }
    return false;
}

// 4. A clone must not cross sexes: keeps the candidates whose sex is unknown or the ped's. False, and the candidates
// left as they were, when every one of them is a known voice of the other sex.
bool keepSameSex(std::vector<uint32_t>& cands, bool male) {
    std::vector<uint32_t> fitting;
    for (uint32_t v : cands) {
        auto g = g_voiceMale.find(v);
        if (g == g_voiceMale.end() || g->second == male) fitting.push_back(v);
    }
    if (fitting.empty()) return false;
    cands = std::move(fitting);
    return true;
}

// 5. Several voices share this repertoire (twins: different people). Keeps the ones that fit the ped: its relationship
// group says a trade (a cop, a gang member) that the voice's own words show, and a civilian should not be given a cop's
// voice.
void preferGroup(const Entity& ped, std::vector<uint32_t>& cands) {
    if (cands.size() < 2) return;
    const uint32_t group = vh::invoke<uint32_t>(N::GET_PED_RELATIONSHIP_GROUP_HASH, ped);
    const char* role = roleOfGroup(group);
    std::vector<uint32_t> best;
    int bestScore = -(1 << 30);
    for (uint32_t v : cands) {
        int score = 0;
        if (role && hasRole(v, role)) score += 2;
        if (!role && hasRole(v, "police officer")) score -= 2;
        if (score > bestScore) bestScore = score, best.clear();
        if (score == bestScore) best.push_back(v);
    }
    if (best.size() < cands.size()) {
        logf("voices: %s: %zu of %zu twins fit its group (%s)", npc::tag(ped).c_str(), best.size(), cands.size(),
             role ? role : "a civilian");
        cands = std::move(best);
    }
}

// Whether the ped should be given `id.voice` (SET_AMBIENT_VOICE_NAME) so that its words are known: the match is a
// guess (several candidates, or probes off), not one the game said, and not of the other sex.
bool wantsPin(const Id& id) {
    return g_settings.pin && id.voice && !id.genderWrong && !id.read && (id.candidates > 1 || id.distance > 0);
}

// The log line of a voice identify() settled on: how sure it is, and how it was found. `twins`: the probes' candidates.
void logIdentity(const Entity& ped, const Id& id, size_t twins, bool overProbes) {
    char readNote[64] = "";
    if (overProbes) snprintf(readNote, sizeof(readNote), ", read from the game over the probes");
    else if (id.read) snprintf(readNote, sizeof(readNote), ", read from the game (%zu twin%s)", twins, twins == 1 ? "" : "s");
    logf("voices: %s is voice %08x (%d candidate%s, %d probe%s differ%s%s%s)", npc::tag(ped).c_str(), id.voice, id.candidates,
         id.candidates == 1 ? "" : "s", id.distance, id.distance == 1 ? "" : "s", readNote, id.pinned ? ", given to it" : "",
         id.genderWrong ? ", every match is the other sex" : "");
}

// --- The files load() reads, in its order.

// The sex of a voice, from two files read after the profiles, the measured one last so it wins: VoiceCity.voicegenders.txt
// is learned in game from exact matches (sparse, certain), VoiceCity.voicegenders.audio.txt is measured on the voice's
// own recordings by tools/voice-profiles.py (an age-gender classifier on the reference clip and on every take; the game's
// own table wins there). Clone pitch, the first method, disagreed with it on 32% of voices and was dropped. One voice a
// line: "<voice hex> male|female".
void loadGenders(const std::wstring& path, const char* label) {
    size_t n = 0;
    std::istringstream in(readFile(path));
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
}

// A voice's mask: one big hex number, bit 0 last; bit i set when the voice has lines for probe i.
std::vector<uint64_t> maskBits(std::string hexs) {
    std::vector<uint64_t> bits((g_probes.size() + 63) / 64, 0);
    while (!hexs.empty() && (hexs.back() == '\r' || hexs.back() == ' ')) hexs.pop_back();
    for (size_t i = 0; i < hexs.size(); i++) {
        char c = hexs[hexs.size() - 1 - i];
        unsigned d = c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0';
        for (int b = 0; b < 4; b++)
            if (d >> b & 1) {
                size_t bit = i * 4 + static_cast<size_t>(b);
                if (bit / 64 < bits.size()) bits[bit / 64] |= 1ull << (bit % 64);
            }
    }
    return bits;
}

// VoiceCity.voices.txt (tools/build-data/make_fingerprint.py): the probes ("probe <context hash>"), then each voice's repertoire over them
// ("voice <voice hex> <mask>"). Voices with the same mask share a speaker() (the lowest of them).
void loadIndex() {
    std::istringstream in(readFile(g_dir + L"\\VoiceCity.voices.txt"));
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("probe ", 0) == 0) {
            g_probes.push_back(static_cast<uint32_t>(strtoul(line.c_str() + 6, nullptr, 16)));
        } else if (line.rfind("voice ", 0) == 0) {
            size_t sp = line.find(' ', 6);
            if (sp == std::string::npos) continue;
            g_masks.push_back({static_cast<uint32_t>(strtoul(line.c_str() + 6, nullptr, 16)), maskBits(line.substr(sp + 1))});
        }
    }
    std::map<std::vector<uint64_t>, uint32_t> lowest;  // a mask -> the lowest voice that has it
    for (const VoiceMask& m : g_masks) {
        auto [it, fresh] = lowest.emplace(m.bits, m.id);
        if (!fresh && m.id < it->second) it->second = m.id;
    }
    for (const VoiceMask& m : g_masks) g_speaker[m.id] = lowest[m.bits];
}

// VoiceCity.lines.txt (tools/build-data/make_lines.py): "player male|female <voice hex>" for the protagonists' voices, then for each
// voice "v <voice hex>" and its takes, one a line: "<context>\t<variation>\t<milliseconds>\t<words>". Returns the takes read.
size_t loadLines() {
    size_t takes = 0;
    std::istringstream in(readFile(g_dir + L"\\VoiceCity.lines.txt"));
    std::string line;
    std::unordered_map<std::string, std::vector<Take>>* cur = nullptr;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("player ", 0) == 0) {
            bool male = line.compare(7, 4, "male") == 0;
            size_t sp = line.find(' ', 7);
            if (sp != std::string::npos) g_playerVoice[male ? 1 : 0] = static_cast<uint32_t>(strtoul(line.c_str() + sp + 1, nullptr, 16));
        } else if (line.rfind("v ", 0) == 0) {
            cur = &g_lines[static_cast<uint32_t>(strtoul(line.c_str() + 2, nullptr, 16))];
        } else if (cur && !line.empty()) {
            size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1),
                   c = b == std::string::npos ? b : line.find('\t', b + 1);
            if (c == std::string::npos) continue;
            (*cur)[line.substr(0, a)].push_back({atoi(line.c_str() + a + 1), atoi(line.c_str() + b + 1), line.substr(c + 1)});
            takes++;
        }
    }
    return takes;
}

// VoiceCity.refs\story\story.idx (tools/build-data/make_story_refs.py): "<voice> <label> <seconds> <lines> <f0> <sex>"
// for each voice of the game's conversations; seconds 0 means no clip, and such a voice is left out of g_story.
void loadStory() {
    std::istringstream in(readFile(g_dir + L"\\VoiceCity.refs\\story\\story.idx"));
    std::string line;
    while (std::getline(in, line)) {
        char v[16] = "", label[96] = "";
        float secs = 0;
        if (sscanf_s(line.c_str(), "%15s %95s %f", v, unsigned(sizeof(v)), label, unsigned(sizeof(label)), &secs) == 3 && secs > 0)
            g_story[static_cast<uint32_t>(strtoul(v, nullptr, 16))] = label;
    }
}

}  // namespace

void load() {
    loadSettings();
    loadProfiles();
    for (const auto& p : g_profiles)
        if (p.second.sex >= 0) g_voiceMale[p.first] = p.second.sex == 1;  // the two files below, which can only agree, still win
    loadGenders(g_dir + L"\\VoiceCity.voicegenders.txt", "known from an exact match in game");
    loadGenders(g_dir + L"\\VoiceCity.voicegenders.audio.txt", "measured on the voice's own recordings");
    loadIndex();
    const size_t takes = loadLines();
    loadStory();
    logf("voices: %zu probes, %zu voices with a repertoire, %zu with lines (%zu takes), %zu voices of the game's conversations "
         "with a clip; subtitles %s, voice pinning %s",
         g_probes.size(), g_masks.size(), g_lines.size(), takes, g_story.size(), g_settings.subtitles ? "on" : "off",
         g_settings.pin ? "on" : "off");
}

bool ready() { return !g_probes.empty() && !g_masks.empty(); }

uint32_t speaker(uint32_t voice) {
    auto it = g_speaker.find(voice);
    return it == g_speaker.end() ? voice : it->second;
}

// The steps: 1 a story voice (storyVoice), else 2 the probes' nearest voices, 3 overruled by the voice the game's
// memory holds when it is one of the index, 4 those of the ped's sex, 5 those that fit its group, 6 one of them by the
// ped's handle, given to the ped when it is a guess (wantsPin).
Id identify(const Entity& ped, bool pin) {
    if (!ready() || !ped.valid()) return Id();
    const PedKey key = std::make_pair(ped.a, ped.b);
    if (auto it = g_cache.find(key); it != g_cache.end()) {
        // The first look is a plain one (npc.cpp asks without pinning, for the persona); a later one that wants the pin gives
        // it now, or the clone of an ambiguous voice would never be the ped's own.
        Id& c = it->second;
        if (pin && !c.pinned && wantsPin(c)) {
            vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, ped, static_cast<int>(c.voice));
            c.pinned = true;
            logf("voices: %s given voice %08x", npc::tag(ped).c_str(), c.voice);
        }
        return c;
    }
    const bool male = vh::invoke<bool>(N::IS_PED_MALE, ped);

    pedvoice::Held held;
    const VoiceMask* named = nullptr;  // a voice of the index that the game's memory holds for the ped
    if (g_settings.readVoice) {
        held = pedvoice::read(ped);
        for (uint32_t v : held.names)
            if (const VoiceMask* m = maskOf(v)) named = m;
    }

    // 1. A story voice.
    if (auto [v, how] = storyVoice(ped, held, named != nullptr); v) {
        Id sid;
        sid.voice = v, sid.candidates = 1, sid.distance = 0, sid.read = true;
        rememberGender(v, male);
        logf("voices: %s %s, a voice of the game's conversations (%s) with a clip: it speaks in it", npc::tag(ped).c_str(),
             how.c_str(), storyLabel(v).c_str());
        return keep(key, sid);
    }

    // 2. The voices of the index nearest the ped's repertoire.
    const std::vector<uint64_t> seen = repertoire(ped);
    Id id;
    std::vector<uint32_t> cands = nearestVoices(seen, id.distance);
    const size_t twins = cands.size();

    // 3.
    const bool overProbes = trustMemory(ped, named, held, seen, cands, id);
    // An exact match ties that voice to this ped, so its sex becomes known.
    if (cands.size() == 1 && id.distance == 0) rememberGender(cands[0], male);

    // 4. When every candidate is a known voice of the other sex, say so and pin nothing: the ped keeps its own voice and
    // the turn uses a recorded line (the gate in model.cpp reads genderWrong), rather than speaking a man's words in a
    // woman's voice.
    id.genderWrong = !keepSameSex(cands, male);
    // 5.
    preferGroup(ped, cands);
    // 6. Several voices left: one of them, the same one every time for this ped.
    id.candidates = static_cast<int>(cands.size());
    id.voice = cands[(ped.a ^ (ped.b * 0x9E3779B97F4A7C15ull)) % cands.size()];
    if (pin && wantsPin(id)) {
        vh::invoke<void>(N::SET_AMBIENT_VOICE_NAME, ped, static_cast<int>(id.voice));
        id.pinned = true;
    }
    logIdentity(ped, id, twins, overProbes);
    return keep(key, id);
}

void forget(const Entity& ped) { g_cache.erase(std::make_pair(ped.a, ped.b)); }

std::string storyLabel(uint32_t voice) {
    auto it = g_story.find(voice);
    if (it == g_story.end()) return std::string();
    char h[9];
    snprintf(h, sizeof(h), "%08x", voice);
    if (it->second == h)  // a voice the game files leave unnamed: its clip is labelled by the hash
        if (const characters::Character* c = characters::of(voice); c && !c->name.empty()) return c->name;
    return it->second;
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

// VoiceCity.personas.txt: "<voice 8 hex> <persona>", one per line, written by tools/voice-personas.py from the
// subtitles of the voice's own takes. Read once, lazily; a missing file just means the persona is invented as before.
std::string personaOf(uint32_t voice) {
    static std::unordered_map<uint32_t, std::string> personas;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        std::istringstream in(readFile(g_dir + L"\\VoiceCity.personas.txt"));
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
        logf("personas: %zu voices with a persona in VoiceCity.personas.txt", personas.size());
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
