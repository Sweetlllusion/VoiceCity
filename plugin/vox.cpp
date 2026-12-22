// See vox.h.
#include "vox.h"

#include <atomic>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <algorithm>
#include <sstream>
#include <unordered_map>

#include "audio.h"
#include "director.h"
#include "json.h"
#include "llm.h"
#include "log.h"
#include "speechapi.h"
#include "subtitle.h"
#include "textfile.h"

namespace vox {
namespace {


llm::Channel *g_stt, *g_tts, *g_tts2;  // one queue and worker per server (a recording is not kept waiting behind a line being made); g_tts2: the hedge
bool g_loaded = false;

std::atomic<bool> g_down{false}, g_up{false};
ULONGLONG g_recStart = 0;
std::string g_problem;
std::string g_hint;  // names for the speech-to-text (setHint)
std::deque<Heard> g_heard;

struct Pending {
    enum Kind { Stt, Tts, Voices, Warm } kind = Stt;
    llm::Channel* ch = nullptr;
    std::string who, text;
    uint32_t color = 0;
    double audioMs = 0;
    ULONGLONG sentAt = 0;
    ULONGLONG firstSentAt = 0;  // when the line was first asked for (sentAt moves when it is sent again)
    bool hedged = false;  // asked again on the other connection (this one is slow)
    uint64_t seq = 0;  // a line's place in what is said (lines come back in the order they were asked, even when one was sent again)
    std::string path, body, contentType;  // the request, kept to send again once when the connection was cut
    bool retried = false;
};
std::unordered_map<uint64_t, Pending> g_pending;  // by request id (the two channels count apart: key = channel tag + id)
ULONGLONG g_playingUntil = 0;
Entity g_speaker;  // the NPC the last words were said for (setSpeaker)

// Lines made, waiting for their turn to play.
struct Done {
    bool ok = false;
    std::string wav, who, text, why;
    uint32_t color = 0;
    double ms = 0;  // how long the server took
    bool silent = false;  // dropped as too old (a later line was asked for): nothing is played or shown
};
std::map<uint64_t, Done> g_done;
uint64_t g_seqNext = 1, g_seqPlay = 1;
struct Sub {
    ULONGLONG at;
    std::string who, text;
    ULONGLONG dur;
    uint32_t color;
};
std::deque<Sub> g_subs;  // subtitles of lines queued to start later

// The server's voice library (audiocpp): which voices it has by name, once it said.
std::set<std::string> g_library;
bool g_libraryKnown = false;
ULONGLONG g_libraryAskAt = 0;
bool g_warmed = false;
std::unordered_map<uint32_t, std::string> g_voiceMap;  // voicemap.txt: voice hash -> a provider's named voice

uint64_t key(const llm::Channel* ch, uint64_t id) { return (ch == g_tts ? (1ull << 62) : ch == g_tts2 ? (1ull << 61) : 0) | id; }

using textfile::readFile;
using textfile::trim;

void loadIni() {
    Settings& s = g_settings;
    std::string sharedUrl, sharedKey, sttUrl, sttKey, ttsUrl, ttsKey;
    int timeout = 30000;
    textfile::forEachSetting(readFile(g_dir + L"\\ViceVersa.voice.ini"), [&](const std::string& k, const std::string& v) {
        if (k == "enabled") s.enabled = atoi(v.c_str()) != 0;
        else if (k == "base_url") sharedUrl = v;
        else if (k == "api_key") sharedKey = v;
        else if (k == "timeout_ms") timeout = atoi(v.c_str());
        else if (k == "volume") s.volume = static_cast<float>(atof(v.c_str()));
        else if (k == "mic") s.micOn = atoi(v.c_str()) != 0;
        else if (k == "tts") s.ttsOn = atoi(v.c_str()) != 0;
        else if (k == "warm_up") s.warmUp = atoi(v.c_str()) != 0;
        else if (k == "tts_hedge_ms") s.hedgeMs = atoi(v.c_str());
        else if (k == "tts_stale_ms") s.staleMs = atoi(v.c_str());
        else if (k == "mood_voices") s.moodVoices = atoi(v.c_str()) != 0;
        else if (k == "language") s.stt.language = v;
        else if (k == "stt_hint") s.stt.hint = atoi(v.c_str()) != 0;
        else if (k == "stt_provider") s.stt.provider = v;
        else if (k == "stt_base_url") sttUrl = v;
        else if (k == "stt_api_key") sttKey = v;
        else if (k == "stt_model") s.stt.model = v;
        else if (k == "stt_path") s.stt.path = v;
        else if (k == "tts_provider") s.tts.provider = v;
        else if (k == "tts_base_url") ttsUrl = v;
        else if (k == "tts_api_key") ttsKey = v;
        else if (k == "tts_model") s.tts.model = v;
        else if (k == "tts_path") s.tts.path = v;
        else if (k == "tts_voice_male") s.tts.voiceMale = v;
        else if (k == "tts_voice_female") s.tts.voiceFemale = v;
        else if (k == "tts_body") s.tts.body = v;
        else if (k == "tts_library") s.tts.library = v;
    });
    if (!sharedUrl.empty()) s.stt.baseUrl = s.tts.baseUrl = sharedUrl;
    if (!sttUrl.empty()) s.stt.baseUrl = sttUrl;
    if (!ttsUrl.empty()) s.tts.baseUrl = ttsUrl;
    s.stt.apiKey = sttKey.empty() ? sharedKey : sttKey;
    s.tts.apiKey = ttsKey.empty() ? sharedKey : ttsKey;
    s.stt.timeoutMs = s.tts.timeoutMs = timeout;
    // Per-voice names for a provider that has voices of its own: "<voice hash> <name>" per line.
    std::istringstream map(readFile(g_dir + L"\\ViceVersa.voicemap.txt"));
    for (std::string line; std::getline(map, line);) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        size_t sp = line.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        g_voiceMap[static_cast<uint32_t>(strtoul(line.substr(0, sp).c_str(), nullptr, 16))] = trim(line.substr(sp));
    }
}

std::string lowerOf(std::string v) {
    for (auto& c : v) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return v;
}


// A voice reference for the model to clone, as it goes with a line: the recording in base64, and its words.
struct Reference {
    std::string b64, text;
};

// ViceVersa.refs\<voice hash>.wav with its words in the .txt beside it (or the same in refs\story), else default_male /
// default_female. Null when there is none (the model then speaks in its own voice). The last few are kept: a scene sends
// the same one with every line, and reading and encoding a clip of up to 5 MB each time would hold up the frame.
const Reference* referenceFor(uint32_t voice, bool male) {
    static std::map<std::string, Reference> cache;  // by the file's name; a missing file is kept too (empty), looked for once
    const std::wstring dir = g_dir + L"\\ViceVersa.refs\\";
    auto load = [&](const std::string& base) -> const Reference* {
        auto it = cache.find(base);
        if (it == cache.end()) {
            if (cache.size() >= 12) cache.clear();
            Reference r;
            const std::wstring w(base.begin(), base.end());
            const std::string wav = readFile(dir + w + L".wav");
            if (!wav.empty() && wav.size() < 5u * 1024 * 1024) {
                r.b64 = speechapi::base64(wav);
                r.text = readFile(dir + w + L".txt");
                while (!r.text.empty() && (r.text.back() == '\n' || r.text.back() == '\r' || r.text.back() == ' ')) r.text.pop_back();
            }
            it = cache.emplace(base, std::move(r)).first;
        }
        return it->second.b64.empty() ? nullptr : &it->second;
    };
    if (voice) {
        char name[32];
        snprintf(name, sizeof(name), "%08x", voice);
        if (const Reference* r = load(name)) return r;
        if (const Reference* r = load(std::string("story\\") + name)) return r;  // a voice of the game's conversations (make_story_refs.py)
    }
    return load(male ? "default_male" : "default_female");
}

// A voice of the game's own conversations has a clip in ViceVersa.refs\story (a mission's or a street encounter's person,
// whose voice the ambient index lacks): the server's library never holds it, so the clip goes with each line.
bool storyClip(uint32_t voice) {
    static std::unordered_map<uint32_t, bool> known;
    auto it = known.find(voice);
    if (it != known.end()) return it->second;
    char hex[16];
    snprintf(hex, sizeof(hex), "%08x", voice);
    const std::wstring w(hex, hex + strlen(hex));
    const bool has = voice && GetFileAttributesW((g_dir + L"\\ViceVersa.refs\\story\\" + w + L".wav").c_str()) != INVALID_FILE_ATTRIBUTES;
    known[voice] = has;
    return has;
}

bool libraryWanted() { return lowerOf(g_settings.tts.provider) == "audiocpp" && lowerOf(g_settings.tts.library) != "off"; }

// The server keeps voices by name. One that answered with an empty list (the LuxTTS server, scripts/luxtts-server.py) has no
// library at all: every line carries its voice's reference recording, as with tts_library=off.
bool libraryInUse() { return libraryWanted() && g_libraryKnown && !g_library.empty(); }

// What a line of `voice` (a hash; 0: none) is said with, for the text-to-speech provider in use.
speechapi::Voice voiceFor(uint32_t voice, bool male) {
    speechapi::Voice v;
    v.male = male;
    std::string provider = lowerOf(g_settings.tts.provider);
    char hex[16];
    snprintf(hex, sizeof(hex), "%08x", voice);
    if (provider == "audiocpp") {
        // The server's voice library: the voice by its name (nothing to send), else the gender's default there.
        bool ask = libraryWanted() && (g_libraryKnown || lowerOf(g_settings.tts.library) == "on");
        if (ask && !(voice && !g_library.count(hex) && storyClip(voice))) {
            const char* dflt = male ? "default_male" : "default_female";
            bool known = g_libraryKnown;
            if (voice && (!known || g_library.count(hex))) return v.name = hex, v;
            if (!known || g_library.count(dflt)) return v.name = dflt, v;
        }
        if (const Reference* r = referenceFor(voice, male)) v.refB64 = r->b64, v.refText = r->text;
        return v;
    }
    auto it = g_voiceMap.find(voice);
    v.name = it != g_voiceMap.end() ? it->second : male ? g_settings.tts.voiceMale : g_settings.tts.voiceFemale;
    if (provider == "custom" && g_settings.tts.body.find("{ref_b64}") != std::string::npos)
        if (const Reference* r = referenceFor(voice, male)) v.refB64 = r->b64, v.refText = r->text;
    return v;
}

// mood_voices=1: the voice's clip of the manner `mood` is spoken in, else of the nearest manner it has (dlg::moodClips),
// sent along with the line in place of its usual reference. A server's library holds one clip per voice
// (start-voice-server.ps1 reads ViceVersa.refs and not its moods folder), so the clip always goes inline. Nothing changes
// for a voice with no clip near that mood, or a provider that takes no reference (openai's named voices).
void withMood(speechapi::Voice& v, uint32_t voice, const std::string& mood) {
    if (!g_settings.moodVoices || !voice || mood.empty()) return;
    const std::string provider = lowerOf(g_settings.tts.provider);
    if (provider != "audiocpp" && !(provider == "custom" && g_settings.tts.body.find("{ref_b64}") != std::string::npos)) return;
    char key[64];
    snprintf(key, sizeof(key), "%08x.%s", voice, mood.c_str());
    struct Clip {
        std::string b64, text, manner;
    };
    static std::unordered_map<std::string, Clip> cache;  // a miss is kept too (empty), so missing files are looked for once
    auto it = cache.find(key);
    if (it == cache.end()) {
        if (cache.size() > 64) cache.clear();
        Clip c;
        const std::wstring dir = g_dir + L"\\ViceVersa.refs\\moods\\";
        for (const char* const* m = dlg::moodClips(mood); *m && c.b64.empty(); m++) {
            char base[48];
            snprintf(base, sizeof(base), "%08x.%s", voice, *m);
            const std::wstring w(base, base + strlen(base));
            const std::string wav = readFile(dir + w + L".wav");
            if (wav.empty() || wav.size() >= 5u * 1024 * 1024) continue;
            c.b64 = speechapi::base64(wav), c.manner = *m;
            c.text = trim(readFile(dir + w + L".txt"));
        }
        static std::set<std::string> told;
        if (told.insert(key).second) {
            if (c.b64.empty()) logf("voice: %08x in mood %s: no clip near that mood, its usual reference", voice, mood.c_str());
            else logf("voice: %08x in mood %s: its own takes said %s%s", voice, mood.c_str(), c.manner.c_str(), c.manner == mood ? "" : " (the nearest it has)");
        }
        it = cache.emplace(key, std::move(c)).first;
    }
    if (it->second.b64.empty()) return;
    v.name.clear();
    v.refB64 = it->second.b64, v.refText = it->second.text;
}

llm::Channel* openChannel(llm::Channel*& ch, const std::string& baseUrl, const std::string& apiKey, int timeoutMs) {
    if (!ch) {
        ch = new llm::Channel;
        llm::registerChannel(ch);
    }
    llm::Server srv;
    srv.baseUrl = baseUrl;
    srv.headers = speechapi::headers(apiKey);
    ch->configure(srv, timeoutMs);
    static std::set<std::string> warned;
    if (!apiKey.empty() && llm::inClear(baseUrl) && warned.insert(baseUrl).second)
        logf("voice: warning: the API key goes to %s unencrypted (http://), readable on the network between: use https://",
             baseUrl.c_str());
    return ch;
}

void configureNet() {
    openChannel(g_stt, g_settings.stt.baseUrl, g_settings.stt.apiKey, g_settings.stt.timeoutMs);
    openChannel(g_tts, g_settings.tts.baseUrl, g_settings.tts.apiKey, g_settings.tts.timeoutMs);
    openChannel(g_tts2, g_settings.tts.baseUrl, g_settings.tts.apiKey, g_settings.tts.timeoutMs);
}

llm::Channel* otherTts(const llm::Channel* ch) { return ch == g_tts ? g_tts2 : g_tts; }

uint64_t send(Pending p, const speechapi::Request& rq, ULONGLONG now) {
    p.path = rq.path, p.body = rq.body, p.contentType = rq.contentType, p.sentAt = now;
    if (!p.firstSentAt) p.firstSentAt = now;
    if (p.ch == g_tts && g_tts->busy() && !g_tts2->busy()) p.ch = g_tts2;  // a stalled connection must not hold the next line
    uint64_t id = p.ch->post(p.path, p.body, p.contentType);
    g_pending[key(p.ch, id)] = std::move(p);
    return id;
}

void sendRecording(const std::string& wav, double ms, ULONGLONG now) {
    Pending p;
    p.kind = Pending::Stt, p.ch = g_stt, p.audioMs = ms;
    uint64_t id = send(p, speechapi::sttRequest(g_settings.stt, wav, "----swvox" + std::to_string(now), g_hint), now);
    (void)id;
}

void onStt(const Pending& p, const llm::Result& r, ULONGLONG) {
    std::string text, err;
    if (!r.ok || r.status != 200) {
        g_problem = !r.ok ? r.error : "speech-to-text: HTTP " + std::to_string(r.status) + " " + r.body.substr(0, 120);
        logf("voice: transcription failed (%s)", g_problem.c_str());
        return;
    }
    if (!speechapi::sttReply(r.body, text, err)) {
        g_problem = "speech-to-text: " + err;
        logf("voice: transcription failed (%s)", g_problem.c_str());
        return;
    }
    logf("voice: heard \"%s\" (%.1f s of speech understood in %.0f ms)", text.c_str(), p.audioMs / 1000, r.ms);
    if (text.empty()) {
        g_problem = "nothing understood";
        return;
    }
    Heard h;
    h.text = text, h.ms = p.audioMs, h.sttMs = r.ms;
    g_heard.push_back(h);
}

// The speech of piece `seq` came back (or failed): kept until its turn, then played right after the piece before.
void onTts(const Pending& p, const llm::Result& r) {
    Done d;
    d.who = p.who, d.text = p.text, d.color = p.color, d.ms = r.ms;
    std::string err;
    if (!r.ok || r.status != 200) {
        d.why = !r.ok ? r.error : "HTTP " + std::to_string(r.status) + " " + r.body.substr(0, 160);
    } else if (speechapi::ttsReply(r.body, d.wav, err)) {
        d.ok = true;
    } else {
        d.why = err;
    }
    if (p.seq >= g_seqPlay) g_done[p.seq] = std::move(d);  // else you talked over it: dropped
}

void showSub(const std::string& who, const std::string& text, ULONGLONG at, ULONGLONG now, ULONGLONG dur, uint32_t color) {
    if (at <= now + 30) subtitle::say(who, text, now, dur, color);
    else g_subs.push_back({at, who, text, dur, color});
}

void playReady(ULONGLONG now) {
    for (auto it = g_done.find(g_seqPlay); it != g_done.end(); it = g_done.find(g_seqPlay)) {
        Done d = std::move(it->second);
        g_done.erase(it);
        g_seqPlay++;
        if (d.silent) {
            logf("voice: speech for \"%s\" dropped (%s)", d.text.c_str(), d.why.c_str());
            continue;
        }
        ULONGLONG start = std::max(now, g_playingUntil > 150 ? g_playingUntil - 150 : 0);
        if (!d.ok) {
            logf("voice: speech for \"%s\" failed (%s): subtitle only", d.text.c_str(), d.why.c_str());
            showSub(d.who, d.text, start, now, 0, d.color);
            continue;
        }
        std::string err;
        double delay = 0;
        double ms = audio::play(d.wav, err, true, &delay);
        // A few milliseconds of audio is not speech: the server answered with an empty take (seen once in the 13:09
        // playtest: 889 ms, 0.0 s of audio, nothing heard). Say the words on screen instead of playing a click.
        if (ms <= 0 || ms < 150) {
            logf("voice: speech for \"%s\" %s: subtitle only", d.text.c_str(),
                 ms <= 0 ? err.c_str() : "came back empty (no audio)");
            showSub(d.who, d.text, start, now, 0, d.color);
            continue;
        }
        ULONGLONG at = now + static_cast<ULONGLONG>(delay);
        g_playingUntil = at + static_cast<ULONGLONG>(ms) + 150;
        showSub(d.who, d.text, at, now, static_cast<ULONGLONG>(ms) + 400, d.color);
        logf("voice: \"%s\" (made in %.0f ms, %.1f s of audio%s)", d.text.c_str(), d.ms, ms / 1000,
             delay > 60 ? ", after the piece before" : "");
    }
}

void askLibrary(ULONGLONG now) {
    g_libraryAskAt = now + 30000;
    Pending p;
    p.kind = Pending::Voices, p.ch = g_tts;
    uint64_t id = p.ch->get("/v1/audio/voices");
    g_pending[key(p.ch, id)] = p;
}

void onVoices(const llm::Result& r, ULONGLONG now) {
    if (!r.ok || r.status != 200) return;  // the server is not up (yet): asked again in a while
    for (auto& v : speechapi::parseVoices(r.body)) g_library.insert(v);
    g_libraryKnown = true;
    if (g_library.empty()) logf("voice: the server has no voice library: each line is sent with its voice's recording (ViceVersa.refs)");
    else logf("voice: the server's voice library has %zu voices", g_library.size());
    if (g_settings.warmUp && !g_warmed && g_settings.ttsOn) {  // one short line, unheard: the model's first request is slow
        g_warmed = true;
        Pending p;
        p.kind = Pending::Warm, p.ch = g_tts;
        send(p, speechapi::ttsRequest(g_settings.tts, "Hello there.", voiceFor(0, true)), now);
    }
}
}  // namespace

