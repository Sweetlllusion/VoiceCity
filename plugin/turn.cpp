// A dialogue turn: the choice fired, you said your line, and the NPC answers once you are done speaking and the
// model has answered (or had its time).
#include "turn.h"

#include <cstdio>
#include <string>

#include "actor.h"
#include "config.h"
#include "convlog.h"
#include "initiative.h"
#include "ltmenu.h"
#include "log.h"
#include "mind.h"
#include "model.h"
#include "prompts.h"
#include "provider.h"
#include "subtitle.h"
#include "voices.h"
#include "vox.h"
#include "text.h"

using namespace game;
using namespace text;

namespace turn {

static int g_myTurns;
// An act waiting for the NPC to finish speaking.
static struct PendingAct {
    Entity e;
    std::string act, mood;
    ULONGLONG due = 0, limit = 0;
    bool on = false;
    int turn = 0;  // the turn of the scene that chose it (the conversation log ties the act to it)
} g_pendingAct;

// The model's pass of this turn, whole (convlog.h writePass): what was sent, what came back, what became of it. The Live tab opens
// it from the turn, which names it by the request's id.
static void logPass(const npc::Watch& w, const std::string& content, bool used, const std::string& why) {
    if (!convlog::on() || !g_turn.llmId) return;
    const bool back = g_turn.llmDone;
    convlog::writePass(convlog::Event("pass")
                           .num("id", static_cast<long long>(g_turn.llmId))
                           .num("scene", w.sceneId)
                           .num("npc", w.number)
                           .num("turn", w.turns)
                           .str("provider", g_llmCfg.provider.name)
                           .str("model", g_llmCfg.provider.model)
                           .flag("back", back)
                           .num("status", back ? g_turn.llm.status : 0)
                           .real("ms", back ? g_turn.llm.ms : 0.0)
                           .str("error", back ? g_turn.llm.error : std::string())
                           .str("reply", content)
                           .flag("used", used)
                           .str("why_not", used ? std::string() : why)
                           .raw("request", g_turn.request)
                           .str("response", back ? g_turn.llm.body : std::string()));
}
static std::unordered_map<uint32_t, int> g_mySaidAt;

static void transcript(const std::string& line) {
    FILE* f = _wfsopen((g_dir + L"\\ViceVersa.dialogue.txt").c_str(), L"a", _SH_DENYWR);
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d  %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, line.c_str());
    fclose(f);
}

void choose(npc::Watch& w, int slot, ULONGLONG now) {
    choices::Offer o = choices::offerOf(w.e, slot);
    g_turn = Turn();
    g_turn.active = true, g_turn.npc = w.e, g_turn.number = w.number, g_turn.from = w.dstate, g_turn.slot = slot;
    g_turn.offer = o, g_turn.at = now;
    int toMale = w.male ? 1 : 0;
    speech::Said said;
    if (!o.line.empty()) {
        const dlg::YouLine* yl = dlg::youLineNamed(o.line);
        said = speech::sayNamed(npc::g_me, yl ? yl->line : o.line, toMale, w.e);
    }
    if (!said.ok) {
        speech::Said f = speech::sayFrom(npc::g_me, *o.say, toMale, w.e, g_mySaidAt, ++g_myTurns, true);
        f.tried = said.tried + f.tried;
        said = f;
    }
    g_turn.you = said;
    if (said.ok && !said.text.empty() && voices::g_settings.subtitles) {
        Entity me = npc::g_me;  // the line shows when your character's voice starts, not when it was asked for
        subtitle::sayWhen([me] { return npc::speaking(me); }, mind::g_you.name.empty() ? "Jason" : mind::g_you.name, said.text, now,
                          static_cast<ULONGLONG>(said.ms) + 900, 0x8FD0FFFF);
    }
    g_turn.youName = said.ok ? mind::youNameOf(said.line) : "";
    g_sceneNpc = w.e;
    actor::begin(w, now);  // the scene goes on: it faces you, hushed (a new stage when the last one lapsed)
    logf("dialogue: NPC #%d, you chose %s and %s", w.number, o.label, said.ok ? ("said " + said.line).c_str() : "said nothing");
    w.sceneChoices += (w.sceneChoices.empty() ? "" : ", ") + std::string(o.label);
    w.dstate = o.next;
    w.turns++;
    w.modelChoices = false;
    model::askModel(w, o, now);
}

