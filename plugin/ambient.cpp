// See ambient.h.
#include "ambient.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "actor.h"
#include "ambientfile.h"
#include "ambientline.h"
#include "live.h"
#include "log.h"
#include "mind.h"
#include "npc.h"
#include "pedvoice.h"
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
        g_report = "no VoiceCity.ambient.txt: the game's own lines get no subtitles (tools/build-data, docs/voice.md)";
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
    ambientline::Ped line;  // what it was saying, and a line that waits for pedSpeech
    ULONGLONG at = 0;       // the last look
};
std::unordered_map<uint64_t, Seen> g_seen;  // by ped handle
std::deque<Said> g_heard;                   // recent(): the last lines with certain words, oldest first
constexpr size_t kHeardMax = 64;
// For the log: lines heard, voices not certain, and the lines with no certain words, by why: a context whose name the mod
// lacks (logged once each), a voice with no takes in the file, or a voice whose takes of that line differ (which take the
// game plays is not known) or that has none of it.
size_t g_heardCount, g_unsure, g_noName, g_noVoice, g_differ;
std::unordered_set<uint32_t> g_unnamed;

// What ViceHook's pedSpeech fills (VhPedSpeech, ViceHook 0.39). Declared here, and the function looked up at run time,
// so the mod still builds against an older SDK and loads in an older ViceHook.
struct PedSpeech {
    uint32_t line;       // the hash of the line's context
    uint32_t recording;  // the hash of the one recording of it
    uint32_t voice;
    uint32_t play;       // another number: another line has started
    int32_t position;    // ms heard
    int32_t length;      // ms
};
static_assert(sizeof(PedSpeech) == 24, "VhPedSpeech's size");
using PedSpeechFn = int (*)(Entity, PedSpeech*);

PedSpeechFn findPedSpeech() {
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const auto fn = vh ? reinterpret_cast<PedSpeechFn>(GetProcAddress(vh, "pedSpeech")) : nullptr;
    logf(fn ? "ped speech: this ViceHook has pedSpeech (exact_lines, speech_probe)"
            : "ped speech: this ViceHook has no pedSpeech (0.39 or later has): exact_lines and speech_probe do nothing");
    return fn;
}

bool g_pedSpeechBroken;  // it answered that it cannot tell

// pedSpeech, looked up when first asked for; null in an older ViceHook.
PedSpeechFn pedSpeechFn() {
    static const PedSpeechFn fn = findPedSpeech();
    return fn;
}

// pedSpeech's answer for `e`: true when it is playing a line it can describe.
bool readPedSpeech(const Entity& e, PedSpeech& s) {
    const PedSpeechFn fn = pedSpeechFn();
    if (!fn) return false;
    const int r = fn(e, &s);
    if (r < 0 && !g_pedSpeechBroken) {
        g_pedSpeechBroken = true;
        logf("ped speech: ViceHook can't tell what a ped says (ViceHook.log says why)");
    }
    return r == 1 && s.length > 0;
}

// A line that has just started: what ViceHook says of it, what the mod knows of the ped, and what the words file has.
void logPlay(const Entity& e, const PedSpeech& s, ULONGLONG now) {
    const std::string who = npc::tag(e);
    const voices::Id id = e == npc::g_me ? voices::known(e) : voices::identify(e, false);
    const pedvoice::Held held = pedvoice::read(e);
    logf("ped speech: %s line %s, recording %08x, voice %08x, play %u, %d of %d ms (the game's context: %08x%s)", who.c_str(),
         ctxName(s.line).c_str(), s.recording, s.voice, s.play, s.position, s.length,
         vh::invoke<uint32_t>(N::GET_PLAYING_SPEECH_CONTEXT, e),
         speech::askedRecently(e, now) ? ", the mod asked for it" : "");
    logf("ped speech: %s mod's voice %08x (%s), game memory's %08x", who.c_str(), id.voice,
         voices::certain(id) ? "certain" : "not certain", held.names.empty() ? 0u : held.names[0]);
    const auto name = g_ctx.find(s.line);
    if (name == g_ctx.end() || !g_ready) {
        logf("ped speech: %s words: %s", who.c_str(), g_ready ? "the line's context has no name" : "the words file is not read");
        return;
    }
    const ambientfile::Recorded rec =
        ambientfile::recordedTake(s.recording, name->second, vh::invoke<bool>(N::IS_PED_MALE, e));
    if (rec.take) logf("ped speech: %s recording is %s_%02d", who.c_str(), rec.name.c_str(), rec.take);
    else logf("ped speech: %s recording is no take of %s", who.c_str(), name->second.c_str());
    if (!g_table.hasVoice(s.voice)) {
        logf("ped speech: %s words: the file lacks this voice", who.c_str());
        return;
    }
    const std::string sexed = name->second + (vh::invoke<bool>(N::IS_PED_MALE, e) ? "_male" : "_female");
    std::string found = name->second;
    ambientfile::Words all = g_table.find(s.voice, found);
    std::vector<ambientfile::Take> takes = g_table.takes(s.voice, found);
    if (all.text.empty() && takes.empty()) {
        found = sexed;
        all = g_table.find(s.voice, found);
        takes = g_table.takes(s.voice, found);
    }
    if (!all.text.empty())
        logf("ped speech: %s words: all takes of %s say \"%s\" (longest %d ms)", who.c_str(), found.c_str(), all.text.c_str(), all.ms);
    else
        logf("ped speech: %s words: %s: %s", who.c_str(), found.c_str(), ambientfile::matchByLength(takes, s.length).c_str());
}

}  // namespace