void load() {
    if (g_loaded) return;
    g_loaded = true;
    loadIni();
    if (!g_settings.enabled) {
        logf("voice: off (ViceVersa.voice.ini has enabled=0)");
        return;
    }
    std::string problem = speechapi::check(g_settings.stt, g_settings.tts);
    if (!problem.empty()) {
        logf("voice: off (ViceVersa.voice.ini: %s)", problem.c_str());
        g_settings.enabled = false;
        return;
    }
    configureNet();
    audio::start(g_settings.volume);
    logf("voice: speech-to-text %s (model %s), text-to-speech %s (model %s) at %s", g_settings.stt.provider.c_str(),
         g_settings.stt.model.c_str(), g_settings.tts.provider.c_str(), g_settings.tts.model.c_str(), g_settings.tts.baseUrl.c_str());
}

bool ready() { return g_settings.enabled && g_tts && audio::ready(); }
bool canSpeak() { return g_settings.enabled && g_settings.ttsOn && g_tts; }

// A free line in a voice the stack cannot clone comes out in the default voice: another person. Cloning providers are
// held to the voice's own reference (the server's library entry, else ViceVersa.refs\<hash>.wav); a provider without
// cloning says every NPC in the same voice anyway, as configured, so nothing is gained by refusing there.
bool canVoice(uint32_t voice, bool male) {
    (void)male;  // the reference is found by the voice's hash, whatever its sex
    if (!voice) return false;
    std::string provider = lowerOf(g_settings.tts.provider);
    if (provider != "audiocpp") return true;
    char hex[16];
    snprintf(hex, sizeof(hex), "%08x", voice);
    if (storyClip(voice)) return true;  // sent with each line, library or not
    if (libraryInUse()) return g_library.count(hex) > 0;
    const std::wstring name(hex, hex + strlen(hex));
    WIN32_FILE_ATTRIBUTE_DATA a;  // a non-empty file is enough: it is read when a line is sent (referenceFor)
    return GetFileAttributesExW((g_dir + L"\\ViceVersa.refs\\" + name + L".wav").c_str(), GetFileExInfoStandard, &a) &&
           !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (a.nFileSizeLow || a.nFileSizeHigh);
}

