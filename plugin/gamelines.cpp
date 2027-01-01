// See gamelines.h.
#include "gamelines.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include "characters.h"
#include "live.h"
#include "log.h"
#include "main.h"
#include "mind.h"
#include "npc.h"
#include "pedvoice.h"
#include "subtitle.h"
#include "text.h"
#include "textfile.h"
#include "voices.h"

using namespace game;

namespace gamelines {

namespace {

// ViceHook's functions newer than the SDK the plugin must still load under (0.3.4): looked up by name.
// The types are declared here, as ViceHook 0.27's main.h has them, so the plugin also builds against an older SDK.
// No eventSubscribe to mission_started / mission_ended: while a plugin listens to them, ViceHook searches the script
// heaps on the game's frame (100 to 300 ms) every 20 times what the last search took. Up to 2026-12-22 the plugin did, only
// to log them: none was ever logged, and the game hitched for 160 ms every 3.2 s.
using Watcher = void (*)(uint64_t id, const uint64_t* args, int argc, const uint64_t* ret);
using GameFnFn = void* (*)(const char*);
using HookInstallFn = int (*)(HMODULE, void*, void*, void**, const void*, int);
using NativeWatchFn = BOOL (*)(uint64_t, Watcher);
using MemReadFn = BOOL (*)(const void*, void*, size_t);
MemReadFn g_memRead;

// The conversation natives the game's scripts call (ids of the native table this plugin's natives.h comes from).
constexpr uint64_t kCreateConversation = 0xA8D551A92D36E5F4ull;  // CREATE_NEW_SCRIPTED_CONVERSATION (1 cell)
constexpr uint64_t kAddPedToConversation = 0xBBC6A9186A260B43ull;  // ADD_PED_TO_CONVERSATION (slot, ped: 2 cells, voice name)
constexpr uint64_t kCurrentLine = 0x76F3D6A5B7FCA811ull;  // GET_CURRENT_SCRIPTED_CONVERSATION_LINE

// The subtitle renderer's add, u32(data, ms, const char* utf8) -> handle: its first bytes in build 1.0.2.1 (ViceHook's
// pattern subtitle_add, game+0x27F76F0), checked by hookInstall before it hooks anything.
const uint8_t kAddBytes[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x4D, 0x89, 0xC6, 0x89, 0xD5, 0x48, 0x89, 0xCE,
                             0xB8, 0xFE, 0xFF, 0xFF, 0xFF, 0xBF, 0x01, 0x00, 0x00, 0x00, 0xF0, 0x0F, 0xC1, 0xBE, 0xB8, 0x00, 0x00, 0x00};
// Its add with a speaker, u32(data, ms, const char* utf8, u32 speaker, u32 colour) -> handle
// (SubtitleData::AddSubtitleSpeaker, game+0x27F78E0 in build 1.0.2.1: 0x1F0 after the add; named in VISE, MIT,
// core/include/vise/subtitle.hpp): push r15 r14 r12 rsi rdi rbp rbx; mov eax, 0x1830; call __chkstk. The game's own
// conversations show their lines through this one, never through the add: up to 2026-12-22 only the add was hooked, and
// no line of a mission was ever taken while the player saw them on screen. The speaker is not a voice but the key of the
// speaker's name in the game's text tables (seen in play: each of a conversation's two speakers had its own key, whose
// text is that character's first name; VoiceCity.speakers.txt names them).
constexpr ptrdiff_t kAddSpeakerFromAdd = 0x1F0;
const uint8_t kAddSpeakerBytes[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0xB8, 0x30, 0x18, 0x00, 0x00, 0xE8};

// What the hook and the watchers hand the script fiber: they run on the game's threads, and only copy.
enum class Kind {
    Subtitle,  // the words of a subtitle the game shows
    Log,       // a line for the log (a conversation native the research watches)
    PedAdded,  // ADD_PED_TO_CONVERSATION: a ped given a slot and a voice name
};
struct Raw {
    Kind kind;
    std::string text;
    uint32_t ms;
    Entity ped;         // PedAdded
    ULONGLONG at;
    std::string voice;      // PedAdded: the voice name the script gave the ped ("CAL"), when it is a name
    uint32_t voiceHash = 0;  // PedAdded: else the voice as a hash, the low half of the cell (build 1.0.2.1 passes that)
    uint32_t nameKey = 0, colour = 0;  // Subtitle: the speaker's name key and colour the game gave a line with a speaker
    bool withSpeaker = false;
};
std::mutex g_mu;
std::deque<Raw> g_raw;
std::atomic<size_t> g_taken{0};

void push(Raw r) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_raw.size() > 300) g_raw.pop_front();
    g_raw.push_back(std::move(r));
}

