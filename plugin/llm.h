// Vice Versa's link to a language model: HTTP/HTTPS requests to a model server (this PC's llama-server, or a
// hosted API), made on a worker thread so that the game's script fiber never waits on the network. The JSON lives
// in json.h, the two wire dialects in provider.h. Nothing here calls the game, and nothing here knows what a
// dialogue is.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace llm {

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------
struct Result {
    uint64_t id = 0;
    bool ok = false;     // a full response came back (any status)
    int status = 0;      // HTTP status
    std::string body;    // the response body (chunked bodies are joined)
    std::string error;   // why it failed, when !ok
    double ms = 0;       // from sending to the last byte
};

// One header a request carries ("Authorization", "Bearer ...").
struct Header {
    std::string name, value;
};

// The most a response may bring. A minute of speech as base64 floats is under 32 MB; a server that sends more is
// broken or hostile, and the game's memory is not its to fill: the request fails ("the answer is over 64 MB").
constexpr size_t kMaxBody = size_t{64} << 20;

// Where requests go: an absolute base URL ("http://127.0.0.1:8089/v1", "https://api.deepseek.com/v1"), the
// headers every request carries (the provider's key where that provider wants it), and how long one may take.
// http:// and https:// both work (WinHTTP does TLS, checks certificates and reads the system's proxy settings).
// A redirect is never followed: it would carry the headers, the key among them, to wherever it points; the
// response comes back with its 3xx status instead. Line breaks in a header are dropped, so a value cannot add a
// header of its own, and a URL with a user name or password in it is refused. Starts the worker thread on first use.
struct Server {
    std::string baseUrl = "http://127.0.0.1:8089/v1";
    std::vector<Header> headers;
};
void configure(const Server& server, int timeoutMs);

// Whether what is sent to `baseUrl` crosses the network unencrypted: a plain http:// URL whose host is not this PC
// (127.0.0.1, localhost, ::1). Who configures a server with a key logs a warning then: anyone on the network between
// could read the key.
bool inClear(const std::string& baseUrl);

// A server's queue of its own, with its own worker (the voice server's: speech and transcription must not queue
// behind the language model, nor the model's newest-wins queue drop them). The language model's is the free
// functions below.
class Channel {
public:
    Channel();
    void configure(const Server& server, int timeoutMs);
    // contentType "" is JSON. newest: a request queued and not yet sent is dropped for this one. stream: the
    // response is read as it comes (server-sent events) and `partial` shows it while it does.
    uint64_t post(const std::string& path, const std::string& body, const std::string& contentType = "",
                  bool newest = false, bool stream = false);
    uint64_t get(const std::string& path);  // a GET, no body
    bool busy();                            // a request is being sent or waits to be
    // What the streaming request `id` has received so far (false when it is not the one being sent).
    bool partial(uint64_t id, std::string& out);
    bool take(Result& r);
    void wake();
    struct Impl;

private:
    Impl* p;
};
// A channel `shutdown` should stop too.
void registerChannel(Channel* c);

// Queues a POST of a JSON body to path, which is added to the base URL ("/chat/completions"). Returns its id. A
// request queued and not yet sent is dropped for it (only the newest wait matters); one being sent runs to its
// end, and its result still comes back (unless it was already reported as timed out).
uint64_t post(const std::string& path, const std::string& body, bool stream = false);
// The language model's streaming request `id`, as far as it has come (raw server-sent events), while it is sent.
bool partial(uint64_t id, std::string& out);
// A finished request, oldest first, or the one being sent once it has passed its timeout (then as a failure with
// "no answer within N ms"). Never blocks on the network.
bool take(Result& r);
// Stops the worker: the request being sent is cut. Safe to call more than once.
void shutdown();

}  // namespace llm
