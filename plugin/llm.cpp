// See llm.h.
#include "llm.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

namespace llm {

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------
namespace {
struct Job {
    uint64_t id;
    std::string path, body, contentType;
    bool get = false;     // GET, no body
    bool stream = false;  // the body so far is readable while the answer comes (Channel::partial)
};
std::atomic<bool> g_stop{false};
}  // namespace

// One server's queue, worker and results (see llm.h). The language model's is g_main; the voice server has its own.
struct Channel::Impl {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Job> jobs;
    std::deque<Result> results;
    Server server;
    int timeoutMs = 15000;
    uint64_t nextId = 1;
    bool started = false, sending = false;
    uint64_t sendingId = 0;  // the request being sent, and the deadline it was given
    double sendingUntil = 0;
    bool sendingReported = false;
    std::string partial;  // what the request being sent has received so far, when it is a streaming one
};

namespace {

double nowMs() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return 1000.0 * static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// An absolute URL, split into what WinHTTP wants.
struct Url {
    bool secure = false;
    std::string host;
    int port = 0;
    std::string path = "/";
};

bool splitUrl(const std::string& url, Url& u, std::string& err) {
    size_t at = url.find("://");
    if (at == std::string::npos) {
        err = "not a URL: " + url;
        return false;
    }
    std::string scheme = url.substr(0, at);
    for (auto& c : scheme) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (scheme == "https") u.secure = true;
    else if (scheme != "http") {
        err = "unknown scheme in " + url;
        return false;
    }
    size_t i = at + 3, slash = url.find('/', i);
    std::string authority = url.substr(i, slash == std::string::npos ? std::string::npos : slash - i);
    u.path = slash == std::string::npos ? "/" : url.substr(slash);
    // host[:port], an IPv6 address in brackets
    std::string host = authority, port;
    if (!authority.empty() && authority[0] == '[') {
        size_t rb = authority.find(']');
        if (rb == std::string::npos) {
            err = "bad address in " + url;
            return false;
        }
        host = authority.substr(1, rb - 1);
        if (rb + 1 < authority.size() && authority[rb + 1] == ':') port = authority.substr(rb + 2);
    } else {
        size_t c = authority.rfind(':');
        if (c != std::string::npos) host = authority.substr(0, c), port = authority.substr(c + 1);
    }
    if (host.empty()) {
        err = "no host in " + url;
        return false;
    }
    u.host = host;
    u.port = u.secure ? 443 : 80;
    if (!port.empty()) {
        char* end = nullptr;
        const long p = strtol(port.c_str(), &end, 10);
        if (*end || p < 1 || p > 65535) {
            err = "bad port in " + url;
            return false;
        }
        u.port = static_cast<int>(p);
    }
    return true;
}

// A header's name or value with its line breaks dropped: one header, whatever the configuration holds.
std::string oneLine(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '\r' || c == '\n'; }), s.end());
    return s;
}

bool isLocal(const std::string& host) { return host == "127.0.0.1" || host == "localhost" || host == "::1"; }

// Why WinHTTP failed, in the words the game's log speaks (a connect failure starts "no server", which the mod
// backs off on).
std::string why(DWORD e, const Url& u, int timeoutMs) {
    char b[300];
    switch (e) {
        case ERROR_WINHTTP_CANNOT_CONNECT:
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        case ERROR_WINHTTP_CONNECTION_ERROR:
            return "no server at " + u.host + ":" + std::to_string(u.port) + " (" + std::to_string(e) + ")";
        case ERROR_WINHTTP_SECURE_FAILURE:
            return "the certificate of " + u.host + " was refused (" + std::to_string(e) + ")";
        case ERROR_WINHTTP_TIMEOUT:
            snprintf(b, sizeof(b), "no answer within %d ms", timeoutMs);
            return b;
        default:
            snprintf(b, sizeof(b), "the request failed (%lu)", static_cast<unsigned long>(e));
            return b;
    }
}

// A request's session and connection, kept for the length of the request. They used to be per thread (to reuse
// the connection), but a thread_local's destructor runs while Windows is tearing the thread down, under its
// loader lock, and closing a WinHTTP handle there can freeze the process: closed here, on the way out of the
// function instead.
struct Conn {
    HINTERNET session = nullptr, connect = nullptr;
    std::string host;
    int port = 0;
    bool secure = false, local = false;