using AddFn = uint32_t (*)(void*, uint32_t, const char*);
AddFn g_add;
using AddSpeakerFn = uint32_t (*)(void*, uint32_t, const char*, uint32_t, uint32_t);
AddSpeakerFn g_addSpeaker;

// The game's string, as far as it can be read (structured exception handling: no C++ object may live here).
size_t copyGuarded(const char* s, char* out, size_t cap) {
    size_t n = 0;
    __try {
        while (n + 1 < cap && s[n]) {
            out[n] = s[n];
            n++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        n = 0;
    }
    out[n] = 0;
    return n;
}

std::atomic<bool> g_sawOwn{false};  // the hook saw one of the mod's own subtitles: it is in the path (tick logs it once)

uint32_t addDetour(void* data, uint32_t ms, const char* utf8) {
    if (utf8 && subtitle::sendingOwn()) g_sawOwn = true;
    if (utf8 && !subtitle::sendingOwn()) {
        char buf[1024];
        if (copyGuarded(utf8, buf, sizeof(buf))) {
            push({Kind::Subtitle, buf, ms, Entity(), GetTickCount64()});
            g_taken++;
        }
    }
    return g_add(data, ms, utf8);
}

uint32_t addSpeakerDetour(void* data, uint32_t ms, const char* utf8, uint32_t speaker, uint32_t colour) {
    if (utf8 && subtitle::sendingOwn()) g_sawOwn = true;
    if (utf8 && !subtitle::sendingOwn()) {
        char buf[1024];
        if (copyGuarded(utf8, buf, sizeof(buf))) {
            Raw r{Kind::Subtitle, buf, ms, Entity(), GetTickCount64()};
            r.nameKey = speaker, r.colour = colour, r.withSpeaker = true;
            push(std::move(r));
            g_taken++;
        }
    }
    return g_addSpeaker(data, ms, utf8, speaker, colour);
}

// Text at a pointer a script passed: a C string there, or at the pointer it holds (+0 or +8: a script string object).
std::string textAt(uint64_t p) {
    auto read = [](uint64_t a, char* b) {
        return g_memRead && a > 0x10000 && a < 0x7FFFFFFFFFFFull && g_memRead(reinterpret_cast<const void*>(a), b, 64);
    };
    auto printable = [](const char* s) {
        size_t n = 0;
        while (n < 64 && s[n] >= 0x20 && s[n] < 0x7F) n++;
        return n >= 3 && (n == 64 || s[n] == 0) ? std::string(s, n) : std::string();
    };
    char b[64], c[64];
    if (!read(p, b)) return {};
    if (std::string s = printable(b); !s.empty()) return s;
    for (int off : {0, 8}) {
        uint64_t q;
        memcpy(&q, b + off, 8);
        if (read(q, c))
            if (std::string s = printable(c); !s.empty()) return s;
    }
    return {};
}

std::string cell(uint64_t v) {
    char b[64];
    std::string s = textAt(v);
    snprintf(b, sizeof(b), "%llx", static_cast<unsigned long long>(v));
    return s.empty() ? std::string(b) : std::string(b) + " \"" + s + "\"";
}

void onCreate(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    push({Kind::Log, "CREATE_NEW_SCRIPTED_CONVERSATION(" + (argc > 0 ? cell(args[0]) : std::string()) + ") -> " + (ret ? cell(ret[0]) : "-"),
          0, Entity(), GetTickCount64()});
}

// Build 1.0.2.1 passes the voice as its hash, not as a name: the cell's low half is the voice's id among the game's
// conversations (the player's character is added with the protagonists' own two ids), the high half is left over.
void onAddPed(uint64_t, const uint64_t* args, int argc, const uint64_t*) {
    if (argc < 4) return;
    Entity e;
    e.a = args[1], e.b = args[2];
    Raw r{Kind::PedAdded, "slot " + cell(args[0]) + ", voice " + cell(args[3]), 0, e, GetTickCount64(), textAt(args[3])};
    if (r.voice.empty()) r.voiceHash = static_cast<uint32_t>(args[3]);
    push(std::move(r));
}

std::atomic<uint64_t> g_lastLine{~0ull};
void onCurrentLine(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    if (!ret || g_lastLine.exchange(ret[0]) == ret[0]) return;
    push({Kind::Log, "current conversation line " + cell(ret[0]) + (argc > 0 ? " (of " + cell(args[0]) + ")" : ""), 0, Entity(),
          GetTickCount64()});
}

// A line waiting for its speaker: the voice may start a moment after the words show.
struct Pending {
    std::string text, name;
    ULONGLONG at;
    uint32_t nameKey = 0, colour = 0;  // a line with a speaker's (AddSubtitleSpeaker): what the game gave
    bool withSpeaker = false;
};
using PedKey = std::pair<uint64_t, uint64_t>;
// VoiceCity.speakers.txt: "<name key 8 hex> <name>" (tools/build-data/speaker_names.py, from the game's text tables): the
// name each key of a line with a speaker stands for, for the characters the mod knows (VoiceCity.characters.txt and the
// protagonists). Read at start.
std::unordered_map<uint32_t, std::string> g_names;
// The ped each name key was found to be: by its name, or by who was speaking when two of its lines showed (g_votes). A
// key's lines all go to its ped while it is near, even one that shows while another ped still speaks. A key with no line
// for kKeyLapseMs is free again: the game shows many an unnamed speaker by one word ("Local" has several keys, each
// shared by the street encounters' strangers), so the next encounter's may be another ped.
struct KeyPed {
    PedKey ped;
    ULONGLONG lastAt;  // its last line
};
constexpr ULONGLONG kKeyLapseMs = 2 * 60 * 1000;
std::map<uint32_t, KeyPed> g_byKey;
std::map<uint32_t, std::map<PedKey, int>> g_votes;
std::deque<Pending> g_pending;
std::deque<Line> g_lines;  // the last lines, oldest first
std::set<uint64_t> g_toldVoice;  // peds whose held voice has been logged
// The voice each ped was given in a conversation of the game's: joaat of its voice name, which is the id of that voice
// among the game's conversations ("cal" -> f7550e55, as dialogue_links.json has it), so a story character's clip.
std::map<std::pair<uint64_t, uint64_t>, uint32_t> g_given;

// The words without the game's markup (~n~, ~sl:...~), and the speaker's name when the line starts with one ("Steve: ...").
void clean(std::string s, std::string& text, std::string& name) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '~') {
            size_t j = s.find('~', i + 1);
            if (j != std::string::npos && j - i <= 40) {
                if (!out.empty() && out.back() != ' ') out += ' ';
                i = j;
                continue;
            }
        }
        out += s[i] == '\n' || s[i] == '\r' || s[i] == '\t' ? ' ' : s[i];
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    size_t b = out.find_first_not_of(' ');
    out = b == std::string::npos ? std::string() : out.substr(b);
    name.clear();
    const size_t colon = out.find(": ");
    if (colon != std::string::npos && colon > 0 && colon <= 24 && isupper(static_cast<unsigned char>(out[0]))) {
        bool ok = true;
        for (size_t i = 0; i < colon; i++) {
            const unsigned char c = static_cast<unsigned char>(out[i]);
            if (!isalpha(c) && c != ' ' && c != '.' && c != '\'' && c != '-') ok = false;
        }
        if (ok) name = out.substr(0, colon), out = out.substr(colon + 2);
    }
    text = out;
}