void spoke(npc::Watch& w, const std::string& words, ULONGLONG now) {
    g_turn = Turn();
    g_turn.active = true, g_turn.npc = w.e, g_turn.number = w.number, g_turn.from = w.dstate, g_turn.slot = -1;
    g_turn.offer = choices::offerOf(w.e, 0);  // the scripted answer, should the model miss the turn
    g_turn.at = now, g_turn.spoken = words;
    g_turn.youHeard = true;
    if (mind::g_youFor != npc::g_me) mind::makeYou(npc::g_me);
    if (voices::g_settings.subtitles)
        subtitle::say(mind::g_you.name, words, now, std::min<ULONGLONG>(9000, 1800 + words.size() * 62), 0x8FD0FFFF);
    g_sceneNpc = w.e;
    actor::begin(w, now);
    logf("dialogue: NPC #%d, you said aloud: %s", w.number, words.c_str());
    w.sceneChoices += (w.sceneChoices.empty() ? "" : ", ") + std::string("spoke");
    w.turns++;
    w.modelChoices = false;
    model::askSpoken(w, words, now);
}

bool open(npc::Watch& w, bool arrival, ULONGLONG now) {
    if (g_turn.active || g_sceneNpc.valid()) return false;
    if (mind::g_youFor != npc::g_me) mind::makeYou(npc::g_me);
    mind::ensureMind(w, now);
    g_turn = Turn();
    g_turn.active = true, g_turn.npc = w.e, g_turn.number = w.number, g_turn.from = w.dstate, g_turn.slot = -1;
    g_turn.offer = choices::offerOf(w.e, 0);
    g_turn.at = now, g_turn.opening = true, g_turn.youHeard = true;
    const std::string message =
        initiative::openingMessage(mind::g_you.name, mind::g_you.male, arrival, prompts::openingRules(mind::g_you.name));
    if (!model::askOpening(w, message, now)) {
        g_turn = Turn();
        mind::endScene(w.e);  // the scene that ensureMind began is closed again (nothing was said)
        return false;
    }
    g_sceneNpc = w.e;
    actor::begin(w, now);  // it stops and faces you, hushed
    w.sceneChoices += (w.sceneChoices.empty() ? "" : ", ") + std::string("it spoke first");
    w.turns++;
    w.modelChoices = false;
    logf("dialogue: NPC #%d speaks first (%s)", w.number, arrival ? "it came to you" : "it noticed you");
    return true;
}

// The model is still writing a spoken answer: speaks its free words, a piece at a time, as they become known.
static void pumpSay(ULONGLONG) {
    if (!g_turn.active || !g_turn.streaming || g_turn.llmDone || !g_turn.llmId) return;
    npc::Watch* w = npc::find(g_turn.npc);
    std::string sse;
    if (!w || !exists(w->e) || !llm::partial(g_turn.llmId, sse)) return;
    std::string say;
    bool done;
    if (!dlg::partialSay(ai::streamedText(g_llmCfg.provider, sse), say, done)) return;
    std::string piece;
    for (;;) {
        size_t at = dlg::sayPiece(say, g_turn.sayAt, done, g_turn.pieces == 0 ? 4 : 6, piece);
        if (piece.empty()) break;
        voices::Id id = voices::identify(w->e, true);
        vox::setSpeaker(w->e);
        if (!vox::speak(std::string(), piece, id.voice, w->male)) {
            g_turn.streaming = false;  // no voice: the whole answer is dealt with at its end
            return;
        }
        g_turn.sayAt = at, g_turn.pieces++;
        g_turn.streamedPrefix = say.substr(0, at);
    }
}

// The act the model chose is done when its words are: not while the NPC is still speaking (up to a limit).
static void stepAct(ULONGLONG now) {
    if (!g_pendingAct.on) return;
    npc::Watch* w = npc::find(g_pendingAct.e);
    if (!w || !exists(w->e)) {
        g_pendingAct.on = false;
        return;
    }
    if (now < g_pendingAct.due) return;
    const bool talking = vox::speaking() || npc::speaking(w->e);
    if (talking && now < g_pendingAct.limit) return;
    g_pendingAct.on = false;
    std::string why;
    std::string done = actor::perform(*w, g_pendingAct.act, g_pendingAct.mood, now, why);
    if (done != g_pendingAct.act) logf("dialogue: NPC #%d does not %s: %s", w->number, g_pendingAct.act.c_str(), why.c_str());
    if (convlog::on())
        convlog::write(convlog::Event("act").num("scene", w->sceneId).num("npc", w->number).num("turn", g_pendingAct.turn)
                           .str("asked", g_pendingAct.act).str("done", done)
                           .str("why_not", done == g_pendingAct.act ? std::string() : why).str("mood", g_pendingAct.mood));
}

