// See ambient.h.
#include "ambient.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "actor.h"
#include "live.h"
#include "log.h"
#include "mind.h"
#include "npc.h"
#include "pedvoice.h"
#include "speech.h"
#include "subtitle.h"
#include "voices.h"

using namespace game;

namespace ambient {

namespace {

// voice << 32 | key(context's name, take) -> where its words start in g_blob ("<ms>\t<text>", NUL after each). Take 0: the
// context's words whichever take plays; take N: that take's, for a context whose takes differ. Written once by the loading
// thread, read only after g_ready.
std::unordered_map<uint64_t, uint32_t> g_index;
std::string g_blob;
std::unordered_set<uint32_t> g_voices;  // the voices the file has: only it speaks for them
std::atomic<bool> g_ready{false};
std::string g_report;  // what the loading thread has to say, logged by the script fiber (logf is the fiber's)
std::atomic<bool> g_reportReady{false};
std::atomic<bool> g_stop{false};  // a reload is coming: the loading thread stops reading
std::wstring g_path;

uint32_t fnv(const char* s, size_t n, uint32_t h = 2166136261u) {
    for (size_t i = 0; i < n; i++) h = (h ^ static_cast<unsigned char>(tolower(static_cast<unsigned char>(s[i])))) * 16777619u;
    return h;
}
uint64_t key(uint32_t voice, const char* name, size_t n, int take) {
    uint32_t h = fnv(name, n);
    if (take > 0) {
        char t[16];
        const int k = snprintf(t, sizeof(t), "#%d", take);
        h = fnv(t, static_cast<size_t>(k), h);
    }
    return static_cast<uint64_t>(voice) << 32 | h;
}

void read(std::wstring path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        g_report = "no ViceVersa.ambient.txt: the game's own lines get no subtitles (tools/build-data, docs/voice.md)";
        g_reportReady = true;
        return;
    }
    const ULONGLONG t0 = GetTickCount64();
    std::string line;
    uint32_t voice = 0;
    size_t n = 0, voices = 0, takes = 0;
    g_blob.reserve(20u << 20);
    while (std::getline(f, line)) {
        if (g_stop) return;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("v ", 0) == 0) {
            voice = static_cast<uint32_t>(strtoul(line.c_str() + 2, nullptr, 16)), voices++;
            g_voices.insert(voice);
            continue;
        }
        // ctx \t take \t ms \t text
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1),
                     c = b == std::string::npos ? b : line.find('\t', b + 1);
        if (!voice || c == std::string::npos || c + 1 >= line.size()) continue;
        const int take = atoi(line.c_str() + a + 1);
        const uint64_t k = key(voice, line.data(), a, take);
        if (g_index.count(k)) continue;
        g_index[k] = static_cast<uint32_t>(g_blob.size());
        g_blob.append(line, b + 1, c - b - 1).append(1, '\t').append(line, c + 1, std::string::npos).append(1, '\0');
        take > 0 ? takes++ : n++;
    }
    char msg[200];
    snprintf(msg, sizeof(msg), "words of %zu ambient lines and %zu single takes of %zu voices, read in %llu ms", n, takes, voices,
             static_cast<unsigned long long>(GetTickCount64() - t0));
    g_report = msg;
    g_ready = true;
    g_reportReady = true;
}

Words find(uint32_t voice, const std::string& name, int take = 0) {
    auto it = g_index.find(key(voice, name.data(), name.size(), take));
    if (it == g_index.end()) return {};
    const char* p = g_blob.c_str() + it->second;
    Words w;
    w.ms = atoi(p);
    if (const char* tab = strchr(p, '\t')) w.text = tab + 1;
    return w;
}

struct Seen {
    uint32_t ctx = 0;     // what it was saying at the last look (0: nothing)
    ULONGLONG at = 0;     // the last look
};
std::unordered_map<uint64_t, Seen> g_seen;  // by ped handle
size_t g_shown, g_exact, g_unsure, g_noWords;  // for the log: lines shown (by the take read), voices not certain, no words

}  // namespace

void load() {
    if (!g_settings.subtitles) {
        logf("ambient: ambient_subtitles=0, the game's own lines get no subtitles");
        return;
    }
    // The thread holds a reference to this module and lets it go as it ends, so a reload (Insert) can't unmap the code it runs.
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&load), &self)) return;
    g_path = g_dir + L"\\ViceVersa.ambient.txt";
    HANDLE t = CreateThread(
        nullptr, 0,
        [](LPVOID m) -> DWORD {
            read(g_path);
            FreeLibraryAndExitThread(static_cast<HMODULE>(m), 0);
        },
        self, 0, nullptr);
    if (t) CloseHandle(t);
    else FreeLibrary(self);
}

void shutdown() { g_stop = true; }