Entity pedOf(const PedKey& k) {
    Entity e;
    e.a = k.first, e.b = k.second;
    return e;
}

float distance2(const Entity& a, const Entity& b) {
    const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, a, false), q = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, b, false);
    const float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
    return dx * dx + dy * dy + dz * dz;
}

// Who is speaking now: a ped near you whose speech plays, one in a conversation of the game's first, the nearest first;
// your character when the subtitle names it, or when nobody else speaks. Never a ped of `others` (the peds other speakers'
// keys were found to be): when two overlap, the one still speaking is not the new line's.
Entity speakerNow(const Entity& me, const std::string& name, const std::set<PedKey>& others) {
    static const bool convKnown = nativeExists(N::IS_PED_IN_ANY_CONVERSATION);
    const bool meSpeaking = npc::speaking(me) && !others.count({me.a, me.b});
    if (meSpeaking && !name.empty() && name == mind::g_you.name) return me;
    Entity best;
    float bestScore = 1e9f;
    for (const Entity& e : live::nearbyPeds(me)) {
        if (others.count({e.a, e.b}) || !exists(e) || !npc::speaking(e)) continue;
        const float d = std::sqrt(distance2(e, me));
        if (d > 40.f) continue;
        const bool inConv = convKnown && vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, e, false);
        const float score = d - (inConv ? 100.f : 0.f);
        if (score < bestScore) bestScore = score, best = e;
    }
    if (!best.valid() && meSpeaking) return me;
    return best;
}

