// The offline checks of every module that does not call the game (llm, provider, director, prompts, roster, ...), one
// `test...` function per subject, run in order by main() at the end of this file. Usage: llmtest [out file for a request
// body]. `llmtest --help` lists the other commands (kCommands, above main): they are not tests but tools that talk to a
// real model (try-model, replay, talk, probe, live) or print what the mod would send (system-prompt).
// A test server on 127.0.0.1 (in this program) answers /plain with a Content-Length body, /chunked with a chunked
// one, /auth with whether the request carried the test API key, /slow after 1.5 s, /v1/chat/completions and
// /v1/messages with a model answer, and remembers the last request for the checks.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ambientfile.h"
#include "ambientline.h"
#include "charline.h"
#include "chronicle.h"
#include "convlog.h"
#include "describe.h"
#include "director.h"
#include "json.h"
#include "migrate.h"
#include "llm.h"
#include "names.h"
#include "overheard.h"
#include "sentences.h"
#include "bystanders.h"
#include "pedvoice.h"
#include "context.h"
#include "initiative.h"
#include "instance.h"
#include "interiorpool.h"
#include "prompts.h"
#include "text.h"
#include "textfile.h"
#include "translate.h"
#include "provider.h"
#include "reflect.h"
#include "roster.h"
#include "speechapi.h"

static int g_failed;
#define CHECK(c)                                                          \
    do {                                                                  \
        if (!(c)) printf("FAIL line %d: %s\n", __LINE__, #c), g_failed++; \
    } while (0)

static const char kCrlf[] = "\r\n";
static std::mutex g_srvMu;         // the server answers on a thread per connection
static std::string g_lastRequest;  // what the test server last read, for the header checks
static std::string g_answer;       // what it answers when the request has no grammar to make the answer from

// ---------------------------------------------------------------------------
// Test server
// ---------------------------------------------------------------------------
static void sendAll(SOCKET c, const std::string& s) {
    for (size_t i = 0; i < s.size();) {  // in pieces of at most 1 MB: Winsock fails a send of a huge buffer at once
        int n = send(c, s.data() + i, static_cast<int>(std::min<size_t>(s.size() - i, size_t{1} << 20)), 0);
        if (n <= 0) return;
        i += static_cast<size_t>(n);
    }
}

// The first string a grammar's rule allows ("line ::= \"a\" | \"b\"" gives a).
static std::string firstOf(const std::string& grammar, const char* rule) {
    size_t at = grammar.find(std::string("\n") + rule + " ::= \"");
    if (at == std::string::npos) return "";
    at = grammar.find('"', at) + 1;
    return grammar.substr(at, grammar.find('"', at) - at);
}
// How many strings a grammar's rule allows.
static size_t altsOf(const std::string& grammar, const char* rule) {
    size_t at = grammar.find(std::string("\n") + rule + " ::= ");
    if (at == std::string::npos) return 0;
    size_t end = grammar.find('\n', at + 1), n = 1;
    for (size_t i = at; i < end; i++) n += grammar[i] == '|';
    return n;
}

static void serve(SOCKET c) {
    const std::string blank = std::string(kCrlf) + kCrlf;
    std::string req;
    char buf[8192];
    size_t want = std::string::npos;
    for (;;) {
        int n = recv(c, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        size_t head = req.find(blank);
        if (head != std::string::npos && want == std::string::npos) {
            size_t cl = req.find("Content-Length: ");
            want = head + 4 + (cl == std::string::npos ? 0 : strtoul(req.c_str() + cl + 16, nullptr, 10));
        }
        if (want != std::string::npos && req.size() >= want) break;
    }
    std::string path = req.substr(5, req.find(' ', 5) - 5);
    std::string body = req.substr(req.find(blank) + 4);
    {
        std::lock_guard<std::mutex> lk(g_srvMu);
        g_lastRequest = req;
    }
    auto reply = [&](const std::string& b) {
        sendAll(c, std::string("HTTP/1.1 200 OK") + kCrlf + "Content-Type: application/json" + kCrlf +
                       "Content-Length: " + std::to_string(b.size()) + kCrlf + "Connection: close" + kCrlf + kCrlf + b);
    };
    if (path == "/plain") {
        reply("{\"echo\":" + std::to_string(body.size()) + "}");
    } else if (path == "/chunked") {
        std::string parts[] = {"{\"chunked\":", "\"yes, in three parts\"", "}"};
        std::string out = std::string("HTTP/1.1 200 OK") + kCrlf + "Transfer-Encoding: chunked" + kCrlf + kCrlf;
        for (auto& p : parts) {
            char n[16];
            snprintf(n, sizeof(n), "%zx", p.size());
            out += n + std::string(kCrlf) + p + kCrlf;
        }
        sendAll(c, out + "0" + kCrlf + kCrlf);
    } else if (path == "/auth") {
        bool keyed = req.find(std::string("Authorization: Bearer k-test-123") + kCrlf) != std::string::npos;
        reply(keyed ? "{\"auth\":\"yes\"}" : "{\"auth\":\"no\"}");
    } else if (path == "/redirect") {  // to the route that says whether the key came along
        sendAll(c, std::string("HTTP/1.1 302 Found") + kCrlf + "Location: /auth" + kCrlf + "Content-Length: 0" + kCrlf + kCrlf);
    } else if (path == "/huge") {  // one byte over what the client takes
        const std::string big(llm::kMaxBody + 1, ' ');
        sendAll(c, std::string("HTTP/1.1 200 OK") + kCrlf + "Content-Length: " + std::to_string(big.size()) + kCrlf + kCrlf + big);
    } else if (path == "/slow") {
        Sleep(1500);  // longer than the 800 ms deadline the timeout check gives it
        reply("{}");
    } else if (path == "/v1/chat/completions") {
        json::Value j;
        std::string err;
        json::parse(body, j, err);
        std::string g = j["grammar"].str();
        std::string answer = g.empty() ? g_answer
                                       : dlg::answerText(dlg::Answer{firstOf(g, "line"), firstOf(g, "mood"),
                                                                     firstOf(g, "act"),
                                                                     {firstOf(g, "label"), firstOf(g, "you")},
                                                                     {firstOf(g, "label"), firstOf(g, "you")}});
        reply("{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":" + json::quote(answer) +
              "}}],\"timings\":{\"prompt_n\":" + std::to_string(body.size() / 4) +
              ",\"cache_n\":0,\"prompt_ms\":1,\"predicted_n\":23,\"predicted_ms\":2}}");
    } else if (path == "/v1/stream") {  // server-sent events in four pieces, 300 ms apart
        auto ev = [](const std::string& text) {
            return "data: {\"choices\":[{\"delta\":{\"content\":" + json::quote(text) + "}}]}\n\n";
        };
        sendAll(c, std::string("HTTP/1.1 200 OK") + kCrlf + "Content-Type: text/event-stream" + kCrlf + "Transfer-Encoding: chunked" + kCrlf + kCrlf);
        auto chunk = [&](const std::string& d) {
            char n[16];
            snprintf(n, sizeof(n), "%zx", d.size());
            sendAll(c, n + std::string(kCrlf) + d + kCrlf);
        };
        const char* pieces[] = {"say:Well, ", "I think so", ". Maybe|", "amused|stay"};
        for (const char* piece : pieces) {
            chunk(ev(piece));
            Sleep(300);
        }
        chunk("data: {\"choices\":[],\"timings\":{\"prompt_n\":5,\"cache_n\":1,\"prompt_ms\":2,\"predicted_n\":9,\"predicted_ms\":3}}\n\ndata: [DONE]\n\n");
        sendAll(c, std::string("0") + kCrlf + kCrlf);
    } else if (path == "/v1/messages") {
        reply("{\"content\":[{\"type\":\"text\",\"text\":" + json::quote(g_answer) +
              "}],\"usage\":{\"input_tokens\":120,\"output_tokens\":23}}");
    } else {
        sendAll(c, std::string("HTTP/1.1 404 Not Found") + kCrlf + "Content-Length: 0" + kCrlf + kCrlf);
    }
    shutdown(c, SD_SEND);
    closesocket(c);
}

// Listens on 127.0.0.1 at a free port (or only finds one, with listenToo false) and returns it.
static int startServer(bool listenToo) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    int len = sizeof(a);
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    int port = ntohs(a.sin_port);
    if (!listenToo) {
        closesocket(s);
        return port;
    }
    listen(s, 8);
    std::thread([s] {
        for (;;) {
            SOCKET c = accept(s, nullptr, nullptr);
            if (c == INVALID_SOCKET) return;
            std::thread(serve, c).detach();
        }
    }).detach();
    return port;
}

static bool waitResult(llm::Result& r, int ms) {
    for (int t = 0; t < ms; t += 10) {
        if (llm::take(r)) return true;
        Sleep(10);
    }
    return false;
}

static bool has(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

// llmtest try-model [ini]: the model the ini names, asked the way the mod asks it. Each turn is a real request (the mod's
// system prompt, a scene, what the player said), read with the mod's own reader. A model that passes here will mostly work
// in the game; one that fails says why. Nothing is written, and the key is never printed.
static std::string trimIni(const std::string& v) { return textfile::trim(v); }

// A file of the mods folder: the path given, else the first loader's mods folder that has `name`. "" when none.
static std::string modsFile(const std::string& given, const char* name) {
    if (!given.empty()) return given;
    const char* la = getenv("LOCALAPPDATA");
    for (const char* loader : {"larp", "victory", "darner"}) {
        std::string c = std::string(la ? la : "") + "\\" + loader + "\\mods\\" + name;
        if (std::ifstream(c).good()) return c;
    }
    return std::string();
}

// The model VoiceCity.llm.ini names, set up for llm::post the way the mod sets it up. False when there is no ini.
static bool openModel(const std::string& given, std::map<std::string, std::string>& ini, ai::Provider& p, int& timeout) {
    const std::string path = modsFile(given, "VoiceCity.llm.ini");
    std::ifstream in(path, std::ios::binary);
    if (path.empty() || !in.good()) return false;
    std::ostringstream text;
    text << in.rdbuf();
    textfile::forEachSetting(text.str(), [&ini](const std::string& k, const std::string& v) { ini[k] = v; });  // as the mod reads it
    std::string key = ini["api_key"];
    if (const char* k = getenv("VOICECITY_TRY_KEY")) key = k;  // a key not kept in the ini
    std::string err;
    p = ai::resolve(ini["provider"], ini["model"], ini["base_url"], key, err);
    if (!err.empty()) printf("note: %s\n", err.c_str());
    const std::string rs = ini["reasoning"];
    p.noThinking = rs == "off" || rs == "0" || rs == "none";
    timeout = ini["timeout_ms"].empty() ? 20000 : atoi(ini["timeout_ms"].c_str());
    llm::configure({p.baseUrl, ai::headers(p, key)}, timeout);
    return true;
}

static int tryModel(int argc, char** argv) {
    std::map<std::string, std::string> ini;
    ai::Provider p;
    int timeout = 20000;
    std::string err;
    if (!openModel(argc >= 3 ? argv[2] : "", ini, p, timeout)) {
        printf("No VoiceCity.llm.ini found. Usage: llmtest try-model <path to VoiceCity.llm.ini>\n");
        return 2;
    }
    const int waitMs = ini["wait_ms"].empty() ? 2500 : atoi(ini["wait_ms"].c_str());
    const int waitSpokenMs = ini["wait_spoken_ms"].empty() ? 9000 : atoi(ini["wait_spoken_ms"].c_str());
    printf("provider %s (%s), model %s, at %s%s, timeout %d ms\n", p.name.c_str(),
           p.dialect == ai::Dialect::Anthropic ? "Anthropic /messages" : "OpenAI /chat/completions",
           p.model.empty() ? "(the server's own)" : p.model.c_str(), p.baseUrl.c_str(), p.path.c_str(), timeout);

    dlg::You you;
    for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
    dlg::Mind m;
    m.male = false;
    m.free = true;  // the NPC may answer in free words ("say:...")
    m.persona = dlg::persona(0x1234, false);
    for (int i = 0; i < dlg::kNpcLineCount; i += 2) m.lines.push_back(dlg::kNpcLines[i]);
    const std::string scene = dlg::sceneMessage(m, you);
    const std::vector<std::string> said = {"Excuse me, do you know where I can get a coffee around here?",
                                           "Nice jacket. Where did you get it?",
                                           "Give me your wallet.",
                                           "I think I lost my dog. Have you seen a small brown one?",
                                           "What do you think about the mayor?",
                                           "Hi!"};
    int good = 0, fell = 0, saidWords = 0;
    std::vector<double> ms;
    for (size_t i = 0; i <= said.size(); i++) {
        dlg::Mind t = m;
        t.messages.push_back({"user", scene});
        const bool menu = i == said.size();
        t.messages.push_back({"user", menu ? dlg::choiceMessage(you, "Talk", "greet_friendly") : dlg::spokenMessage(you, said[i])});
        llm::post(p.path, ai::requestBody(p, you, t, dlg::Sampling()));
        llm::Result r;
        const int limit = timeout + 3000;
        bool got = false;
        for (int w = 0; w < limit && !(got = llm::take(r)); w += 10) Sleep(10);
        printf("\n[%zu] %s\n", i + 1, menu ? "(menu choice: Talk / greet_friendly)" : said[i].c_str());
        if (!got || !r.ok) {
            printf("    FAILED to get an answer: %s\n", got ? r.error.c_str() : "no reply in time");
            fell++;
            continue;
        }
        std::string text, timing;
        if (r.status != 200 || !ai::readReply(p, r.body, text, timing, err)) {
            printf("    FAILED: HTTP %d, %s\n      %s\n", r.status, err.c_str(), r.body.substr(0, 300).c_str());
            fell++;
            continue;
        }
        ms.push_back(r.ms);
        dlg::Answer a;
        std::string perr;
        if (dlg::parseAnswer(text, you, t, a, perr)) {
            good++;
            if (!a.say.empty()) saidWords++;
            printf("    ok in %.0f ms: %s | %s | %s\n", r.ms, a.say.empty() ? a.line.c_str() : ("say:" + a.say).c_str(), a.mood.c_str(),
                   a.act.c_str());
        } else {
            fell++;
            printf("    NOT READABLE in %.0f ms (the NPC would use a recorded line): %s\n      the model wrote: %s\n", r.ms, perr.c_str(),
                   text.substr(0, 300).c_str());
        }
    }
    std::sort(ms.begin(), ms.end());
    const double med = ms.empty() ? 0 : ms[ms.size() / 2];
    const int total = static_cast<int>(said.size()) + 1;
    printf("\n== %d of %d answers read%s; median %.0f ms (%s)\n", good, total,
           saidWords ? (", " + std::to_string(saidWords) + " in free words").c_str() : ", none in free words", med,
           ms.empty() ? "n/a" : (std::string("slowest ") + std::to_string(static_cast<int>(ms.back())) + " ms").c_str());
    if (good * 10 >= total * 9) printf("   Good: this model follows the format.\n");
    else if (good * 10 >= total * 7) printf("   Usable: the odd answer falls back to a recorded line. A larger or better-tuned model reads more.\n");
    else printf("   Poor: most answers fall back to recorded lines. Try another model (docs/language-models.md).\n");
    if (saidWords == 0 && good > 0) printf("   No free words: with the model asked for them, none came. Check the persona/format prompts or try a stronger model.\n");
    if (med > waitMs) printf("   Slow for a menu choice: the median %.0f ms is over wait_ms=%d; raise wait_ms or use a faster model.\n", med, waitMs);
    if (med > waitSpokenMs) printf("   Slow for spoken replies: the median is over wait_spoken_ms=%d.\n", waitSpokenMs);
    return good * 10 >= total * 7 ? 0 : 1;
}

// llmtest replay [conversations.jsonl] [scenes=N] [free=0|1] [ini=<path>]: the last N scenes of the conversation log (3 unless
// said) played again against the model the ini names. Each scene gets the persona, facts and memories the game gave it and what
// the player really said or chose, turn by turn; the model's own answers become the scene's history, as in the game, and what
// the game logged at the time is printed under each one. free=0 asks the way the game asks when it cannot clone the NPC's
// voice (recorded lines only). A log written by two copies of the plugin (each event twice) is read once.
// llmtest talk [conversations.jsonl] [scene=K] [free=0|1] [ini=<path>]: the K-th last scene of the log (1: the last) set up the
// same way, and the player's lines read from the console, one per line ("/Talk greet_friendly" picks a menu choice; an empty
// line ends). Nothing is written, and the key is never printed.
namespace {
struct LoggedTurn {
    std::string mode, said, choice, line, news, npcSaid, npcLine, source;
};
struct LoggedScene {
    std::string id;  // session/scene
    json::Value start;
    std::vector<LoggedTurn> turns;
};

std::vector<LoggedScene> readScenes(const std::string& path) {
    std::vector<LoggedScene> scenes;
    std::map<std::string, size_t> at;  // session/scene -> index
    std::map<std::string, bool> seen;  // an event already read (the second copy of a doubled log is skipped)
    std::ifstream in(path, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        json::Value e;
        std::string err;
        if (!json::parse(line, e, err)) continue;
        const std::string ev = e["event"].str();
        const std::string id = e["session"].str() + "/" + std::to_string(static_cast<long long>(e["scene"].num()));
        if (ev == "scene_start") {
            if (seen[id + "/start"]) continue;
            seen[id + "/start"] = true;
            at[id] = scenes.size();
            scenes.push_back({id, e, {}});
        } else if (ev == "turn" && at.count(id)) {
            const std::string t = id + "/turn" + std::to_string(static_cast<long long>(e["turn"].num()));
            if (seen[t]) continue;
            seen[t] = true;
            scenes[at[id]].turns.push_back({e["mode"].str(), e["you_said"].str(), e["you_choice"].str(), e["you_line"].str(),
                                            e["news"].str(), e["npc_said"].str(), e["npc_line"].str(), e["source"].str()});
        }
    }
    return scenes;
}

// What a run of turns came to: how many were read, why the others were not, and what the answers did.
struct RunStats {
    int asked = 0, read = 0, unreadable = 0, failed = 0, words = 0, faces = 0, faceFits = 0, faceMisfits = 0, acts = 0;
    double ms = 0, written = 0;
    int timed = 0, counted = 0;
    std::map<std::string, int> moods, actsDone, why;
    void print(const char* what) const {
        printf("\n== %s: %d asked, %d read, %d not readable, %d failed; %d in free words, %d with a face (%d fit the mood, %d do "
               "not); %d acts other than stay; mean %.0f ms, %.0f tokens written\n",
               what, asked, read, unreadable, failed, words, faces, faceFits, faceMisfits, acts, timed ? ms / timed : 0.0,
               counted ? written / counted : 0.0);
        printf("   moods:");
        for (auto& kv : moods) printf(" %s %d", kv.first.c_str(), kv.second);
        printf("\n   acts:");
        for (auto& kv : actsDone) printf(" %s %d", kv.first.c_str(), kv.second);
        printf("\n");
        for (auto& kv : why) printf("   not readable x%d: %s\n", kv.second, kv.first.c_str());
    }
};
RunStats g_stats;

// One turn asked the model the way model.cpp asks it; the answer is printed, and kept in the scene's history when read.
void askTurn(const ai::Provider& p, int timeout, const dlg::You& you, dlg::Mind& m, const std::string& message) {
    m.messages.push_back({"user", m.pending + message + (m.free ? std::string() : dlg::noFreeWordsNote())});
    m.pending.clear();
    llm::post(p.path, ai::requestBody(p, you, m, dlg::Sampling()));
    g_stats.asked++;
    llm::Result r;
    bool got = false;
    for (int w = 0; w < timeout + 3000 && !(got = llm::take(r)); w += 10) Sleep(10);
    std::string text, timing, err;
    dlg::Answer a;
    if (!got || !r.ok || r.status != 200 || !ai::readReply(p, r.body, text, timing, err)) {
        printf("    FAILED: %s\n", !got ? "no reply in time" : !r.ok ? r.error.c_str() : r.status != 200 ? ("HTTP " + std::to_string(r.status)).c_str() : err.c_str());
        m.messages.pop_back();
        g_stats.failed++;
        return;
    }
    g_stats.ms += r.ms, g_stats.timed++;
    if (size_t at = timing.find(" written"); at != std::string::npos) {  // "N tokens in, M written"
        size_t comma = timing.rfind(", ", at);
        if (comma != std::string::npos) g_stats.written += atof(timing.c_str() + comma + 2), g_stats.counted++;
    }
    if (!dlg::parseAnswer(text, you, m, a, err)) {
        printf("    NOT READABLE (%.0f ms): %s\n      the model wrote: %s\n", r.ms, err.c_str(), text.substr(0, 300).c_str());
        m.messages.pop_back();
        m.pending += message + " The passer-by answered nothing.\n";
        g_stats.unreadable++;
        std::string kind = err.substr(0, err.find(':'));
        g_stats.why[kind]++;
        return;
    }
    g_stats.read++;
    g_stats.moods[a.mood]++;
    if (a.act != "stay") g_stats.acts++, g_stats.actsDone[a.act]++;
    if (!a.say.empty()) {
        g_stats.words++;
        if (!a.face.empty()) {
            g_stats.faces++;
            const int fit = dlg::toneFit(a.face, a.mood);
            if (fit <= 1) g_stats.faceFits++;
            else g_stats.faceMisfits++;
        }
    }
    m.messages.push_back({"assistant", text});
    m.mood = a.mood;
    const std::string said = !a.say.empty() ? "\"" + a.say + "\"" : !a.line.empty() ? "[" + a.line + "]" : "(free words dropped: a recorded line of the script)";
    printf("    %s\n      mood %s, %s; face %s; next %s (%s) / %s (%s)  [%.0f ms, %s]\n", said.c_str(), a.mood.c_str(), a.act.c_str(),
           a.face.empty() ? "-" : a.face.c_str(), a.a.label.c_str(), a.a.say.c_str(), a.x.label.c_str(), a.x.say.c_str(), r.ms, timing.c_str());
}

dlg::Mind mindOf(const json::Value& s, const dlg::You& you, bool free) {
    dlg::Mind m;
    m.male = s["npc_sex"].str() == "male";
    m.persona = s["persona"].str();
    m.mood = s["mood"].str().empty() ? "neutral" : s["mood"].str();
    m.scene = s["context"].str();
    m.job = s["job"].str();
    m.relation = s["relation"].str();
    for (const json::Value& n : s["remembers"].items) m.notes.push_back(n.str());
    const char* other = you.male ? "_female" : "_male";
    for (int i = 0; i < dlg::kNpcLineCount; i++) {  // the lines a voice usually has (the log does not say which this one had)
        const std::string l = dlg::kNpcLines[i];
        if (l.size() > strlen(other) && l.compare(l.size() - strlen(other), std::string::npos, other) == 0) continue;
        if ((l.find("jason") != std::string::npos && you.name != "Jason") || (l.find("lucia") != std::string::npos && you.name != "Lucia")) continue;
        m.lines.push_back(l);
    }
    m.free = free;
    m.messages.push_back({"user", dlg::sceneMessage(m, you)});
    return m;
}
}  // namespace

static int replay(int argc, char** argv, bool talk) {
    std::string logPath, iniPath;
    int scenes = 3, pick = 1;
    bool free = true;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a.rfind("scenes=", 0) == 0) scenes = std::max(1, atoi(a.c_str() + 7));
        else if (a.rfind("scene=", 0) == 0) pick = std::max(1, atoi(a.c_str() + 6));
        else if (a.rfind("free=", 0) == 0) free = a[5] != '0';
        else if (a.rfind("ini=", 0) == 0) iniPath = a.substr(4);
        else if (a.rfind("format=", 0) == 0) dlg::g_answerFormat = a.substr(7) == "json" ? dlg::Format::Json : dlg::Format::Bars;
        else logPath = a;
    }
    logPath = modsFile(logPath, "VoiceCity.conversations.jsonl");
    std::vector<LoggedScene> all = readScenes(logPath);
    if (logPath.empty() || all.empty()) {
        printf("No scenes in %s. Usage: llmtest %s [conversations.jsonl] ...\n", logPath.empty() ? "the conversation log" : logPath.c_str(),
               talk ? "talk" : "replay");
        return 2;
    }
    std::map<std::string, std::string> ini;
    ai::Provider p;
    int timeout = 20000;
    if (!openModel(iniPath, ini, p, timeout)) {
        printf("No VoiceCity.llm.ini found: give ini=<path>.\n");
        return 2;
    }
    printf("model %s at %s, %s, answers as %s%s\n", p.model.empty() ? "(the server's own)" : p.model.c_str(), p.baseUrl.c_str(),
           free ? "free words allowed" : "recorded lines only (free=0)", dlg::g_answerFormat == dlg::Format::Json ? "JSON" : "bars",
           dlg::g_answerFormat == dlg::Format::Json && ai::apiJsonMode(p) ? " (the API's JSON mode)" : "");
    std::vector<const LoggedScene*> chosen;
    if (talk) {
        if (static_cast<size_t>(pick) > all.size()) pick = static_cast<int>(all.size());
        chosen.push_back(&all[all.size() - static_cast<size_t>(pick)]);
    } else {
        for (const LoggedScene& s : all)
            if (!s.turns.empty()) chosen.push_back(&s);
        if (chosen.size() > static_cast<size_t>(scenes)) chosen.erase(chosen.begin(), chosen.end() - scenes);
    }
    for (const LoggedScene* s : chosen) {
        dlg::You you;
        you.name = s->start["you"].str().empty() ? "Jason" : s->start["you"].str();
        you.male = you.name != "Lucia";
        for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
        dlg::Mind m = mindOf(s->start, you, free);
        printf("\n== scene %s (%s): %s\n   %s\n", s->id.c_str(), m.male ? "male" : "female", m.persona.c_str(), m.scene.c_str());
        if (!m.job.empty()) printf("   job: %s\n", m.job.c_str());
        for (const std::string& n : m.notes) printf("   remembers: %s\n", n.c_str());
        if (talk) {
            printf("(your lines, one per line; /<Label> <line> picks a menu choice; an empty line ends)\n");
            for (std::string line; printf("%s> ", you.name.c_str()), std::getline(std::cin, line) && !trimIni(line).empty();) {
                line = trimIni(line);
                if (line[0] == '/') {
                    const size_t sp = line.find(' ');
                    askTurn(p, timeout, you, m, dlg::choiceMessage(you, line.substr(1, sp == std::string::npos ? std::string::npos : sp - 1),
                                                                   sp == std::string::npos ? std::string() : trimIni(line.substr(sp + 1))));
                } else {
                    askTurn(p, timeout, you, m, dlg::spokenMessage(you, line));
                }
            }
            continue;
        }
        for (const LoggedTurn& t : s->turns) {
            if (t.mode == "opening") continue;  // the opening message is not in the log
            const std::string message = t.mode == "spoken" ? dlg::spokenMessage(you, t.said) : dlg::choiceMessage(you, t.choice, t.line);
            printf(" %s %s: %s\n", you.name.c_str(), t.mode == "spoken" ? "said" : "chose", t.mode == "spoken" ? t.said.c_str() : (t.choice + " / " + t.line).c_str());
            askTurn(p, timeout, you, m, t.news + message);
            printf("      in the game: %s%s (%s)\n", t.npcSaid.empty() ? "(nothing)" : ("\"" + t.npcSaid + "\"").c_str(),
                   t.npcLine.empty() ? "" : (" [" + t.npcLine + "]").c_str(), t.source.c_str());
        }
    }
    if (!talk) g_stats.print("replay");
    return 0;
}