void setHint(const std::string& names) { g_hint = names; }
void talkDown() { g_down = true; }
void talkUp() { g_up = true; }
bool talking() { return audio::recording(); }

namespace {

// The microphone: opened while the talk button is held (what plays stops: you talk over it), sent to the speech server when
// it is let go, unless it was too short or silent. Twenty seconds at most.
void pushToTalk(ULONGLONG now) {
    bool down = g_down.exchange(false), up = g_up.exchange(false);
    if (down && g_settings.micOn && !audio::recording()) {
        if (!audio::ready()) {
            g_problem = "the audio is not open yet";
        } else if (audio::beginRecording()) {
            g_recStart = now;
            audio::stopPlaying();  // you talk over it: the NPC stops, and what was still being made is dropped
            g_done.clear(), g_subs.clear(), g_seqPlay = g_seqNext, g_playingUntil = 0;
        } else {
            g_problem = "the microphone did not open";
        }
    }
    if (audio::recording() && (up || now - g_recStart > 20000)) {
        std::string wav, err;
        double ms = 0;
        float peak = 0;
        if (!audio::endRecording(wav, ms, peak, err)) {
            g_problem = err;
        } else if (ms < g_settings.minMs) {
            g_problem = "too short";
            logf("voice: %.0f ms of microphone dropped (too short)", ms);
        } else if (peak < 0.004f) {
            g_problem = "nothing heard on the microphone";
            logf("voice: %.1f s of microphone dropped (silent, peak %.4f)", ms / 1000, static_cast<double>(peak));
        } else {
            sendRecording(wav, ms, now);
        }
    }
}

// The servers' answers, each to what asked for it. A request whose connection was cut as it went (WinHTTP 12030/12031,
// or any other failure of the exchange) is sent once more; a line goes on the other connection, as the one that cut it
// may be the one that stalls.
void takeAnswers(ULONGLONG now) {
    for (llm::Channel* ch : {g_stt, g_tts, g_tts2}) {
        llm::Result r;
        while (ch->take(r)) {
            auto it = g_pending.find(key(ch, r.id));
            if (it == g_pending.end()) continue;
            Pending p = std::move(it->second);
            g_pending.erase(it);
            const bool cut = r.error.rfind("the request failed", 0) == 0 || r.error.find("(1203") != std::string::npos;
            if (p.kind == Pending::Tts && (p.seq < g_seqPlay || g_done.count(p.seq))) continue;  // the other connection was first
            if (p.kind == Pending::Tts && !r.ok) {  // a sibling (the hedge) may still bring it
                bool sibling = false;
                for (auto& kv : g_pending) sibling = sibling || (kv.second.kind == Pending::Tts && kv.second.seq == p.seq);
                if (sibling) continue;
            }
            if (!r.ok && !p.retried && cut && p.kind != Pending::Voices) {
                p.retried = true;
                logf("voice: request cut (%s), sending it again", r.error.c_str());
                llm::Channel* to = p.kind == Pending::Tts ? otherTts(ch) : ch;
                p.ch = to, p.sentAt = now;
                const uint64_t id = to->post(p.path, p.body, p.contentType);
                g_pending[key(to, id)] = std::move(p);
                continue;
            }
            if (p.kind == Pending::Stt) onStt(p, r, now);
            else if (p.kind == Pending::Tts) onTts(p, r);
            else if (p.kind == Pending::Voices) onVoices(r, now);
            else if (!(r.ok && r.status == 200)) logf("voice: the speech model is not answering (%.0f ms)", r.ms);
        }
    }
}

// How long ago `t` was. speak() stamps a line with the clock of the moment, which can be later than this frame's `now`:
// unguarded, the difference wrapped to 2^64 ms, so a line asked for this very frame was "asked for 18446744073709551 s
// ago", dropped as stale the moment a second piece queued behind it, and asked for again.
ULONGLONG since(ULONGLONG now, ULONGLONG t) { return now > t ? now - t : 0; }

// tts_hedge_ms: a line still not back is asked again on the other connection, and the first to answer wins. Only when it
// is the one line in flight: a server with a queue of lines is slow because it is busy, not because a connection stalled,
// and asking it again only doubles its work (measured: 20-30 s a line).
void hedgeSlowLine(ULONGLONG now, const std::set<uint64_t>& inFlight) {
    if (g_settings.hedgeMs <= 0 || inFlight.size() > 1) return;
    std::vector<Pending> again;
    for (auto& kv : g_pending) {
        Pending& p = kv.second;
        if (p.kind == Pending::Tts && !p.hedged && since(now, p.sentAt) > static_cast<ULONGLONG>(g_settings.hedgeMs)) {
            p.hedged = true;
            again.push_back(p);
        }
    }
    for (Pending p : again) {
        logf("voice: speech for \"%s\" not back after %d ms, asking again on a second connection", p.text.c_str(), g_settings.hedgeMs);
        p.ch = otherTts(p.ch), p.hedged = true, p.retried = true, p.sentAt = now;
        uint64_t id = p.ch->post(p.path, p.body, p.contentType);
        g_pending[key(p.ch, id)] = std::move(p);
    }
}

// tts_stale_ms: a line asked for long ago, with a later one behind it, is dropped: the moment has passed (the voice server
// is behind), and the lines after it are not kept waiting for it. The newest line is always waited for.
void dropStaleLines(ULONGLONG now, const std::set<uint64_t>& inFlight) {
    if (g_settings.staleMs <= 0 || inFlight.size() + g_done.size() <= 1) return;
    uint64_t newest = 0;
    for (uint64_t s : inFlight) newest = std::max(newest, s);
    if (!g_done.empty()) newest = std::max(newest, g_done.rbegin()->first);
    std::vector<std::pair<uint64_t, Pending>> old;
    for (auto& kv : g_pending)
        if (kv.second.kind == Pending::Tts && kv.second.seq < newest && !g_done.count(kv.second.seq) &&
            since(now, kv.second.firstSentAt) > static_cast<ULONGLONG>(g_settings.staleMs))
            old.emplace_back(kv.first, kv.second);
    for (auto& o : old) {
        const uint64_t seq = o.second.seq;
        if (g_done.count(seq)) continue;
        for (auto it = g_pending.begin(); it != g_pending.end();)
            it = (it->second.kind == Pending::Tts && it->second.seq == seq) ? g_pending.erase(it) : std::next(it);
        Done d;
        d.who = o.second.who, d.text = o.second.text, d.color = o.second.color, d.silent = true;
        d.why = "asked for " + std::to_string(since(now, o.second.firstSentAt) / 1000) + " s ago and a later line is waiting";
        g_done[seq] = std::move(d);
    }
}

// The subtitles of lines that start later (queued behind the one playing), when their time comes.
void showQueuedSubtitles(ULONGLONG now) {
    while (!g_subs.empty() && g_subs.front().at <= now + 30) {
        Sub u = std::move(g_subs.front());
        g_subs.pop_front();
        subtitle::say(u.who, u.text, now, u.dur, u.color);
    }
}

}  // namespace