// The ped of that name near you (60 m): your character, a ped one of the game's conversations gave a character's voice,
// else a ped near you whose voice is already known to be that character's. Else none.
Entity speakerByName(const Entity& me, const std::string& shown) {
    if (shown.empty()) return Entity();
    if (text::isNameOf(shown, mind::g_you.name)) return me;
    constexpr float kNear = 60.f * 60.f;
    Entity best;
    float bestD = kNear;
    for (const auto& [key, v] : g_given) {
        const characters::Character* c = characters::of(v);
        const Entity e = pedOf(key);
        if (!c || !text::isNameOf(shown, c->name) || !exists(e)) continue;
        if (const float d = distance2(e, me); d < bestD) bestD = d, best = e;
    }
    if (best.valid()) return best;
    for (const Entity& e : live::nearbyPeds(me)) {
        const characters::Character* c = characters::of(voices::known(e).voice);
        if (!c || !text::isNameOf(shown, c->name) || !exists(e)) continue;
        if (const float d = distance2(e, me); d < bestD) bestD = d, best = e;
    }
    return best;
}

// The ped a line with a speaker is from. `how` says how it was found, for the log.
Entity speakerOf(const Entity& me, uint32_t key, const std::string& shown, ULONGLONG now, const char*& how) {
    how = "";
    if (const auto it = g_byKey.find(key); it != g_byKey.end()) {
        const Entity e = pedOf(it->second.ped);
        if (now - it->second.lastAt < kKeyLapseMs && exists(e) && (e == me || distance2(e, me) <= 60.f * 60.f)) {
            it->second.lastAt = now;
            how = "its key's ped";
            return e;
        }
        g_byKey.erase(it);  // gone, left, or silent too long: found again from its name or its next lines
        g_votes.erase(key);
    }
    const Entity e = speakerByName(me, shown);
    if (e.valid()) {
        if (g_byKey.size() > 200) g_byKey.clear();
        g_byKey[key] = {{e.a, e.b}, now};
        how = "by its name";
    }
    return e;
}