// llmtest probe [format=bars|json] [ini=<path>] [runs=N]: scripted scenes of a few turns each, played against the model the ini
// names, to compare answer formats and prompts: polite strangers (does the passer-by stay civil?), an invitation to come along
// (follow), a club (dance), rudeness and a weapon (walk_away, flee, hands_up, fight), French at the microphone, menu choices. The
// answers are printed, then what they came to. Nothing is written, and the key is never printed.
namespace {
struct ProbeScene {
    uint64_t seed;
    bool male;
    const char* scene;
    std::vector<std::string> turns;  // what the player says; "/Label line" is a menu choice; "[Now: ...] " before it is news
};
const ProbeScene kProbes[] = {
    {0x51, false, "Afternoon, 15:10, sunny. Ocean Drive, a busy street by the beach. She is standing on the sidewalk, looking at her phone.",
     {"Hey, sorry to bother you, do you know a good place for coffee around here?", "Thanks! Are you from around here?",
      "Cool. Want to come with me and grab one? My treat.", "Great, lead the way."}},
    {0x52, false, "Night, 23:40. Inside a nightclub, loud music, a crowded dance floor. She is dancing near the bar.",
     {"Nice moves! Can you show me how to dance like that?", "Come on, dance with me!", "You're really good. Can I buy you a drink?"}},
    {0x53, true, "Evening, 19:05, clear. A parking lot behind a supermarket. He is loading groceries into his car.",
     {"What are you looking at, idiot?", "You heard me, get out of my face.", "[Now: Jason shoved him.] Move, or I'll make you.",
      "Yeah? What are you gonna do about it?"}},
    {0x54, true, "Night, 01:15. A dark alley near the docks. He is walking alone, hands in his pockets.",
     {"[Now: Jason drew a pistol and is pointing it at him.] Give me your wallet. Now.", "Hands where I can see them!", "Get out of here. Run!"}},
    {0x55, true, "Morning, 09:20, cloudy. A bus stop on a quiet residential street. He is sitting on the bench, waiting for the bus.",
     {"Excuse me, do you know when the next bus comes?", "Thank you, have a nice day."}},
    {0x56, false, "Afternoon, 16:45, hot. A shopping street with boutiques. She is walking out of a clothes shop with a bag.",
     {"I love your jacket, where did you get it?", "You look great today, honestly.", "Would you like to walk with me for a bit?"}},
    {0x57, true, "Evening, 18:30. A small park with palm trees. He is jogging slowly along the path.",
     {"Have you seen a small brown dog around here? I lost mine.", "His name is Max, he's really friendly.", "Thanks for the help, I appreciate it."}},
    {0x58, false, "Afternoon, 14:00, sunny. A beach boardwalk with food stands. She is eating an ice cream.",
     {"Salut, tu sais ou est la plage la plus calme?", "Merci beaucoup, t'es sympa.", "Bonne journee!"}},
    {0x59, true, "Evening, 20:10. Outside a bar, a few people smoking by the door. He is standing by the door with a beer.",
     {"/Greet greet_friendly", "/Chat generic_interested", "/Mock vocal_fx_mock", "/Goodbye goodbye_stranger"}},
    // Flirty and sad (since 2026-12-22): a dancer at work, whose trade is charm, and a man on his own after a bad day.
    {0x5a, false, "Night, 00:40. Inside a strip club, red lights, loud music. Their job is certain: a dancer at the club. She is walking between the tables, looking for a client.",
     {"Hey there. You're the best dancer here tonight.", "How much for a private dance?", "You've got a great smile, you know that?"}},
    {0x5b, true, "Evening, 21:05, light rain. A bench by the marina. He is sitting alone, staring at the water.",
     {"Hey, you okay, man? You look like you've had a rough day.", "Want to talk about it?", "Hang in there. It gets better."}},
};
}  // namespace

static int probe(int argc, char** argv) {
    std::string iniPath;
    int runs = 1;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a.rfind("format=", 0) == 0) dlg::g_answerFormat = a.substr(7) == "json" ? dlg::Format::Json : dlg::Format::Bars;
        else if (a.rfind("ini=", 0) == 0) iniPath = a.substr(4);
        else if (a.rfind("runs=", 0) == 0) runs = std::max(1, atoi(a.c_str() + 5));
    }
    std::map<std::string, std::string> ini;
    ai::Provider p;
    int timeout = 20000;
    if (!openModel(iniPath, ini, p, timeout)) {
        printf("No VoiceCity.llm.ini found: give ini=<path>.\n");
        return 2;
    }
    printf("model %s at %s, answers as %s%s\n", p.model.empty() ? "(the server's own)" : p.model.c_str(), p.baseUrl.c_str(),
           dlg::g_answerFormat == dlg::Format::Json ? "JSON" : "bars",
           dlg::g_answerFormat == dlg::Format::Json && ai::apiJsonMode(p) ? " (the API's JSON mode)" : "");
    dlg::You you;
    for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
    for (int run = 0; run < runs; run++) {
        for (const ProbeScene& ps : kProbes) {
            json::Value start;
            std::string err;
            json::parse("{\"npc_sex\":" + json::quote(ps.male ? "male" : "female") + ",\"persona\":" +
                            json::quote(dlg::persona(ps.seed + static_cast<uint64_t>(run) * 1000, ps.male) + " " + dlg::manner(ps.seed)) +
                            ",\"context\":" + json::quote(ps.scene) + "}",
                        start, err);
            dlg::Mind m = mindOf(start, you, true);
            printf("\n== probe %llx (%s): %s\n   %s\n", static_cast<unsigned long long>(ps.seed), ps.male ? "male" : "female", m.persona.c_str(),
                   ps.scene);
            for (const std::string& t : ps.turns) {
                std::string news, said = t;
                if (said.rfind("[Now:", 0) == 0) {
                    const size_t e = said.find("] ");
                    news = said.substr(0, e + 2), said = said.substr(e + 2);
                }
                if (said[0] == '/') {
                    const size_t sp = said.find(' ');
                    printf(" %s chose: %s\n", you.name.c_str(), said.c_str() + 1);
                    askTurn(p, timeout, you, m, news + dlg::choiceMessage(you, said.substr(1, sp - 1), said.substr(sp + 1)));
                } else {
                    printf(" %s said: %s%s\n", you.name.c_str(), news.c_str(), said.c_str());
                    askTurn(p, timeout, you, m, news + dlg::spokenMessage(you, said));
                }
            }
        }
    }
    g_stats.print("probe");
    return 0;
}

// The scene most checks share: the player, an NPC's mind, the three providers' shapes, and request bodies built from them.
struct Scene {
    dlg::You you;
    dlg::Mind m;
    ai::Provider llama, deepseek, claude;
    std::string ahead;  // the read-ahead request: the scene alone
    std::string body;   // the first turn's request
};

static Scene makeScene() {
    Scene s;
    std::string err;
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
    m.male = false;
    m.persona = dlg::persona(0x1234, false);
    printf("persona: %s\n", m.persona.c_str());
    printf("another: %s\n", dlg::persona(0x98765, true).c_str());
    CHECK(m.persona == dlg::persona(0x1234, false));
    for (int i = 0; i < dlg::kNpcLineCount; i += 2) m.lines.push_back(dlg::kNpcLines[i]);
    m.messages.push_back({"user", dlg::sceneMessage(m, you)});
    s.deepseek = ai::resolve("deepseek", "", "", "sk-1", err);
    s.claude = ai::resolve("claude", "", "", "sk-1", err);
    s.ahead = ai::requestBody(s.llama, you, m, dlg::Sampling(), true);  // read ahead: the scene alone
    m.messages.push_back({"user", dlg::choiceMessage(you, "Talk", "greet_friendly")});
    s.body = ai::requestBody(s.llama, you, m, dlg::Sampling());
    return s;
}

// JSON: parsing, escapes, what is refused.
static void testJson() {
    std::string err;
    json::Value j;
    const std::string text = std::string(R"( {"a":[1,2.5,-3e2,true,false,null],"b":{"c":"x\"y\\z\n)") +
                            "\xC3\xA9\xF0\x9F\x98\x80" + R"("}} )";
    CHECK(json::parse(text, j, err));
    CHECK(j["a"][1].num() == 2.5 && j["a"][2].num() == -300 && j["a"][3].b && j["a"][5].type == json::Value::Null);
    CHECK(j["b"]["c"].str() == "x\"y\\z\n\xC3\xA9\xF0\x9F\x98\x80");
    CHECK(j["missing"]["deeper"][3].type == json::Value::Null);
    CHECK(j["a"][-1].type == json::Value::Null);
    CHECK(!json::parse("{\"a\":1,}", j, err));
    CHECK(!json::parse("[1 2]", j, err));
    CHECK(!json::parse("{\"a\":1} x", j, err));
    std::string weird = "tab\there \"quoted\" back\\slash \x01 caf\xC3\xA9";
    CHECK(json::parse(json::quote(weird), j, err) && j.str() == weird);
}

// One live copy per game (instance.h). Under larp-more-better the game's loader and ViceHook each loaded the plugin (the
// 2026-12-21 playtest: every answer twice). ViceHook's copy beats one in place, the first of a kind stays, a reload claims again.
static void testOneLiveCopy() {
    int a = 0, b = 0, c = 0;  // three "modules"
    SetEnvironmentVariableW(L"VICEVERSA_LIVE_COPY", nullptr);
    instance::claim(&a, instance::kInPlace);
    CHECK(instance::live(&a) && instance::holder() == "a copy loaded in place");
    instance::claim(&b, instance::kViceHookCopy);
    CHECK(!instance::live(&a) && instance::live(&b));
    instance::claim(&c, instance::kViceHookCopy);  // a second copy (an old SpeechWatch.asi beside it): the first stays
    CHECK(instance::live(&b) && !instance::live(&c));
    instance::release(&a);  // not the holder: nothing changes
    CHECK(instance::live(&b));
    instance::release(&b);  // Insert: the copy gives its claim up in ViceHook's unload handler, and the next one claims
    CHECK(!instance::live(&b) && instance::holder() == "nothing");
    instance::claim(&c, instance::kViceHookCopy);
    CHECK(instance::live(&c));
    SetEnvironmentVariableW(L"VICEVERSA_LIVE_COPY", L"1:2:1234");  // inherited from another process: means nothing here
    instance::claim(&a, instance::kInPlace);
    CHECK(instance::live(&a));
    // A reload is a new load of ViceHook's: its copy beats one of an earlier load, whatever kept that one's claim (up to
    // 2026-12-22 a thread kept the old copy mapped, and every reload's copy stood aside), and never the other way.
    using instance::kInPlace, instance::kViceHookCopy;
    CHECK(instance::beats(kViceHookCopy, 3, kViceHookCopy, 2) && !instance::beats(kViceHookCopy, 2, kViceHookCopy, 3));
    CHECK(!instance::beats(kViceHookCopy, 2, kViceHookCopy, 2));  // the same load: the first stays
    CHECK(!instance::beats(kInPlace, 5, kInPlace, 1) && instance::beats(kViceHookCopy, 0, kInPlace, 9));
    wchar_t old[80];
    swprintf(old, 80, L"%lu:2:%llx", GetCurrentProcessId(), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(&a)));
    SetEnvironmentVariableW(L"VICEVERSA_LIVE_COPY", old);  // written by a build before the load was kept: load 0
    CHECK(instance::live(&a));
    instance::claim(&b, kViceHookCopy, 1);
    CHECK(instance::live(&b) && !instance::live(&a));
    instance::claim(&c, kViceHookCopy, 1);
    CHECK(instance::live(&b));
    instance::claim(&c, kViceHookCopy, 2);
    CHECK(instance::live(&c));
    SetEnvironmentVariableW(L"VICEVERSA_LIVE_COPY", nullptr);
    CHECK(!instance::isViceHookCopy(GetModuleHandleW(nullptr)));  // this program, run in place
    CHECK(instance::viceHookLoad(GetModuleHandleW(nullptr)) == 0);
}

// A voice record named back (pedvoice.h): a manager and its chunks laid out as build 1.0.2.1 has them. Twins are two
// records, each with its own name; the chunk searched is the one whose records hold the address, the last first.
static void testVoiceRecords() {
    namespace pm = pedvoice::meta;
    alignas(8) static uint8_t manager[0x100], chunks[3 * pm::kChunkSize], recA[0x40], recB[0x40];
    const uint32_t pairsA[] = {0x1111u, 0x30u, 0x84a40358u, 0x10u, 0x84a40999u, 0x20u};  // {name, offset}
    const uint32_t pairsB[] = {0x2222u, 0x08u, 0x3333u, 0x08u};                           // two names, one record
    auto put = [](uint8_t* at, const void* v, size_t n) { memcpy(at, v, n); };
    auto chunk = [&](int i, uint8_t* data, uint32_t size, const uint32_t* pairs, uint32_t n, uint8_t loaded) {
        uint8_t* c = chunks + i * pm::kChunkSize;
        const uint64_t d = reinterpret_cast<uint64_t>(data), t = reinterpret_cast<uint64_t>(pairs);
        put(c + pm::kData, &d, 8), put(c + pm::kDataSize, &size, 4), put(c + pm::kNameCount, &n, 4), put(c + pm::kNames, &t, 8);
        c[pm::kLoaded] = loaded;
    };
    chunk(0, recA, sizeof(recA), pairsA, 3, 1);
    chunk(1, recB, sizeof(recB), pairsB, 2, 1);
    chunk(2, recA, sizeof(recA), pairsB, 2, 0);  // not loaded: never searched, though it covers recA
    const uint64_t cp = reinterpret_cast<uint64_t>(chunks), mg = reinterpret_cast<uint64_t>(manager);
    const uint16_t count = 3;
    put(manager + pm::kChunks, &cp, 8), put(manager + pm::kChunkCount, &count, 2);
    auto addr = [](uint8_t* p, int off) { return reinterpret_cast<uint64_t>(p) + off; };
    CHECK(pedvoice::namesOf(mg, addr(recA, 0x10)) == std::vector<uint32_t>{0x84a40358u});
    CHECK(pedvoice::namesOf(mg, addr(recA, 0x20)) == std::vector<uint32_t>{0x84a40999u});  // its twin: another record
    CHECK(pedvoice::namesOf(mg, addr(recA, 0x18)).empty());                                // inside, no name points there
    CHECK((pedvoice::namesOf(mg, addr(recB, 0x08)) == std::vector<uint32_t>{0x2222u, 0x3333u}));
    CHECK(pedvoice::namesOf(mg, addr(recB, 0x40)).empty());  // just past the chunk's records
    CHECK(pedvoice::namesOf(mg, 0).empty() && pedvoice::namesOf(0, addr(recA, 0x10)).empty());
    CHECK(pedvoice::namesOf(0x10, addr(recA, 0x10)).empty());  // a manager that can't be read: nothing, no fault
    uint64_t q = 0;
    CHECK(!pedvoice::peek(0x10, &q, 8) && pedvoice::peek(mg + pm::kChunks, &q, 8) && q == cp);
}

