// The wire side of the voice stack: how a recording is sent to a speech-to-text server and its answer read, and how
// a line is sent to a text-to-speech server and its audio read. Like provider.h for the language model, it is the
// part that changes when the server does: the dialects below are chosen by `stt_provider=` and `tts_provider=` in
// VoiceCity.voice.ini, and the two servers may be different ones (another address, another key). Nothing here
// touches the network, the game or the audio device; vox.cpp does, with the requests built here.
//
//   audiocpp  audio.cpp's server (this PC): OpenAI's routes, and voice cloning: the voice is a name in the server's
//             voice library (voice_dir), else a reference recording sent with the request.
//   openai    any OpenAI-compatible server (OpenAI, Kokoro-FastAPI, speaches, ...): /v1/audio/transcriptions and
//             /v1/audio/speech with a named voice (no cloning): tts_voice_male / tts_voice_female, and a line of
//             VoiceCity.voicemap.txt per voice that has a name of its own.
//   custom    any other JSON text-to-speech route: tts_path and a body template (tts_body) with {text}, {model},
//             {voice}, {ref_b64} and {ref_text} in it, each replaced by a JSON string.
// A server must answer in WAV (or JSON holding base64 WAV): the audio is played by miniaudio, built with WAV only.
#pragma once

#include <string>
#include <vector>

#include "llm.h"

namespace speechapi {

struct Stt {
    std::string provider = "audiocpp";  // audiocpp | openai (the same route: a multipart file)
    std::string baseUrl = "http://127.0.0.1:8090", apiKey;
    std::string model = "stt", path = "/v1/audio/transcriptions", language = "en";
    bool hint = true;  // send the names of the moment as the `prompt` (a recogniser that takes none ignores it)
    int timeoutMs = 30000;
};

struct Tts {
    std::string provider = "audiocpp";  // audiocpp | openai | custom
    std::string baseUrl = "http://127.0.0.1:8090", apiKey;
    std::string model = "omni", path = "/v1/audio/speech";
    std::string voiceMale, voiceFemale;  // openai / custom: the named voices of a line without a voice of its own
    std::string body;                    // custom: the body template
    std::string library = "auto";        // audiocpp: the server's voice library: auto (ask it) | on | off (send the recording)
    int timeoutMs = 30000;
};

// What a line is said with.
struct Voice {
    std::string name;        // the voice library's name, or the named voice of the provider (empty: none)
    std::string refB64, refText;  // a reference recording (base64 WAV) and its words, to be cloned (empty: none)
    bool male = true;
};

struct Request {
    std::string path, body, contentType;
};

// Names the providers an ini may use: "audiocpp, openai, custom".
std::string sttProviders();
std::string ttsProviders();
// A problem with the settings ("unknown tts_provider ..."), or "".
std::string check(const Stt& s, const Tts& t);

std::vector<llm::Header> headers(const std::string& apiKey);

// `hint`: words the recogniser should expect (names), as OpenAI's `prompt`; "" or Stt::hint off sends none.
Request sttRequest(const Stt& s, const std::string& wav, const std::string& boundary, const std::string& hint = std::string());
// The words of a transcription answer ({"text": ...}, or plain text); false, with err, when it has none.
bool sttReply(const std::string& body, std::string& text, std::string& err);

Request ttsRequest(const Tts& t, const std::string& text, const Voice& v);
// The audio of a speech answer: a WAV as is, or the base64 of one in a JSON field (audio, b64_json, audio_content,
// data). False, with err, when it is neither (an error body, or a format the player cannot read).
bool ttsReply(const std::string& body, std::string& wav, std::string& err);

// The voice names of GET /v1/audio/voices ({"voices":["a","b"]}).
std::vector<std::string> parseVoices(const std::string& body);

std::string base64(const std::string& in);
std::string unbase64(const std::string& in);

}  // namespace speechapi