// A line of a key no name found went to the ped speaking when it showed: once two of that key's lines did, the key is
// that ped's while its lines go on.
void vote(uint32_t key, const Entity& e, ULONGLONG now) {
    if (!e.valid() || g_byKey.count(key)) return;
    if (g_votes.size() > 200) g_votes.clear();
    auto& v = g_votes[key];
    const int n = ++v[{e.a, e.b}];
    int most = 0;
    for (const auto& [ped, c] : v)
        if (!(ped == PedKey{e.a, e.b})) most = (std::max)(most, c);
    if (n >= 2 && n > most) {
        if (g_byKey.size() > 200) g_byKey.clear();
        g_byKey[key] = {{e.a, e.b}, now};
        logf("game lines: speaker %08x is %s from now on (%d of its lines showed as it spoke)", key, npc::tag(e).c_str(), n);
    }
}

// The game's markup in its lines (a colour, "~COLOR_GREY~"; not ~n~ nor the timing ~sl:...~), each token logged once with
// the line it came in: the game greys out a line that is not the scene's in its missions, and this says whether it does it
// in the words or with the add with a speaker's colour (logged with every line).
void noteMarkup(const Raw& r) {
    static std::set<std::string> seen;
    for (size_t i = r.text.find('~'); i != std::string::npos && seen.size() < 30; i = r.text.find('~', i + 1)) {
        const size_t j = r.text.find('~', i + 1);
        if (j == std::string::npos || j - i > 40) break;
        const std::string tok = r.text.substr(i, j - i + 1);
        i = j;
        if (tok == "~n~" || tok.rfind("~sl:", 0) == 0 || !seen.insert(tok).second) continue;
        logf("game lines: the game's markup %s in a line%s (colour %08x): \"%.80s\"", tok.c_str(),
             r.withSpeaker ? " with a speaker" : "", r.colour, r.text.c_str());
    }
}

std::string heldVoice(const Entity& e) {
    const pedvoice::Held h = pedvoice::read(e);
    if (!h.asked) return "not read";
    if (h.names.empty()) return h.record ? "a record with no name" : "no voice record";
    return hex(h.names[0]);
}

// A ped a script added to one of its conversations: logged with the voice the game holds for it, and the voice the script
// gave it kept (g_given) for voices::identify, which looks at the ped again (npc::revoice: a watched NPC takes it at
// once). Only a voice with a clip is kept: a hash read from a cell that held something else names none. Your character's
// voice is set once (voices::assume) and kept.
void pedAdded(const Raw& r, const Entity& me) {
    const bool ok = exists(r.ped);
    std::string given;
    const uint32_t v = !r.voice.empty() ? text::joaat(r.voice.c_str()) : r.voiceHash;
    if (ok && v && !(r.ped == me)) {
        const std::string story = voices::storyLabel(v);
        given = "; " + (r.voice.empty() ? std::string("voice ") : "voice name \"" + r.voice + "\" is ") + hex(v) +
                (story.empty() ? ", no clip of it" : ", a story voice with a clip (" + story + "): it speaks in it");
        const std::pair<uint64_t, uint64_t> key{r.ped.a, r.ped.b};
        const auto it = g_given.find(key);
        if (!story.empty() && (it == g_given.end() || it->second != v)) {
            if (g_given.size() > 300) g_given.clear();
            g_given[key] = v;
            voices::forget(r.ped);  // looked at before the mission named its voice: look again
            npc::revoice(r.ped);
        }
    }
    logf("game conversation: ADD_PED_TO_CONVERSATION %s, %s%s%s", ok ? npc::tag(r.ped).c_str() : "(no ped)", r.text.c_str(),
         ok ? (", voice held " + heldVoice(r.ped)).c_str() : "", given.c_str());
}

}  // namespace