void load() {
    if (!g_settings.subtitles)
        logf("ambient: ambient_subtitles=0: the game's own lines get no subtitles; the model is told their words all the same");
    // A std::thread holds the DLL until it returns (instance.h), so a reload (Insert) can't unmap the code it runs.
    g_path = g_dir + L"\\VoiceCity.ambient.txt";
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

namespace {

// recent() keeps the lines by when they started: one that waited for pedSpeech goes back to its place.
void remember(const Entity& e, const std::string& words, bool male, ULONGLONG at) {
    auto it = g_heard.end();
    while (it != g_heard.begin() && std::prev(it)->at > at) --it;
    g_heard.insert(it, Said{e, words, male, at});
    if (g_heard.size() > kHeardMax) g_heard.pop_front();
}

// A line a ped was heard starting: its words, when they are certain, are kept for recent() and shown.
void heardLine(const Entity& me, const Entity& e, const ambientline::Line& line, ULONGLONG now) {
    // Not ours: the mod's own (it has its subtitle), a scene NPC's (its mouth lines are silent, its voice is the clone),
    // a conversation of the game's (the game shows its words).
    static const bool convKnown = nativeExists(N::IS_PED_IN_ANY_CONVERSATION);
    if (speech::askedRecently(e, now) || (actor::inScene(e) || actor::quieted(e))) return;
    if (convKnown && vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, e, false)) return;
    const bool isMe = e == me;
    float metres = 0;
    if (!isMe) {
        const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
        const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
        const float dx = p.x - mp.x, dy = p.y - mp.y, dz = p.z - mp.z;
        metres = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (metres > g_settings.range) return;
        if (vh::invoke<bool>(N::IS_PED_DEAD_OR_DYING, e, true)) return;
    }
    const bool male = vh::invoke<bool>(N::IS_PED_MALE, e);
    // pedSpeech's report of this line (exact_lines): its recording names the take, and its voice is the recording's.
    const auto name = g_ctx.find(line.ctx);
    const int take = line.report.line && name != g_ctx.end()
                         ? ambientfile::recordedTake(line.report.recording, name->second, male).take
                         : 0;
    uint32_t voice = take && g_ready && g_table.hasVoice(line.report.voice) ? line.report.voice : 0;
    if (!voice) {
        // Your character's voice is the protagonist's, set by mind.cpp; a passer-by's is found by its repertoire and must
        // be certain: a guessed voice's take says other words. Failing that, the voice pedSpeech gives the recording.
        // (Looking for the game's request of the line near the ped's speech component, to read its take, cost 2.5 s of a
        // frozen frame per look and found it in no session: it was taken out.)
        const voices::Id id = isMe ? voices::known(e) : voices::identify(e, false);
        voice = id.voice && (isMe || voices::certain(id)) ? id.voice : line.report.voice;
    }
    if (!voice) {
        g_unsure++;
        return;
    }
    const Words w = words(voice, line.ctx, male, take);
    if (w.text.empty()) {
        if (name == g_ctx.end()) {
            g_noName++;
            if (g_unnamed.size() < 40 && g_unnamed.insert(line.ctx).second)
                logf("ambient: context %08x is not a name the mod knows (its words can't be looked up)", line.ctx);
        } else if (!(g_ready && g_table.hasVoice(voice)) && voice != voices::playerVoice(true) &&
                   voice != voices::playerVoice(false)) {
            g_noVoice++;
        } else {
            g_differ++;
        }
        return;
    }
    remember(e, w.text, male, line.at);
    const bool closeBy = g_settings.subtitleRange <= 0 || metres <= g_settings.subtitleRange;
    if (closeBy && g_settings.subtitles && voices::g_settings.subtitles) {  // subtitles=0 turns them all off
        // On screen until the take has run out, counted from when it started.
        const ULONGLONG end = line.at + static_cast<ULONGLONG>(w.ms) + 500;
        subtitle::ambient(isMe ? mind::g_you.name : npc::nameOf(e), w.text, now, end > now + 500 ? end - now : 500);
    }
    if (++g_heardCount <= 20 || g_heardCount % 50 == 0)
        logf("ambient: %s said \"%s\" (%s, take %d; %zu heard, %zu voices not certain; no certain words: %zu of a context "
             "with no name, %zu of a voice with no takes, %zu whose takes differ or lack it)",
             npc::tag(e).c_str(), w.text.c_str(), ctxName(line.ctx).c_str(), take, g_heardCount, g_unsure, g_noName,
             g_noVoice, g_differ);
}

}  // namespace