void tick(ULONGLONG now) {
    if (!g_settings.enabled || !g_tts) return;
    pushToTalk(now);
    takeAnswers(now);
    std::set<uint64_t> inFlight;  // the lines asked for and not back, by their place in what is said
    for (auto& kv : g_pending)
        if (kv.second.kind == Pending::Tts) inFlight.insert(kv.second.seq);
    hedgeSlowLine(now, inFlight);
    dropStaleLines(now, inFlight);
    playReady(now);
    showQueuedSubtitles(now);
    if (libraryWanted() && !g_libraryKnown && now >= g_libraryAskAt) {  // the server may come up after the game
        bool asking = false;
        for (auto& kv : g_pending) asking = asking || kv.second.kind == Pending::Voices;
        if (!asking) askLibrary(now);
    }
    if (audio::recording()) {  // the one thing on screen: you must know when the microphone is open
        drawRect(0.43f, 0.742f, 0.14f, 0.032f, 0x0B0E14B0);
        drawText("\xE2\x97\x8F Listening", 0.445f, 0.747f, 0.020f, 0xFF6060FFu, 0);
    }
}

bool transcribeFile(const std::wstring& path) {
    if (!g_settings.enabled || !g_stt) return false;
    std::string wav = readFile(path);
    if (wav.size() < 44) return false;
    sendRecording(wav, 1000.0 * static_cast<double>(wav.size() - 44) / 32000.0, GetTickCount64());
    return true;
}

