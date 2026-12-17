// Offline checks of llm.cpp, provider.cpp and director.cpp, without the game. Usage: llmtest [out file for a
// request body]
// `llmtest try-model [ViceVersa.llm.ini]` is not a test: it asks the model the ini names a few questions the way the mod does
// and says how many answers the mod could read (docs/language-models.md).
// A test server on 127.0.0.1 (in this program) answers /plain with a Content-Length body, /chunked with a chunked
// one, /auth with whether the request carried the test API key, /slow after 5 s, /v1/chat/completions and
// /v1/messages with a model answer, and remembers the last request for the checks.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "chronicle.h"
#include "convlog.h"
#include "describe.h"
#include "director.h"
#include "json.h"
#include "migrate.h"
#include "llm.h"
#include "names.h"
#include "context.h"
#include "initiative.h"
#include "prompts.h"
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
    for (size_t i = 0; i < s.size();) {
        int n = send(c, s.data() + i, static_cast<int>(s.size() - i), 0);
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
static std::string trimIni(std::string v) {
    while (!v.empty() && (v.back() == '\r' || v.back() == ' ' || v.back() == '\t')) v.pop_back();
    size_t b = v.find_first_not_of(" \t");
    return b == std::string::npos ? std::string() : v.substr(b);
}

static int tryModel(int argc, char** argv) {
    std::string path = argc >= 3 ? argv[2] : "";
    if (path.empty()) {
        const char* la = getenv("LOCALAPPDATA");
        for (const char* loader : {"larp", "victory", "darner"}) {
            std::string c = std::string(la ? la : "") + "\\" + loader + "\\mods\\ViceVersa.llm.ini";
            if (std::ifstream(c).good()) {
                path = c;
                break;
            }
        }
    }
    std::ifstream in(path);
    if (path.empty() || !in.good()) {
        printf("No ViceVersa.llm.ini found. Usage: llmtest try-model <path to ViceVersa.llm.ini>\n");
        return 2;
    }
    std::map<std::string, std::string> ini;
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq != std::string::npos) ini[trimIni(line.substr(0, eq))] = trimIni(line.substr(eq + 1));
    }
    std::string key = ini["api_key"];
    if (const char* k = getenv("VICEVERSA_TRY_KEY")) key = k;  // a key not kept in the ini
    std::string err;
    ai::Provider p = ai::resolve(ini["provider"], ini["model"], ini["base_url"], key, err);
    if (!err.empty()) printf("note: %s\n", err.c_str());
    const std::string rs = ini["reasoning"];
    p.noThinking = rs == "off" || rs == "0" || rs == "none";
    const int timeout = ini["timeout_ms"].empty() ? 20000 : atoi(ini["timeout_ms"].c_str());
    const int waitMs = ini["wait_ms"].empty() ? 2500 : atoi(ini["wait_ms"].c_str());
    const int waitSpokenMs = ini["wait_spoken_ms"].empty() ? 9000 : atoi(ini["wait_spoken_ms"].c_str());
    printf("provider %s (%s), model %s, at %s%s, timeout %d ms\n", p.name.c_str(),
           p.dialect == ai::Dialect::Anthropic ? "Anthropic /messages" : "OpenAI /chat/completions",
           p.model.empty() ? "(the server's own)" : p.model.c_str(), p.baseUrl.c_str(), p.path.c_str(), timeout);
    llm::configure({p.baseUrl, ai::headers(p, key)}, timeout);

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

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);  // so a run that hangs says how far it got
    if (argc >= 2 && std::string(argv[1]) == "try-model") return tryModel(argc, argv);
    if (argc >= 4 && std::string(argv[1]) == "live") {  // llmtest live <base url> <key>: a streamed answer, timed
        ai::Provider p;
        std::string e;
        p = ai::resolve("llama", "", argv[2], "", e);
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
    if (argc >= 3 && std::string(argv[1]) == "--write-prompt-defaults") {  // llmtest --write-prompt-defaults <file>: the built-in prompt text, as the launcher shows it
        FILE* f = fopen(argv[2], "wb");
        if (!f) return 1;
        const std::string d = prompts::defaultsText();
        fwrite(d.data(), 1, d.size(), f);
        fclose(f);
        return 0;
    }
    if (argc >= 3 && std::string(argv[1]) == "--check-prompt-defaults") {  // llmtest --check-prompt-defaults <file>: is that file still what the code says?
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
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    int port = startServer(true), deadPort = startServer(false);
    std::string err;

    // JSON
    {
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

    // Providers: the ini's name alone is enough for the ones this build knows.
    {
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

    // Director: the scene, and a request body per dialect.
    dlg::You you;
    for (int i = 0; i < dlg::kYouLineCount; i++) you.lines.push_back(dlg::kYouLines[i].name);
    dlg::Mind m;
    m.male = false;
    m.persona = dlg::persona(0x1234, false);
    printf("persona: %s\n", m.persona.c_str());
    printf("another: %s\n", dlg::persona(0x98765, true).c_str());
    CHECK(m.persona == dlg::persona(0x1234, false));
    {   // The invented persona (name, trade, age, traits) for 600 seeds: one number, so a change in how they are drawn shows up.
        uint64_t h = 1469598103934665603ull;
        for (uint64_t seed = 1; seed <= 600; seed++) {
            const std::string p = dlg::persona(seed * 7919, seed & 1) + dlg::persona(seed, seed & 2, "a bouncer", "older") + dlg::persona(seed, true, nullptr, "young");
            for (unsigned char c : p) h = (h ^ c) * 1099511628211ull;
        }
        // Taken from the code that drew them from arrays in director.cpp, before names and trades could be edited (prompts.h).
        CHECK(h == 8717863448872472439ull);
        CHECK(dlg::persona(0x1234, false) == "Gabriela, a woman in her twenties, a waiter just off shift; chatty and polite.");
    }
    for (int i = 0; i < dlg::kNpcLineCount; i += 2) m.lines.push_back(dlg::kNpcLines[i]);
    m.messages.push_back({"user", dlg::sceneMessage(m, you)});
    ai::Provider llama;
    ai::Provider deepseek = ai::resolve("deepseek", "", "", "sk-1", err);
    ai::Provider claude = ai::resolve("claude", "", "", "sk-1", err);
    std::string ahead = ai::requestBody(llama, you, m, dlg::Sampling(), true);  // read ahead: the scene alone
    m.messages.push_back({"user", dlg::choiceMessage(you, "Talk", "greet_friendly")});
    std::string body = ai::requestBody(llama, you, m, dlg::Sampling());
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
        if (argc > 1) {
            FILE* f = fopen(argv[1], "wb");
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

    // Director: reading answers.
    {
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

    // A reply, in each shape, and each one's complaint.
    {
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
    {
        llm::configure({"http://127.0.0.1:" + std::to_string(deadPort), {}}, 3000);
        DWORD t0 = GetTickCount();
        uint64_t id = llm::post("/v1/chat/completions", "{}");
        llm::Result r;
        CHECK(waitResult(r, 5000) && r.id == id && !r.ok);
        printf("nothing listening: \"%s\" after %lu ms\n", r.error.c_str(), GetTickCount() - t0);
    }
    // HTTP: the test server.
    {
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
    }
    // The whole path the mod takes, with a provider's headers: Claude's shape to a server that answers it.
    {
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
    {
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
    {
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
        CHECK(dlg::sayPiece("It costs 3.5 bucks, maybe more. Ok", 0, false, 4, piece) == 19 && piece == "It costs 3.5 bucks,");
    }
    // The voice stack's dialects.
    {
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
    {   // v9: model names, scenarios, acts, the scene's gist, what outlives a session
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
            CHECK(has(describe::jobText(sal), "they work as or at: pearl house salon") && has(describe::lookText(sal, false), "uniform of: pearl house salon"));
            CHECK(describe::roleWords("banktellerhigh") == "bank teller (upscale)" && describe::roleWords("hotelstafffrontdeskmid") == "hotel staff front desk (mid-range)");
            CHECK(describe::roleWords("burgershotstaff") == "burger shot staff" && describe::roleWords("airlineattendant") == "airline attendant");
            CHECK(describe::roleWords("prison guard") == "prison guard" && describe::roleWords("yhotelstaffvaletsupervisor") == "hotel staff valet supervisor");
            CHECK(describe::roleWords("kingfishers") == "kingfishers" && describe::roleWords("").empty());
            describe::Model bld = model("a_m_m_aa_localbeachpop_casual_athletic_mid_00");
            CHECK(bld.build == "athletic" && has(describe::lookText(bld, true), "athletic") && model("a_m_m_aa_corporate_formal_mixed_high_00").build.empty());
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
        CHECK(has(describe::lookText(a, true), "well-off") && has(describe::lookText(a, true), "middle-aged"));
        CHECK(describe::scenarioText("sit_ground_smoke_pipe") == "sitting on the ground smoking a pipe");
        CHECK(describe::scenarioText("lean_wall_back_drink_gangvibe") == "leaning against a wall with a drink with a tough air");
        CHECK(describe::scenarioText("stand_cellphone_payterminal") == "standing on their phone at a payment terminal");
        CHECK(describe::scenarioText("").empty() && describe::scenarioText("walk") == "walking");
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
            std::string m1 = dlg::manner(1001, true), m2 = dlg::manner(1001, true);
            CHECK(m1 == m2 && has(m1, "Manner:") && has(m1, "On their mind lately:"));
            int different = 0;
            for (uint64_t s = 1; s < 30; s++) different += dlg::manner(s, true) != dlg::manner(s + 1, true);
            CHECK(different >= 25);  // neighbouring seeds rarely draw the same two phrases
        }
        // What a recorded line said, in words: the context names are the game's.
        CHECK(dlg::sayingWords("generic_greet") == "a greeting" && dlg::sayingWords("insult_response_dismissive") == "an insult or a retort");
        CHECK(dlg::sayingWords("listening_bored") == "listening to someone" && dlg::sayingWords("strange_ctx_name") == "strange ctx name");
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
        CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 7200).empty());  // two hours later he has forgotten
        chronicle::setWindow(3600);                                               // the ini's memory_minutes
        CHECK(chronicle::characterNotes("Cal Hampton", 6, now + 1800).size() == 1);
        chronicle::setWindow(0);                                                  // unset: back to ten minutes
        CHECK(chronicle::window() == 600);
        CHECK(chronicle::characterNotes("Lori Heder").empty());
        DeleteFileW(path.c_str());
    }
    {  // The conversation log: one JSON object a line, parseable, with the quotes of what was said escaped.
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
        convlog::open(L"", "");
        DeleteFileW(lp.c_str());
    }
    {  // The roster: long-term memory and respawn (both OFF in the plugin; this is the arithmetic and the file).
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
            CHECK(has(roster::reunionLine(*roster::find(aid), T + 100 + 7200, "Collins Ave", "Jason", false), "2 hours ago on Ocean Drive; this is Collins Ave."));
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
        roster::markOut(aid, false);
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
            roster::save();
            roster::load(rp);
            CHECK(roster::records().size() == 1 && roster::spots().size() == 1);
            const roster::Record* b = roster::find(id);
            CHECK(b && b->persona == "Mar\xc3\xad" "a \"Mari\" O'Neil, a bartender" && b->mood == "amused" && b->notes.size() == 1);
            CHECK(b && b->model == 0xABCDEF0123456789ull && b->voiceHash == 0x84a40358u && !b->male && b->talkSeconds == 200 && b->turns == 9);
            CHECK(b && b->anchor.set && b->anchor.street == "Ocean Drive" && b->anchor.hour == 23 && b->notes[0].at == T + 100);
            CHECK(roster::spots()[0].street == "Collins Ave" && roster::spots()[0].hour == 21);
            CHECK(roster::open(1, 2, 3, true, "x", T).id == id + 1);  // ids go on from the file's
            DeleteFileW(rp.c_str());
            roster::load(L"");
        }
        roster::clear();
        roster::g_settings = roster::Settings();
    }
    // v12: prompts in a file, extra context, who speaks first, gossip, reflection. Each of these is OFF in the ini; here each is switched on.
    {
        // ---- prompts.h: the built-in text, and what ViceVersa.prompts.txt replaces ----
        prompts::load(L"");
        CHECK(prompts::list(prompts::kTalkStyles).size() == 16 && prompts::list(prompts::kOnMind).size() == 16 && prompts::list(prompts::kTraits).size() == 15);
        CHECK(prompts::text(prompts::kHouseRules).empty() && !prompts::overridden(prompts::kTalkStyles));
        const std::string before = dlg::manner(12345, true);
        CHECK(before.find("Manner: ") == 0 && before.find("On their mind lately: ") != std::string::npos);
        CHECK(dlg::systemPrompt(dlg::You()).find("HOUSE RULES") == std::string::npos);
        {
            FILE* f = fopen("swtest-prompts.txt", "wb");
            fputs("# a comment\r\n[talk_styles]\r\nspeaks only in riddles\r\n\r\n[house_rules]\r\nNever mention food.\r\nKeep it PG.\r\n[nonsense]\r\nignored\r\n[traits]\r\n# only a comment here: the built-in ones stay\r\n", f);
            fclose(f);
        }
        prompts::load(L"swtest-prompts.txt");
        CHECK(prompts::overridden(prompts::kTalkStyles) && prompts::list(prompts::kTalkStyles).size() == 1);
        CHECK(dlg::manner(1, true).find("Manner: speaks only in riddles.") == 0 && dlg::manner(99, false).find("speaks only in riddles") != std::string::npos);
        CHECK(!prompts::overridden(prompts::kTraits) && prompts::list(prompts::kTraits).size() == 15);  // a section with no lines keeps the built-in
        CHECK(prompts::text(prompts::kHouseRules) == "Never mention food.\nKeep it PG.");
        {
            const std::string sp = dlg::systemPrompt(dlg::You());
            CHECK(sp.find("HOUSE RULES") != std::string::npos && sp.find("Never mention food.\nKeep it PG.") != std::string::npos);
            CHECK(sp.find("HOUSE RULES") < sp.find("LABELS: "));  // before the lists, which the grammar relies on being last
        }
        prompts::load(L"");  // forgets the file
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
        CHECK(dlg::manner(12345, true) == before && dlg::systemPrompt(dlg::You()).find("HOUSE RULES") == std::string::npos);
        DeleteFileW(L"swtest-prompts.txt");
        const std::string defaults = prompts::defaultsText();
        for (const std::string& n : prompts::sectionNames()) CHECK(defaults.find("[" + n + "]") != std::string::npos);
        CHECK(prompts::fallbackLine("angry", 7) == "Back off." && prompts::fallbackLine("scared", 1).find("leave me alone") != std::string::npos);
        {
            const std::string any = prompts::fallbackLine("no such mood", 3);  // no line for it: one of "any"
            CHECK(any == "Hm." || any == "Yeah... I don't know." || any == "Sorry, what was that?");
        }
        CHECK(prompts::openingRules("Lucia").find("Lucia") != std::string::npos && prompts::openingRules("Lucia").find("{you}") == std::string::npos);

        // ---- context.h ----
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

        // ---- initiative.h ----
        {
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

        // ---- gossip (chronicle.h) ----
        {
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

        // ---- reflect.h: folding old notes, with the mock server answering ----
        {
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
    }
    {   // migrate.h: the files of the old name (SpeechWatch.*) become Vice Versa's, nothing is overwritten, the old plugin is left alone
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
        put(L"SpeechWatch.roster.jsonl", "old roster");
        put(L"ViceVersa.roster.jsonl", "new roster");   // already there: the old one stays, the new one is not overwritten
        put(L"SpeechWatch.asi", "old plugin");
        put(L"SpeechWatch.asi.before-v12", "a backup");
        put(L"ViceHook.dll", "not ours");
        CreateDirectoryW((dir + L"\\SpeechWatch.refs").c_str(), nullptr);
        put(L"SpeechWatch.refs\\aabbccdd.wav", "wav");
        const migrate::Result r = migrate::legacyFiles(dir);
        CHECK(read(L"ViceVersa.llm.ini") == "old ini" && !exists(L"SpeechWatch.llm.ini"));
        CHECK(read(L"ViceVersa.roster.jsonl") == "new roster" && read(L"SpeechWatch.roster.jsonl") == "old roster");
        CHECK(read(L"ViceVersa.refs\\aabbccdd.wav") == "wav" && !exists(L"SpeechWatch.refs"));  // a folder moves with its files
        CHECK(r.oldPlugin && exists(L"SpeechWatch.asi") && exists(L"SpeechWatch.asi.before-v12") && !exists(L"ViceVersa.asi"));
        CHECK(r.moved.size() == 2 && r.kept.size() == 1 && r.kept[0].find("already exists") != std::string::npos);
        const migrate::Result again = migrate::legacyFiles(dir);  // safe to run on every start
        CHECK(again.moved.empty() && again.kept.size() == 1);
        CHECK(migrate::legacyFiles(L"swtest-no-such-folder").moved.empty());
        for (const wchar_t* n : {L"ViceVersa.llm.ini", L"SpeechWatch.roster.jsonl", L"ViceVersa.roster.jsonl", L"SpeechWatch.asi", L"SpeechWatch.asi.before-v12",
                                 L"ViceHook.dll", L"ViceVersa.refs\\aabbccdd.wav"})
            DeleteFileW((dir + L"\\" + n).c_str());
        RemoveDirectoryW((dir + L"\\ViceVersa.refs").c_str());
        RemoveDirectoryW(dir.c_str());
    }
    llm::shutdown();
    printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