void tick(const Entity& me, ULONGLONG now) {
    if (g_reportReady.exchange(false)) logf("ambient: %s", g_report.c_str());
    if (!me.valid()) return;  // the lines are heard whether their subtitles are shown or not (recent())
    static ULONGLONG next;
    if (now < next) return;
    next = now + 120;  // a line runs a second or more: a few looks a second catch its start
    const bool exact = g_settings.exactLines && pedSpeechFn();
    std::vector<Entity> peds = live::nearbyPeds(me);
    peds.push_back(me);
    std::vector<ambientline::Line> started;
    for (const Entity& e : peds) {
        if (!exists(e)) continue;
        Seen& s = g_seen[e.a ^ (e.b * 0x9E3779B97F4A7C15ull)];
        s.at = now;
        const uint32_t ctx = vh::invoke<uint32_t>(N::GET_PLAYING_SPEECH_CONTEXT, e);
        PedSpeech p{};
        ambientline::Report report;
        if (exact && (ctx || s.line.waiting.ctx) && readPedSpeech(e, p)) report = {p.line, p.recording, p.voice, p.play};
        started.clear();
        ambientline::look(s.line, ctx, report, exact && !g_pedSpeechBroken, now, started);
        for (const ambientline::Line& line : started) heardLine(me, e, line, now);
    }
    if (g_seen.size() > 300)  // peds out of the list for half a minute
        for (auto it = g_seen.begin(); it != g_seen.end();) it = now - it->second.at > 30000 ? g_seen.erase(it) : std::next(it);
}

std::vector<Said> recent(ULONGLONG now, ULONGLONG withinMs) {
    std::vector<Said> out;
    for (const Said& s : g_heard)
        if (now - s.at <= withinMs) out.push_back(s);
    return out;
}

void probe(const Entity& me, ULONGLONG now) {
    if (!g_settings.probe || !me.valid()) return;
    static ULONGLONG next;
    if (!pedSpeechFn() || now < next) return;
    next = now + 100;
    static std::unordered_map<uint64_t, uint32_t> last;  // by ped handle: the play last logged
    const Vector3 mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
    std::vector<Entity> peds = live::nearbyPeds(me);
    peds.push_back(me);
    for (const Entity& e : peds) {
        if (!exists(e)) continue;
        PedSpeech s{};
        if (!readPedSpeech(e, s)) continue;
        uint32_t& seen = last[e.a ^ (e.b * 0x9E3779B97F4A7C15ull)];
        if (s.play == seen) continue;
        const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, e, false);
        const float dx = p.x - mp.x, dy = p.y - mp.y, dz = p.z - mp.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > g_settings.range) continue;
        seen = s.play;
        logPlay(e, s, now);
    }
    if (last.size() > 300) last.clear();
}

}  // namespace ambient