void inject(const std::string& words) {
    Heard h;
    h.text = words;
    g_heard.push_back(h);
}

bool takeHeard(Heard& h) {
    if (g_heard.empty()) return false;
    h = std::move(g_heard.front());
    g_heard.pop_front();
    return true;
}

std::string takeProblem() {
    std::string p;
    p.swap(g_problem);
    return p;
}

bool speak(const std::string& who, const std::string& text, uint32_t voice, bool male, uint32_t whoColor, const std::string& mood) {
    if (!canSpeak() || text.empty()) return false;
    speechapi::Voice v = voiceFor(voice, male);
    withMood(v, voice, mood);
    Pending p;
    p.kind = Pending::Tts, p.ch = g_tts, p.who = who, p.text = text, p.color = whoColor, p.seq = g_seqNext++;
    uint64_t id = send(p, speechapi::ttsRequest(g_settings.tts, text, v), GetTickCount64());
    (void)id;
    return true;
}

void setSpeaker(const Entity& e) { g_speaker = e; }

bool audibleFor(const Entity& e, ULONGLONG now, ULONGLONG& endsInMs) {
    if (!e.valid() || e != g_speaker || !audio::playing()) return false;
    endsInMs = g_playingUntil > now ? g_playingUntil - now : 0;
    return true;
}

bool speaking() {
    if (!g_settings.enabled) return false;
    for (auto& kv : g_pending)
        if (kv.second.kind == Pending::Tts && kv.second.seq >= g_seqPlay) return true;
    return !g_done.empty() || GetTickCount64() < g_playingUntil;
}

}  // namespace vox