    ~Conn() {
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
    void dropConnect() {
        if (connect) WinHttpCloseHandle(connect);
        connect = nullptr, host.clear(), port = 0;
    }
};

bool ensureSession(Conn& c, bool local, int timeoutMs, std::string& err) {
    if (c.session && c.local != local) {  // a proxy setting fits one kind of server, not both
        if (c.connect) WinHttpCloseHandle(c.connect);
        WinHttpCloseHandle(c.session);
        c = Conn();
    }
    if (!c.session) {
        c.session = WinHttpOpen(L"ViceVersa/1.0",
                                local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!c.session) {
            err = "WinHTTP did not start (" + std::to_string(GetLastError()) + ")";
            return false;
        }
        c.local = local;
    }
    // Resolving and connecting may not take the whole wait: the model has to answer inside the game's.
    WinHttpSetTimeouts(c.session, timeoutMs, std::min(timeoutMs, 4000), timeoutMs, timeoutMs);
    return true;
}

bool ensureConnect(Conn& c, const Url& u, std::string& err) {
    if (c.connect && c.host == u.host && c.port == u.port && c.secure == u.secure) return true;
    c.dropConnect();
    std::wstring host = wide(u.host);
    c.connect = WinHttpConnect(c.session, host.c_str(), static_cast<INTERNET_PORT>(u.port), 0);
    if (!c.connect) {
        err = "cannot reach " + u.host + ":" + std::to_string(u.port) + " (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    c.host = u.host, c.port = u.port, c.secure = u.secure;
    return true;
}

// One request, to its end: nothing here gives up early, the caller does (see worker).
Result request(Channel::Impl& ch, const Job& job) {
    Result r;
    r.id = job.id;
    std::string base;
    std::vector<Header> headers;
    int timeoutMs;
    {
        std::lock_guard<std::mutex> lk(ch.mu);
        base = ch.server.baseUrl, headers = ch.server.headers, timeoutMs = ch.timeoutMs;
    }
    Url u;
    if (!splitUrl(base + job.path, u, r.error)) return r;
    double t0 = nowMs();
    Conn c;
    if (!ensureSession(c, isLocal(u.host), timeoutMs, r.error) || !ensureConnect(c, u, r.error)) return r;
    HINTERNET req = WinHttpOpenRequest(c.connect, job.get ? L"GET" : L"POST", wide(u.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req) {
        r.error = "cannot make a request (" + std::to_string(GetLastError()) + ")";
        return r;
    }
    // A redirect would take the headers, the key among them, to wherever it points: never followed (llm.h).
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    std::string hs = job.get ? std::string("Accept: */*\r\n")
                             : "Content-Type: " + (job.contentType.empty() ? std::string("application/json") : job.contentType) +
                                   "\r\nAccept: " + (job.stream ? "text/event-stream" : "*/*") + "\r\n";
    for (auto& h : headers) hs += oneLine(h.name) + ": " + oneLine(h.value) + "\r\n";
    std::wstring whs = wide(hs);
    BOOL ok = WinHttpSendRequest(req, whs.c_str(), static_cast<DWORD>(-1), const_cast<char*>(job.body.data()),
                                 static_cast<DWORD>(job.body.size()), static_cast<DWORD>(job.body.size()), 0);
    DWORD failed = ok ? 0 : GetLastError();
    bool tooBig = false;
    if (ok) {
        ok = WinHttpReceiveResponse(req, nullptr);
        if (!ok) failed = GetLastError();
    }
    if (ok) {
        DWORD status = 0, len = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &len, WINHTTP_NO_HEADER_INDEX);
        r.status = static_cast<int>(status);
        char buf[16384];
        for (;;) {
            DWORD got = 0, want = sizeof(buf);
            if (job.stream) {  // WinHttpReadData alone holds the bytes until its buffer is full: ask what has come
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(req, &avail)) {
                    failed = GetLastError();
                    break;
                }
                if (avail == 0) break;
                want = std::min<DWORD>(avail, sizeof(buf));
            }
            if (!WinHttpReadData(req, buf, want, &got)) {
                failed = GetLastError();
                break;
            }
            if (got == 0) break;
            if (r.body.size() + got > kMaxBody) {
                tooBig = true;
                break;
            }
            r.body.append(buf, got);
            if (job.stream) {
                std::lock_guard<std::mutex> lk(ch.mu);
                if (ch.sendingId == job.id) ch.partial.append(buf, got);
            }
        }
    }
    WinHttpCloseHandle(req);
    r.ms = nowMs() - t0;
    if (g_stop) {
        r.error = "stopped";
        return r;
    }
    if (failed || tooBig) {
        r.error = tooBig ? "the answer is over " + std::to_string(kMaxBody >> 20) + " MB: dropped" : why(failed, u, timeoutMs);
        r.body.clear();
        c.dropConnect();  // the next request starts a new one
        return r;
    }
    r.ok = true;
    return r;
}

// The worker: one request at a time, straight through. WinHTTP cannot be told to give up on a wait for the first
// byte of an answer, and closing its handles from another thread freezes the process, so the deadline is kept
// here as a note instead: take() reports the request as timed out when its deadline passes, while the worker
// carries on with it (its answer is then dropped, and the next request waits for it). The game never waits on
// the network, and one slow server costs at most the turn it was asked for.
void worker(Channel::Impl* ch) {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lk(ch->mu);
            ch->cv.wait(lk, [ch] { return g_stop || !ch->jobs.empty(); });
            if (g_stop) break;
            job = std::move(ch->jobs.front());
            ch->jobs.pop_front();
            ch->sending = true;
            ch->sendingId = job.id;
            ch->sendingUntil = nowMs() + ch->timeoutMs;
            ch->sendingReported = false;
            ch->partial.clear();
        }
        Result r = request(*ch, job);
        std::lock_guard<std::mutex> lk(ch->mu);
        ch->sending = false;
        bool reported = ch->sendingId == job.id && ch->sendingReported;
        ch->sendingId = 0;
        if (!reported) ch->results.push_back(std::move(r));  // else the timeout was the answer, and this is late
    }
}
}  // namespace

