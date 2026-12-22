// The lines: which contexts a voice has, and how one is asked for (plain, then with you as the listener, then
// with each speech params preset).
#include "speech.h"

#include <algorithm>
#include <cstring>

#include "text.h"
#include "voices.h"

using namespace game;
using namespace text;

namespace speech {

namespace {

// A line the plain call refused is tried again as the scripts do it: the speech params preset that forces it, and
// you as the listener. In play, only `speech_params_force` ever made a refused line play; the two calls that won
// were these (measured in play).
bool sayLine(const Entity& ped, uint32_t ctx, const Entity& listener, std::string& how, int variation = 0) {
    how = "plain";
    if (playSpeech(ped, ctx, 0, Entity(), variation)) return true;
    how = "speech_params_force";
    return playSpeech(ped, ctx, joaat("speech_params_force"), listener, variation);
}

// The ped says the line `name`: a take whose words are known when its voice is (variation N is take N), else
// the game's choice. `r` gets what was said.
bool sayTake(const Entity& ped, const std::string& name, uint32_t ctx, const Entity& listener, Said& r) {
    const voices::Take* tk = nullptr;
    // An NPC's voice is found by its repertoire; the player's is the one the lines file names for the protagonist
    // (mind.cpp tells the module), and is never asked of the game (the player is not given a voice).
    voices::Id id = ped == npc::g_me ? voices::known(ped) : voices::identify(ped, true);
    if (id.voice) tk = voices::pick(id.voice, name);
    if (tk && sayLine(ped, ctx, listener, r.how, tk->take)) {
        r.variation = tk->take, r.text = tk->text, r.ms = tk->ms;
        return true;
    }
    if (tk) r.tried += ", take " + std::to_string(tk->take) + " of " + name + " refused";
    return sayLine(ped, ctx, listener, r.how);
}

}  // namespace

namespace {
struct Asked {
    Entity ped;
    ULONGLONG at;
};
Asked g_asked[16];  // the last peds the mod asked a line of, oldest overwritten
size_t g_askedNext;
constexpr ULONGLONG kAskedMs = 4000;  // a line starts within a second of the ask; the rest is the line itself
}  // namespace

bool askedRecently(const Entity& ped, ULONGLONG now) {
    for (const Asked& a : g_asked)
        if (a.ped == ped && now - a.at < kAskedMs) return true;
    return false;
}

bool playSpeech(const Entity& ped, uint32_t context, uint32_t params, const Entity& listener, int variation) {
    g_asked[g_askedNext++ % (sizeof(g_asked) / sizeof(g_asked[0]))] = {ped, GetTickCount64()};
    alignas(16) uint8_t p[0x80] = {};
    memcpy(p + 0x10, &context, 4);
    memcpy(p + 0x18, &variation, 4);
    memcpy(p + 0x1C, &params, 4);
    memcpy(p + 0x2C, &listener, sizeof(Entity));
    return vh::invoke<bool>(N::PLAY_PED_AMBIENT_SPEECH_NATIVE, ped, reinterpret_cast<uint64_t>(p));
}

bool playForMouth(const Entity& ped, uint32_t context, int take) {
    std::string how;
    return sayLine(ped, context, Entity(), how, take);
}

uint32_t contextOf(const Entity& ped, const char* line) {
    for (uint32_t h : {speechHash(line), fullHash(line)})
        if (vh::invoke<bool>(N::DOES_CONTEXT_EXIST_FOR_THIS_PED, ped, h, false)) return h;
    return 0;
}

Said sayFrom(const Entity& ped, const choices::Lines& lines, int toMale, const Entity& listener,
             std::unordered_map<uint32_t, int>& saidAt, int turn, bool unchecked) {
    struct Cand {
        int at;
        size_t i;
        uint32_t h;
    };
    std::vector<Cand> cands;
    for (size_t i = 0; i < lines.size(); i++) {
        const char* l = lines[i];
        if (toMale >= 0 && (endsWith(l, "_female") ? toMale != 0 : endsWith(l, "_male") && toMale != 1)) continue;
        uint32_t h = contextOf(ped, l);
        if (!h && !unchecked) continue;
        if (!h) h = speechHash(l);
        auto it = saidAt.find(h);
        cands.push_back({it == saidAt.end() ? -1 : it->second, i, h});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.at != b.at ? a.at < b.at : a.i < b.i; });
    Said r;
    for (auto& c : cands) {
        saidAt[c.h] = turn;
        if (sayTake(ped, lines[c.i], c.h, listener, r)) {
            r.ok = true;
            r.line = lines[c.i];
            return r;
        }
        r.tried += std::string(", ") + lines[c.i] + " refused";
    }
    if (cands.empty()) r.tried = ", no line of the list in this voice";
    return r;
}

Said sayNamed(const Entity& ped, const std::string& line, int toMale, const Entity& listener, int variation) {
    Said r;
    std::vector<std::string> tries;
    if (line[0] != '#' && toMale >= 0) tries.push_back(line + (toMale ? "_male" : "_female"));
    tries.push_back(line);
    for (size_t i = 0; i < tries.size(); i++) {
        uint32_t h = contextOf(ped, tries[i].c_str());
        if (!h && i + 1 < tries.size()) continue;  // no such variant
        if (!h) h = speechHash(tries[i].c_str());
        if (variation ? sayLine(ped, h, listener, r.how, variation) : sayTake(ped, tries[i], h, listener, r)) {
            r.ok = true;
            r.line = tries[i];
            if (variation) {  // asked for a take by hand: its words, when its voice is known
                r.variation = variation;
                voices::Id id = ped == npc::g_me ? voices::known(ped) : voices::identify(ped, false);
                if (const std::vector<voices::Take>* t = id.voice ? voices::takes(id.voice, tries[i]) : nullptr)
                    for (const voices::Take& tk : *t)
                        if (tk.take == variation) r.text = tk.text, r.ms = tk.ms;
            }
            return r;
        }
        r.tried += ", " + tries[i] + " refused";
    }
    return r;
}

}  // namespace speech
