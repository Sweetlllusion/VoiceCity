// See provider.h.
#include "provider.h"

#include <cctype>
#include <cstdio>

#include "json.h"

namespace ai {
namespace {

struct Preset {
    const char* name;
    const char* baseUrl;  // "" when the ini has to bring one
    const char* model;    // "" when the ini has to bring one
    const char* path;
    Dialect dialect;
    bool grammar;
    bool keyRequired;
    bool modelRequired;
};

// The shapes this build speaks. Adding a provider that answers like OpenAI is one row; a provider with another
// wire format is a Dialect and a branch in requestBody/readReply. The order is the order names() lists them.
const Preset kPresets[] = {
    // name          base URL                            model                    path                 dialect
    {"llama", "http://127.0.0.1:8089/v1", "", "/chat/completions", Dialect::OpenAi, true, false, false},
    {"ollama", "http://127.0.0.1:11434/v1", "", "/chat/completions", Dialect::OpenAi, false, false, true},
    {"lmstudio", "http://127.0.0.1:1234/v1", "", "/chat/completions", Dialect::OpenAi, false, false, true},
    {"openai", "https://api.openai.com/v1", "gpt-4o-mini", "/chat/completions", Dialect::OpenAi, false, true, true},
    {"deepseek", "https://api.deepseek.com/v1", "deepseek-chat", "/chat/completions", Dialect::OpenAi, false, true, true},
    {"openrouter", "https://openrouter.ai/api/v1", "", "/chat/completions", Dialect::OpenAi, false, true, true},
    {"claude", "https://api.anthropic.com/v1", "claude-haiku-4-5", "/messages", Dialect::Anthropic, false, true, true},
    {"groq", "https://api.groq.com/openai/v1", "llama-3.3-70b-versatile", "/chat/completions", Dialect::OpenAi, false, true, true},
    {"mistral", "https://api.mistral.ai/v1", "mistral-small-latest", "/chat/completions", Dialect::OpenAi, false, true, true},
    {"custom", "", "", "/chat/completions", Dialect::OpenAi, false, false, true},
};
const Preset* const kCustom = &kPresets[sizeof(kPresets) / sizeof(kPresets[0]) - 1];
const Preset* const kLlama = &kPresets[0];

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}

const Preset* preset(const std::string& name) {
    for (const Preset& p : kPresets)
        if (name == p.name) return &p;
    if (name == "anthropic") return &kPresets[6];
    if (name == "openai-compatible" || name == "local") return name == "local" ? kLlama : kCustom;
    return nullptr;
}

// The scene as the messages array, with the system prompt first (or, for Anthropic, out of it).
std::string messages(const dlg::You& you, const dlg::Mind& m, bool systemInside) {
    std::string o = "[";
    if (systemInside) o += "{\"role\":\"system\",\"content\":" + json::quote(dlg::systemPrompt(you)) + "}";
    for (auto& msg : m.messages) {
        if (o.size() > 1) o += ",";
        o += "{\"role\":" + json::quote(msg.role) + ",\"content\":" + json::quote(msg.content) + "}";
    }
    return o + "]";
}

// llama-server's timings, or an API's token counts, as one short note.
std::string timingOf(const json::Value& r) {
    const json::Value& t = r["timings"];
    if (t.type == json::Value::Object) {
        char b[200];
        snprintf(b, sizeof(b), "prompt %d tokens (%d cached) in %.0f ms, %d tokens written in %.0f ms",
                 static_cast<int>(t["prompt_n"].num()), static_cast<int>(t["cache_n"].num()), t["prompt_ms"].num(),
                 static_cast<int>(t["predicted_n"].num()), t["predicted_ms"].num());
        return b;
    }
    const json::Value& u = r["usage"];
    if (u.type == json::Value::Object) {
        double in = u["prompt_tokens"].num(u["input_tokens"].num());
        double out = u["completion_tokens"].num(u["output_tokens"].num());
        char b[120];
        snprintf(b, sizeof(b), "%d tokens in, %d written", static_cast<int>(in), static_cast<int>(out));
        return b;
    }
    return "no timings";
}

// The answer's token budget: a JSON answer spells out nine keys, ~40 tokens more than the same answer in bars, and an answer
// cut by the budget is lost whole.
int maxTokensOf(const dlg::Sampling& s) { return dlg::g_answerFormat == dlg::Format::Json ? s.maxTokens + 80 : s.maxTokens; }

bool jsonMode(const Provider& p) { return dlg::g_answerFormat == dlg::Format::Json && apiJsonMode(p); }

// A text block of a reply, which some APIs send as an array of parts.
void parts(const json::Value& v, std::string& o) {
    if (v.isString()) {
        o += v.str();
        return;
    }
    for (auto& part : v.items) o += part["text"].str();
}

}  // namespace

