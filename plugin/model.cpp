// The model's part of a turn: the request, the scene read ahead, and the answers that come back.
#include "model.h"

#include <string>

#include "actor.h"
#include "characters.h"
#include "config.h"
#include "convlog.h"
#include "director.h"
#include "log.h"
#include "mind.h"
#include "provider.h"
#include "turn.h"
#include "voices.h"
#include "vox.h"
#include "translate.h"

using namespace game;

namespace model {

static void ask(npc::Watch& w, const std::string& choice, bool free, ULONGLONG now);

// Free words are spoken in a clone of a voice the voice stack has. Two things make that voice the NPC's:
//   - an exact identification (one candidate, no probe differs), or
//   - a pin: `identify` GIVES that voice to the ped, so the game's own lines for it play in it too, and the clone
//     matches what the player hears. Pinning does not have to have happened yet: asking is where it happens.
// What it must not be is a voice the server cannot say: it would come out in a default voice, somebody else. Then the
// turn asks for a recorded line instead, which is the ped's by definition.
bool genericVoices() { return g_llmCfg.genericVoices && !voices::ready(); }

static bool freeWordsOk(npc::Watch& w) {
    if (genericVoices()) return true;  // nobody's own voice is known, so any voice is as good: the server's default (or only subtitles)
    if (!vox::canSpeak()) return false;
    voices::Id id = voices::identify(w.e, true);
    // A story character's voice is known by its repertoire alone: its ped may miss a probe or two without being anybody else.
    const bool character = characters::of(id.voice) && id.candidates == 1;
    const bool theirs = (voices::certain(id) || id.pinned || character) && !id.genderWrong;
    if (theirs && vox::canVoice(id.voice)) return true;
    logf("language model: NPC #%d answers with a recorded line: its voice %08x is %s", w.number, id.voice,
         id.genderWrong ? "a voice of the other sex" : (!theirs ? "a guess (pinning is off)" : "not on the voice server"));
    return false;
}

void askModel(npc::Watch& w, const choices::Offer& o, ULONGLONG now) {
    ask(w, dlg::choiceMessage(mind::g_you, o.label, turn::g_turn.youName), freeWordsOk(w), now);
}

void askSpoken(npc::Watch& w, const std::string& words, ULONGLONG now) {
    ask(w, dlg::spokenMessage(mind::g_you, words), freeWordsOk(w), now);
}

static void ask(npc::Watch& w, const std::string& choice, bool free, ULONGLONG now) {
    if (!g_llmOn) return;
    if (now < g_llmDownUntil) return;
    if (mind::g_youFor != npc::g_me) mind::makeYou(npc::g_me);
    mind::ensureMind(w, now);
    if ((w.mind.lines.size() < 3 && !free) || mind::g_you.lines.size() < 3) {
        logf("language model: not asked (NPC #%d has %zu lines, you %zu)", w.number, w.mind.lines.size(), mind::g_you.lines.size());
        return;
    }
    // Before the scene's message is written and the pending text read: what the NPC was heard saying may move from there
    // into this block, among the others' lines.
    turn::g_turn.overheard = g_llmCfg.overhear ? mind::overheardAround(w, now) : std::string();
    if (w.mind.messages.empty()) w.mind.messages.push_back({"user", dlg::sceneMessage(w.mind, mind::g_you)});
    const std::string news = actor::news(w);
    turn::g_turn.news = news;
    w.mind.messages.push_back(
        {"user", w.mind.pending + turn::g_turn.overheard + news + choice + (free ? std::string() : dlg::noFreeWordsNote())});
    w.mind.pending.clear();
    w.mind.free = free;  // the grammar of this request lets the NPC speak freely
    bool stream = free && g_llmCfg.streamSay && vox::canSpeak();  // the words of a spoken answer are spoken as they come
    std::string body = ai::requestBody(g_llmCfg.provider, mind::g_you, w.mind, g_llmCfg.sampling, false, stream);
    turn::g_turn.llmId = llm::post(g_llmCfg.provider.path, body, stream);
    turn::g_turn.streaming = stream;
    if (convlog::on()) {  // what was sent, for the pass log (turn.cpp writes it with the answer) and the launcher's Prompts tab
        turn::g_turn.request = std::move(body);
        convlog::writePrompt(dlg::systemPrompt(mind::g_you));
    }
    logf("language model: asked about NPC #%d (message %zu of the scene): %s", w.number, w.mind.messages.size(), choice.c_str());
}

bool askOpening(npc::Watch& w, const std::string& message, ULONGLONG now) {
    if (!g_llmOn || now < g_llmDownUntil) return false;
    if (mind::g_youFor != npc::g_me) mind::makeYou(npc::g_me);
    mind::ensureMind(w, now);
    const bool free = freeWordsOk(w);
    if ((w.mind.lines.size() < 3 && !free) || mind::g_you.lines.size() < 3) return false;
    ask(w, message, free, now);
    return turn::g_turn.llmId != 0;
}

namespace {
struct Translation {
    llm::Channel ch;
    bool configured = false;
    uint64_t id = 0;
    std::string words;
};
Translation& translation() {
    static Translation t;
    return t;
}
}  // namespace

bool askTranslation(const std::string& words, ULONGLONG now) {
    if (!g_llmOn || now < g_llmDownUntil) return false;
    Translation& t = translation();
    if (!t.configured) {
        t.ch.configure({g_llmCfg.provider.baseUrl, ai::headers(g_llmCfg.provider, g_llmCfg.apiKey)}, translate::kWaitMs);
        llm::registerChannel(&t.ch);
        t.configured = true;
    }
    t.words = words;
    t.id = t.ch.post(g_llmCfg.provider.path,
                     ai::plainBody(g_llmCfg.provider, translate::systemPrompt(), translate::userPrompt(words), translate::kMaxTokens, 0.0),
                     "", true);
    return t.id != 0;
}

bool takeTranslation(std::string& english, std::string& why, double& ms) {
    Translation& t = translation();
    llm::Result r;
    while (t.ch.take(r)) {
        if (r.id != t.id) continue;  // an older line's, no longer waited for
        std::string text, timing;
        english.clear(), why.clear(), ms = r.ms;
        if (!r.ok) why = r.error;
        else if (r.status != 200) why = "HTTP " + std::to_string(r.status);
        else if (ai::readReply(g_llmCfg.provider, r.body, text, timing, why)) {
            english = translate::clean(text, t.words);
            if (english.empty()) why = "the reply is not a translation";
        }
        return true;
    }
    return false;
}

void drainModel() {
    llm::Result r;
    while (llm::take(r)) {
        if (turn::g_turn.active && turn::g_turn.llmId == r.id) {
            turn::g_turn.llmDone = true;
            turn::g_turn.llm = std::move(r);
        } else {
            logf("language model: a late answer dropped (request %llu, %.0f ms)", static_cast<unsigned long long>(r.id), r.ms);
            // Its pass was logged with no answer when its turn gave up waiting: this is the answer, under the same id.
            if (convlog::on())
                convlog::writePass(convlog::Event("pass_late").num("id", static_cast<long long>(r.id)).num("status", r.status)
                                       .real("ms", r.ms).str("error", r.error).str("response", r.body));
        }
    }
}

}  // namespace model