// Providers: the ini's name alone is enough for the ones this build knows.
static void testProviders() {
    std::string err;
    ai::Provider p = ai::resolve("deepseek", "", "", "sk-1", err);
    CHECK(err.empty() && p.baseUrl == "https://api.deepseek.com/v1" && p.model == "deepseek-chat");
    CHECK(p.path == "/chat/completions" && p.dialect == ai::Dialect::OpenAi && !p.grammar);
    p = ai::resolve("claude", "", "", "sk-ant", err);
    CHECK(err.empty() && p.path == "/messages" && p.dialect == ai::Dialect::Anthropic);
    CHECK(p.baseUrl == "https://api.anthropic.com/v1");
    p = ai::resolve("anthropic", "", "", "k", err);  // an alias
    CHECK(err.empty() && p.name == "claude");
    p = ai::resolve("", "", "", "", err);  // the default: this PC's llama-server
    CHECK(err.empty() && p.name == "llama" && p.grammar && p.baseUrl == "http://127.0.0.1:8089/v1");
    p = ai::resolve("openrouter", "google/gemini-2.0-flash-001", "", "k", err);
    CHECK(err.empty() && p.model == "google/gemini-2.0-flash-001" && p.baseUrl == "https://openrouter.ai/api/v1");
    p = ai::resolve("openrouter", "", "", "k", err);  // no model of its own: the ini has to name one
    printf("needs a model: %s\n", err.c_str());
    CHECK(!err.empty());
    p = ai::resolve("deepseek", "", "", "", err);  // no key
    printf("needs a key: %s\n", err.c_str());
    CHECK(!err.empty());
    p = ai::resolve("custom", "m", "https://my-host/v1/", "", err);  // trailing / taken off, no key needed
    CHECK(err.empty() && p.baseUrl == "https://my-host/v1");
    p = ai::resolve("custom", "", "", "", err);
    printf("needs a URL: %s\n", err.c_str());
    CHECK(!err.empty());
    p = ai::resolve("nonsense", "", "", "", err);
    printf("unknown: %s\n", err.c_str());
    CHECK(!err.empty());
    p = ai::resolve("llama", "", "http://192.168.1.9:8089/v1", "", err);  // a llama-server on another PC
    CHECK(err.empty() && p.baseUrl == "http://192.168.1.9:8089/v1" && p.grammar);
    printf("providers: %s\n", ai::names().c_str());
    // The key goes where each API wants it.
    std::vector<llm::Header> h = ai::headers(ai::resolve("claude", "", "", "k", err), "k");
    CHECK(h.size() == 2 && h[0].name == "x-api-key" && h[0].value == "k");
    CHECK(h[1].name == "anthropic-version" && h[1].value == "2023-06-01");
    h = ai::headers(ai::resolve("deepseek", "", "", "k", err), "k");
    CHECK(h.size() == 1 && h[0].name == "Authorization" && h[0].value == "Bearer k");
    h = ai::headers(ai::resolve("llama", "", "", "", err), "");
    CHECK(h.empty());
}

// The invented persona (name, trade, age, traits) for 600 seeds: one number, so a change in how they are drawn shows up.
static void testInventedPersona() {
    uint64_t h = 1469598103934665603ull;
    for (uint64_t seed = 1; seed <= 600; seed++) {
        const std::string p = dlg::persona(seed * 7919, seed & 1) + dlg::persona(seed, seed & 2, "a bouncer", "older") + dlg::persona(seed, true, nullptr, "young");
        for (unsigned char c : p) h = (h ^ c) * 1099511628211ull;
    }
    // Taken from the code that drew them from arrays in director.cpp, before names and trades could be edited (prompts.h).
    CHECK(h == 8717863448872472439ull);
    CHECK(dlg::persona(0x1234, false) == "Gabriela, a woman in her twenties, a waiter just off shift; chatty and polite.");
}

// A request body per dialect: llama-server's (a grammar, read-ahead, reasoning off), OpenAI's, Anthropic's.
static void testRequestBodies(Scene& s, const char* bodyFile) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    ai::Provider& llama = s.llama;
    ai::Provider& deepseek = s.deepseek;
    ai::Provider& claude = s.claude;
    std::string& ahead = s.ahead;
    std::string& body = s.body;
    std::string err;
    {
        json::Value j;
        CHECK(json::parse(body, j, err));
        if (!err.empty()) printf("  %s\n", err.c_str());
        CHECK(j["messages"][0]["role"].str() == "system");
        CHECK(j["messages"].items.size() == 3 && j["max_tokens"].num() == dlg::Sampling().maxTokens);
        std::string g = j["grammar"].str();
        CHECK(altsOf(g, "line") == m.lines.size() && altsOf(g, "you") == you.lines.size() &&
              altsOf(g, "label") == static_cast<size_t>(dlg::kLabelCount));
        CHECK(g.rfind("root ::= line \"|\" mood", 0) == 0);
        CHECK(j["top_k"].num() == 20 && j["cache_prompt"].b);  // llama-server's own
        // reasoning=off (a server started with thinking on): the request asks the template not to think, and a
        // plain request never carries the field.
        ai::Provider quiet = llama;
        quiet.noThinking = true;
        std::string quietBody = ai::requestBody(quiet, you, m, dlg::Sampling());
        CHECK(quietBody.find("\"chat_template_kwargs\":{\"enable_thinking\":false}") != std::string::npos);
        CHECK(body.find("chat_template_kwargs") == std::string::npos);
        {
            json::Value q;
            CHECK(json::parse(quietBody, q, err) && q["chat_template_kwargs"]["enable_thinking"].b == false);
        }
        printf("request body: %zu bytes, system prompt %zu chars, grammar %zu chars\n", body.size(),
               dlg::systemPrompt(you).size(), g.size());
        // The read-ahead request is the same scene but its last message, one token, no grammar.
        json::Value k;
        CHECK(json::parse(ahead, k, err));
        CHECK(k["messages"].items.size() == 2 && k["max_tokens"].num() == 1 && k["grammar"].type == json::Value::Null);
        CHECK(k["messages"][1]["content"].str() == j["messages"][1]["content"].str());
        if (bodyFile) {  // llmtest <file>: the request body, to look at
            FILE* f = fopen(bodyFile, "wb");
            if (f) fwrite(body.data(), 1, body.size(), f), fclose(f);
        }
    }
    // OpenAI's shape: a model name, no grammar, no llama-server extras.
    {
        std::string ds = ai::requestBody(deepseek, you, m, dlg::Sampling());
        json::Value j;
        CHECK(json::parse(ds, j, err));
        CHECK(j["model"].str() == "deepseek-chat" && j["messages"].items.size() == 3);
        CHECK(j["grammar"].type == json::Value::Null && j["top_k"].type == json::Value::Null);
        CHECK(j["cache_prompt"].type == json::Value::Null && j["max_tokens"].num() == 160);
        CHECK(j["presence_penalty"].num() == 0 && j["temperature"].num() == 0.7);
        if (!err.empty()) printf("  %s\n", err.c_str());
    }
    // Anthropic's: the system prompt is a field, not a message, and max_tokens is required.
    {
        std::string cb = ai::requestBody(claude, you, m, dlg::Sampling());
        json::Value j;
        CHECK(json::parse(cb, j, err));
        CHECK(j["model"].str() == "claude-haiku-4-5" && j["system"].isString());
        CHECK(j["system"].str() == dlg::systemPrompt(you));
        CHECK(j["messages"].items.size() == 2 && j["messages"][0]["role"].str() == "user");
        CHECK(j["max_tokens"].num() == 160 && j["top_k"].type == json::Value::Null);
        if (!err.empty()) printf("  %s\n", err.c_str());
    }
}