// Never freed: the worker thread may outlive the DLL's statics, and a DLL can't wait for its threads.
Channel::Channel() : p(new Impl) {}

void Channel::configure(const Server& server, int timeoutMs) {
    std::lock_guard<std::mutex> lk(p->mu);
    p->server = server, p->timeoutMs = timeoutMs;
    if (!p->started && !g_stop) {
        p->started = true;
        std::thread(worker, p).detach();  // never joined: a DLL can't wait for its threads while unloading
    }
}

uint64_t Channel::post(const std::string& path, const std::string& body, const std::string& contentType, bool newest,
                       bool stream) {
    std::lock_guard<std::mutex> lk(p->mu);
    if (newest) p->jobs.clear();
    uint64_t id = p->nextId++;
    p->jobs.push_back({id, path, body, contentType, false, stream});
    p->cv.notify_one();
    return id;
}

uint64_t Channel::get(const std::string& path) {
    std::lock_guard<std::mutex> lk(p->mu);
    uint64_t id = p->nextId++;
    p->jobs.push_back({id, path, "", "", true, false});
    p->cv.notify_one();
    return id;
}

bool Channel::busy() {
    std::lock_guard<std::mutex> lk(p->mu);
    return p->sending || !p->jobs.empty();
}

bool Channel::partial(uint64_t id, std::string& out) {
    std::lock_guard<std::mutex> lk(p->mu);
    if (!p->sending || p->sendingId != id) return false;
    out = p->partial;
    return true;
}

bool Channel::take(Result& r) {
    std::lock_guard<std::mutex> lk(p->mu);
    if (!p->results.empty()) {
        r = std::move(p->results.front());
        p->results.pop_front();
        return true;
    }
    // The request being sent has outlasted its deadline: say so now, and drop whatever it brings back.
    if (p->sending && !p->sendingReported && nowMs() >= p->sendingUntil) {
        r = Result();
        r.id = p->sendingId;
        r.error = "no answer within " + std::to_string(p->timeoutMs) + " ms";
        r.ms = p->timeoutMs;
        p->sendingReported = true;
        return true;
    }
    return false;
}

namespace {
Channel& mainChannel() {
    static Channel* c = new Channel;
    return *c;
}
std::vector<Channel*> g_channels;
}  // namespace

void configure(const Server& server, int timeoutMs) { mainChannel().configure(server, timeoutMs); }
uint64_t post(const std::string& path, const std::string& body, bool stream) {
    return mainChannel().post(path, body, "", true, stream);
}
bool partial(uint64_t id, std::string& out) { return mainChannel().partial(id, out); }
bool take(Result& r) { return mainChannel().take(r); }

void shutdown() {
    g_stop = true;
    // Wakes every worker: the main channel's, and the voice one's (it registered itself).
    mainChannel().wake();
    for (Channel* c : g_channels) c->wake();
}

void Channel::wake() {
    {
        std::lock_guard<std::mutex> lk(p->mu);
        p->jobs.clear();
    }
    p->cv.notify_all();
}

void registerChannel(Channel* c) { g_channels.push_back(c); }

}  // namespace llm