void stepTurn(ULONGLONG now) {
    model::drainModel();
    pumpSay(now);
    stepAct(now);
    if (!g_turn.active) return;
    bool speaking = vh::invoke<bool>(N::IS_ANY_SPEECH_PLAYING, npc::g_me);
    if (speaking) g_turn.youHeard = true;
    ULONGLONG t = now - g_turn.at;
    bool waitForYou = g_turn.you.ok && (speaking || (!g_turn.youHeard && t < kYouStartMs));
    if (t < kReplyMinMs || (waitForYou && t < kReplyMaxMs)) return;
    if (!g_turn.youDoneAt) g_turn.youDoneAt = now;
    int waitMs = g_turn.spoken.empty() && !g_turn.opening ? g_llmCfg.waitMs : g_llmCfg.waitSpokenMs;
    if (g_turn.llmId && !g_turn.llmDone && now - g_turn.youDoneAt < static_cast<ULONGLONG>(waitMs)) return;
    g_turn.active = false;
    npc::Watch* w = npc::find(g_turn.npc);
    if (!w || !exists(w->e)) {
        logf("dialogue: NPC #%d gone before answering", g_turn.number);
        return;
    }
    const choices::Offer& o = g_turn.offer;

    // The model's answer, if it came and fits.
    dlg::Answer ans;
    bool fromModel = false;
    std::string why, timing, content;
    if (g_turn.llmId) {
        if (!g_turn.llmDone) {
            why = "no answer " + std::to_string(waitMs) + " ms after your line";
        } else if (!g_turn.llm.ok) {
            why = g_turn.llm.error;
            if (why.rfind("no server", 0) == 0) model::g_llmDownUntil = now + static_cast<ULONGLONG>(g_llmCfg.retryMs);
        } else if (g_turn.llm.status != 200) {
            why = "HTTP " + std::to_string(g_turn.llm.status) + ": " + g_turn.llm.body.substr(0, 200);
        } else {
            // The provider turns the response into text; the director checks the text against the dialogue's lists.
            if (ai::readReply(g_llmCfg.provider, g_turn.llm.body, content, timing, why) &&
                dlg::parseAnswer(content, mind::g_you, w->mind, ans, why)) {
                fromModel = true;
                w->mind.messages.push_back({"assistant", content});
                logf("language model: NPC #%d answered in %.0f ms (%s): %s", w->number, g_turn.llm.ms, timing.c_str(),
                     content.c_str());
            }
        }
        if (!fromModel) {
            logf("language model: NPC #%d answers from the script (%s)", w->number, why.c_str());
        }
    }
    logPass(*w, content, fromModel, why);

    if (g_turn.opening && !fromModel) {  // it was to speak first and the model failed: it says nothing, and the scene is not begun
        logf("dialogue: NPC #%d does not speak first after all (%s)", w->number, why.empty() ? "no answer" : why.c_str());
        w->sceneChoices.clear();
        w->turns--;
        g_sceneNpc = Entity();
        mind::endScene(w->e);
        return;
    }

    // The NPC answers.
    speech::Said npc;
    bool freeWords = fromModel && !ans.say.empty();
    if (freeWords && !model::genericVoices()) {  // the same certainty model.cpp asks for before it offers free words: a model may write them anyway
        voices::Id trust = voices::identify(w->e, true);  // the pin (if any) is what makes the clone the ped's voice
        const bool theirs = (voices::certain(trust) || trust.pinned) && !trust.genderWrong;
        if (!theirs || !vox::canVoice(trust.voice, w->male)) {
            logf("dialogue: NPC #%d's free words dropped: its voice %08x is %s", w->number, trust.voice,
                 trust.genderWrong ? "a voice of the other sex"
                                   : (!theirs ? "a guess (pinning is off)" : "not on the voice server"));
            freeWords = false;
        }
    }
    if (freeWords) {  // words nobody recorded: the voice server speaks them, in this NPC's voice
        voices::Id id = voices::identify(w->e, true);
        const std::string who;  // no name on the subtitle: the persona's name is invented, and a voice is shared by many peds
        std::string rest = ans.say;  // pieces spoken while the model wrote are not said again
        if (g_turn.pieces > 0) {
            const std::string& pre = g_turn.streamedPrefix;
            if (rest.compare(0, pre.size(), pre) == 0) rest = rest.substr(pre.size());
            else rest.clear(), logf("dialogue: NPC #%d's answer differs from the pieces already spoken (%s)", w->number, pre.c_str());
            size_t b = rest.find_first_not_of(" \t");
            rest = b == std::string::npos ? std::string() : rest.substr(b);
        }
        vox::setSpeaker(w->e);
        actor::setFace(w->e, ans.face, ans.mood, w->turns);  // the silent line under the words: the model's pick, else one of the mood
        if (!rest.empty() && !vox::speak(who, rest, id.voice, w->male, 0, ans.mood) && voices::g_settings.subtitles) subtitle::say(who, rest, now);
        npc.ok = true, npc.line = ans.say, npc.how = g_turn.pieces ? "voice server, in pieces" : (vox::canSpeak() ? "voice server" : "subtitles only");
    } else if (g_turn.pieces > 0) {  // the model's answer did not come out whole, but its first words were already said
        npc.ok = true, npc.line = g_turn.streamedPrefix, npc.how = "voice server, cut short";
    }
    if (fromModel && !freeWords && !ans.line.empty()) {
        actor::loud(w->e, 5000, now);  // a recorded line is its own voice, at full volume (the rest of the scene is hushed)
        npc = speech::sayNamed(w->e, ans.line, -1, npc::g_me);
    }
    if (!npc.ok) {
        if (g_turn.pieces == 0) actor::loud(w->e, 5000, now);
        speech::Said f = speech::sayFrom(w->e, *o.reply, -1, npc::g_me, w->saidAt, w->turns, false);
        f.tried = npc.tried + f.tried;
        npc = f;
    }
    if (!npc.ok && g_llmCfg.fallbackLines && g_turn.pieces == 0) {  // fallback_lines=1: no recorded line is left, a short filler in its own voice
        const std::string words = prompts::fallbackLine(w->mind.mood, now ^ (w->e.a * 31) ^ static_cast<uint64_t>(w->turns));
        voices::Id fid = voices::identify(w->e, true);
        if (!words.empty() && (model::genericVoices() || ((voices::certain(fid) || fid.pinned) && !fid.genderWrong && vox::canVoice(fid.voice, w->male)))) {
            vox::setSpeaker(w->e);
            if (vox::speak(std::string(), words, fid.voice, w->male, 0, w->mind.mood)) {
                npc.ok = true, npc.line = words, npc.how = "fallback line", freeWords = true;
                logf("dialogue: NPC #%d: nothing else to say, a filler: %s", w->number, words.c_str());
            }
        }
    }
    if (npc.ok && !freeWords && g_turn.pieces == 0) actor::loud(w->e, static_cast<ULONGLONG>(npc.ms > 0 ? npc.ms : 2500) + 700, now, false);
    if (npc.ok && !freeWords && g_turn.pieces == 0 && !npc.text.empty() && voices::g_settings.subtitles) {
        Entity speaker = w->e;  // the words show when its voice starts
        subtitle::sayWhen([speaker] { return npc::speaking(speaker); }, std::string(), npc.text, now,
                          static_cast<ULONGLONG>(npc.ms) + 900);
    }
    if (npc.ok) {
        if (!freeWords) w->saidAt[speechHash(npc.line.c_str())] = w->turns;
    } else logf("dialogue: NPC #%d had no line left to say", w->number);

    if (fromModel && ans.act != "stay") {  // what the model decided it does, once it has said its words
        g_pendingAct = {w->e, ans.act, ans.mood, now + 700, now + 9000, true, w->turns};
    }
    // What comes next: the model's choices, or (when it missed the turn) the dialogue state's, the model
    // hearing of the turn with the next message.
    if (fromModel) {
        w->answer = ans;
        w->modelChoices = true;
        w->mind.mood = ans.mood;
        w->dstate = choices::stateOfMood(ans.mood);
        if (!w->special) lt::addLt(w->e);  // the replies you can go on with replace the game's menu (not a scripted NPC's: that menu is the game's)
    } else if (g_turn.llmId) {
        if (!w->mind.messages.empty() && w->mind.messages.back().role == "user") w->mind.messages.pop_back();
        w->mind.pending += (g_turn.spoken.empty() ? dlg::choiceMessage(mind::g_you, o.label, g_turn.youName)
                                                  : dlg::spokenMessage(mind::g_you, g_turn.spoken) + ".") + " The passer-by answered " +
                           (npc.ok ? npc.line : std::string("nothing")) + ".\n";
    }
    if (lt::g_lt.npc == w->e && lt::g_lt.group > 0) lt::refreshLt(w->e);  // the menu on screen takes the next choices
    choices::Offer na = choices::offerOf(w->e, 0), nx = choices::offerOf(w->e, 1);
    std::string you = g_turn.you.ok ? g_turn.you.line : std::string("-");
    std::string said = npc.ok ? npc.line : std::string("nothing");
    std::string act = fromModel && ans.act != "stay" ? " (" + ans.act + ")" : "";
    logf("dialogue: NPC #%d answers %s%s (after %llu ms)%s%s -> %s, next %s / %s", w->number,
         npc.ok ? (npc.line + " (" + npc.how + ")").c_str() : "nothing", npc.tried.c_str(),
         static_cast<unsigned long long>(t), fromModel ? ", the model's line, mood " : "",
         fromModel ? (ans.mood + act).c_str() : "", choices::choicesOf(w->e).c_str(), na.label, nx.label);
    if (convlog::on()) {
        const bool spokenTurn = !g_turn.spoken.empty();
        const std::string youSaid = spokenTurn ? g_turn.spoken : (g_turn.you.ok ? (g_turn.you.text.empty() ? g_turn.you.line : g_turn.you.text) : std::string());
        const std::string npcSaid = !npc.ok ? std::string() : (freeWords || g_turn.pieces > 0 || npc.text.empty() ? npc.line : npc.text);
        convlog::write(convlog::Event("turn")
                           .num("scene", w->sceneId)
                           .num("npc", w->number)
                           .num("turn", w->turns)
                           .str("mode", spokenTurn ? "spoken" : g_turn.opening ? "opening" : "menu")
                           .str("you_said", youSaid)
                           .str("you_choice", spokenTurn || g_turn.opening ? std::string() : std::string(o.label))
                           .str("you_line", g_turn.you.ok ? g_turn.you.line : std::string())
                           .str("npc_said", npcSaid)
                           .str("npc_line", freeWords || !npc.ok ? std::string() : npc.line)
                           .str("how", npc.ok ? npc.how : std::string("nothing"))
                           .str("source", fromModel ? "model" : (g_turn.llmId ? "script, the model missed" : "script"))
                           .str("miss", fromModel ? std::string() : why)
                           .str("mood", fromModel ? ans.mood : w->mind.mood)
                           .str("act", fromModel ? ans.act : std::string("stay"))
                           .str("face", freeWords && fromModel ? ans.face : std::string())
                           .num("pass", static_cast<long long>(g_turn.llmId))
                           .real("model_ms", g_turn.llmDone ? g_turn.llm.ms : 0.0)
                           .num("reply_after_ms", static_cast<long long>(t))
                           .str("news", g_turn.news)
                           .str("next_a", na.label)
                           .str("next_a_line", fromModel ? ans.a.say : std::string())
                           .str("next_x", nx.label)
                           .str("next_x_line", fromModel ? ans.x.say : std::string()));
    }
    transcript("NPC #" + std::to_string(w->number) + " (" + (w->male ? "male" : "female") +
               (w->mindReady ? ", " + w->mind.persona : std::string()) + ") " +
               (o.model ? "model" : choices::stateName(g_turn.from)) + ": you " + o.label + " [" + you + "]  NPC [" +
               said + "]" +
               (fromModel ? "  mood " + ans.mood + act + "  (" + timing + ")"
                          : g_turn.llmId ? "  (model missed: " + why + ")" : "") +
               "  -> " + na.label + " / " + nx.label);
}

}  // namespace turn