bool apiJsonMode(const Provider& p) {
    if (p.dialect != Dialect::OpenAi || p.grammar) return false;
    return p.name == "deepseek" || p.name == "openai" || p.name == "groq" || p.name == "mistral";
}

std::string names() {
    std::string o;
    for (const Preset& p : kPresets) {
        if (&p == kCustom) continue;  // listed last, by hand
        o += o.empty() ? "" : ", ";
        o += p.name;
    }
    return o + ", custom";
}

Provider resolve(const std::string& nameIn, const std::string& modelIn, const std::string& baseUrlIn,
                 const std::string& apiKey, std::string& err) {
    err.clear();
    Provider p;
    std::string name = lower(trim(nameIn));
    if (name.empty()) name = "llama";
    const Preset* pr = preset(name);
    if (!pr) {
        err = "unknown provider \"" + name + "\" (provider= one of " + names() + ")";
        return p;  // the local llama-server, where the code was before
    }
    p.name = pr->name, p.baseUrl = pr->baseUrl, p.model = pr->model, p.path = pr->path;
    p.dialect = pr->dialect, p.grammar = pr->grammar, p.keyRequired = pr->keyRequired;
    if (!trim(baseUrlIn).empty()) p.baseUrl = trim(baseUrlIn);
    if (!trim(modelIn).empty()) p.model = trim(modelIn);
    while (!p.baseUrl.empty() && p.baseUrl.back() == '/') p.baseUrl.pop_back();
    if (p.baseUrl.empty())
        err = "provider \"" + name + "\" needs base_url= (for example https://api.deepseek.com/v1)";
    else if (p.baseUrl.rfind("http://", 0) != 0 && p.baseUrl.rfind("https://", 0) != 0)
        err = "base_url must start with http:// or https://: " + p.baseUrl;
    else if (p.model.empty() && pr->modelRequired)
        err = "provider \"" + name + "\" needs model= (the name the provider knows the model by)";
    else if (p.keyRequired && trim(apiKey).empty())
        err = "provider \"" + name + "\" needs api_key=";
    return p;
}

std::vector<llm::Header> headers(const Provider& p, const std::string& apiKey) {
    std::vector<llm::Header> h;
    if (p.dialect == Dialect::Anthropic) {
        if (!apiKey.empty()) h.push_back({"x-api-key", apiKey});
        h.push_back({"anthropic-version", "2023-06-01"});
    } else if (!apiKey.empty()) {
        h.push_back({"Authorization", "Bearer " + apiKey});
    }
    if (p.name == "openrouter") {
        h.push_back({"X-Title", "Voice City"});
    }
    return h;
}

std::string requestBody(const Provider& p, const dlg::You& you, const dlg::Mind& m, const dlg::Sampling& s,
                        bool readAhead, bool stream) {
    char num[256];
    if (p.dialect == Dialect::Anthropic) {
        // The system prompt is a field of its own here, and max_tokens is required.
        snprintf(num, sizeof(num), "\"temperature\":%.3f,\"top_p\":%.3f,\"max_tokens\":%d", s.temperature, s.topP,
                 readAhead ? 1 : maxTokensOf(s));
        return "{\"model\":" + json::quote(p.model) + ",\"system\":" + json::quote(dlg::systemPrompt(you)) +
               ",\"messages\":" + messages(you, m, false) + "," + num + (stream ? ",\"stream\":true" : "") + "}";
    }
    snprintf(num, sizeof(num), "\"temperature\":%.3f,\"top_p\":%.3f,\"presence_penalty\":%.3f,\"max_tokens\":%d",
             s.temperature, s.topP, s.presencePenalty, readAhead ? 1 : maxTokensOf(s));
    // A local llama-server names no model: naming one could only be a name it doesn't know.
    std::string body = std::string("{") + (p.model.empty() ? "" : "\"model\":" + json::quote(p.model) + ",") +
                       (stream ? "\"stream\":true,\"stream_options\":{\"include_usage\":true}," : "\"stream\":false,") +
                       "\"messages\":" + messages(you, m, true) + "," + num;
    if (p.noThinking) body += ",\"chat_template_kwargs\":{\"enable_thinking\":false}";
    if (jsonMode(p) && !readAhead) body += ",\"response_format\":{\"type\":\"json_object\"}";
    if (p.grammar) {  // llama-server alone: it reads the prompt ahead, and holds the answer to a grammar
        char llama[96];
        snprintf(llama, sizeof(llama), ",\"top_k\":%d,\"cache_prompt\":true", s.topK);
        body += llama;
        if (!readAhead) body += ",\"grammar\":" + json::quote(dlg::grammar(you, m));
    }
    return body + "}";
}

