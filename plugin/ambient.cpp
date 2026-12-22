// See ambient.h.
#include "ambient.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "actor.h"
#include "ambientfile.h"
#include "live.h"
#include "log.h"
#include "mind.h"
#include "npc.h"
#include "speech.h"
#include "subtitle.h"
#include "textfile.h"
#include "voices.h"

using namespace game;

namespace ambient {

namespace {

ambientfile::Table g_table;  // written once by the loading thread, read only after g_ready
std::atomic<bool> g_ready{false};
std::string g_report;  // what the loading thread has to say, logged by the script fiber (logf is the fiber's)
std::atomic<bool> g_reportReady{false};
std::atomic<bool> g_stop{false};  // a reload is coming: the loading thread stops reading
std::wstring g_path;

void read(const std::wstring& path) {
    const ULONGLONG t0 = GetTickCount64();
    std::string text = textfile::readFile(path);
    if (text.empty()) {
        g_report = "no ViceVersa.ambient.txt: the game's own lines get no subtitles (tools/build-data, docs/voice.md)";
        g_reportReady = true;
        return;
    }
    if (!g_table.parse(std::move(text), &g_stop)) return;
    const ambientfile::Table::Counts& c = g_table.counts();
    char msg[240];
    snprintf(msg, sizeof(msg), "words of %zu ambient lines and %zu single takes of %zu voices (%zu keys seen twice), read in %llu ms",
             c.lines, c.takes, c.voices, c.twice, static_cast<unsigned long long>(GetTickCount64() - t0));
    g_report = msg;
    g_ready = true;
    g_reportReady = true;
}
struct Seen {
    uint32_t ctx = 0;     // what it was saying at the last look (0: nothing)
    ULONGLONG at = 0;     // the last look
};
std::unordered_map<uint64_t, Seen> g_seen;  // by ped handle
// For the log: lines shown, voices not certain, and the lines with no certain words, by why: a context whose name the mod
// lacks (logged once each), a voice with no takes in the file, or a voice whose takes of that line differ (which take the
// game plays is not known) or that has none of it.
size_t g_shown, g_unsure, g_noName, g_noVoice, g_differ;
std::unordered_set<uint32_t> g_unnamed;

}  // namespace

void load() {
    if (!g_settings.subtitles)
        logf("ambient: ambient_subtitles=0: the game's own lines get no subtitles; the model is told their words all the same");
    // A std::thread holds the DLL until it returns (instance.h), so a reload (Insert) can't unmap the code it runs.
    g_path = g_dir + L"\\ViceVersa.ambient.txt";
    std::thread([] { read(g_path); }).detach();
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
    if (g_ready && g_table.hasVoice(voice)) {  // every take of this voice was read: what the file lacks is not certain
        if (take > 0) {  // the game said which take it plays: its own words first
            w = g_table.find(voice, name, take);
            if (w.text.empty()) w = g_table.find(voice, sexed, take);
            if (!w.text.empty()) return w;
        }
        w = g_table.find(voice, name);
        if (w.text.empty()) w = g_table.find(voice, sexed);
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
        // Your character's voice is the protagonist's, set by mind.cpp; a passer-by's is found by its repertoire and must be
        // certain: a guessed voice's take says other words. Which take the game plays is not known, so only a context whose
        // takes all say the same is shown. (Looking for the game's request of the line near the ped's speech component, to
        // read its take, cost 2.5 s of a frozen frame per look and found it in no session: it was taken out.)
        const voices::Id id = isMe ? voices::known(e) : voices::identify(e, false);
        if (!id.voice || (!isMe && !voices::certain(id))) {
            g_unsure++;
            continue;
        }
        const bool male = vh::invoke<bool>(N::IS_PED_MALE, e);
        const Words w = words(id.voice, ctx, male);
        if (w.text.empty()) {
            if (!g_ctx.count(ctx)) {
                g_noName++;
                if (g_unnamed.size() < 40 && g_unnamed.insert(ctx).second)
                    logf("ambient: context %08x is not a name the mod knows (its words can't be looked up)", ctx);
            } else if (!(g_ready && g_table.hasVoice(id.voice)) && id.voice != voices::playerVoice(true) &&
                       id.voice != voices::playerVoice(false)) {
                g_noVoice++;
            } else {
                g_differ++;
            }
            continue;
        }
        std::string who = isMe ? mind::g_you.name : npc::nameOf(e);
        subtitle::ambient(who, w.text, now, static_cast<ULONGLONG>(w.ms) + 500);
        if (++g_shown <= 20 || g_shown % 50 == 0)
            logf("ambient: %s said \"%s\" (%s; %zu shown, %zu voices not certain; no certain words: %zu of a context with no name, "
                 "%zu of a voice with no takes, %zu whose takes differ or lack it)",
                 npc::tag(e).c_str(), w.text.c_str(), ctxName(ctx).c_str(), g_shown, g_unsure, g_noName, g_noVoice, g_differ);
    }
    if (g_seen.size() > 300)  // peds out of the list for half a minute
        for (auto it = g_seen.begin(); it != g_seen.end();) it = now - it->second.at > 30000 ? g_seen.erase(it) : std::next(it);
}

}  // namespace ambient