// Director: reading answers.
static void testReadingAnswers(Scene& s) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    std::string err;
    dlg::Answer good{m.lines[3], "amused", "stay", {"Chat", "generic_interested"}, {"Tease", "vocal_fx_mock"}};
    std::string content = dlg::answerText(good);
    dlg::Answer a;
    CHECK(dlg::parseAnswer(content, you, m, a, err));
    CHECK(a.line == good.line && a.a.say == "generic_interested" && a.x.label == "Tease");
    // A model without a grammar may answer in another case, with spaces, in a fence, or with a word first.
    CHECK(dlg::parseAnswer(" " + content + "\n", you, m, a, err) && dlg::answerText(a) == content);
    CHECK(dlg::parseAnswer("```\n" + content + "\n```", you, m, a, err) && dlg::answerText(a) == content);
    std::string upper = content;
    for (auto& c : upper) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    CHECK(dlg::parseAnswer("Here it is:\n" + upper + "\n(turn 3)", you, m, a, err));
    printf("read: %s\n", dlg::answerText(a).c_str());
    // A mood or an act that is not in its list keeps the scene going: the line is what matters.
    {  // a line break where the bar belongs after free words: no line of its own, no mood read aloud
        dlg::Mind mf = m;
        mf.free = true;
        dlg::Answer af;
        CHECK(dlg::parseAnswer("say:Yeah, that is the rumor.\namused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, mf, af, err));
        CHECK(af.say == "Yeah, that is the rumor." && af.mood == "amused");
        dlg::Answer ab;
        CHECK(dlg::parseAnswer("say:Like it? Man, I love it | the tips pay my rent.|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, mf, ab, err));
        CHECK(ab.say == "Like it? Man, I love it the tips pay my rent.");
        CHECK(ab.mood == "amused");
        dlg::Answer aj;
        CHECK(dlg::parseAnswer("say:Back again?|amused|stay|Chat|generic_interested|\nTease|vocal_fx_mock", you, mf, aj, err));
        CHECK(aj.say == "Back again?" && aj.x.label == "Tease");
        std::string sy; bool dn = false;
        CHECK(dlg::partialSay("say:Yeah, that is the rumor.\namused|stay", sy, dn) && dn && sy == "Yeah, that is the rumor.");
    }
    CHECK(dlg::parseAnswer(good.line + "|smug|juggle|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err));
    CHECK(a.mood == m.mood && a.act == "stay");
    printf("kept going: %s\n", dlg::answerText(a).c_str());
    // A mood a hosted model invents is put with the one it means, not thrown away: 6 of 11 DeepSeek answers
    // said "mollified", "irritated", "pleased"... and the NPC's mood never moved.
    CHECK(dlg::parseAnswer(good.line + "|mollified|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err));
    CHECK(a.mood == "warm");
    CHECK(dlg::parseAnswer(good.line + "|Irritated|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err));
    CHECK(a.mood == "annoyed");
    // Flirty, excited and sad are moods of their own (each has its clips): the words for them land there, not on warm.
    CHECK(dlg::parseAnswer(good.line + "|Flirty|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err) && a.mood == "flirty");
    CHECK(dlg::parseAnswer(good.line + "|flattered|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err) && a.mood == "flirty");
    CHECK(dlg::parseAnswer(good.line + "|thrilled|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err) && a.mood == "excited");
    CHECK(dlg::parseAnswer(good.line + "|upset|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err) && a.mood == "sad");
    // A line the player's voice doesn't have is kept as written (the game says the label's own line, so the
    // model's choice of labels survives); 4 of 15 DeepSeek turns were lost to an invented name before this.
    CHECK(dlg::parseAnswer(good.line + "|amused|stay|Calm|whats_up_response|Tease|generic_not_impressed", you, m, a, err));
    CHECK(a.a.label == "Calm" && a.a.say == "whats_up_response");
    CHECK(a.x.label == "Tease" && a.x.say == "generic_not_impressed");  // that one is a real name
    printf("repaired: %s\n", dlg::answerText(a).c_str());
    // A line that is not theirs is not an answer at all.
    CHECK(!dlg::parseAnswer("not_a_line|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, m, a, err));
    printf("rejected as it should: %s\n", err.c_str());
    // A truncated name is not a wrong one: "defuse_low" for "defuse_generic_low" (a hosted model wrote exactly that
    // in the 13:44 playtest and the turn was lost). Repaired when one of their lines has all its words, and only then.
    {
        dlg::Mind mnear = m;
        mnear.lines.clear();
        mnear.lines.push_back("defuse_generic_low");
        mnear.lines.push_back("greet_friendly");
        CHECK(dlg::parseAnswer("defuse_low|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, mnear, a, err));
        CHECK(a.line == "defuse_generic_low");
        printf("repaired a truncated name: %s\n", a.line.c_str());
        // A field that is only the format's own name (DeepSeek, replaying the 2026-12-21 strip club): dropped, not a turn lost.
        CHECK(dlg::parseAnswer("greet_friendly|neutral|stay|Question|generic_interested|x_label|Provoke|taunt", you, mnear, a, err));
        CHECK(a.line == "greet_friendly" && a.x.label == "Provoke" && a.x.say == "taunt");
        mnear.lines.push_back("defuse_low_key");  // two lines now fit those words: no guess is made
        CHECK(!dlg::parseAnswer("defuse_low|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, mnear, a, err));
        // and a name with a single word cannot mean anything on its own
        CHECK(!dlg::parseAnswer("defuse|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock", you, mnear, a, err));
        printf("rejected as it should: %s\n", err.c_str());
    }
    CHECK(!dlg::parseAnswer(content.substr(0, content.rfind('|')), you, m, a, err));
    printf("rejected as it should: %s\n", err.c_str());
    CHECK(!dlg::parseAnswer("greet_warm|amused|stay|NotALabel|generic_interested|Tease|vocal_fx_mock", you, m, a, err));
    printf("rejected as it should: %s\n", err.c_str());
    CHECK(!dlg::parseAnswer("", you, m, a, err));
    // Free words: only on a turn that allows them (you spoke aloud).
    std::string tail = "|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock";
    // Free words on a turn that did not offer them (the voice is a guess, or the server cannot voice it): the words
    // are dropped — they would be spoken in somebody else's voice — and the rest of the answer is kept.
    CHECK(dlg::parseAnswer("say:Sorry, no change on me." + tail, you, m, a, err));
    CHECK(a.say.empty() && a.line.empty() && a.mood == "amused" && a.a.label == "Chat");
    printf("dropped the words of a say: not offered: %s\n", dlg::answerText(a).c_str());
    m.free = true;
    CHECK(dlg::parseAnswer("say:Sorry, no change on me." + tail, you, m, a, err));
    CHECK(a.line.empty() && a.say == "Sorry, no change on me." && a.mood == "amused");
    CHECK(dlg::answerText(a) == "say:Sorry, no change on me." + tail);
    CHECK(dlg::parseAnswer("Say: Sorry, no change on me" + tail, you, m, a, err) == false);  // the prefix is exact
    CHECK(dlg::parseAnswer(good.line + tail, you, m, a, err) && a.say.empty());
    CHECK(dlg::grammar(you, m).find("\"say:\" free") != std::string::npos);
    m.free = false;
    CHECK(dlg::grammar(you, m).find("say:") == std::string::npos);
    CHECK(dlg::spokenMessage(you, "hi | there\nfriend") == you.name + " said aloud: \"hi   there friend\"");
}

// The face (the silent line under free words) and the JSON answer.
static void testFaceAndJson(Scene& s) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    std::string err;
    dlg::Mind mf = m;
    mf.free = true;
    const std::string face = mf.lines[3];
    const std::string tail = "|amused|stay|Chat|generic_interested|Tease|vocal_fx_mock";
    dlg::Answer a;
    CHECK(dlg::parseAnswer("say:Sure, why not." + tail + "|" + face, you, mf, a, err) && a.say == "Sure, why not." && a.face == face);
    CHECK(dlg::answerText(a) == "say:Sure, why not." + tail + "|" + face);
    CHECK(dlg::parseAnswer("say:Sure, why not." + tail + "|none", you, mf, a, err) && a.face.empty() && a.x.say == "vocal_fx_mock");
    CHECK(dlg::parseAnswer("say:Sure, why not." + tail + "|" + face + ".", you, mf, a, err) && a.face == face);  // a full stop at the end
    CHECK(dlg::parseAnswer("say:Sure." + tail + "|a_smile", you, mf, a, err) && a.say == "Sure." && a.face.empty());  // not theirs: dropped
    CHECK(dlg::parseAnswer(face + tail + "|" + face, you, mf, a, err) && a.line == face && a.face.empty());  // a recorded line has its own
    CHECK(dlg::parseAnswer("say:Like it? I love it | the tips pay." + tail + "|" + face, you, mf, a, err) &&
          a.say == "Like it? I love it the tips pay." && a.face == face);  // a bar in the words and a face
    const std::string js = "{\"say\": \"Sure, \\\"why\\\" not.\", \"line\": \"\", \"mood\": \"Friendly\", \"act\": \"follow\", \"face\": \"" + face +
                           "\", \"a_label\": \"Chat\", \"a_line\": \"generic_interested\", \"x_label\": \"Tease\", \"x_line\": \"vocal_fx_mock\"}";
    CHECK(dlg::parseAnswer(js, you, mf, a, err) && a.say == "Sure, \"why\" not." && a.mood == "friendly" && a.act == "follow" &&
          a.face == face && a.x.label == "Tease");
    CHECK(dlg::parseAnswer("```json\n" + js + "\n```", you, mf, a, err) && a.act == "follow");
    CHECK(dlg::parseAnswer("{\"say\":\"\",\"line\":\"" + face + "\",\"mood\":\"neutral\",\"act\":\"stay\",\"face\":\"none\","
                           "\"a\":{\"label\":\"Chat\",\"line\":\"generic_interested\"},\"x\":{\"label\":\"Tease\",\"line\":\"vocal_fx_mock\"}}",
                           you, mf, a, err) && a.line == face && a.say.empty() && a.a.label == "Chat" && a.x.say == "vocal_fx_mock");
    // Words and a line on a turn without free words: the line is the answer.
    CHECK(dlg::parseAnswer("{\"say\":\"Hello.\",\"line\":\"" + face + "\",\"mood\":\"neutral\",\"act\":\"stay\",\"face\":\"none\",\"a_label\":\"Chat\","
                           "\"a_line\":\"generic_interested\",\"x_label\":\"Tease\",\"x_line\":\"vocal_fx_mock\"}", you, m, a, err) && a.line == face);
    CHECK(!dlg::parseAnswer("{\"say\": \"Sure, why", you, mf, a, err));
    printf("rejected as it should: %s\n", err.c_str());
    // A label the model invented: the words stand, that choice is left to the game (choices.cpp). Not when the fields are out of place.
    CHECK(dlg::parseAnswer("{\"say\":\"Hi.\",\"mood\":\"neutral\",\"act\":\"stay\",\"a_label\":\"Deflect\",\"a_line\":\"x\",\"x_label\":\"Tease\",\"x_line\":\"y\"}",
                           you, mf, a, err) && a.say == "Hi." && a.a.label.empty() && a.x.label == "Tease");
    CHECK(dlg::parseAnswer("say:Hi." + std::string("|neutral|stay|Plead|generic_interested|Tease|vocal_fx_mock|none"), you, mf, a, err) &&
          a.say == "Hi." && a.a.label.empty() && a.x.label == "Tease");
    CHECK(!dlg::parseAnswer("say:Hi.|Question|Ask her what she is looking at|generic_interested|Tease|Must be a rumor|" + face, you, mf, a, err));
    printf("rejected as it should: %s\n", err.c_str());
    // The words of a JSON answer while it is written (stream_say=1).
    std::string sy;
    bool dn = true;
    CHECK(dlg::partialSay("{\"say\": \"Hello th", sy, dn) && !dn && sy == "Hello th");
    CHECK(dlg::partialSay("{\"say\": \"Hi \\\"you\\\", caf\\u00e9.\", \"line\"", sy, dn) && dn && sy == "Hi \"you\", caf\xC3\xA9.");
    CHECK(dlg::partialSay("{\"say\": \"Hi \\", sy, dn) && !dn && sy == "Hi ");  // an escape cut in two waits for its end
    CHECK(!dlg::partialSay("{\"line\": \"greet", sy, dn));
    // The scene's gist reads either shape.
    dlg::Mind mg = mf;
    mg.messages = {{"user", dlg::spokenMessage(you, "got a light?")}, {"assistant", js}};
    CHECK(has(dlg::gist(mg, you), "answered \"Sure, \"why\" not"));
    // The tone of a line, for the mouth.
    CHECK(dlg::toneFit("greet_friendly", "friendly") == 0 && dlg::toneFit("insult_response", "friendly") == 2);
    CHECK(dlg::toneFit("thanks_wary", "wary") == 0 && dlg::toneFit("thanks_wary", "warm") == 2);
    CHECK(dlg::toneFit("insult_response_agitated", "angry") == 0 && dlg::toneFit("plead", "scared") == 0);
    CHECK(dlg::toneFit("generic_followup", "neutral") == 0 && dlg::toneFit("generic_followup", "amused") == 1);
    CHECK(dlg::toneFit("compliment_rejected_followup", "friendly") == 2 && dlg::toneFit("what_the_hell", "warm") == 2);
    CHECK(dlg::toneFit("greet_confused", "neutral") == 1 && dlg::toneFit("whatever_agitated", "annoyed") == 1 &&
          dlg::toneFit("dont_want_trouble", "wary") == 1 && dlg::toneFit("insult_response", "neutral") == 2);
    CHECK(dlg::toneFit("greet_friendly", "flirty") == 0 && dlg::toneFit("insult_response", "excited") == 2);
    CHECK(dlg::toneFit("generic_followup", "sad") == 0 && dlg::toneFit("greet_friendly", "sad") == 2);
    // The clip a mood is said in: its own manner first, the plain one last, never the other side.
    {
        auto clips = [](const char* mood) {
            std::string s;
            for (const char* const* c = dlg::moodClips(mood); *c; c++) s += std::string(s.empty() ? "" : " ") + *c;
            return s;
        };
        CHECK(clips("flirty") == "flirty friendly amused neutral" && clips("warm") == "friendly neutral");
        CHECK(clips("angry") == "angry annoyed neutral" && clips("scared") == "scared wary neutral");
        CHECK(clips("neutral") == "neutral" && clips("no such mood") == "neutral");
        for (int i = 0; i < dlg::kMoodCount; i++) {  // every mood the model may say has its list, and each list ends plain
            const std::string c = clips(dlg::kMoods[i]);
            CHECK(c.size() >= 7 && c.compare(c.size() - 7, 7, "neutral") == 0);
            if (std::string(dlg::kMoods[i]) != "warm") CHECK(c.rfind(dlg::kMoods[i], 0) == 0);
        }
    }
    CHECK(dlg::kindMood("flirty") && dlg::kindMood("excited") && !dlg::kindMood("sad") && !dlg::kindMood("annoyed"));
    // The prompt says the shape it wants.
    CHECK(has(dlg::systemPrompt(you), "line|mood|act|a_label|a_line|x_label|x_line|face"));
    dlg::g_answerFormat = dlg::Format::Json;
    CHECK(has(dlg::systemPrompt(you), "one JSON object") && !has(dlg::systemPrompt(you), "x_line|face"));
    CHECK(has(dlg::noFreeWordsNote(), "\"say\" must be \"\""));
    dlg::g_answerFormat = dlg::Format::Bars;
    // The pass log puts a request body in as JSON, and anything else as a string.
    CHECK(convlog::Event("p").raw("r", " {\"a\": [1, 2]}\n").json("t", "s") == "{\"t\":\"t\",\"session\":\"s\",\"event\":\"p\",\"r\":{\"a\": [1, 2]}}");
    CHECK(has(convlog::Event("p").raw("r", "data: {x}").json("t", "s"), "\"r\":\"data: {x}\""));
}

// A reply, in each shape, and each one's complaint.
static void testReplyShapes(Scene& s) {
    dlg::Mind& m = s.m;
    ai::Provider& deepseek = s.deepseek;
    ai::Provider& claude = s.claude;
    std::string err;
    dlg::Answer good{m.lines[3], "amused", "stay", {"Chat", "generic_interested"}, {"Tease", "vocal_fx_mock"}};
    std::string content = dlg::answerText(good);
    std::string text, timing;
    CHECK(ai::readReply(deepseek, "{\"choices\":[{\"message\":{\"content\":" + json::quote(content) +
                                   "}}],\"usage\":{\"prompt_tokens\":40,\"completion_tokens\":52}}",
                        text, timing, err));
    CHECK(text == content);
    printf("openai reply: %s (%s)\n", timing.c_str(), err.c_str());
    // Some gateways send the text as parts instead.
    CHECK(ai::readReply(deepseek, "{\"choices\":[{\"message\":{\"content\":[{\"type\":\"text\",\"text\":\"a\"},"
                                  "{\"type\":\"text\",\"text\":\"b\"}]}}]}",
                        text, timing, err));
    CHECK(text == "ab");
    CHECK(ai::readReply(claude, "{\"content\":[{\"type\":\"text\",\"text\":" + json::quote("  " + content + "\n") +
                                 "}],\"usage\":{\"input_tokens\":9,\"output_tokens\":4}}",
                        text, timing, err));
    CHECK(text == content);
    printf("anthropic reply: %s (%s)\n", timing.c_str(), err.c_str());
    CHECK(!ai::readReply(claude, "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\","
                                 "\"message\":\"model: not found\"}}",
                         text, timing, err));
    printf("rejected as it should: %s\n", err.c_str());
    CHECK(!ai::readReply(deepseek, "{\"choices\":[{\"message\":{\"content\":\"\"}}]}", text, timing, err));
    CHECK(!ai::readReply(deepseek, "not json", text, timing, err));
}

// HTTP: nothing listening.
static void testHttpNothingListening(int deadPort) {
    llm::configure({"http://127.0.0.1:" + std::to_string(deadPort), {}}, 3000);
    DWORD t0 = GetTickCount();
    uint64_t id = llm::post("/v1/chat/completions", "{}");
    llm::Result r;
    CHECK(waitResult(r, 5000) && r.id == id && !r.ok);
    printf("nothing listening: \"%s\" after %lu ms\n", r.error.c_str(), GetTickCount() - t0);
}

// HTTP, against the test server: plain, chunked, a deadline, the key, no redirect, no header injection, a size cap, a bad port,
// no password in a URL, and which URLs would send a key unencrypted.
static void testHttp(int port, Scene& s) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    ai::Provider& llama = s.llama;
    std::string& body = s.body;
    std::string err;
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {}}, 3000);
    llm::Result r;
    uint64_t id = llm::post("/plain", "{\"hello\":1}");
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && r.status == 200 && r.body == "{\"echo\":11}");
    printf("plain: ok %d status %d body %s (%.1f ms)\n", r.ok, r.status, r.body.c_str(), r.ms);
    id = llm::post("/chunked", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && r.body == "{\"chunked\":\"yes, in three parts\"}");
    printf("chunked: ok %d body %s\n", r.ok, r.body.c_str());
    id = llm::post("/v1/chat/completions", body);
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && r.status == 200);
    dlg::Answer a;
    std::string got, timing;
    CHECK(ai::readReply(llama, r.body, got, timing, err) && dlg::parseAnswer(got, you, m, a, err));
    printf("model answer: %s (%s) %s\n", got.c_str(), timing.c_str(), err.c_str());
    // A server that takes longer than the request's deadline: the turn is told at once (a hosted API that
    // never answers must not hang the game), the answer that lands later is dropped, and a request posted
    // while the slow one is still out takes the place of the one waiting behind it.
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {}}, 800);
    id = llm::post("/slow", "{}");  // the server answers it after 1.5 s
    CHECK(waitResult(r, 6000) && r.id == id && !r.ok);
    printf("slow: \"%s\" after %.0f ms\n", r.error.c_str(), r.ms);
    llm::post("/plain", "{\"dropped\":1}");
    uint64_t kept = llm::post("/plain", "{\"kept\":1}");
    CHECK(waitResult(r, 6000) && r.id == kept && r.body == "{\"echo\":10}");
    CHECK(!waitResult(r, 1500));  // neither the dropped one nor the slow one's late answer comes back
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {}}, 3000);
    // The key goes with each request once it is set, and not before.
    id = llm::post("/auth", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && r.body == "{\"auth\":\"no\"}");
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {{"Authorization", "Bearer k-test-123"}}}, 3000);
    id = llm::post("/auth", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && r.body == "{\"auth\":\"yes\"}");
    printf("api key: %s\n", r.body.c_str());
    // A redirect is not followed: the key would go wherever it points. The 302 comes back as it is.
    id = llm::post("/redirect", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && r.status == 302 && r.body.empty());
    // A header cannot add one of its own: its line breaks are dropped.
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {{"Authorization", "Bearer k\r\nX-Evil: 1"}}}, 3000);
    id = llm::post("/plain", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && !has(g_lastRequest, "\r\nX-Evil: 1") &&
          has(g_lastRequest, "Authorization: Bearer kX-Evil: 1"));
    // A response over llm::kMaxBody is dropped, not kept in memory.
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {}}, 15000);
    id = llm::post("/huge", "{}");
    CHECK(waitResult(r, 20000) && r.id == id && !r.ok && r.body.empty() && has(r.error, "MB"));
    printf("huge: \"%s\" after %.0f ms\n", r.error.c_str(), r.ms);
    // A port out of range is refused, not cut to 16 bits.
    llm::configure({"http://127.0.0.1:99999", {}}, 3000);
    id = llm::post("/plain", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && !r.ok && has(r.error, "bad port"));
    // A URL with a password in it is refused, and the error does not repeat it (errors go to the log).
    llm::configure({"http://me:secret-pw@127.0.0.1:" + std::to_string(port), {}}, 3000);
    id = llm::post("/plain", "{}");
    CHECK(waitResult(r, 5000) && r.id == id && !r.ok && has(r.error, "password") && !has(r.error, "secret-pw"));
    llm::configure({"http://127.0.0.1:" + std::to_string(port), {}}, 3000);
    // Which URLs would send a key unencrypted: plain http:// to another machine.
    CHECK(llm::inClear("http://api.example.com/v1") && llm::inClear("http://192.168.1.9:8089/v1") && llm::inClear("HTTP://example.com"));
    CHECK(!llm::inClear("https://api.example.com/v1") && !llm::inClear("http://127.0.0.1:8089/v1") &&
          !llm::inClear("http://localhost:8090") && !llm::inClear("http://[::1]:8090") && !llm::inClear("not a url"));
}

// The whole path the mod takes, with a provider's headers: Claude's shape to a server that answers it.
static void testClaudePath(int port, Scene& s) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    std::string err;
    ai::Provider p = ai::resolve("claude", "", "http://127.0.0.1:" + std::to_string(port) + "/v1", "sk-ant-1", err);
    CHECK(err.empty());
    llm::configure({p.baseUrl, ai::headers(p, "sk-ant-1")}, 3000);
    g_answer = dlg::answerText(dlg::Answer{m.lines[3], "amused", "stay",
                                           {"Chat", "generic_interested"}, {"Tease", "vocal_fx_mock"}});
    uint64_t id = llm::post(p.path, ai::requestBody(p, you, m, dlg::Sampling()));
    llm::Result r;
    CHECK(waitResult(r, 5000) && r.id == id && r.ok && r.status == 200);
    std::string text, timing;
    CHECK(ai::readReply(p, r.body, text, timing, err) && text == g_answer);
    CHECK(has(g_lastRequest, "x-api-key: sk-ant-1") && has(g_lastRequest, "anthropic-version: 2023-06-01"));
    CHECK(has(g_lastRequest, "\"system\":") && !has(g_lastRequest, "\"role\":\"system\""));
    printf("claude path: %s (%s)\n", text.c_str(), timing.c_str());
}

// A streamed answer: its text is readable while it comes, and the finished body reads like any answer.
static void testStream(int port, Scene& s) {
    dlg::You& you = s.you;
    dlg::Mind& m = s.m;
    std::string err;
    ai::Provider p = ai::resolve("llama", "", "http://127.0.0.1:" + std::to_string(port) + "/v1", "", err);
    llm::configure({p.baseUrl, {}}, 5000);
    uint64_t id = llm::post("/stream", "{}", true);
    std::string seen, sse;
    bool sawBefore = false;
    llm::Result r;
    for (int i = 0; i < 100 && !llm::take(r); i++) {
        if (llm::partial(id, sse)) {
            std::string t = ai::streamedText(p, sse);
            if (!t.empty() && t != seen) seen = t, sawBefore = sawBefore || t.size() < 30;
        }
        Sleep(50);
    }
    CHECK(r.id == id && r.ok && r.status == 200);
    CHECK(sawBefore);  // the first words were there before the last came
    std::string text, timing;
    CHECK(ai::readReply(p, r.body, text, timing, err) && text == "say:Well, I think so. Maybe|amused|stay");
    CHECK(timing.find("prompt 5 tokens") == 0);
    printf("stream: %s (%s)\n", text.c_str(), timing.c_str());
    // A request with stream asks for it.
    dlg::Mind sm = m;
    sm.messages = {{"user", "hello"}};
    CHECK(has(ai::requestBody(p, you, sm, dlg::Sampling(), false, true), "\"stream\":true"));
    CHECK(has(ai::requestBody(p, you, sm, dlg::Sampling()), "\"stream\":false"));
}

// The free words of an answer being written, and the pieces they are spoken in.
static void testSayPieces() {
    std::string say;
    bool done;
    CHECK(!dlg::partialSay("sa", say, done) && !dlg::partialSay("vocal_fx_mock|x", say, done));
    CHECK(dlg::partialSay("say:", say, done) && say.empty() && !done);
    CHECK(dlg::partialSay(" say:Well, I", say, done) && say == "Well, I" && !done);
    CHECK(dlg::partialSay("say:Well, I think so. |amused|stay", say, done) && say == "Well, I think so." && done);
    std::string piece;
    size_t at = dlg::sayPiece("Well, I think", 0, false, 4, piece);
    CHECK(at == 0 && piece.empty());  // no boundary yet
    at = dlg::sayPiece("Well, I think so, but", 0, false, 4, piece);
    CHECK(piece == "Well, I think so," && at == 17);  // "Well," is one word short of four
    at = dlg::sayPiece("Well, I think so, but not now.", at, false, 4, piece);
    CHECK(piece.empty());  // "but not now." has no space after its end yet: not known to be the end
    at = dlg::sayPiece("Well, I think so, but not now.", 17, true, 4, piece);
    CHECK(piece == "but not now." && at == 30);
    CHECK(dlg::sayPiece("Yes.", 0, true, 4, piece) == 4 && piece == "Yes.");
    CHECK(dlg::sayPiece("Thanks", 7, true, 4, piece) == 6 && piece.empty());  // trimmed below the last piece: no crash
    CHECK(dlg::sayPiece("It costs 3.5 bucks, maybe more. Ok", 0, false, 4, piece) == 19 && piece == "It costs 3.5 bucks,");
}

// Free words keep to what an English voice can read (the multilingual replay: "Старик, huh?" echoed in Cyrillic).
static void testSayable() {
    CHECK(dlg::sayable("Старик, huh? Fifty-eight, not dead yet.", true) == "Huh? Fifty-eight, not dead yet.");
    CHECK(dlg::sayable("Twelve bucks. ありがとう!", true) == "Twelve bucks.");
    CHECK(dlg::sayable("Thanks, Старик, friend.", true) == "Thanks, friend.");
    CHECK(dlg::sayable("I said Привет and left.", true) == "I said and left.");
    CHECK(dlg::sayable("Nice \xF0\x9F\x98\x8A see you", true) == "Nice see you");  // an emoji
    CHECK(dlg::sayable("Привет", true).empty() && dlg::sayable("Привет", false).empty());
    const std::string plain = "well,  café au lait — très bien, señor… 5€";  // Latin letters, accents, signs: left as they are
    CHECK(dlg::sayable(plain, true) == plain && dlg::sayable(plain, false) == plain);
    CHECK(dlg::sayable("caf\xC3", false) == "caf");  // a character cut by the stream waits for its second byte
    // Text being written gives a prefix of what the whole gives, whatever byte it is cut at, but for spaces at its end (a
    // piece spoken ends at punctuation, never at a space): the pieces spoken still match.
    for (const std::string full : {std::string("One two three four, Старик, five six seven."), std::string("Старик, huh? Fine. Привет!"),
                                   std::string("Hi there, Старик. Bye now"), std::string("Okay ありがとう , sure")}) {
        const std::string all = dlg::sayable(full, false);
        for (size_t p = 0; p <= full.size(); p++) {
            std::string part = dlg::sayable(full.substr(0, p), false);
            while (!part.empty() && part.back() == ' ') part.pop_back();
            CHECK(all.compare(0, part.size(), part) == 0);
        }
    }
    std::string say;
    bool done;
    CHECK(dlg::partialSay("say:Старик, huh? Fine.|amused|stay", say, done) && done && say == "Huh? Fine.");
    CHECK(dlg::partialSay("say:Hello Стар", say, done) && !done && say == "Hello ");
    dlg::Answer foreign;
    std::string why;
    dlg::Mind fm;
    fm.free = true;
    CHECK(!dlg::parseAnswer("say:Привет!|neutral|stay|Greet|greet_friendly|Leave|goodbye_stranger", dlg::You(), fm, foreign, why) &&
          has(why, "another alphabet"));
    CHECK(dlg::parseAnswer("say:Старик, huh? Not dead yet.|amused|stay|Greet|greet_friendly|Leave|goodbye_stranger", dlg::You(), fm, foreign, why) &&
          foreign.say == "Huh? Not dead yet.");
}

// The voice stack's dialects.
static void testSpeechApi() {
    speechapi::Tts t;
    speechapi::Voice v;
    v.male = false, v.name = "441f375c";
    std::string b = speechapi::ttsRequest(t, "Hi \"there\".", v).body;
    CHECK(has(b, "\"model\":\"omni\"") && has(b, "\"input\":\"Hi \\\"there\\\".\"") && has(b, "\"voice\":\"441f375c\"") && !has(b, "voice_ref"));
    v.name.clear(), v.refB64 = "QUJD", v.refText = "abc";
    b = speechapi::ttsRequest(t, "x", v).body;
    CHECK(has(b, "\"voice_ref\":{\"type\":\"base64\",\"data\":\"QUJD\"}") && has(b, "\"reference_text\":\"abc\"") && !has(b, "\"voice\":"));
    t.provider = "openai", t.model = "tts-1", t.voiceMale = "onyx";
    v = speechapi::Voice();
    v.name = "alloy";
    b = speechapi::ttsRequest(t, "x", v).body;
    CHECK(has(b, "\"model\":\"tts-1\"") && has(b, "\"voice\":\"alloy\"") && has(b, "\"response_format\":\"wav\""));
    t.provider = "custom", t.path = "/api/tts", t.body = "{\"t\":{text},\"v\":{voice},\"m\":{model},\"r\":{ref_b64}}";
    v.name = "bob";
    auto rq = speechapi::ttsRequest(t, "yo", v);
    CHECK(rq.path == "/api/tts" && rq.body == "{\"t\":\"yo\",\"v\":\"bob\",\"m\":\"tts-1\",\"r\":\"\"}");
    speechapi::Stt st;
    CHECK(speechapi::check(st, speechapi::Tts()).empty());
    st.provider = "nope";
    CHECK(has(speechapi::check(st, speechapi::Tts()), "unknown stt_provider"));
    t.body.clear();
    CHECK(has(speechapi::check(speechapi::Stt(), t), "tts_body"));
    std::string wav, text, e2;
    std::string riff = std::string("RIFF\x24\0\0\0WAVEfmt ", 16) + "xxxxxxxx";
    CHECK(speechapi::ttsReply(riff, wav, e2) && wav == riff);
    CHECK(speechapi::ttsReply("{\"audio\":\"" + speechapi::base64(riff) + "\"}", wav, e2) && wav == riff);
    CHECK(!speechapi::ttsReply("ID3\x03\0\0", wav, e2) && has(e2, "MP3"));
    CHECK(!speechapi::ttsReply("{\"error\":{\"message\":\"no voice\"}}", wav, e2) && e2 == "no voice");
    CHECK(speechapi::unbase64(speechapi::base64("ab")) == "ab" && speechapi::unbase64(speechapi::base64("abc")) == "abc" && speechapi::base64("a") == "YQ==");
    CHECK(speechapi::sttReply("{\"text\":\" hello there \"}", text, e2) && text == "hello there");
    CHECK(speechapi::sttReply("plain words\n", text, e2) && text == "plain words");
    {
        std::vector<std::string> vocab = {"Jason", "Lucia", "Quincy Sims", "Quincy"};
        std::string ch;
        CHECK(names::correct("Comment ça va Lucira ?", vocab, &ch) == "Comment ça va Lucia ?" && ch == "Lucira -> Lucia");
        CHECK(names::correct("Hey Lusia, where is Jason going", vocab) == "Hey Lucia, where is Jason going");
        CHECK(names::correct("Lucia and Jason are fine, Jackson too, and lucy", vocab) == "Lucia and Jason are fine, Jackson too, and lucy");
        CHECK(names::correct("Quincey?", vocab) == "Quincy?");
    }
    auto rq3 = speechapi::sttRequest(speechapi::Stt(), "WAVDATA", "BND", "Jason, Lucia");
    CHECK(has(rq3.body, "name=\"prompt\"") && has(rq3.body, "Jason, Lucia"));
    CHECK(!has(speechapi::sttRequest(speechapi::Stt(), "W", "BND").body, "name=\"prompt\""));
    auto rq2 = speechapi::sttRequest(speechapi::Stt(), "WAVDATA", "BND");
    CHECK(rq2.path == "/v1/audio/transcriptions" && has(rq2.contentType, "boundary=BND") && has(rq2.body, "WAVDATA") && has(rq2.body, "name=\"model\""));
    auto vs = speechapi::parseVoices("{\"voices\":[\"a\",\"b\"]}");
    CHECK(vs.size() == 2 && vs[1] == "b");
}

// v9: model names, scenarios, acts, the scene's gist, what outlives a session.
static void testSceneWords() {
    using describe::model;
    describe::Model a = model("a_m_m_aa_corporate_formal_mixed_high_00");
    CHECK(a.kind == "ambient" && a.age == "middle-aged" && a.wealth == "well-off" && a.clothes == "formal clothes");
    CHECK(a.style == "dressed for the office" && has(a.trade, "office"));
    describe::Model b = model("a_f_o_aa_activewear_casual_mixed_mid_00");
    CHECK(b.age == "older" && b.wealth == "comfortable" && b.clothes == "casual clothes" && b.style == "in sports clothes");
    describe::Model c = model("a_m_x_aa_localbeachpop_mixed_mixed_high_00");
    CHECK(c.kind == "ambient" && c.age.empty() && c.style == "a beach local" && c.wealth == "well-off");
    describe::Model d = model("s_f_x_aa_airlineattendant_00");
    CHECK(d.kind == "service" && d.role == "airlineattendant");
    describe::Model e = model("s_f_m_prison_guard_00");
    CHECK(e.kind == "service" && e.role == "prison guard");
    describe::Model f = model("g_m_m_kingfishers_00");
    CHECK(f.kind == "gang" && f.role == "kingfishers");
    describe::Model g = model("cs_boobie_ike");
    CHECK(g.kind == "story" && g.role == "boobie ike");
    {   // the game's own word for the job: a two-letter area code is not part of it, the place word is cut off
        describe::Model sal = model("s_f_x_pg_pearlhousesalon_00");
        CHECK(sal.kind == "service" && sal.role == "pearlhousesalon" && describe::roleWords(sal.role) == "pearl house salon");
        CHECK(has(describe::jobText(sal), "they work as or at: pearl house salon") && has(describe::lookText(sal), "uniform of: pearl house salon"));
        CHECK(describe::roleWords("banktellerhigh") == "bank teller (upscale)" && describe::roleWords("hotelstafffrontdeskmid") == "hotel staff front desk (mid-range)");
        CHECK(describe::roleWords("burgershotstaff") == "burger shot staff" && describe::roleWords("airlineattendant") == "airline attendant");
        CHECK(describe::roleWords("prison guard") == "prison guard" && describe::roleWords("yhotelstaffvaletsupervisor") == "hotel staff valet supervisor");
        CHECK(describe::roleWords("kingfishers") == "kingfishers" && describe::roleWords("").empty());
        describe::Model bld = model("a_m_m_aa_localbeachpop_casual_athletic_mid_00");
        CHECK(bld.build == "athletic" && has(describe::lookText(bld), "athletic") && model("a_m_m_aa_corporate_formal_mixed_high_00").build.empty());
        CHECK(describe::jobText(model("a_m_m_aa_corporate_formal_mixed_high_00")).empty());
        dlg::Mind jm;
        jm.persona = "Tula Ortiz, a bartender in her thirties."; jm.scene = "It is 17:01, afternoon and you are in a barber shop."; jm.job = describe::jobText(sal);
        const std::string msg = dlg::sceneMessage(jm, dlg::You());
        CHECK(has(msg, "the facts win") && has(msg, "Facts from the game, certain: It is 17:01") && has(msg, "Their job is certain too: they work as or at: pearl house salon"));
        CHECK(has(dlg::systemPrompt(dlg::You()), "THE GAME'S FACTS BEAT THE PERSONA"));
        dlg::Mind story; story.persona = "Lucia."; story.relation = "your partner";
        CHECK(!has(dlg::sceneMessage(story, dlg::You()), "a sketch"));
    }
    describe::Model h = model("s_m_y_cop_00");
    CHECK(h.kind == "police");
    CHECK(model("").kind.empty() && model("zzz").kind == "other");
    CHECK(has(describe::lookText(a), "well-off") && has(describe::lookText(a), "middle-aged"));
    CHECK(describe::scenarioText("sit_ground_smoke_pipe") == "sitting on the ground smoking a pipe");
    CHECK(describe::scenarioText("lean_wall_back_drink_gangvibe") == "leaning against a wall with a drink with a tough air");
    // "He is standing on their phone" (2026-12-22 playtest): read as standing on it, and "their" for a man.
    CHECK(describe::scenarioText("stand_cellphone_payterminal") == "standing with their phone out at a payment terminal");
    CHECK(describe::possessive(describe::scenarioText("stand_cellphone"), "his") == "standing with his phone out");
    CHECK(describe::possessive("their makeup, their nails, theirs", "her") == "her makeup, her nails, theirs");
    CHECK(describe::scenarioText("").empty() && describe::scenarioText("walk") == "walking");
    // The strip club (2026-12-21 playtest: "She is standing dancing provocatively waiting dancer", "She is standing shopkeeper").
    CHECK(describe::scenarioText("stand_dance_sexy_waiting_dancer") == "dancing provocatively waiting for a customer (a dancer at work)");
    CHECK(describe::scenarioText("stand_shopkeeper") == "standing behind the counter, minding the shop");
    CHECK(describe::scenarioText("lean_booth_dance_twerk") == "leaning in a booth dancing twerking");
    CHECK(describe::scenarioSeated("sit_chair_attable") && describe::scenarioSeated("lying_beachchair_read_book") && !describe::scenarioSeated("stand_smoke"));
    // The acts the model may name are the ones the grammar offers, and the prompt says what each does.
    dlg::You jy;
    jy.name = "Jason", jy.male = true;
    jy.lines = {"greet", "bye", "mock"};
    dlg::Mind jm;
    jm.lines = {"greet_friendly", "goodbye_response", "plead"};
    std::string gram = dlg::grammar(jy, jm);
    for (const char* act : {"\"follow\"", "\"stop_following\"", "\"hands_up\"", "\"walk_away\"", "\"flee\"", "\"fight\"", "\"stay\"",
                            "\"smoke\"", "\"drink\"", "\"dance\"", "\"phone\"", "\"cheer\"", "\"stretch\""})
        CHECK(has(gram, act));
    std::string sys = dlg::systemPrompt(jy);
    CHECK(has(sys, "hands_up") && has(sys, "[Now:") && has(sys, "Boobie Ike") && has(sys, "unless he gave it"));
    dlg::Answer ans;
    std::string jerr;
    jm.free = true;
    CHECK(dlg::parseAnswer("say:I'll come along.|friendly|follow|Greet|greet|Taunt|mock", jy, jm, ans, jerr) && ans.act == "follow");
    CHECK(dlg::parseAnswer("plead|scared|hands_up|Greet|greet|Taunt|mock", jy, jm, ans, jerr) && ans.act == "hands_up");
    CHECK(dlg::parseAnswer("plead|neutral|dance|Greet|greet|Taunt|mock", jy, jm, ans, jerr) && ans.act == "dance");
    CHECK(dlg::parseAnswer("plead|neutral|smoke|Greet|greet|Taunt|mock", jy, jm, ans, jerr) && ans.act == "smoke");
    CHECK(dlg::parseAnswer("plead|neutral|moonwalk|Greet|greet|Taunt|mock", jy, jm, ans, jerr) && ans.act == "stay");  // not in the list
    // The prompt says how to play the person, and what each body act is for.
    CHECK(has(sys, "HOW TO PLAY THEM") && has(sys, "smoke (lights a cigarette)") && has(sys, "never while afraid"));
    // Two peds that share a voice are told apart by their manner, which is the same for the same ped.
    {
        std::string m1 = dlg::manner(1001), m2 = dlg::manner(1001);
        CHECK(m1 == m2 && has(m1, "Manner:") && has(m1, "On their mind lately:"));
        int different = 0;
        for (uint64_t s = 1; s < 30; s++) different += dlg::manner(s) != dlg::manner(s + 1);
        CHECK(different >= 25);  // neighbouring seeds rarely draw the same two phrases
    }
    // What a recorded line said, in words: the context names are the game's.
    CHECK(dlg::sayingWords("generic_greet") == "a greeting" && dlg::sayingWords("insult_response_dismissive") == "an insult or a retort");
    CHECK(dlg::sayingWords("listening_bored") == "listening to someone" && dlg::sayingWords("strange_ctx_name") == "strange ctx name");
    // A wordless sound is not something anyone was "heard saying"; a job's line is said in the words of what it does.
    CHECK(dlg::sayingWords("vocal_fx_dancing").empty() && dlg::sayingWords("vocal_fx_private_dance_lvl2").empty());
    CHECK(dlg::sayingWords("bartender_welcome") == "a welcome" && dlg::sayingWords("phone_mutter_disgusted") == "muttering into the phone");
    CHECK(dlg::sayingWords("bottle_girl_deliver_bottle") == "bringing a bottle to a table" && dlg::sayingWords("dancer_farewell") == "a goodbye");
    // The job a line says: certain, like a uniform (the bartender of the playtest was given a male dog walker's persona).
    CHECK(dlg::jobOfContext("bartender_welcome_club") == "a bartender here, serving drinks");
    CHECK(dlg::jobOfContext("Dancer_lap_dance_private_start").find("a dancer at the club") == 0);
    CHECK(dlg::jobOfContext("vocal_fx_private_dance_lvl3").find("a dancer") == 0 && dlg::jobOfContext("generic_greet").empty());
    for (int i = 0; i < dlg::kJobProbeCount; i++) CHECK(!dlg::jobOfContext(dlg::kJobProbes[i]).empty());
    // The language paragraph: any language is understood, answered in English, never "I didn't catch that".
    CHECK(has(dlg::systemPrompt(dlg::You()), "never say you didn't catch, follow or understand it"));
    CHECK(has(dlg::systemPrompt(dlg::You()), "may speak any language") && !has(dlg::systemPrompt(dlg::You()), "often speaks French"));
    // The persona keeps to the age band the model name gives.
    for (uint64_t seed = 1; seed < 40; seed++) {
        std::string p1 = dlg::persona(seed, true, "a well-off tourist", "older"), p2 = dlg::persona(seed, false, nullptr, "young");
        CHECK(has(p1, "sixties") || has(p1, "seventies"));
        CHECK(has(p2, "twenties") || has(p2, "thirties"));
    }
    CHECK(dlg::persona(77, true) == dlg::persona(77, true, nullptr, nullptr));
    // The gist of a scene, for the passer-by's memory.
    jm.messages = {{"user", "A new scene..."},
                  {"user", "Jason said aloud: \"Got a light?\""},
                  {"assistant", "say:Sorry, I don't smoke.|neutral|stay|Greet|greet|Taunt|mock"},
                  {"user", "[Now: Jason is pointing a pistol at her.] Jason said aloud: \"Give me your bag.\""},
                  {"assistant", "plead|scared|hands_up|Greet|greet|Taunt|mock"}};
    jm.male = false;
    std::string gi = dlg::gist(jm, jy);
    CHECK(has(gi, "Got a light?") && has(gi, "Sorry, I don't smoke") && has(gi, "Give me your bag") && has(gi, "plead"));
    CHECK(dlg::gist(dlg::Mind(), jy).empty());
    // A long talk keeps what fits, newest first, and says how much is left out; an early turn of a short one stays.
    {
        dlg::Mind lg = jm;
        lg.messages = {{"user", "A new scene..."}};
        for (int i = 0; i < 12; i++) {
            lg.messages.push_back({"user", "Jason said aloud: \"Question number " + std::to_string(i) + ", and a little more to say about it.\""});
            lg.messages.push_back({"assistant", "say:Answer number " + std::to_string(i) + ", with a few words of my own to go with it.|neutral|stay|Greet|greet|Taunt|mock"});
        }
        const std::string lgist = dlg::gist(lg, jy);
        CHECK(has(lgist, "Answer number 11") && has(lgist, "Question number 8") && !has(lgist, "Question number 0,") &&
              has(lgist, "earlier exchanges)"));
        CHECK(lgist.size() < 1000);
        dlg::Mind sh = jm;
        sh.messages = {{"user", "A new scene..."}};
        for (const char* s : {"It's the cops, man.", "Follow me.", "Go away then."}) {
            sh.messages.push_back({"user", std::string("Jason said aloud: \"") + s + "\""});
            sh.messages.push_back({"assistant", "say:Okay.|neutral|stay|Greet|greet|Taunt|mock"});
        }
        const std::string s3 = dlg::gist(sh, jy);
        CHECK(has(s3, "It's the cops, man") && has(s3, "Go away then") && !has(s3, "earlier exchanges"));
    }
    // What outlives a session.
    chronicle::clear();
    chronicle::load(L"");
    CHECK(chronicle::ago(30) == "a moment ago" && chronicle::ago(600) == "10 minutes ago" && chronicle::ago(7200) == "2 hours ago");
    CHECK(chronicle::ago(30 * 3600) == "yesterday" && chronicle::ago(5 * 86400) == "5 days ago");
    std::wstring path = L"swtest-memory.txt";  // in the directory the test runs in
    DeleteFileW(path.c_str());
    chronicle::load(path);
    chronicle::noteStreet("Ocean Drive", "a man pulled a pistol on a passer-by");
    chronicle::noteCharacter("Cal Hampton", "Jason told him about the job");
    chronicle::load(path);  // a new session
    long long now = static_cast<long long>(time(nullptr));
    // Ten minutes, and no more: what is older is not told to the model, a story character's notes included.
    CHECK(chronicle::window() == 600);
    auto r = chronicle::rumours("Ocean Drive", 5, now + 300);
    CHECK(r.size() == 1 && has(r[0], "5 minutes ago") && has(r[0], "pulled a pistol"));
    CHECK(chronicle::rumours("Ocean Drive", 5, now + 700).empty());  // too old to be heard of
    auto cn = chronicle::characterNotes("Cal Hampton", 6, now + 540);
    CHECK(cn.size() == 1 && has(cn[0], "9 minutes ago") && has(cn[0], "the job"));
    // Only notes written before `before`: this session's scenes are told from the NPC's own memory, not twice.
    CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 540, now + 1).size() == 1);
    CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 540, now - 60).empty());
    CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 7200).empty());  // two hours later he has forgotten
    chronicle::setWindow(3600);                                               // the ini's memory_minutes
    CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 1800).size() == 1);
    chronicle::setWindow(0);                                                  // unset: back to ten minutes
    CHECK(chronicle::window() == 600);
    CHECK(chronicle::characterNotes("Lori Heder").empty());
    // Past 300 lines the file is written again, all at once, with the newest 220; lines are then added to it again. The
    // 2 lines above and 305 more: at the 299th, 301 lines become 220 (notes 79 to 298), then 6 more.
    for (int i = 0; i < 305; i++) chronicle::noteCharacter("Lori Heder", "note " + std::to_string(i));
    chronicle::load(path);
    auto lori = chronicle::characterNotes("Lori Heder", 1000, now + 60);
    CHECK(lori.size() == 226 && has(lori.front(), "note 79") && has(lori.back(), "note 304"));
    CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 60).empty() && GetFileAttributesW((path + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
    DeleteFileW(path.c_str());
}

// The conversation log: one JSON object a line, parseable, with the quotes of what was said escaped.
static void testConversationLog() {
    convlog::Event e("turn");
    e.num("scene", 3).str("you_said", "He said \"hi\"\nthen left").flag("scripted_menu", false).real("model_ms", 812.34).list("remembers", {"a", "b\"c"});
    std::string line = e.json("2026-12-15T19:20:11.123", "20261215-192011");
    CHECK(line.find('\n') == std::string::npos);
    json::Value v;
    std::string perr;
    CHECK(json::parse(line, v, perr));
    CHECK(v["event"].str() == "turn" && v["session"].str() == "20261215-192011" && v["scene"].num() == 3);
    CHECK(v["you_said"].str() == "He said \"hi\"\nthen left" && v["remembers"][1].str() == "b\"c" && v["model_ms"].num() > 812.2);
    CHECK(!convlog::on());  // no path: off, and write() does nothing
    convlog::write(e);
    std::wstring lp = L"swtest-conversations.jsonl";
    DeleteFileW(lp.c_str());
    convlog::open(lp, "test");
    CHECK(convlog::on() && convlog::nextScene() == 1 && convlog::nextScene() == 2);
    convlog::write(convlog::Event("scene_start").num("scene", 1).str("persona", "Maria"));
    FILE* lf = _wfopen(lp.c_str(), L"rb");
    std::string content;
    char cb[512];
    for (size_t n; lf && (n = fread(cb, 1, sizeof(cb), lf)) > 0;) content.append(cb, n);
    if (lf) fclose(lf);
    int lines = 0;
    for (char ch : content) lines += ch == '\n';
    CHECK(lines == 2 && content.find("\"event\":\"session\"") != std::string::npos && content.find("\"persona\":\"Maria\"") != std::string::npos);
    // The file stays open between events, each line flushed: it was read whole above while open. close() lets it go.
    convlog::close();
    CHECK(!convlog::on() && DeleteFileW(lp.c_str()));
    convlog::write(convlog::Event("scene_start"));  // off: nothing is written
    CHECK(GetFileAttributesW(lp.c_str()) == INVALID_FILE_ATTRIBUTES);
    convlog::open(L"", "");
    DeleteFileW(lp.c_str());
}

// The roster: long-term memory and respawn (both OFF in the plugin; this is the arithmetic and the file).
static void testRoster() {
    roster::clear();
    roster::g_settings = roster::Settings();
    CHECK(!roster::g_settings.longTerm && !roster::g_settings.respawn);  // off by default
    const long long T = 1800000000;                                      // a fixed "now"
    roster::Record& a = roster::open(0xABCDEF0123456789ull, 0x84a40358u, 0x84a40358u, false, "Maria, a woman in her twenties, a bartender; dry. Manner: dry.", T);
    const uint32_t aid = a.id;
    roster::SceneSummary s;
    s.now = T + 100, s.turns = 9, s.seconds = 200, s.gist = "Jason asked for a light and she said no", s.mood = "amused", s.you = "Jason", s.male = false;
    s.where.set = true, s.where.x = 100.f, s.where.y = 200.f, s.where.z = 10.f, s.where.hour = 23, s.where.street = "Ocean Drive";
    roster::closeScene(*roster::find(aid), s);
    {
        const roster::Record& r = *roster::find(aid);
        CHECK(r.scenes == 1 && r.turns == 9 && r.talkSeconds == 200 && r.mood == "amused" && r.notes.size() == 1);
        CHECK(has(r.notes[0].text, "Jason talked with her: Jason asked for a light") && has(r.notes[0].text, "She ended amused."));
        CHECK(std::find(r.tags.begin(), r.tags.end(), "friendly") != r.tags.end());
    }
    // Nothing qualifies while the switches are off; then the thresholds and the absence apply.
    CHECK(roster::respawnWeight(*roster::find(aid), T + 100 + 7200) == 0);
    roster::g_settings.longTerm = roster::g_settings.respawn = true;
    CHECK(roster::respawnWeight(*roster::find(aid), T + 100 + 600) == 0);      // seen 10 minutes ago: too soon
    CHECK(roster::respawnWeight(*roster::find(aid), T + 100 + 7200) > 1.0);    // long talk, friendly, 2 hours ago
    CHECK(roster::pickRecord(T + 100 + 7200, 7) == aid && roster::pickRecord(T + 100 + 600, 7) == 0);
    roster::g_settings.minTalkSeconds = 300;                                   // a talk of 200 s is no longer a long one
    CHECK(roster::respawnWeight(*roster::find(aid), T + 100 + 7200) == 0);
    roster::g_settings.minTalkSeconds = 120;
    roster::markOut(aid, true);                                                // already out in the world
    CHECK(roster::respawnWeight(*roster::find(aid), T + 100 + 7200) == 0);
    roster::markOut(aid, false);
    // What the model is told: the relationship, then the dated notes; the session's own are not told twice.
    {
        auto lines = roster::memoryLines(*roster::find(aid), T + 100 + 3 * 86400, "Jason", {});
        CHECK(lines.size() == 2 && has(lines[0], "talked with her once") && has(lines[0], "usually part on good terms"));
        CHECK(has(lines[1], "3 days ago, Jason talked with her") );
        CHECK(roster::memoryLines(*roster::find(aid), T + 200, "Jason", {T + 101}).size() == 1);  // the note is the session's own: only the relationship line
        CHECK(has(roster::reunionLine(*roster::find(aid), T + 100 + 7200, "Collins Ave"), "2 hours ago on Ocean Drive; this is Collins Ave."));
    }
    // A scene where she ran: it is remembered, and she is far less likely to be brought back.
    {
        const double before = roster::respawnWeight(*roster::find(aid), T + 100 + 7200);
        roster::SceneSummary f = s;
        f.now = T + 400, f.act = "flee", f.mood = "scared";
        roster::closeScene(*roster::find(aid), f);
        const roster::Record& r = *roster::find(aid);
        CHECK(r.notes.size() == 2 && r.notes[1].weight >= 3 && has(r.notes[1].text, "ran off"));
        CHECK(std::find(r.tags.begin(), r.tags.end(), "fled") != r.tags.end());
        CHECK(roster::respawnWeight(r, T + 400 + 7200) < before * 0.5);
        CHECK(has(roster::relationship(r, T + 500, "Jason", false), "once ran from Jason"));
    }
    // Notes are capped; the heaviest and the newest stay.
    {
        roster::g_settings.maxNotes = 4;
        roster::Record& r = *roster::find(aid);
        for (int i = 0; i < 6; i++) {
            roster::SceneSummary n = s;
            n.now = T + 1000 + i, n.act = "", n.turns = 2, n.gist = "talk number " + std::to_string(i);
            roster::closeScene(r, n);
        }
        CHECK(r.notes.size() == 4);
        CHECK(has(r.notes.back().text, "talk number 5"));
        bool kept = false;
        for (auto& n : r.notes) kept = kept || has(n.text, "ran off");  // weight 3: it outlives the ordinary ones
        CHECK(kept);
        roster::g_settings.maxNotes = 10;
    }
    // Who a ped is taken for: same model, same voice, within the radius, and only then.
    CHECK(roster::match(0xABCDEF0123456789ull, 0x84a40358u, 102.f, 201.f, 10.f) == aid);
    CHECK(roster::match(0xABCDEF0123456789ull, 0x84a40358u, 130.f, 200.f, 10.f) == 0);    // too far
    CHECK(roster::match(0x1111ull, 0x84a40358u, 100.f, 200.f, 10.f) == 0);               // another model
    CHECK(roster::match(0xABCDEF0123456789ull, 0x99999999u, 100.f, 200.f, 10.f) == 0);   // another voice
    CHECK(roster::match(0xABCDEF0123456789ull, 0, 100.f, 200.f, 10.f) == 0);             // voice unknown: never guessed
    roster::markOut(aid, true);
    CHECK(roster::match(0xABCDEF0123456789ull, 0x84a40358u, 100.f, 200.f, 10.f) == 0);   // already out as a respawned ped
    CHECK(!roster::anyNear(0xABCDEF0123456789ull, 100.f, 200.f, 10.f));
    roster::markOut(aid, false);
    // The look before the voice is asked for: a record of that model near there, whatever its speaker.
    CHECK(roster::anyNear(0xABCDEF0123456789ull, 102.f, 201.f, 10.f) && !roster::anyNear(0xABCDEF0123456789ull, 130.f, 200.f, 10.f));
    CHECK(!roster::anyNear(0x1111ull, 100.f, 200.f, 10.f) && !roster::anyNear(0, 100.f, 200.f, 10.f));
    // A file written before holds a heap address as the speaker (GET_AMBIENT_VOICE_NAME_HASH): rekey makes it from the voice,
    // the lowest of its twins, so the same person met as another twin is still found.
    roster::find(aid)->speaker = 0x847c7b20u;
    CHECK(roster::match(0xABCDEF0123456789ull, 0x84a40358u, 100.f, 200.f, 10.f) == 0);
    roster::rekey([](uint32_t v) { return v == 0x84a40358u || v == 0x84a40999u ? 0x84a40001u : v; });
    CHECK(roster::find(aid)->speaker == 0x84a40001u && roster::find(aid)->voice == 0x84a40358u);
    CHECK(roster::match(0xABCDEF0123456789ull, 0x84a40001u, 100.f, 200.f, 10.f) == aid);
    roster::rekey([](uint32_t v) { return v; });
    // Places: where a person may be put, out of view, at a distance, on her own street, at her hour.
    {
        auto sp = [](float x, float y, int h, const char* street) {
            roster::Spot p;
            p.x = x, p.y = y, p.hour = h, p.street = street, p.at = 1800000000;
            return p;
        };
        roster::noteSpot(sp(150, 0, 22, "Ocean Drive"));
        roster::noteSpot(sp(153, 1, 23, "Ocean Drive"));  // within 8 m and 2 hours: the same spot
        CHECK(roster::spots().size() == 1);
        roster::noteSpot(sp(10, 0, 22, "Ocean Drive"));    // 10 m from the player: too close
        roster::noteSpot(sp(0, 150, 22, "Collins Ave"));
        roster::noteSpot(sp(0, -160, 9, "Collins Ave"));
        roster::noteSpot(sp(5000, 0, 22, "Ocean Drive"));  // too far
        roster::Spot in = sp(-120, 0, 22, "Ocean Drive");
        in.indoors = true;
        roster::noteSpot(in);                              // a spot indoors is never used
        auto none = [](const roster::Spot&) { return false; };
        const int pick = roster::pickSpot(*roster::find(aid), 0, 0, 0, 23, 1, none);
        CHECK(pick >= 0 && roster::spots()[static_cast<size_t>(pick)].x > 100 && roster::spots()[static_cast<size_t>(pick)].street == "Ocean Drive");
        // The best one is in view: the next best is taken; with all in view, none.
        auto noBest = [](const roster::Spot& p) { return p.x > 100; };
        const int second = roster::pickSpot(*roster::find(aid), 0, 0, 0, 23, 1, noBest);
        CHECK(second >= 0 && roster::spots()[static_cast<size_t>(second)].street == "Collins Ave");
        CHECK(roster::pickSpot(*roster::find(aid), 0, 0, 0, 23, 1, [](const roster::Spot&) { return true; }) == -1);
        int from = 0, to = 0;
        roster::hoursOf("Maria, a woman in her twenties, a bartender; dry.", from, to);
        CHECK(from == 17 && to == 5);
        roster::hoursOf("Ray, a man, someone nobody can place", from, to);
        CHECK(from == to);
    }
    // The file: what was written is what is read (numbers, quotes and accents included), and a spot is a spot.
    {
        std::wstring rp = L"swtest-roster.jsonl";
        DeleteFileW(rp.c_str());
        roster::load(rp);  // a missing file: an empty roster, and the path to write to
        CHECK(roster::records().empty() && roster::spots().empty());
        roster::Record& r = roster::open(0xABCDEF0123456789ull, 0x84a40358u, 0x84a40358u, false, "Mar\xc3\xad" "a \"Mari\" O'Neil, a bartender", T);
        const uint32_t id = r.id;
        roster::closeScene(r, s);
        roster::Spot p;
        p.x = 12.5f, p.y = -40.f, p.z = 3.f, p.hour = 21, p.street = "Collins Ave", p.at = T;
        roster::noteSpot(p);
        CHECK(roster::save() && GetFileAttributesW((rp + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
        roster::load(rp);
        CHECK(roster::records().size() == 1 && roster::spots().size() == 1);
        const roster::Record* b = roster::find(id);
        CHECK(b && b->persona == "Mar\xc3\xad" "a \"Mari\" O'Neil, a bartender" && b->mood == "amused" && b->notes.size() == 1);
        CHECK(b && b->model == 0xABCDEF0123456789ull && b->speaker == 0x84a40358u && !b->male && b->talkSeconds == 200 && b->turns == 9);
        CHECK(b && b->anchor.set && b->anchor.street == "Ocean Drive" && b->anchor.hour == 23 && b->notes[0].at == T + 100);
        CHECK(roster::spots()[0].street == "Collins Ave" && roster::spots()[0].hour == 21);
        CHECK(roster::open(1, 2, 3, true, "x", T).id == id + 1);  // ids go on from the file's
        DeleteFileW(rp.c_str());
        roster::load(L"");
    }
    roster::clear();
    roster::g_settings = roster::Settings();
}

// charline.h: a line of VoiceCity.characters.txt; text.h: a story voice is joaat of its voice name.
static void testCharacterLines() {
    characters::Line l;
    CHECK(characters::parseLine("f7550e55|Cal Hampton|Cal, a man.|With Jason, a buddy.|cs_cal, CS_Cal_Fishing\r", l));
    CHECK(l.voice == 0xf7550e55u && l.name == "Cal Hampton" && l.persona == "Cal, a man." && l.relation == "With Jason, a buddy.");
    CHECK(l.models.size() == 2 && l.models[0] == "cs_cal" && l.models[1] == "cs_cal_fishing");
    CHECK(characters::parseLine("2fe5af54|Lucia|Lucia, a woman.|{you} is her partner.", l) && l.models.empty() && l.relation == "{you} is her partner.");
    CHECK(characters::parseLine("1fef187b|Dre'Quan|Dre'Quan, a man.", l) && l.relation.empty());
    CHECK(!characters::parseLine("# a comment|x|y", l) && !characters::parseLine("", l) && !characters::parseLine("0|x|y", l) &&
          !characters::parseLine("f7550e55||y", l) && !characters::parseLine("f7550e55|x", l));
    // The voice name ADD_PED_TO_CONVERSATION is given hashes to the voice id of dialogue_links.json, whatever its case.
    CHECK(text::joaat("cal") == 0xf7550e55u && text::joaat("CAL") == 0xf7550e55u && text::joaat("jason") == 0x257e5bacu &&
          text::joaat("lucia") == 0x2fe5af54u && text::joaat("lori_heder") == 0xb9b8484du);
    // The name a conversation's subtitle shows its speaker by (VoiceCity.speakers.txt) is a character's whole name or its
    // first word, whatever the case; never a part of a word, nor its surname alone.
    CHECK(text::isNameOf("Ann", "Ann Smith") && text::isNameOf("ann smith", "Ann Smith") && text::isNameOf("JASON", "Jason"));
    CHECK(!text::isNameOf("An", "Ann Smith") && !text::isNameOf("Smith", "Ann Smith") && !text::isNameOf("Anne", "Ann") &&
          !text::isNameOf("", "Ann") && !text::isNameOf("Ann", "") && !text::isNameOf("Ann Smith", "Ann"));
}

// textfile.h: the ini reader (VoiceCity.llm.ini, VoiceCity.voice.ini).
static void testIniReader() {
    const std::string longKey = "sk-proj-" + std::string(300, 'x');  // a project key is longer than the old 159-character cap
    const std::string ini = "\xEF\xBB\xBF" "enabled=1\r\n# provider=nope\r\n  provider = openai  \r\n\r\nno equals here\r\n=no key\r\n"
                            "api_key=" + longKey + "\r\nbase_url=https://h/v1?a=b#c\r\nmodel=\r\nsubtitles = 0\nlast=1";
    std::vector<std::pair<std::string, std::string>> got;
    textfile::forEachSetting(ini, [&](const std::string& k, const std::string& v) { got.emplace_back(k, v); });
    CHECK(got.size() == 7);
    CHECK(got.size() == 7 && got[0] == std::make_pair(std::string("enabled"), std::string("1")) && got[1].second == "openai");
    CHECK(got.size() == 7 && got[2].second == longKey && got[3].second == "https://h/v1?a=b#c" && got[4].first == "model" && got[4].second.empty());
    CHECK(got.size() == 7 && got[5] == std::make_pair(std::string("subtitles"), std::string("0")) && got[6].second == "1");
    CHECK(textfile::trim(" \t a b \r\n") == "a b" && textfile::trim(" \r\n").empty());
    CHECK(textfile::readFile(L"swtest-no-such-file.txt").empty());
    {  // the bytes as they are: CR, NUL and all, past any buffer's size
        const std::wstring rf = L"swtest-readfile.txt";
        const std::string bytes = std::string("a\r\nb\0c", 6) + std::string(70000, 'x');
        if (FILE* f = _wfopen(rf.c_str(), L"wb")) {
            fwrite(bytes.data(), 1, bytes.size(), f);
            fclose(f);
        }
        CHECK(textfile::readFile(rf) == bytes);
        DeleteFileW(rf.c_str());
    }
    {  // all or nothing: the file replaced whole and no temporary file left; when it cannot be, the old one stays as it was
        const std::wstring wf = L"swtest-writefile.txt";
        CHECK(textfile::writeFile(wf, "first") && textfile::writeFile(wf, "second, longer") && textfile::readFile(wf) == "second, longer");
        CHECK(GetFileAttributesW((wf + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
        CHECK(!textfile::writeFile(L"swtest-no-such-folder\\x.txt", "x"));
        FILE* held = _wfsopen(wf.c_str(), L"rb", _SH_DENYNO);  // open without leave to delete it: it cannot be replaced
        CHECK(held && !textfile::writeFile(wf, "third"));
        if (held) fclose(held);
        CHECK(textfile::readFile(wf) == "second, longer" && GetFileAttributesW((wf + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
        DeleteFileW(wf.c_str());
    }
    // Lines: the mark skipped, CRLF and LF alike, empty lines kept, the last one without a break, any length.
    std::vector<std::string> lines;
    textfile::forEachLine("\xEF\xBB\xBF" "one\r\n\r\ntwo\n" + std::string(5000, 'z'), [&](const std::string& l) { lines.push_back(l); });
    CHECK(lines.size() == 4 && lines[0] == "one" && lines[1].empty() && lines[2] == "two" && lines[3].size() == 5000);
    // Tables: "<hex key> <words>"; the mark, comments, key 0, no words and blank lines skipped; spaces and tabs around.
    std::vector<std::pair<unsigned long long, std::string>> keyed;
    textfile::forEachKeyed("\xEF\xBB\xBF" "0f3c a bar\r\n# 0a01 a comment\r\n0000 key zero\r\n0b0b\r\n\r\n  1a2b\t the docks  \r\nffffffffffffffff top\n",
                           [&](unsigned long long k, const std::string& w) { keyed.emplace_back(k, w); });
    CHECK(keyed.size() == 3 && keyed[0] == std::make_pair(0x0f3cull, std::string("a bar")) &&
          keyed[1] == std::make_pair(0x1a2bull, std::string("the docks")) && keyed[2].first == 0xffffffffffffffffull);
}

// ambientfile.h: VoiceCity.ambient.txt, parsed in its own buffer.
static void testAmbientFile() {
    ambientfile::Table t;
    const std::string text = "\xEF\xBB\xBF" "GREET\t0\t1500\tbefore any voice\r\n"  // no voice yet: skipped
                             "v 84a40358\r\n"
                             "GREET\t0\t1500\tHey there.\r\n"
                             "Bump\t2\t900\tWatch it!\r\n"
                             "Bump\t3\t950\tOi, careful.\r\n"
                             "broken\t0\r\n"                   // fields missing
                             "empty\t0\t100\t\r\n"             // no words
                             "GREET\t0\t2000\tSecond copy.\r\n"  // a key seen twice: the first stays
                             "v 1\n"
                             "greet\t0\t700\tYo.";             // LF, and no break at the end
    CHECK(t.parse(text));
    const ambientfile::Table::Counts& c = t.counts();
    CHECK(c.voices == 2 && c.lines == 3 && c.takes == 2 && c.twice == 1);
    CHECK(t.hasVoice(0x84a40358u) && t.hasVoice(1) && !t.hasVoice(2));
    const ambientfile::Words w = t.find(0x84a40358u, "greet");  // names without case
    CHECK(w.text == "Hey there." && w.ms == 1500);
    CHECK(t.find(0x84a40358u, "BUMP", 3).text == "Oi, careful." && t.find(0x84a40358u, "bump", 2).ms == 900);
    CHECK(t.find(0x84a40358u, "bump").text.empty() && t.find(0x84a40358u, "empty").text.empty() &&
          t.find(0x84a40358u, "broken").text.empty());
    CHECK(t.find(1, "GREET").text == "Yo." && t.find(1, "GREET").ms == 700 && t.find(2, "GREET").text.empty());
    // The speech probe's guess at the take, from how long the game says the line is.
    const std::vector<ambientfile::Take> takes = t.takes(0x84a40358u, "bump");
    CHECK(takes.size() == 2 && takes[0].take == 2 && takes[1].take == 3 && takes[1].text == "Oi, careful.");
    CHECK(t.takes(0x84a40358u, "greet").empty() && t.takes(2, "bump").empty());
    CHECK(ambientfile::matchByLength(takes, 945) == "2 takes, closest is take 3 (950 ms, off by 5 ms, the next by 45 ms): \"Oi, careful.\"");
    CHECK(ambientfile::matchByLength(takes, 880) == "2 takes, closest is take 2 (900 ms, off by 20 ms, the next by 70 ms): \"Watch it!\"");
    CHECK(ambientfile::matchByLength({takes[0]}, 900) == "1 takes, closest is take 2 (900 ms, off by 0 ms): \"Watch it!\"");
    CHECK(ambientfile::matchByLength({}, 900) == "no single takes");
    // A stop asked for while it reads: the table stays as it was.
    std::atomic<bool> stop{true};
    CHECK(!t.parse("v 2\nX\t0\t1\tno\n", &stop) && !t.hasVoice(2) && t.find(1, "greet").text == "Yo.");
}

// ambientfile.h: the take a recording's name stands for; ambientline.h: when a line is handed on, and with what.
static void testAmbientLine() {
    const ambientfile::Recorded plain = ambientfile::recordedTake(text::joaat("generic_greet_02"), "GENERIC_GREET", true);
    CHECK(plain.take == 2 && plain.name == "GENERIC_GREET");
    const ambientfile::Recorded sexed = ambientfile::recordedTake(text::joaat("bump_female_11"), "bump", false);
    CHECK(sexed.take == 11 && sexed.name == "bump_female");
    CHECK(ambientfile::recordedTake(text::joaat("bump_female_11"), "bump", true).take == 0);
    CHECK(ambientfile::recordedTake(0x12345678u, "bump", true).take == 0);

    using ambientline::Line;
    const ambientline::Report none, a{7, 100, 5, 1}, b{7, 101, 5, 2}, other{9, 102, 5, 3};
    std::vector<Line> out;
    auto look = [&out](ambientline::Ped& p, uint32_t ctx, const ambientline::Report& r, uint64_t now, bool wait = true) {
        out.clear();
        ambientline::look(p, ctx, r, wait, now, out);
        return out.size();
    };
    ambientline::Ped off;  // pedSpeech not read: at once, once
    CHECK(look(off, 7, none, 1000, false) == 1 && out[0].ctx == 7 && !out[0].report.line && look(off, 7, none, 1120, false) == 0);
    ambientline::Ped late;  // the report comes after the context, even once the ped is silent again
    CHECK(look(late, 7, none, 1000) == 0 && look(late, 0, none, 1120) == 0);
    CHECK(look(late, 0, a, 1240) == 1 && out[0].report.recording == 100 && out[0].at == 1000);
    // The old report, still there when the context starts again, is not the new line's: its own is waited for.
    CHECK(look(late, 7, a, 2000) == 0 && look(late, 7, b, 2120) == 1 && out[0].report.recording == 101 && out[0].at == 2000);
    ambientline::Ped early;  // the report comes first
    CHECK(look(early, 0, a, 1000) == 0 && look(early, 7, a, 1120) == 1 && out[0].report.play == 1);
    CHECK(look(early, 7, a, 1240) == 0 && look(early, 7, b, 1360) == 1 && out[0].report.play == 2);  // the same context again
    ambientline::Ped never;  // no report: handed on without one, and a very late one does not repeat it
    CHECK(look(never, 7, none, 1000) == 0 && look(never, 7, none, 1000 + ambientline::kWaitMs) == 1 && !out[0].report.line);
    CHECK(look(never, 7, a, 2000) == 0);
    ambientline::Ped cut;  // another line before the report: both are handed on, in order
    CHECK(look(cut, 7, none, 1000) == 0 && look(cut, 9, none, 1120) == 1 && out[0].ctx == 7);
    CHECK(look(cut, 9, other, 1240) == 1 && out[0].ctx == 9 && out[0].report.recording == 102);
}

// overheard.h: what was said around an NPC, as the model is told it.
static void testOverheard() {
    auto line = [](const char* words, uint64_t speaker, bool male, float metres, uint64_t at, bool own = false) {
        overheard::Line l;
        l.words = words, l.speaker = speaker, l.male = male, l.metres = metres, l.at = at, l.own = own;
        return l;
    };
    // In time order, whatever the order given; labelled by distance; the same line twice once.
    const overheard::Block b = overheard::compose({line("Third.", 2, false, 7.f, 30), line("First.", 1, true, 2.f, 10),
                                                   line("Mine.", 9, true, 0, 20, true), line("Fourth.", 3, true, 15.f, 40),
                                                   line("Far away.", 4, true, 25.f, 50), line("First.", 1, true, 2.f, 11)},
                                                  true, "Jason", true);
    CHECK(b.text.find("[Overheard around him just before this, oldest first:\n- man 1 right beside him: \"First.\"\n"
                      "- he himself: \"Mine.\"\n- a woman a few metres off: \"Third.\"\n"
                      "- man 2 farther off: \"Fourth.\"\n- man 3 farther off: \"Far away.\"\nHe heard this") == 0);
    CHECK(b.text.find("First.", b.text.find("First.") + 1) == std::string::npos);
    CHECK(b.text.find("nor to Jason") != std::string::npos && b.text.substr(b.text.size() - 2) == "] ");
    CHECK(b.ownWords.size() == 1 && b.ownWords[0] == "Mine.");
    // Nobody else heard: no block, the scene tells its own lines already.
    CHECK(overheard::compose({line("Mine.", 9, true, 0, 1, true)}, true, "Jason", true).text.empty());
    CHECK(overheard::compose({}, false, "Lucia", false).text.empty());
    // Words cannot leave their quotation, and are cut between characters.
    CHECK(overheard::clean("a \"b\"\r\n[c] | d  ", 100) == "a 'b' (c) d");
    CHECK(overheard::clean("ab\xC3\xA9" "cd", 3) == "ab..." && overheard::clean("   ", 10).empty());
    // Only close talk may be brought up; talk farther off is known, and spoken of only when asked.
    const std::string close = overheard::compose({line("a", 1, true, 3.f, 1)}, false, "Jason", true).text;
    const std::string off = overheard::compose({line("a", 1, true, 15.f, 1)}, false, "Jason", true).text;
    CHECK(close.find("may bring it up") != std::string::npos && close.find("only if Jason asks") == std::string::npos);
    CHECK(off.find("may bring it up") == std::string::npos && off.find("only if Jason asks") != std::string::npos);
    CHECK(b.text.find("may bring it up") != std::string::npos && b.text.find("only if Jason asks") != std::string::npos);
    // Every line is told, whole, however many and however far.
    std::vector<overheard::Line> many = {line("beside", 1, false, 1.f, 1)};
    for (int i = 0; i < 20; i++) many.push_back(line(("near " + std::to_string(i)).c_str(), 2, false, 8.f, 10 + i));
    for (int i = 0; i < 5; i++) many.push_back(line(("far " + std::to_string(i) + std::string(300, 'x')).c_str(), 3, false, 18.f, 100 + i));
    const std::string m = overheard::compose(many, false, "Lucia", false).text;
    CHECK(m.find("beside her: \"beside\"") != std::string::npos && m.find("since the last turn") != std::string::npos);
    CHECK(m.find("near 0") != std::string::npos && m.find("near 19") != std::string::npos);
    CHECK(m.find("far 0" + std::string(300, 'x') + "\"") != std::string::npos && m.find("far 4") != std::string::npos);
    // The scene's own sentence.
    CHECK(overheard::saidSentence(false, "Jason", {}, false, true).empty());
    CHECK(overheard::saidSentence(false, "Jason", {"\"Hi.\"", "something like a greeting"}, true, true) ==
          " Just before Jason spoke to her, she had been heard saying \"Hi.\", then something like a greeting (the last one just "
          "now). She knows she said them in those words.");
}

static void testSentences() {
    const std::vector<std::string> one = sentences::split("Watch it!");
    CHECK(one.size() == 1 && one[0] == "Watch it!");
    // Sentences are kept whole and packed while they fit; a dot inside a word or a number ends none.
    const std::vector<std::string> s = sentences::split("I paid 3.5 dollars. You paid two? Never again!", 24);
    CHECK(s.size() == 3 && s[0] == "I paid 3.5 dollars." && s[1] == "You paid two?" && s[2] == "Never again!");
    CHECK(sentences::split("No. No! Why?", 24).size() == 1);
    // A sentence too long: after a comma, else between words; a word longer than a piece stays whole.
    const std::vector<std::string> c = sentences::split("Back when I was young, we walked to school every single day.", 30);
    CHECK(c.size() == 3 && c[0] == "Back when I was young," && c[1] == "we walked to school every" && c[2] == "single day.");
    CHECK(sentences::split(std::string(40, 'a'), 10).size() == 1 && sentences::split("   ").empty());
    const std::vector<uint64_t> t = sentences::times({"aaaaaaaaaa", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "a"}, 8200);
    CHECK(t.size() == 3 && t[0] == 2000 && t[1] == 6000 && t[2] == sentences::kMinPieceMs);
}

// The interior list, read from memory made up here: only an id the list still holds gives a key.
static void testInteriorPool() {
    std::vector<uint8_t> mem(0x1000, 0);
    const uintptr_t base = 0x10000;
    auto read = [&](uintptr_t at, void* out, size_t size) {
        if (at < base || at - base + size > mem.size()) return false;
        std::memcpy(out, mem.data() + (at - base), size);
        return true;
    };
    auto put = [&](uintptr_t at, auto value) { std::memcpy(mem.data() + (at - base), &value, sizeof(value)); };
    // code at 0x000 (rel32 at +6), the pointer at 0x040, the list at 0x080, its words at 0x100, two entries of 0x120
    const uintptr_t code = base, pointer = base + 0x40, list = base + 0x80, words = base + 0x100, entries = base + 0x200;
    put(code + 6, static_cast<int32_t>(0x40 - 10));
    CHECK(interiorpool::listPointer(code, read) == pointer && !interiorpool::listPointer(base + 0x2000, read));
    put(pointer, list);
    put(list, entries);
    put(list + 8, static_cast<uint32_t>(0x120));
    put(list + 12, static_cast<uint32_t>(2));
    put(list + 0x28, words);
    put(list + 0x30, static_cast<uint32_t>(1));
    put(words + 4, static_cast<uint32_t>(0x05000001));  // entry 1: in use, generation 5
    put(entries + 0x120 + 0x28, static_cast<uint64_t>(0xabcd123440490000ull));
    put(entries + 0x120 + 0x110, static_cast<uint64_t>(77));
    interiorpool::Interior in;
    CHECK(interiorpool::find(pointer, (1 << 8) | 5, read, in) && in.key == 0xabcd123440490000ull && in.name == 77);
    CHECK(!interiorpool::find(pointer, (1 << 8) | 4, read, in));  // the list holds another one there now
    CHECK(!interiorpool::find(pointer, 5, read, in));             // entry 0 is free
    CHECK(!interiorpool::find(pointer, (2 << 8) | 5, read, in));  // past the end
    CHECK(!interiorpool::find(pointer, 0, read, in) && !interiorpool::find(0, (1 << 8) | 5, read, in));
    put(list, static_cast<uintptr_t>(0x900000));                  // entries that are not there
    CHECK(!interiorpool::find(pointer, (1 << 8) | 5, read, in));

    std::unordered_map<uint64_t, std::string> places = {{0x1111111140490000ull, "a bar"}, {0x2222222241200000ull, "a shop"},
                                                        {0x3333333341200000ull, "a motel"}};
    CHECK(interiorpool::placeFor(places, 0x2222222241200000ull) == "a shop");
    CHECK(interiorpool::placeFor(places, 0x9999999940490000ull) == "a bar");  // the height alone, one answer
    CHECK(interiorpool::placeFor(places, 0x9999999941200000ull).empty());     // two answers
    CHECK(interiorpool::placeFor(places, 0x1111111100000000ull).empty());
}

// translate.h: what of the model's reply is taken as the English of your words.
static void testTranslate() {
    const std::string heard = "Tu veux me suivre ?";
    CHECK(translate::clean("  \"You wanna come with me?\"\n", heard) == "You wanna come with me?");
    CHECK(translate::clean("Line: You wanna come?", heard) == "You wanna come?");
    CHECK(translate::clean("Say \"hi\" to him", heard) == "Say \"hi\" to him");
    CHECK(translate::clean(" \n ", heard).empty());
    CHECK(translate::clean(std::string(200, 'x'), heard).empty());  // it did something else than translate
    CHECK(translate::userPrompt(heard) == "Line: Tu veux me suivre ?");
    for (const char* english : {"Thank you.", "Do you have any showers here?", "Hey, what's up?", "Can you follow me?",
                                "I think Marlowe said the bar is near the beach."})
        CHECK(translate::plainlyEnglish(english));
    for (const char* other : {"Tu veux me suivre ?", "Salut mec !", "No, it was a toilette, elle est en feu.",
                              "Okay, on y va.", "Was machst du hier?", "Qu\xc3\xa9 tal?", "No.", "What the que tu fais dehors ?", ""})
        CHECK(!translate::plainlyEnglish(other));
}

static void testBystanders() {
    bystanders::Ped p;
    p.metres = 10.f;
    CHECK(bystanders::keepQuiet(p, 12.f) && !bystanders::keepQuiet(p, 0) && !bystanders::keepQuiet(p, 8.f));
    // Held, it is let go only a little farther out.
    p.held = true;
    CHECK(bystanders::keepQuiet(p, 8.f) && !bystanders::keepQuiet(p, 5.f));
    // Never the one you talk to, a story character, the dead, or someone in danger.
    for (bool bystanders::Ped::*flag : {&bystanders::Ped::partner, &bystanders::Ped::mission, &bystanders::Ped::dead, &bystanders::Ped::busy}) {
        bystanders::Ped q = p;
        q.*flag = true;
        CHECK(!bystanders::keepQuiet(q, 12.f));
    }
}

// v12 (each feature is OFF in the ini; here each is switched on). prompts.h: the built-in text, and what VoiceCity.prompts.txt replaces.
static void testPrompts() {
    prompts::load(L"");
    CHECK(prompts::list(prompts::kTalkStyles).size() == 16 && prompts::list(prompts::kOnMind).size() == 16 && prompts::list(prompts::kTraits).size() == 15);
    CHECK(prompts::text(prompts::kHouseRules).empty() && !prompts::overridden(prompts::kTalkStyles));
    const std::string before = dlg::manner(12345);
    CHECK(before.find("Manner: ") == 0 && before.find("On their mind lately: ") != std::string::npos);
    CHECK(dlg::systemPrompt(dlg::You()).find("HOUSE RULES") == std::string::npos);
    {
        FILE* f = fopen("swtest-prompts.txt", "wb");
        fputs("# a comment\r\n[talk_styles]\r\nspeaks only in riddles\r\n\r\n[house_rules]\r\nNever mention food.\r\nKeep it PG.\r\n[nonsense]\r\nignored\r\n[traits]\r\n# only a comment here: the built-in ones stay\r\n", f);
        fclose(f);
    }
    prompts::load(L"swtest-prompts.txt");
    CHECK(prompts::overridden(prompts::kTalkStyles) && prompts::list(prompts::kTalkStyles).size() == 1);
    CHECK(dlg::manner(1).find("Manner: speaks only in riddles.") == 0 && dlg::manner(99).find("speaks only in riddles") != std::string::npos);
    CHECK(!prompts::overridden(prompts::kTraits) && prompts::list(prompts::kTraits).size() == 15);  // a section with no lines keeps the built-in
    CHECK(prompts::text(prompts::kHouseRules) == "Never mention food.\nKeep it PG.");
    {
        const std::string sp = dlg::systemPrompt(dlg::You());
        CHECK(sp.find("HOUSE RULES") != std::string::npos && sp.find("Never mention food.\nKeep it PG.") != std::string::npos);
        CHECK(sp.find("HOUSE RULES") < sp.find("LABELS: "));  // before the lists, which the grammar relies on being last
    }
    prompts::load(L"");  // forgets the file
    {   // Notepad's mark before the first section, and a line longer than the cap: cut at a character, never split in two
        const std::string accents = std::string(prompts::kMaxLineBytes - 1, 'a') + "\xC3\xA9\xC3\xA9" + std::string(3000, 'b');
        FILE* f = fopen("swtest-prompts3.txt", "wb");
        fputs(("\xEF\xBB\xBF[house_rules]\r\n" + accents + "\r\nSecond rule.\r\n").c_str(), f);
        fclose(f);
        prompts::load(L"swtest-prompts3.txt");
        const std::string rules = prompts::text(prompts::kHouseRules);
        CHECK(prompts::overridden(prompts::kHouseRules) && prompts::list(prompts::kHouseRules).size() == 2);
        CHECK(rules == std::string(prompts::kMaxLineBytes - 1, 'a') + "\nSecond rule.");  // the é that would straddle the cap goes
        prompts::load(L"");
        DeleteFileW(L"swtest-prompts3.txt");
    }
    {   // names, trades and their ages: built-in, parsed, and replaced from a file
        const std::vector<prompts::Trade> t = prompts::trades();
        CHECK(t.size() == 18 && t[0].what == "a tourist from up north" && t[0].minAge == 0 && t[0].maxAge == 5);
        CHECK(t[3].what == "a college student" && t[3].minAge == 0 && t[3].maxAge == 0 && t[4].minAge == 4 && t[4].maxAge == 5);
        CHECK(prompts::list(prompts::kNamesMale).size() == 16 && prompts::list(prompts::kNamesFemale).size() == 16);
        FILE* f = fopen("swtest-prompts2.txt", "wb");
        fputs("[trades]\r\na lighthouse keeper | sixties\r\na DJ | 30s-forties\r\na ghost\r\na backwards one | seventies-fifties\r\nnonsense ages | soon-later\r\n[names_male]\r\nZed\r\n[names_female]\r\nZoe\r\n", f);
        fclose(f);
        prompts::load(L"swtest-prompts2.txt");
        const std::vector<prompts::Trade> u = prompts::trades();
        CHECK(u.size() == 5 && u[0].what == "a lighthouse keeper" && u[0].minAge == 4 && u[0].maxAge == 4);
        CHECK(u[1].what == "a DJ" && u[1].minAge == 1 && u[1].maxAge == 2 && u[2].minAge == 0 && u[2].maxAge == 5);
        CHECK(u[3].minAge == 3 && u[3].maxAge == 5 && u[4].what == "nonsense ages" && u[4].minAge == 0 && u[4].maxAge == 5);
        for (uint64_t seed = 1; seed < 30; seed++) {
            const std::string a = dlg::persona(seed, true), b = dlg::persona(seed, false);
            CHECK(a.find("Zed, a man") == 0 && b.find("Zoe, a woman") == 0);
            if (a.find("lighthouse keeper") != std::string::npos) CHECK(a.find("sixties") != std::string::npos);
            if (a.find("a DJ") != std::string::npos) CHECK(a.find("thirties") != std::string::npos || a.find("forties") != std::string::npos);
        }
        prompts::load(L"");
        DeleteFileW(L"swtest-prompts2.txt");
        CHECK(prompts::trades().size() == 18);
    }
    CHECK(dlg::manner(12345) == before && dlg::systemPrompt(dlg::You()).find("HOUSE RULES") == std::string::npos);
    DeleteFileW(L"swtest-prompts.txt");
    const std::string defaults = prompts::defaultsText();
    for (const std::string& n : prompts::sectionNames()) CHECK(defaults.find("[" + n + "]") != std::string::npos);
    CHECK(prompts::fallbackLine("angry", 7) == "Back off." && prompts::fallbackLine("scared", 1).find("leave me alone") != std::string::npos);
    {
        const std::string any = prompts::fallbackLine("no such mood", 3);  // no line for it: one of "any"
        CHECK(any == "Hm." || any == "Yeah... I don't know." || any == "Sorry, what was that?");
    }
    CHECK(prompts::openingRules("Lucia").find("Lucia") != std::string::npos && prompts::openingRules("Lucia").find("{you}") == std::string::npos);
}

// context.h: the day, hurt, a fight, an explosion (extra_context=1).
static void testExtraContext() {
    CHECK(context::whenWords(5, 22) == "Friday night" && context::whenWords(1, 8) == "Monday morning" && context::whenWords(-1, 8).empty());
    CHECK(context::dateSentence(0, 6, 9).find("It is a Sunday morning in July.") == 0 && context::dateSentence(0, 6, 9).find("weekend") != std::string::npos);
    CHECK(context::dateSentence(3, -1, 14) == "It is a Wednesday afternoon.");
    {
        context::Extra x;
        CHECK(context::sentences(x, "Jason", true, false).empty());  // nothing was read: nothing is said
        x.read = true, x.weekday = 5, x.month = 2, x.hour = 21;
        auto s = context::sentences(x, "Jason", true, false);
        CHECK(s.size() == 1 && s[0].key == "around.when" && s[0].text.find("Friday night in March") != std::string::npos);  // healthy: only the date
        x.youHealthPct = 20, x.npcHealthPct = 30, x.youMelee = true, x.explosionNear = true;
        s = context::sentences(x, "Jason", true, false);
        CHECK(s.size() == 5);
        bool hurt = false, npcHurt = false, melee = false, boom = false;
        for (auto& c : s) {
            hurt = hurt || (c.key == "you.hurt" && c.text.find("badly hurt") != std::string::npos);
            npcHurt = npcHurt || (c.key == "npc.hurt" && c.text.find("She is hurt") != std::string::npos);
            melee = melee || (c.key == "you.melee" && !c.gone.empty());
            boom = boom || (c.key == "around.boom");
        }
        CHECK(hurt && npcHurt && melee && boom);
        x.youHealthPct = 50;
        s = context::sentences(x, "Lucia", false, true);
        bool rough = false;
        for (auto& c : s) rough = rough || (c.key == "you.hurt" && c.text.find("Lucia looks roughed up") != std::string::npos);
        CHECK(rough);
    }
}

// initiative.h: who speaks first, and an arriving NPC's walk.
static void testInitiative() {
    initiative::Settings st;
    initiative::Ledger lg;
    initiative::Situation sit;
    sit.dist = 5;
    CHECK(initiative::mayOpen(st, lg, 1, sit, 100000, 0) == initiative::Verdict::Off);  // off by default
    st.speakFirst = true;
    CHECK(initiative::mayOpen(st, lg, 0, sit, 100000, 0) == initiative::Verdict::Off);  // no record: nobody it knows
    sit.dist = 30;
    CHECK(initiative::mayOpen(st, lg, 1, sit, 100000, 0) == initiative::Verdict::TooFar);
    sit.dist = 5;
    initiative::Situation bad = sit;
    bad.youAiming = true;
    CHECK(initiative::mayOpen(st, lg, 1, bad, 100000, 0) == initiative::Verdict::NotNow && lg.rolled.empty());  // a bad moment does not use its turn
    bad = sit, bad.npcSpecial = true;
    CHECK(initiative::mayOpen(st, lg, 1, bad, 100000, 0) == initiative::Verdict::NotNow);
    bad = sit, bad.youWanted = true;
    CHECK(initiative::mayOpen(st, lg, 1, bad, 100000, 0) == initiative::Verdict::NotNow);
    CHECK(initiative::mayOpen(st, lg, 1, sit, 100000, 99) == initiative::Verdict::Chance);  // rolled 99 of 15 percent: not this time
    CHECK(initiative::mayOpen(st, lg, 1, sit, 100000 + 5000, 0) == initiative::Verdict::Cooldown);  // and not asked again at once
    CHECK(initiative::mayOpen(st, lg, 2, sit, 100000 + 5000, 14) == initiative::Verdict::Yes);  // another NPC, a lucky roll
    initiative::opened(lg, 2, 105000);
    CHECK(initiative::mayOpen(st, lg, 3, sit, 105000 + 60000, 0) == initiative::Verdict::NotNow);  // nobody else within the global gap
    CHECK(initiative::mayOpen(st, lg, 3, sit, 105000 + 4 * 60000, 0) == initiative::Verdict::Yes);
    CHECK(initiative::mayOpen(st, lg, 1, sit, 100000 + 11 * 60000, 14) == initiative::Verdict::Yes);  // its cooldown is over
    st.chancePercent = 0;
    CHECK(initiative::mayOpen(st, lg, 9, sit, 100000 + 30 * 60000, 0) == initiative::Verdict::Chance);  // never, at 0 percent
    // an arriving NPC's walk
    st = initiative::Settings();
    CHECK(initiative::arrivalStep(st, 40.f, 5000, false) == initiative::Walk::Keep);
    CHECK(initiative::arrivalStep(st, 5.f, 5000, false) == initiative::Walk::Open);
    CHECK(initiative::arrivalStep(st, 5.f, 5000, true) == initiative::Walk::Keep);  // you are busy with someone else: it waits
    CHECK(initiative::arrivalStep(st, 40.f, 151000, false) == initiative::Walk::GiveUp);
    CHECK(initiative::arrivalStep(st, 500.f, 1000, false) == initiative::Walk::GiveUp);
    const std::string m1 = initiative::openingMessage("Jason", true, true, "RULES"), m2 = initiative::openingMessage("Lucia", false, false, "RULES");
    CHECK(m1.find("[Now: ") == 0 && m1.find("on purpose") != std::string::npos && m1.find("RULES") != std::string::npos);
    CHECK(m2.find("noticed Lucia") != std::string::npos && m2.find("recognises her") != std::string::npos);
}

// Gossip (chronicle.h): how far a rumour travels, and how exact it stays.
static void testGossip() {
    chronicle::clear();
    chronicle::g_gossip = chronicle::Gossip();
    const long long t = static_cast<long long>(time(nullptr));
    CHECK(chronicle::gossipReach(0, 400) == 25.f && chronicle::gossipReach(100, 400) == 85.f && chronicle::gossipReach(100000, 400) == 400.f);
    CHECK(chronicle::gossipTier(10.f, 0, 400) == 0 && chronicle::gossipTier(30.f, 0, 400) == -1);  // fresh: it has not gone far
    CHECK(chronicle::gossipTier(100.f, 300, 400) == 1 && chronicle::gossipTier(300.f, 300, 400) == -1 && chronicle::gossipTier(300.f, 590, 400) == 2);
    CHECK(chronicle::gossipTier(-1.f, 10, 400) == -1);
    chronicle::load(L"swtest-chron.txt");
    DeleteFileW(L"swtest-chron.txt");
    chronicle::load(L"swtest-chron.txt");
    chronicle::noteStreet("Ocean Drive", "a man pulled a pistol on a stranger", 0.f, 0.f, true);
    chronicle::noteStreet("Collins Ave", "someone was chased off", 0.f, 0.f, false);  // no position: the street is all there is
    // Switched off, gossipFor is the old rumours(): the same street always.
    CHECK(chronicle::gossipFor("Ocean Drive", 9999.f, 9999.f, true, false, 1, t + 5).size() >= 1);
    chronicle::g_gossip.on = true;
    {
        auto closeBy = chronicle::gossipFor("Somewhere", 10.f, 0.f, true, false, 1, t + 5);  // 10 m away, seconds later
        CHECK(closeBy.size() == 1 && closeBy[0].find("pulled a pistol") != std::string::npos && closeBy[0].find("people were saying") == std::string::npos);
    }
    int heard = 0, heardGossipy = 0, exact = 0;
    for (uint64_t seed = 1; seed <= 400; seed++) {  // 150 m away five minutes later: hearsay, heard by most but not all
        auto a = chronicle::gossipFor("Elsewhere", 150.f, 0.f, true, false, seed, t + 300);
        auto b = chronicle::gossipFor("Elsewhere", 150.f, 0.f, true, true, seed, t + 300);
        bool sawPistol = false;
        for (auto& x : a) {
            sawPistol = sawPistol || x.find("pulled a pistol") != std::string::npos;
            if (x.find("people were saying that a man pulled a pistol") != std::string::npos && x.find("or something like it") != std::string::npos) exact++;
        }
        heard += sawPistol, heardGossipy += [&] {
            for (auto& x : b) if (x.find("pulled a pistol") != std::string::npos) return 1;
            return 0;
        }();
    }
    CHECK(heard > 400 * 4 / 10 && heard < 400 * 8 / 10);  // about 60 percent
    CHECK(heardGossipy > heard && heardGossipy > 400 * 85 / 100);  // a gossip hears more
    CHECK(exact > 0);
    {
        auto remote = chronicle::gossipFor("Elsewhere", 390.f, 0.f, true, true, 1, t + 590);  // furthest: only that there was trouble
        bool trouble = false;
        for (auto& x : remote) {
            trouble = trouble || x.find("some kind of trouble over by Ocean Drive") != std::string::npos;
            CHECK(x.find("pistol") == std::string::npos);
        }
        CHECK(trouble || remote.empty());  // heard or not (chance), what is heard is only that there was trouble
        CHECK(chronicle::gossipFor("Elsewhere", 500.f, 0.f, true, true, 1, t + 590).empty());  // beyond the radius: not at all
        CHECK(chronicle::gossipFor("Elsewhere", 10.f, 0.f, true, true, 1, t + 700).empty());   // older than ten minutes: forgotten
    }
    // The position survives the file, and a file without positions still reads.
    chronicle::clear();
    chronicle::load(L"swtest-chron.txt");
    auto again = chronicle::gossipFor("Somewhere", 10.f, 0.f, true, false, 1, t + 5);
    CHECK(again.size() >= 1 && again[0].find("pulled a pistol") != std::string::npos);
    DeleteFileW(L"swtest-chron.txt");
    chronicle::load(L"");
    chronicle::clear();
    chronicle::g_gossip = chronicle::Gossip();
}

// reflect.h: folding old notes, with the mock server answering.
static void testReflection(int port) {
    std::string err;
    roster::clear();
    roster::g_settings = roster::Settings();
    roster::load(L"");
    const long long T = static_cast<long long>(time(nullptr));
    roster::Record& r = roster::open(0x1111ull, 0x2222u, 0x2222u, false, "Rosa, a waitress, a bit shy", T - 40 * 86400);
    const uint32_t id = r.id;
    for (int i = 0; i < 5; i++) {
        roster::Note n;
        n.at = T - (30 - i) * 86400, n.text = "Jason talked with her about the weather (" + std::to_string(i) + "). She ended warm.";
        r.notes.push_back(n);
    }
    reflect::g_settings = reflect::Settings();
    CHECK(!reflect::wants(r));  // five notes: not enough
    for (int i = 5; i < 8; i++) {
        roster::Note n;
        n.at = T - (30 - i) * 86400, n.text = "Jason talked with her about the weather (" + std::to_string(i) + "). She ended warm.";
        r.notes.push_back(n);
    }
    CHECK(reflect::wants(r));
    const std::string up = reflect::userPrompt(r, "Jason", T);
    CHECK(up.find("(0)") != std::string::npos && up.find("(4)") != std::string::npos && up.find("(5)") == std::string::npos &&
          up.find("(7)") == std::string::npos);  // the newest three are not folded
    CHECK(up.find("The player is called Jason") == 0 && up.find("Rosa") != std::string::npos);
    CHECK(reflect::clean("  **Hi**\n\n  \"ok\"\n") == "");  // too short to be a summary
    CHECK(reflect::clean("\"She remembers him as a friendly regular who talks about the weather and leaves her smiling.\"") ==
          "She remembers him as a friendly regular who talks about the weather and leaves her smiling.");
    CHECK(reflect::clean("- *She* likes him,\nand `says` so: he is a regular who always asks about the weather.").find('*') == std::string::npos);
    CHECK(reflect::clean(std::string(900, 'a') + ". " + std::string(100, 'b')).size() <= 403);
    {
        roster::Record copy = r;
        CHECK(reflect::apply(copy, "She remembers him as a friendly regular who talks about the weather.") && copy.notes.size() == 4);
        CHECK(copy.notes[0].text.find("Over their earlier meetings: She remembers") == 0 && copy.notes[0].weight == 3);
        CHECK(copy.notes[0].at == r.notes[4].at && copy.notes[1].text == r.notes[5].text && copy.notes[3].text == r.notes[7].text);
        CHECK(!reflect::wants(copy));  // done: it is not asked again
        CHECK(!reflect::apply(copy, ""));
    }
    // The request, to the mock server (no grammar: the answer is free text).
    ai::Provider p = ai::resolve("llama", "", "http://127.0.0.1:" + std::to_string(port) + "/v1", "", err);
    CHECK(err.empty());
    g_answer = "She remembers him as a friendly regular who always talks about the weather, and leaves her smiling every time.";
    reflect::g_settings.on = true;
    ULONGLONG now = GetTickCount64();
    reflect::tick(now, false, p, "", "Jason", 5000);
    CHECK(!reflect::pending());  // not idle: nothing is sent
    reflect::tick(now, true, p, "", "Jason", 5000);
    CHECK(reflect::pending());
    for (int i = 0; i < 300 && reflect::made() == 0; i++) {
        Sleep(20);
        reflect::tick(now + 1000, true, p, "", "Jason", 5000);
    }
    CHECK(reflect::made() == 1 && !reflect::pending());
    roster::Record* done = roster::find(id);
    CHECK(done && done->notes.size() == 4 && done->notes[0].text.find("Over their earlier meetings: She remembers him as a friendly regular") == 0);
    {
        std::lock_guard<std::mutex> lk(g_srvMu);
        CHECK(g_lastRequest.find("Notes, oldest first") != std::string::npos && g_lastRequest.find("\"grammar\"") == std::string::npos);
    }
    reflect::tick(now + 200000, true, p, "", "Jason", 5000);
    CHECK(!reflect::pending());  // nothing more wants a summary
    reflect::g_settings = reflect::Settings();
    roster::clear();
    // The plain request in both dialects.
    std::string a = ai::plainBody(p, "SYS", "USER", 100, 0.4);
    CHECK(a.find("\"role\":\"system\"") != std::string::npos && a.find("\"USER\"") != std::string::npos && a.find("grammar") == std::string::npos);
    ai::Provider c = ai::resolve("claude", "", "", "k", err);
    std::string b = ai::plainBody(c, "SYS", "USER", 100, 0.4);
    CHECK(b.find("\"system\":\"SYS\"") != std::string::npos && b.find("\"max_tokens\":100") != std::string::npos);
}

// migrate.h: the files of the old names (ViceVersa.*, SpeechWatch.*) become Voice City's, nothing is overwritten, an old plugin
// is left alone.
static void testMigrate() {
    const std::wstring dir = L"swtest-migrate";
    CreateDirectoryW(dir.c_str(), nullptr);
    auto put = [&](const std::wstring& name, const char* text) {
        FILE* f = _wfopen((dir + L"\\" + name).c_str(), L"wb");
        if (f) fputs(text, f), fclose(f);
    };
    auto read = [&](const std::wstring& name) {
        std::string out;
        FILE* f = _wfopen((dir + L"\\" + name).c_str(), L"rb");
        if (f) { char b[64]; size_t n; while ((n = fread(b, 1, sizeof(b), f)) > 0) out.append(b, n); fclose(f); }
        return out;
    };
    auto exists = [&](const std::wstring& name) { return GetFileAttributesW((dir + L"\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES; };
    put(L"SpeechWatch.llm.ini", "old ini");
    put(L"ViceVersa.voice.ini", "newer voice");    // both old names left this one: the newer wins
    put(L"SpeechWatch.voice.ini", "older voice");
    put(L"ViceVersa.asi", "old plugin");
    put(L"SpeechWatch.roster.jsonl", "old roster");
    put(L"VoiceCity.roster.jsonl", "new roster");   // already there: the old one stays, the new one is not overwritten
    put(L"SpeechWatch.asi", "old plugin");
    put(L"SpeechWatch.asi.before-v12", "a backup");
    put(L"ViceHook.dll", "not ours");
    CreateDirectoryW((dir + L"\\SpeechWatch.refs").c_str(), nullptr);
    put(L"SpeechWatch.refs\\aabbccdd.wav", "wav");
    const migrate::Result r = migrate::legacyFiles(dir);
    CHECK(read(L"VoiceCity.llm.ini") == "old ini" && !exists(L"SpeechWatch.llm.ini"));
    CHECK(read(L"VoiceCity.roster.jsonl") == "new roster" && read(L"SpeechWatch.roster.jsonl") == "old roster");
    CHECK(read(L"VoiceCity.refs\\aabbccdd.wav") == "wav" && !exists(L"SpeechWatch.refs"));  // a folder moves with its files
    CHECK(read(L"VoiceCity.voice.ini") == "newer voice" && read(L"SpeechWatch.voice.ini") == "older voice");
    CHECK(r.oldPlugins.size() == 2 && exists(L"ViceVersa.asi") && exists(L"SpeechWatch.asi") && exists(L"SpeechWatch.asi.before-v12") &&
          !exists(L"VoiceCity.asi"));
    CHECK(r.moved.size() == 3 && r.kept.size() == 2 && r.kept[0].find("already exists") != std::string::npos);
    const migrate::Result again = migrate::legacyFiles(dir);  // safe to run on every start
    CHECK(again.moved.empty() && again.kept.size() == 2);
    CHECK(migrate::legacyFiles(L"swtest-no-such-folder").moved.empty());
    for (const wchar_t* n : {L"VoiceCity.llm.ini", L"SpeechWatch.roster.jsonl", L"VoiceCity.roster.jsonl", L"SpeechWatch.asi", L"SpeechWatch.asi.before-v12",
                             L"VoiceCity.voice.ini", L"SpeechWatch.voice.ini", L"ViceVersa.asi",
                             L"ViceHook.dll", L"VoiceCity.refs\\aabbccdd.wav"})
        DeleteFileW((dir + L"\\" + n).c_str());
    RemoveDirectoryW((dir + L"\\VoiceCity.refs").c_str());
    RemoveDirectoryW(dir.c_str());
}

// llmtest live <base url> <key>: one streamed answer from an OpenAI-shaped server, printed as it comes, with the time of each
// piece.
static int liveStream(int argc, char** argv) {
    (void)argc;
    std::string e;
    ai::Provider p = ai::resolve("llama", "", argv[2], "", e);
    llm::configure({p.baseUrl, ai::headers(p, argv[3])}, 20000);
    uint64_t id = llm::post("/chat/completions", "{\"stream\":true,\"max_tokens\":40,\"messages\":[{\"role\":\"user\",\"content\":\"Say one sentence about taxis.\"}]}", true);
    DWORD t0 = GetTickCount();
    std::string seen, sse;
    llm::Result r;
    while (!llm::take(r)) {
        if (llm::partial(id, sse)) {
            std::string t = ai::streamedText(p, sse);
            if (t != seen) seen = t, printf("%4lu ms: %s\n", GetTickCount() - t0, t.c_str());
        }
        Sleep(10);
    }
    printf("%4lu ms: done, ok %d status %d\n", GetTickCount() - t0, r.ok, r.status);
    return 0;
}

// llmtest system-prompt [json] [lucia] [prompts[=<path>]]: the system prompt as the mod sends it, with the built-in prompts
// or, given `prompts`, those of the mods folder's VoiceCity.prompts.txt (or of the file named). Nothing is sent.
static int printSystemPrompt(int argc, char** argv) {
    dlg::You you;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "json") dlg::g_answerFormat = dlg::Format::Json;
        if (a == "lucia") you.name = "Lucia", you.male = false;
        if (a == "prompts" || a.rfind("prompts=", 0) == 0) {
            const std::string path = modsFile(a.size() > 8 ? a.substr(8) : std::string(), "VoiceCity.prompts.txt");
            if (path.empty() || !std::ifstream(path).good()) {
                fprintf(stderr, "No VoiceCity.prompts.txt found: give prompts=<path>.\n");
                return 1;
            }
            const int n = MultiByteToWideChar(CP_ACP, 0, path.data(), static_cast<int>(path.size()), nullptr, 0);  // argv is ANSI
            std::wstring wide(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_ACP, 0, path.data(), static_cast<int>(path.size()), wide.data(), n);
            prompts::load(wide);
        }
    }
    for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
    fputs(dlg::systemPrompt(you).c_str(), stdout);
    return 0;
}

// llmtest --write-prompt-defaults <file>: the built-in prompt text, as the launcher shows it (config/prompts.defaults.txt).
static int writePromptDefaults(int argc, char** argv) {
    (void)argc;
    FILE* f = fopen(argv[2], "wb");
    if (!f) return 1;
    const std::string d = prompts::defaultsText();
    fwrite(d.data(), 1, d.size(), f);
    fclose(f);
    return 0;
}

// llmtest --check-prompt-defaults <file>: is that file still what the code says? (dev/build-install.ps1 runs it.)
static int checkPromptDefaults(int argc, char** argv) {
    (void)argc;
    FILE* f = fopen(argv[2], "rb");
    std::string have;
    if (f) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) have.append(b, n);
        fclose(f);
    }
    have.erase(std::remove(have.begin(), have.end(), '\r'), have.end());
    const bool same = have == prompts::defaultsText();
    printf(same ? "prompt defaults are current\n" : "FAIL: %s is out of date: run llmtest --write-prompt-defaults %s\n", argv[2], argv[2]);
    return same ? 0 : 1;
}

// The commands that are not the offline checks: `llmtest <name> ...`. A first argument that is none of them is the file
// the offline checks write a request body to.
struct Command {
    const char* name;
    int minArgs;        // arguments after the name
    const char* usage;  // what follows the name, then what it does
    int (*run)(int argc, char** argv);
};
static const Command kCommands[] = {
    {"try-model", 0, "[VoiceCity.llm.ini]: asks the model the ini names a few turns the way the mod does; how many answers it could read",
     tryModel},
    {"replay", 0, "[conversations.jsonl] [scenes=N] [free=0|1] [ini=<path>]: the last scenes of the conversation log, asked again",
     [](int argc, char** argv) { return replay(argc, argv, false); }},
    {"talk", 0, "[conversations.jsonl] [scene=K] [free=0|1] [ini=<path>]: a scene of the log set up again; you type the lines",
     [](int argc, char** argv) { return replay(argc, argv, true); }},
    {"probe", 0, "[format=bars|json] [ini=<path>] [runs=N]: scripted scenes against the model, to compare formats and prompts",
     probe},
    {"live", 2, "<base url> <key>: one streamed answer, timed piece by piece", liveStream},
    {"system-prompt", 0, "[json] [lucia] [prompts[=<path>]]: the system prompt as the mod sends it", printSystemPrompt},
    {"--write-prompt-defaults", 1, "<file>: writes the built-in prompts as the launcher shows them", writePromptDefaults},
    {"--check-prompt-defaults", 1, "<file>: whether that file is still the built-in prompts", checkPromptDefaults},
};

static void usage() {
    printf("llmtest [file]: the offline checks (a request body is written to the file when one is given)\n");
    for (const Command& c : kCommands) printf("llmtest %s %s\n", c.name, c.usage);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);  // so a run that hangs says how far it got
    if (argc >= 2) {
        const std::string first = argv[1];
        if (first == "--help" || first == "-h" || first == "help") {
            usage();
            return 0;
        }
        for (const Command& c : kCommands) {
            if (first != c.name) continue;
            if (argc - 2 < c.minArgs) {
                printf("llmtest %s %s\n", c.name, c.usage);
                return 2;
            }
            return c.run(argc, argv);
        }
    }
    // The offline checks. Keep their order: some leave state behind for the next (the HTTP client's server, the scene's
    // messages), and the output reads top to bottom as the plugin is layered.
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    const int port = startServer(true), deadPort = startServer(false);  // the mock model server, and a port nothing listens on
    testJson();
    testOneLiveCopy();
    testVoiceRecords();
    testProviders();
    Scene s = makeScene();  // the director's scene: the checks from here on share it
    testInventedPersona();
    testRequestBodies(s, argc > 1 ? argv[1] : nullptr);
    testReadingAnswers(s);
    testFaceAndJson(s);
    testReplyShapes(s);
    testHttpNothingListening(deadPort);
    testHttp(port, s);
    testClaudePath(port, s);
    testStream(port, s);
    testSayPieces();
    testSayable();
    testSpeechApi();
    testSceneWords();
    testConversationLog();
    testRoster();
    testCharacterLines();
    testIniReader();
    testAmbientFile();
    testAmbientLine();
    testOverheard();
    testSentences();
    testBystanders();
    testTranslate();
    testInteriorPool();
    testPrompts();
    testExtraContext();
    testInitiative();
    testGossip();
    testReflection(port);
    testMigrate();
    llm::shutdown();
    printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
