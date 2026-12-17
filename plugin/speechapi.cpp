// See speechapi.h.
#include "speechapi.h"

#include "json.h"

namespace speechapi {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
}

const char* const kTtsProviders[] = {"audiocpp", "openai", "custom"};
const char* const kSttProviders[] = {"audiocpp", "openai"};

template <size_t N>
bool oneOf(const std::string& v, const char* const (&names)[N]) {
    for (const char* n : names)
        if (v == n) return true;
    return false;
}
}  // namespace

std::string sttProviders() { return "audiocpp, openai"; }
std::string ttsProviders() { return "audiocpp, openai, custom"; }

std::string check(const Stt& s, const Tts& t) {
    if (!oneOf(lower(s.provider), kSttProviders)) return "unknown stt_provider \"" + s.provider + "\" (one of " + sttProviders() + ")";
    if (!oneOf(lower(t.provider), kTtsProviders)) return "unknown tts_provider \"" + t.provider + "\" (one of " + ttsProviders() + ")";
    if (lower(t.provider) == "custom" && t.body.empty()) return "tts_provider=custom needs tts_body= (a JSON body with {text} in it)";
    if (s.baseUrl.find("://") == std::string::npos) return "stt_base_url must start with http:// or https://";
    if (t.baseUrl.find("://") == std::string::npos) return "tts_base_url must start with http:// or https://";
    return "";
}

std::vector<llm::Header> headers(const std::string& apiKey) {
    std::vector<llm::Header> h;
    if (!apiKey.empty()) h.push_back({"Authorization", "Bearer " + apiKey});
    return h;
}

Request sttRequest(const Stt& s, const std::string& wav, const std::string& boundary, const std::string& hint) {
    std::string b;
    auto field = [&](const char* name, const std::string& v) {
        b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + v + "\r\n";
    };
    field("model", s.model);
    if (!s.language.empty()) field("language", s.language);
    if (s.hint && !hint.empty()) field("prompt", hint);
    b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"mic.wav\"\r\n"
         "Content-Type: audio/wav\r\n\r\n";
    b += wav;
    b += "\r\n--" + boundary + "--\r\n";
    return {s.path, b, "multipart/form-data; boundary=" + boundary};
}

bool sttReply(const std::string& body, std::string& text, std::string& err) {
    text.clear(), err.clear();
    json::Value j;
    std::string e;
    if (json::parse(body, j, e) && j.type == json::Value::Object) {
        if (j["error"].type != json::Value::Null) {
            const json::Value& x = j["error"];
            err = x["message"].isString() ? x["message"].str() : (x.isString() ? x.str() : std::string("the server refused"));
            return false;
        }
        text = j["text"].str();
    } else {
        text = body;  // response_format=text
    }
    size_t b = text.find_first_not_of(" \t\r\n"), e2 = text.find_last_not_of(" \t\r\n");
    text = b == std::string::npos ? std::string() : text.substr(b, e2 - b + 1);
    return true;
}

Request ttsRequest(const Tts& t, const std::string& text, const Voice& v) {
    std::string provider = lower(t.provider), body;
    if (provider == "custom") {
        body = t.body;
        body = replaceAll(body, "{text}", json::quote(text));
        body = replaceAll(body, "{model}", json::quote(t.model));
        body = replaceAll(body, "{voice}", json::quote(v.name));
        body = replaceAll(body, "{ref_b64}", json::quote(v.refB64));
        body = replaceAll(body, "{ref_text}", json::quote(v.refText));
    } else if (provider == "openai") {
        body = "{\"model\":" + json::quote(t.model) + ",\"input\":" + json::quote(text) + ",\"voice\":" +
               json::quote(v.name.empty() ? (v.male ? "onyx" : "nova") : v.name) + ",\"response_format\":\"wav\"}";
    } else {  // audiocpp
        body = "{\"model\":" + json::quote(t.model) + ",\"input\":" + json::quote(text);
        if (!v.refB64.empty()) {
            body += ",\"voice_ref\":{\"type\":\"base64\",\"data\":" + json::quote(v.refB64) + "}";
            if (!v.refText.empty()) body += ",\"reference_text\":" + json::quote(v.refText);
        } else if (!v.name.empty()) {
            body += ",\"voice\":" + json::quote(v.name);
        }
        body += "}";
    }
    return {t.path, body, ""};
}

bool ttsReply(const std::string& body, std::string& wav, std::string& err) {
    wav.clear(), err.clear();
    if (body.size() >= 12 && body.compare(0, 4, "RIFF") == 0) {
        wav = body;
        return true;
    }
    if (body.compare(0, 3, "ID3") == 0 || (body.size() > 2 && static_cast<unsigned char>(body[0]) == 0xFF &&
                                            (static_cast<unsigned char>(body[1]) & 0xE0) == 0xE0)) {
        err = "the server sent MP3: ask it for WAV";
        return false;
    }
    if (body.compare(0, 4, "OggS") == 0 || body.compare(0, 4, "fLaC") == 0) {
        err = "the server sent Ogg or FLAC: ask it for WAV";
        return false;
    }
    json::Value j;
    std::string e;
    if (!json::parse(body, j, e)) {
        err = "not audio and not JSON";
        return false;
    }
    if (j["error"].type != json::Value::Null) {
        const json::Value& x = j["error"];
        err = x["message"].isString() ? x["message"].str() : (x.isString() ? x.str() : std::string("the server refused"));
        return false;
    }
    for (const char* key : {"audio", "b64_json", "audio_content", "data", "audio_base64"}) {
        if (!j[key].isString()) continue;
        std::string raw = unbase64(j[key].str());
        if (raw.size() >= 12 && raw.compare(0, 4, "RIFF") == 0) {
            wav = raw;
            return true;
        }
    }
    err = "no WAV audio in the answer";
    return false;
}

std::vector<std::string> parseVoices(const std::string& body) {
    std::vector<std::string> o;
    json::Value j;
    std::string e;
    if (!json::parse(body, j, e)) return o;
    const json::Value& v = j.type == json::Value::Array ? j : j["voices"];
    for (auto& x : v.items) {
        if (x.isString()) o.push_back(x.str());
        else if (x["id"].isString()) o.push_back(x["id"].str());
        else if (x["name"].isString()) o.push_back(x["name"].str());
    }
    return o;
}

std::string base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned v = static_cast<unsigned char>(in[i]) << 16;
        if (i + 1 < in.size()) v |= static_cast<unsigned char>(in[i + 1]) << 8;
        if (i + 2 < in.size()) v |= static_cast<unsigned char>(in[i + 2]);
        o += t[(v >> 18) & 63], o += t[(v >> 12) & 63];
        o += i + 1 < in.size() ? t[(v >> 6) & 63] : '=';
        o += i + 2 < in.size() ? t[v & 63] : '=';
    }
    return o;
}

std::string unbase64(const std::string& in) {
    std::string o;
    unsigned acc = 0;
    int bits = 0;
    for (unsigned char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63;
        else continue;  // '=' and whitespace
        acc = (acc << 6) | static_cast<unsigned>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            o += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    return o;
}

}  // namespace speechapi
