// Who answers: the model server behind Voice City, in the shapes the mod can talk to. A provider is a base URL,
// a wire dialect (OpenAI's /chat/completions or Anthropic's /messages), a model name, and the headers its API
// wants; the presets below are the names an ini may use instead of spelling all of that out. provider.cpp turns
// the dialogue director's scene into a request and the reply back into one line of text. Nothing here calls the
// game.
#pragma once

#include <string>
#include <vector>

#include "director.h"
#include "llm.h"

namespace ai {

enum class Dialect { OpenAi, Anthropic };

struct Provider {
    std::string name = "llama";                     // as the ini spells it: llama, deepseek, openrouter...
    std::string baseUrl = "http://127.0.0.1:8089/v1";  // no trailing slash
    std::string path = "/chat/completions";         // after the base URL
    std::string model;                              // empty for a local llama-server
    Dialect dialect = Dialect::OpenAi;
    // llama-server only: it takes a GBNF grammar (which holds a weak model to the seven fields), reads a prompt
    // ahead, and reports its timings. A hosted API has none of that, and its answer is checked after the fact.
    // The defaults are this PC's llama-server, so a provider built by resolve() is the only one the mod uses.
    bool grammar = true;
    bool keyRequired = false;
    // A llama-server started with reasoning on writes its thinking first and the answer after it, so inside a
    // 160-token budget `content` comes back empty and every turn falls back to the script. This asks the chat
    // template not to think (Qwen and its siblings honour `enable_thinking`; a template that has never heard of the
    // field ignores it). The ini's `reasoning=off` sets it; start-llm-server.ps1 does not need it (--reasoning off).
    bool noThinking = false;
};

// The provider the ini names. An empty name is llama; an empty model or base URL keeps the preset's. On a
// misconfiguration returns a usable provider anyway and says what is wrong in err.
Provider resolve(const std::string& name, const std::string& model, const std::string& baseUrl,
                 const std::string& apiKey, std::string& err);
// The names of the presets, for a log line or an error: "llama, ollama, lmstudio, openai, deepseek, ...".
std::string names();
// The provider's API has a JSON mode (response_format json_object), which holds the answer to one valid JSON object: DeepSeek,
// OpenAI, Groq, Mistral. When the answer format is JSON (dlg::g_answerFormat), their requests ask for it; other providers (a local
// server, ollama, lmstudio, openrouter's many models, custom) get the prompt's word for it.
bool apiJsonMode(const Provider& p);

// The headers every request carries: the key where this provider wants it, and the version header its API wants.
std::vector<llm::Header> headers(const Provider& p, const std::string& apiKey);

// The request body for the scene so far (m.messages must end with a user message): the system prompt, the scene,
// the choice, then what was said. readAhead: one token of answer, for a server whose prompt cache it warms.
// stream: the answer comes as server-sent events, which readReply reads once complete and streamedText while it
// comes.
std::string requestBody(const Provider& p, const dlg::You& you, const dlg::Mind& m, const dlg::Sampling& s,
                        bool readAhead = false, bool stream = false);
// A plain request: a system prompt and one user message, no grammar and no scene (reflection.h summarises notes with it). The reply is
// read with readReply like any other.
std::string plainBody(const Provider& p, const std::string& system, const std::string& user, int maxTokens, double temperature);
// The answer's text so far in the events received so far (the complete lines of them).
std::string streamedText(const Provider& p, const std::string& sse);
// The model's text in a response body, trimmed, and a short timing note (llama-server's timings, or the API's
// token counts). False, with err, when the body carries no usable text.
bool readReply(const Provider& p, const std::string& body, std::string& text, std::string& timing, std::string& err);
// The timing note alone, for a request whose answer is thrown away (the read-ahead).
std::string timingOf(const std::string& body);

}  // namespace ai