// The lines file's takes of a context: words when there is one take or all say the same.
Words fromLines(uint32_t voice, const std::string& name) {
    const std::vector<voices::Take>* ts = voices::takes(voice, name);
    if (!ts || ts->empty()) return {};
    auto norm = [](const std::string& s) {
        std::string n;
        for (unsigned char c : s)
            if (isalnum(c) || c == '\'') n += static_cast<char>(tolower(c));
        return n;
    };
    Words w;
    const std::string first = norm((*ts)[0].text);
    for (const voices::Take& t : *ts) {
        if (norm(t.text) != first) return {};
        if (t.text.size() > w.text.size()) w.text = t.text;
        w.ms = std::max(w.ms, t.ms);
    }
    return w;
}

Words words(uint32_t voice, uint32_t ctx, bool male, int take) {
    if (!voice || !ctx) return {};
    auto it = g_ctx.find(ctx);
    if (it == g_ctx.end()) return {};
    const std::string& name = it->second;
    const std::string sexed = name + (male ? "_male" : "_female");
    Words w;
    if (g_ready && g_voices.count(voice)) {  // every take of this voice was read: what the file lacks is not certain
        if (take > 0) {  // the game said which take it plays: its own words first
            w = find(voice, name, take);
            if (w.text.empty()) w = find(voice, sexed, take);
            if (!w.text.empty()) return w;
        }
        w = find(voice, name);
        if (w.text.empty()) w = find(voice, sexed);
        return w;
    }
    // The protagonists' voices, which the file doesn't have: the lines file, whose takes may be fewer than the voice has (the
    // short ones are left out of it), so this is a little less sure. A passer-by gets words from the ambient file only.
    if (voice != voices::playerVoice(true) && voice != voices::playerVoice(false)) return w;
    w = fromLines(voice, name);
    if (w.text.empty()) w = fromLines(voice, sexed);
    return w;
}

void tick(const Entity& me, ULONGLONG now) {
    if (g_reportReady.exchange(false)) logf("ambient: %s", g_report.c_str());
    if (!g_settings.subtitles || !voices::g_settings.subtitles || !me.valid()) return;  // subtitles=0 turns them all off
    static ULONGLONG next;
    if (now < next) return;
    next = now + 120;  // a line runs a second or more: a few looks a second catch its start
    static const bool convKnown = nativeExists(N::IS_PED_IN_ANY_CONVERSATION);
    const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    std::vector<Entity> peds = live::nearbyPeds(me);
    peds.push_back(me);
    for (const Entity& e : peds) {
        if (!exists(e)) continue;
        Seen& s = g_seen[e.a ^ (e.b * 0x9E3779B97F4A7C15ull)];
        s.at = now;
        const uint32_t ctx = vh::invoke<uint32_t>(N::GET_PLAYING_SPEECH_CONTEXT, e);
        if (ctx == s.ctx) continue;
        s.ctx = ctx;
        if (!ctx) continue;
        // A line starts. Not ours to show: the mod's own (it has its subtitle), a scene NPC's (its mouth lines are silent,
        // its voice is the clone), a conversation of the game's (the game shows its words).
        if (speech::askedRecently(e, now) || actor::inScene(e)) continue;
        if (convKnown && vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, e, false)) continue;
        const bool isMe = e == me;
        if (!isMe) {
            const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
            const float dx = p.x - mp.x, dy = p.y - mp.y, dz = p.z - mp.z;
            if (std::sqrt(dx * dx + dy * dy + dz * dz) > g_settings.range) continue;
            if (vh::invoke<bool>(N::IS_PED_DEAD_OR_DYING, e, true)) continue;
        }
        // The game's request for the line says its voice and take, when it can be read (pedvoice::line). Otherwise your
        // character's voice is the protagonist's, set by mind.cpp, and a passer-by's is found by its repertoire and must be
        // certain: a guessed voice's take says other words.
        const pedvoice::Line ln = pedvoice::line(e, ctx);
        uint32_t voice = ln.found ? ln.voice : 0;
        if (!voice) {
            const voices::Id id = isMe ? voices::known(e) : voices::identify(e, false);
            if (!id.voice || (!isMe && !voices::certain(id))) {
                g_unsure++;
                continue;
            }
            voice = id.voice;
        }
        const bool male = vh::invoke<bool>(N::IS_PED_MALE, e);
        const Words w = words(voice, ctx, male, ln.found ? static_cast<int>(ln.variation) : 0);
        if (w.text.empty()) {
            g_noWords++;
            continue;
        }
        if (ln.found) g_exact++;
        std::string who = isMe ? mind::g_you.name : npc::nameOf(e);
        subtitle::ambient(who, w.text, now, static_cast<ULONGLONG>(w.ms) + 500);
        if (++g_shown <= 20 || g_shown % 50 == 0)
            logf("ambient: %s said \"%s\" (%s, take %u; %zu shown, %zu of them by the take the game played, %zu voices not "
                 "certain, %zu with no certain words)", npc::tag(e).c_str(), w.text.c_str(), ctxName(ctx).c_str(),
                 ln.found ? ln.variation : 0u, g_shown, g_exact, g_unsure, g_noWords);
    }
    if (g_seen.size() > 300)  // peds out of the list for half a minute
        for (auto it = g_seen.begin(); it != g_seen.end();) it = now - it->second.at > 30000 ? g_seen.erase(it) : std::next(it);
}

}  // namespace ambient