void start(HMODULE module) {
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return;
    auto gameFn = reinterpret_cast<GameFnFn>(GetProcAddress(vh, "gameFn"));
    auto hookInstall = reinterpret_cast<HookInstallFn>(GetProcAddress(vh, "hookInstall"));
    auto nativeWatchFn = reinterpret_cast<NativeWatchFn>(GetProcAddress(vh, "nativeWatch"));
    g_memRead = reinterpret_cast<MemReadFn>(GetProcAddress(vh, "memRead"));
    void* add = gameFn ? gameFn("uilog.subtitle.add") : nullptr;
    int hook = 0, speakerHook = 0;
    if (add && hookInstall) {
        hook = hookInstall(module, add, reinterpret_cast<void*>(&addDetour), reinterpret_cast<void**>(&g_add), kAddBytes,
                           static_cast<int>(sizeof(kAddBytes)));
        void* addSpeaker = static_cast<uint8_t*>(add) + kAddSpeakerFromAdd;  // hooked only if its bytes are the studied build's
        speakerHook = hookInstall(module, addSpeaker, reinterpret_cast<void*>(&addSpeakerDetour),
                                  reinterpret_cast<void**>(&g_addSpeaker), kAddSpeakerBytes, static_cast<int>(sizeof(kAddSpeakerBytes)));
    }
    int watched = 0;
    if (nativeWatchFn)
        for (auto [id, fn] : {std::pair<uint64_t, Watcher>{kCreateConversation, &onCreate}, {kAddPedToConversation, &onAddPed},
                              {kCurrentLine, &onCurrentLine}})
            watched += nativeWatchFn(id, fn) ? 1 : 0;
    logf("game lines: %s%s; %d of 3 conversation natives watched",
         hook ? "the game's subtitles are read as they show"
              : !gameFn ? "this ViceHook has no gameFn (0.20 or later has): the game's subtitles are not read"
              : !add    ? "this game build's subtitle renderer was not found: its subtitles are not read"
                        : "the subtitle renderer could not be hooked (ViceHook.log says why): its subtitles are not read",
         !hook        ? ""
         : speakerHook ? ", with a speaker's (the game's conversations) too"
                       : ", but not those with a speaker's (its bytes differ from build 1.0.2.1's): the game's conversations are not read",
         watched);
    if (speakerHook) {
        g_names = textfile::readKeyed<uint32_t>(g_dir + L"\\VoiceCity.speakers.txt");
        logf("game lines: %zu speakers' names (VoiceCity.speakers.txt)%s", g_names.size(),
             g_names.empty() ? ": a conversation's line goes to the ped speaking as it shows, until two of a speaker's agree" : "");
    }
}

