// See reflect.h.
#include "reflect.h"

#include <algorithm>
#include <ctime>
#include <map>

#include "llm.h"
#include "log.h"

namespace reflect {
namespace {

struct State {
    llm::Channel ch;
    bool configured = false;
    uint64_t id = 0;
    uint32_t record = 0;
    ULONGLONG sentAt = 0, nextTry = 0;
    std::map<uint32_t, ULONGLONG> tried;  // when a record was last asked about (a failure is not retried at once)
    int made = 0;
    std::string configuredFor;
};
State& st() {
    static State s;
    return s;
}

constexpr ULONGLONG kRetryMs = 10 * 60000, kGiveUpMs = 90000, kGapMs = 20000;

}  // namespace

bool wants(const roster::Record& r) {
    const size_t keep = static_cast<size_t>(g_settings.keepNewest > 0 ? g_settings.keepNewest : 3);
    return static_cast<int>(r.notes.size()) >= g_settings.minNotes && r.notes.size() >= keep + 3;
}

std::string systemPrompt() {
    return "You keep the memory of a passer-by in a street-life game. You are given dated notes of what passed between the passer-by and "
           "the player over several meetings. Write what the passer-by would remember of all of it: two or three plain sentences in the "
           "third person (the passer-by's name is not known, say \"she\" or \"he\" as the notes do), keeping the relationship, anything "
           "promised or owed, any fight or fright, and the feeling they were left with; drop small talk. No bullet points, no quotes, "
           "no preface: only the sentences.";
}

std::string userPrompt(const roster::Record& r, const std::string& you, long long now) {
    const size_t keep = static_cast<size_t>(g_settings.keepNewest > 0 ? g_settings.keepNewest : 3);
    std::string s = "The player is called " + you + ". The passer-by: " + r.persona + "\nNotes, oldest first:\n";
    const size_t upto = r.notes.size() > keep ? r.notes.size() - keep : 0;
    for (size_t i = 0; i < upto; i++) s += "- " + roster::ago(now - r.notes[i].at) + ": " + r.notes[i].text + "\n";
    return s;
}

std::string clean(const std::string& reply) {
    std::string s;
    for (char c : reply) s += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    // markdown and quotes a model likes to add
    s.erase(std::remove(s.begin(), s.end(), '*'), s.end());
    s.erase(std::remove(s.begin(), s.end(), '`'), s.end());
    s.erase(std::remove(s.begin(), s.end(), '#'), s.end());
    std::string out;
    bool space = false;
    for (char c : s) {
        if (c == ' ') {
            space = true;
            continue;
        }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += c;
    }
    while (!out.empty() && (out.front() == '"' || out.front() == '\'' || out.front() == '-')) out.erase(out.begin());
    while (!out.empty() && (out.back() == '"' || out.back() == '\'')) out.pop_back();
    if (out.size() > 420) {  // cut at the last full sentence that fits
        size_t cut = out.rfind(". ", 400);
        out = cut != std::string::npos && cut > 120 ? out.substr(0, cut + 1) : out.substr(0, 400) + "...";
    }
    return out.size() < 20 ? std::string() : out;
}

bool apply(roster::Record& r, const std::string& summary) {
    const size_t keep = static_cast<size_t>(g_settings.keepNewest > 0 ? g_settings.keepNewest : 3);
    if (summary.empty() || r.notes.size() <= keep) return false;
    const size_t upto = r.notes.size() - keep;
    roster::Note n;
    n.at = r.notes[upto - 1].at;
    n.text = "Over their earlier meetings: " + summary;
    n.weight = 3;
    r.notes.erase(r.notes.begin(), r.notes.begin() + static_cast<long>(upto));
    r.notes.insert(r.notes.begin(), n);
    return true;
}

void tick(ULONGLONG now, bool idle, const ai::Provider& provider, const std::string& apiKey, const std::string& you, int timeoutMs) {
    if (!g_settings.on) return;
    State& s = st();
    if (s.id) {
        llm::Result r;
        if (s.ch.take(r) && r.id == s.id) {
            s.id = 0;
            roster::Record* rec = roster::find(s.record);
            std::string text, timing, why;
            if (rec && r.ok && r.status == 200 && ai::readReply(provider, r.body, text, timing, why)) {
                const std::string summary = clean(text);
                if (apply(*rec, summary)) {
                    s.made++;
                    roster::save();
                    logf("reflection: record %u: %zu notes folded into one (%.0f ms): %s", s.record, rec->notes.size(), r.ms, summary.c_str());
                } else {
                    logf("reflection: record %u: the reply was not usable (%s)", s.record, text.substr(0, 80).c_str());
                }
            } else {
                logf("reflection: record %u: no summary (%s)", s.record, r.ok ? ("HTTP " + std::to_string(r.status)).c_str() : r.error.c_str());
            }
            s.nextTry = now + kGapMs;
        } else if (now - s.sentAt > kGiveUpMs) {
            s.id = 0;  // the reply never came: whatever arrives later is dropped (its id is not the current one)
            s.nextTry = now + kGapMs;
        }
        return;
    }
    if (!idle || now < s.nextTry) return;
    roster::Record* pick = nullptr;
    for (const roster::Record& r : roster::records()) {
        if (!wants(r)) continue;
        auto it = s.tried.find(r.id);
        if (it != s.tried.end() && now - it->second < kRetryMs) continue;
        pick = roster::find(r.id);
        break;
    }
    if (!pick) return;
    const std::string where = provider.baseUrl + "|" + apiKey;
    if (!s.configured || s.configuredFor != where) {
        s.ch.configure({provider.baseUrl, ai::headers(provider, apiKey)}, timeoutMs > 0 ? timeoutMs : 20000);
        llm::registerChannel(&s.ch);
        s.configured = true, s.configuredFor = where;
    }
    const long long t = static_cast<long long>(time(nullptr));
    const std::string body = ai::plainBody(provider, systemPrompt(), userPrompt(*pick, you, t), g_settings.maxTokens, 0.4);
    s.id = s.ch.post(provider.path, body);
    s.record = pick->id, s.sentAt = now, s.tried[pick->id] = now;
    logf("reflection: asking about record %u (%zu notes)", pick->id, pick->notes.size());
}

int made() { return st().made; }
bool pending() { return st().id != 0; }

}  // namespace reflect