std::string plainBody(const Provider& p, const std::string& system, const std::string& user, int maxTokens, double temperature) {
    char num[160];
    if (p.dialect == Dialect::Anthropic) {
        snprintf(num, sizeof(num), "\"temperature\":%.3f,\"max_tokens\":%d", temperature, maxTokens);
        return "{\"model\":" + json::quote(p.model) + ",\"system\":" + json::quote(system) + ",\"messages\":[{\"role\":\"user\",\"content\":" +
               json::quote(user) + "}]," + num + "}";
    }
    snprintf(num, sizeof(num), "\"temperature\":%.3f,\"max_tokens\":%d", temperature, maxTokens);
    std::string body = std::string("{") + (p.model.empty() ? "" : "\"model\":" + json::quote(p.model) + ",") + "\"stream\":false,\"messages\":[" +
                       "{\"role\":\"system\",\"content\":" + json::quote(system) + "},{\"role\":\"user\",\"content\":" + json::quote(user) + "}]," + num;
    if (p.noThinking) body += ",\"chat_template_kwargs\":{\"enable_thinking\":false}";
    if (p.grammar) body += ",\"cache_prompt\":true";  // llama-server: no grammar here, the answer is free text
    return body + "}";
}

namespace {
// Server-sent events (a streamed answer): the text of every complete `data:` line, joined. `last` gets the last
// event that carried timings or token counts (llama-server's final chunk, an API's usage), `error` the first one
// that carried an error.
std::string sseText(const Provider& p, const std::string& sse, json::Value* last, std::string* error) {
    std::string text;
    size_t pos = 0;
    while (pos < sse.size()) {
        size_t nl = sse.find('\n', pos);
        if (nl == std::string::npos) break;  // a line still coming
        std::string line = sse.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 5, "data:") != 0) continue;
        size_t b = line.find_first_not_of(' ', 5);
        if (b == std::string::npos || line.compare(b, 6, "[DONE]") == 0) continue;
        json::Value e;
        std::string err;
        if (!json::parse(line.substr(b), e, err)) continue;
        if (e["error"].type != json::Value::Null) {
            if (error && error->empty()) {
                const json::Value& x = e["error"];
                *error = "the API said: " + (x["message"].isString() ? x["message"].str() : (x.isString() ? x.str() : std::string("?")));
            }
            continue;
        }
        if (p.dialect == Dialect::Anthropic) {
            if (e["delta"]["text"].isString()) text += e["delta"]["text"].str();
            if (e["usage"].type == json::Value::Object || e["message"]["usage"].type == json::Value::Object) {
                if (last) *last = e;
            }
        } else {
            parts(e["choices"][0]["delta"]["content"], text);
            if (last && (e["timings"].type == json::Value::Object || e["usage"].type == json::Value::Object)) *last = e;
        }
    }
    return text;
}

bool isSse(const std::string& body) {
    size_t b = body.find_first_not_of(" \t\r\n");
    return b != std::string::npos && (body.compare(b, 5, "data:") == 0 || body.compare(b, 6, "event:") == 0 || body[b] == ':');
}
}  // namespace

std::string streamedText(const Provider& p, const std::string& sse) { return sseText(p, sse, nullptr, nullptr); }

bool readReply(const Provider& p, const std::string& body, std::string& text, std::string& timing, std::string& err) {
    err.clear();
    text.clear(), timing.clear();
    json::Value r;
    if (isSse(body)) {  // a streamed answer
        json::Value last;
        std::string error;
        text = sseText(p, body, &last, &error);
        timing = last.type == json::Value::Object ? timingOf(last) : "no timings";
        size_t b = text.find_first_not_of(" \t\r\n"), e = text.find_last_not_of(" \t\r\n");
        if (b == std::string::npos) {
            err = !error.empty() ? error : "an empty answer";
            return false;
        }
        text = text.substr(b, e - b + 1);
        return true;
    }
    if (!json::parse(body, r, err)) {
        err = "the answer is not JSON: " + err;
        return false;
    }
    timing = timingOf(r);
    if (r["error"].type != json::Value::Null) {
        const json::Value& e = r["error"];
        err = "the API said: " + (e["message"].isString() ? e["message"].str() : (e.isString() ? e.str() : std::string("?")));
        return false;
    }
    if (p.dialect == Dialect::Anthropic) parts(r["content"], text);
    else parts(r["choices"][0]["message"]["content"], text);
    size_t b = text.find_first_not_of(" \t\r\n"), e = text.find_last_not_of(" \t\r\n");
    if (b == std::string::npos) {
        err = "an empty answer";
        return false;
    }
    text = text.substr(b, e - b + 1);
    return true;
}

std::string timingOf(const std::string& body) {
    json::Value r;
    std::string err;
    return json::parse(body, r, err) ? timingOf(r) : "no timings (" + err + ")";
}

}  // namespace ai