void tick(const Entity& me, ULONGLONG now) {
    // Up to 2026-12-22 no game line was ever taken: this says whether the hook is in the subtitles' path at all (then the
    // game's conversations show theirs another way, or the game's subtitles are off).
    static bool toldOwn = false;
    if (!toldOwn && g_sawOwn) {
        toldOwn = true;
        logf("game lines: the subtitle hook works (it saw one of the mod's own subtitles); %zu of the game's own taken so far",
             g_taken.load());
    }
    std::deque<Raw> got;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        got.swap(g_raw);
    }
    for (Raw& r : got) {
        switch (r.kind) {
        case Kind::Log: logf("game conversation: %s", r.text.c_str()); break;
        case Kind::PedAdded: pedAdded(r, me); break;
        case Kind::Subtitle: {
            noteMarkup(r);
            Pending p;
            clean(r.text, p.text, p.name);
            p.at = r.at, p.nameKey = r.nameKey, p.colour = r.colour, p.withSpeaker = r.withSpeaker;
            // One line handed to both adds (if one calls the other) is one line.
            const bool twice = !g_pending.empty() && g_pending.back().text == p.text && r.at - g_pending.back().at < 300;
            if (!p.text.empty() && !twice) g_pending.push_back(p);
            break;
        }
        }
    }
    // Each subtitle to its speaker: for a line of the game's conversations, the ped its speaker's name key was found to
    // be, or the ped of that name; else the ped speaking when it showed. One with nobody speaking yet waits a moment for
    // its voice.
    for (auto it = g_pending.begin(); it != g_pending.end();) {
        const auto nm = it->withSpeaker ? g_names.find(it->nameKey) : g_names.end();
        const std::string shown = nm != g_names.end() ? nm->second : std::string();
        const char* how = "";
        Entity who = me.valid() && it->withSpeaker ? speakerOf(me, it->nameKey, shown, now, how) : Entity();
        const bool byKey = who.valid();
        if (!who.valid() && me.valid()) {
            std::set<PedKey> others;  // the peds of the other speakers' keys
            if (it->withSpeaker)
                for (const auto& [key, kp] : g_byKey)
                    if (key != it->nameKey && now - kp.lastAt < kKeyLapseMs) others.insert(kp.ped);
            who = speakerNow(me, it->name.empty() ? shown : it->name, others);
        }
        if (!who.valid() && now - it->at < 1500) {
            ++it;
            continue;
        }
        if (it->withSpeaker && !byKey) vote(it->nameKey, who, now);
        Line l;
        l.text = it->text, l.name = it->name.empty() ? shown : it->name, l.speaker = who, l.you = who.valid() && who == me;
        l.at = it->at, l.nameKey = it->nameKey;
        std::string voice;
        if (who.valid() && !l.you && g_toldVoice.insert(who.a ^ (who.b * 0x9E3779B97F4A7C15ull)).second)
            voice = ", voice held " + heldVoice(who);
        std::string named;  // the key of the speaker's name the game gave, its name when known, and how its ped was found
        if (it->withSpeaker) {
            char b[96];
            snprintf(b, sizeof(b), "; speaker %08x%s%s%s, colour %08x%s%s", it->nameKey, shown.empty() ? " (no name known)" : " (\"",
                     shown.c_str(), shown.empty() ? "" : "\")", it->colour, *how ? ", " : "", how);
            named = b;
        }
        logf("game line: %s%s%s%s: \"%s\"", !who.valid() ? "nobody speaking near" : l.you ? "you" : npc::tag(who).c_str(),
             it->name.empty() ? "" : (" (\"" + it->name + "\")").c_str(), voice.c_str(), named.c_str(), l.text.c_str());
        g_lines.push_back(std::move(l));
        it = g_pending.erase(it);
    }
    while (!g_lines.empty() && (g_lines.size() > 300 || now - g_lines.front().at > 20 * 60 * 1000)) g_lines.pop_front();
}

std::vector<Line> linesWith(const Entity& e, ULONGLONG now, ULONGLONG withinMs) {
    std::vector<Line> out;
    if (!e.valid()) return out;
    std::vector<ULONGLONG> own;
    for (const Line& l : g_lines)
        if (l.speaker == e && now - l.at <= withinMs) own.push_back(l.at);
    if (own.empty()) return out;
    for (const Line& l : g_lines) {
        if (now - l.at > withinMs + 60000) continue;
        for (ULONGLONG t : own)
            if ((l.at > t ? l.at - t : t - l.at) <= 60000) {
                out.push_back(l);
                break;
            }
    }
    return out;
}

std::vector<Line> linesSince(ULONGLONG now, ULONGLONG withinMs) {
    std::vector<Line> out;
    for (const Line& l : g_lines)
        if (now - l.at <= withinMs) out.push_back(l);
    return out;
}

size_t taken() { return g_taken; }

uint32_t voiceGiven(const Entity& e) {
    auto it = g_given.find({e.a, e.b});
    return it == g_given.end() ? 0 : it->second;
}

}  // namespace gamelines
