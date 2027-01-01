// See mind.h. ensureMind() builds what the model is told of an NPC, one named step after another; endScene() keeps
// what is left of a scene when it ends.
#include "mind.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "actor.h"
#include "ambient.h"
#include "characters.h"
#include "convlog.h"
#include "chronicle.h"
#include "gamelines.h"
#include "describe.h"
#include "live.h"
#include "log.h"
#include "overheard.h"
#include "respawn.h"
#include "roster.h"
#include "speech.h"
#include "voices.h"
#include "text.h"

using namespace game;
using namespace text;

namespace mind {

void makeYou(const Ped& me) {
    g_youFor = me;
    g_you = dlg::You();
    g_you.male = vh::invoke<bool>(N::IS_PED_MALE, me);
    g_you.name = g_you.male ? "Jason" : "Lucia";
    if (uint32_t v = voices::playerVoice(g_you.male)) voices::assume(me, v);  // so the words of your lines are known
    for (int i = 0; i < dlg::kYouLineCount; i++) {
        const dlg::YouLine& l = dlg::kYouLines[i];
        std::string base = l.line;
        bool unchecked = l.line[0] == '#' || base.rfind("defuse_", 0) == 0;
        if (unchecked || speech::contextOf(me, l.line) || speech::contextOf(me, (base + "_male").c_str()) ||
            speech::contextOf(me, (base + "_female").c_str()))
            g_you.lines.push_back(l.name);
    }
}

namespace {

const char* he(bool male) { return male ? "he" : "she"; }
const char* He(bool male) { return male ? "He" : "She"; }
const char* him(bool male) { return male ? "him" : "her"; }

// The same number for the same ped every time: what is invented for it (persona, manner) does not change between scenes.
uint64_t pedSeed(const npc::Watch& w) { return w.e.a * 0x9E3779B97F4A7C15ull ^ w.e.b ^ w.model; }

// An NPC remembers you for ten minutes after the last time you spoke (chronicle::window()), no longer: what is older is
// gone, and with it the mood it left in, and what it did about you. A roster record keeps how it ended, for good.
void forgetOld(const npc::Watch& w, npc::Memory& mem, const roster::Record* rec, ULONGLONG now) {
    const ULONGLONG keepMs = static_cast<ULONGLONG>(chronicle::window()) * 1000;
    const size_t before = mem.scenes.size();
    mem.scenes.erase(std::remove_if(mem.scenes.begin(), mem.scenes.end(), [&](const npc::Encounter& e) { return now - e.at > keepMs; }),
                     mem.scenes.end());
    if (mem.scenes.empty() && before) logf("memory: NPC #%d has forgotten you (%zu scenes older than %lld s)", w.number, before, chronicle::window());
    if (mem.scenes.empty()) mem.mood = rec ? rec->mood : std::string("neutral");
    if (mem.lastActAt && now - mem.lastActAt > keepMs) mem.lastAct.clear(), mem.lastActAt = 0;
}

// The persona, once per ped: the same as last time when a roster record has one, else the one written for its voice
// (VoiceCity.personas.txt: what the voice's own takes say about who it is), else invented from the game's word for its
// trade (a cop, a gang member: scene::Facts) or its model.
void choosePersona(const npc::Watch& w, npc::Memory& mem, const roster::Record* rec) {
    if (mem.persona.empty() && rec) mem.persona = rec->persona;
    if (!mem.persona.empty()) return;
    // A voice whose every match is of the other sex is a wrong guess: its persona ("a dog walker in his forties") belongs to
    // somebody else, and the model would play a woman as that man. One is invented for this ped instead.
    if (!w.voiceOtherSex) mem.persona = voices::personaOf(w.voice);
    if (mem.persona.empty()) {
        // What the game files say of the ped's model (age, wealth, style) narrows the invention: a well-off tourist is not a retiree.
        describe::Model look = describe::model(live::modelName(w.model));
        const char* role = !w.facts.groupName.empty() ? w.facts.groupName.c_str() : (!look.trade.empty() ? look.trade.c_str() : nullptr);
        mem.persona = dlg::persona(pedSeed(w), w.male, role, look.age.c_str());
    }
    // What was measured of the voice (voices::factsOf: its age decade, the trades its words show) is not added: it was
    // looked up by the number GET_AMBIENT_VOICE_NAME_HASH gave, which never named a voice (natives.h), so it was never
    // in a game, and the measured age can contradict an invented one ("a tourist in her sixties (voice: in their 30s)").
}

// A story character plays its brief, and knows what it is to you (a brief may name the player: "calls {you} Jay"). Anyone
// else gets a manner of its own, drawn from the ped: what sets it apart from the others that share its voice.
void castAs(const npc::Watch& w, npc::Memory& mem, dlg::Mind& m, const characters::Character* character) {
    if (!character) {
        if (mem.persona.find("Manner:") == std::string::npos) mem.persona += " " + dlg::manner(pedSeed(w));
        return;
    }
    mem.persona = character->persona;
    m.relation = character->relation;
    for (std::string* s : {&mem.persona, &m.relation})
        for (size_t p; (p = s->find("{you}")) != std::string::npos;) s->replace(p, 5, g_you.name);
}

// For the log: each context heard, by name (#hex when the mod does not know it), and its words when they are certain.
std::vector<std::string> heardForLog(const npc::Watch& w) {
    std::vector<std::string> names;
    const bool sure = voices::certain(voices::known(w.e));
    for (uint32_t h : w.heard) {
        auto it = g_ctx.find(h);
        std::string e = it != g_ctx.end() ? it->second : "#" + hex(h);
        if (sure)
            if (const ambient::Words x = ambient::words(w.voice, h, w.male); !x.text.empty()) e += ": \"" + x.text + "\"";
        names.push_back(e);
    }
    return names;
}

// What it said on its own before you spoke (the last three, oldest first; the newest is what it said last): it knows it
// said them, and may pick them up. Its words when they are certain (ambient.h: its voice is known for sure and every take
// of that line says the same), else what kind of line it was, from the context's name. A line can also say its job
// ("bartender_welcome": she tends this bar).
void addWhatItSaid(npc::Watch& w, dlg::Mind& m, bool character) {
    std::vector<std::string> said;
    bool quoted = false;
    const bool sure = voices::certain(voices::known(w.e));
    for (size_t i = w.heard.size() > 3 ? w.heard.size() - 3 : 0; i < w.heard.size(); i++) {
        auto it = g_ctx.find(w.heard[i]);
        if (it == g_ctx.end()) continue;
        if (m.job.empty() && !character) m.job = dlg::jobOfContext(it->second);
        std::string words = dlg::sayingWords(it->second);
        if (words.empty()) continue;  // a wordless sound
        const ambient::Words exact = sure ? ambient::words(w.voice, w.heard[i], w.male) : ambient::Words();
        if (!exact.text.empty()) words = "\"" + exact.text + "\"", quoted = true;
        else words = "something like " + words;
        if (said.empty() || said.back() != words) said.push_back(words);
    }
    w.saidList = said;
    w.saidNote = overheard::saidSentence(w.male, g_you.name, said, quoted, true);
    m.scene += w.saidNote;
}

struct GameTalk {
    long long secondsAgo = -1;     // since the NPC was last in a conversation of the game's own (-1: not seen)
    std::vector<std::string> log;  // its words, when the game showed them, for the conversation log
};

// A conversation of the game's own (a mission's lines, a scripted exchange) in the last few minutes: the model must not
// act as if they had never met when the player thanks them for what was said. Its words, when the game showed them as
// subtitles (gamelines.h): the last of that exchange, who said each; else only that it happened. The words are the
// subtitles' language (a French game's are French): the model is told they were spoken in English, so that it neither
// answers in that language nor takes the NPC for one who speaks it.
GameTalk addGameTalk(const npc::Watch& w, dlg::Mind& m, ULONGLONG now) {
    GameTalk talk;
    talk.secondsAgo = w.gameTalkAt && now >= w.gameTalkAt ? static_cast<long long>((now - w.gameTalkAt) / 1000) : -1;
    const std::vector<gamelines::Line> lines = gamelines::linesWith(w.e, now);
    for (const gamelines::Line& l : lines)
        talk.log.push_back((l.speaker == w.e ? std::string("them") : l.you ? g_you.name : l.name.empty() ? "someone" : l.name) + ": " + l.text);
    if (!lines.empty()) {
        const ULONGLONG ago = now - lines.back().at;
        std::string said;
        for (size_t i = lines.size() > 8 ? lines.size() - 8 : 0; i < lines.size(); i++) {
            const gamelines::Line& l = lines[i];
            said += std::string(" ") + (l.speaker == w.e ? He(w.male) : l.you ? g_you.name : l.name.empty() ? "Someone else" : l.name) + ": \"" +
                    l.text + "\"";
        }
        m.scene += std::string(" ") + (ago < 60000 ? "Just before" : "A few minutes before") + ", " + he(w.male) +
                   " was in an exchange that was part of something going on here. Its last words (quoted here perhaps in "
                   "another language; they were spoken in English):" + said + " " +
                   He(w.male) + " remembers all of it and does not contradict it.";
    } else if (talk.secondsAgo >= 0 && talk.secondsAgo <= 300) {
        const bool withYou = std::find(w.prior.begin(), w.prior.end(), std::string("SpokeToPlayer")) != w.prior.end();
        m.scene += std::string(" ") + (talk.secondsAgo < 60 ? "Just before" : "A few minutes before") + ", " + he(w.male) + " was talking" +
                   (withYou ? " with " + g_you.name : std::string()) +
                   ", in an exchange that was part of something going on here (the words are not known to you). If " + g_you.name +
                   " refers to it, go along with it naturally: " + he(w.male) + " remembers saying it, and you do not invent what it was.";
    }
    return talk;
}

// Its voice's own lines say its job when nothing else did: only a dancer's voice has "dancer_farewell", only a bartender's
// "bartender_welcome". A persona drawn from a shared or misread voice can say otherwise (a dog walker tending the bar).
std::string jobFromVoice(const Entity& e) {
    for (int i = 0; i < dlg::kJobProbeCount; i++)
        if (speech::contextOf(e, dlg::kJobProbes[i]))
            if (std::string job = dlg::jobOfContext(dlg::kJobProbes[i]); !job.empty()) return job;
    return std::string();
}

// The game's lines its voice has, that the model may pick for it: not those said to someone of the other sex, nor those
// that name the other player character.
std::vector<std::string> linesItHas(const Entity& e) {
    std::vector<std::string> lines;
    const char* other = g_you.male ? "_female" : "_male";
    for (int i = 0; i < dlg::kNpcLineCount; i++) {
        const char* l = dlg::kNpcLines[i];
        if (endsWith(l, other)) continue;
        if ((strstr(l, "jason") && g_you.name != "Jason") || (strstr(l, "lucia") && g_you.name != "Lucia")) continue;
        if (speech::contextOf(e, l)) lines.push_back(l);
    }
    return lines;
}

// Talked to again within kResumeMs of its last scene (it walked off and you followed, you looked away a moment): the talk
// goes on from that scene's own messages, told what time passed and what is true now, rather than from a summary of it.
// In play an NPC that walked off while you talked started a new scene at every press, and knew only the last two
// exchanges of the one before.
constexpr ULONGLONG kResumeMs = 120000;
constexpr size_t kResumeMessages = 40;  // a longer talk is summed up instead: the request would grow without end

bool resumeTalk(const npc::Watch& w, npc::Memory& mem, dlg::Mind& m, ULONGLONG now) {
    const bool fresh = mem.talkEndedAt && now - mem.talkEndedAt <= kResumeMs;
    if (mem.talk.empty() || !fresh || mem.talk.size() > kResumeMessages) {
        mem.talk.clear();
        return false;
    }
    m.messages = std::move(mem.talk);
    mem.talk.clear();
    const ULONGLONG s = (now - mem.talkEndedAt) / 1000;
    m.pending = "[" + (s < 5 ? std::string("A few seconds") : std::to_string(s) + " seconds") + " later, " + g_you.name +
                " speaks to " + him(w.male) + " again. Now: " + m.scene + "] ";
    return true;
}

// This session's scenes with you, with how long ago and how each ended; the last left out when the talk goes on from it.
void rememberScenes(const npc::Watch& w, const npc::Memory& mem, dlg::Mind& m, ULONGLONG now, bool resumed) {
    for (size_t i = 0; i + (resumed ? 1 : 0) < mem.scenes.size(); i++) {
        const npc::Encounter& sc = mem.scenes[i];
        ULONGLONG ago = (now - sc.at) / 60000;
        std::string when = ago < 1 ? "A moment ago" : std::to_string(ago) + (ago == 1 ? " minute ago" : " minutes ago");
        // The words when there are some ("(spoke, spoke, spoke)" says nothing they don't), else the choices made.
        const std::string what = !sc.gist.empty() ? ": " + sc.gist + "." : sc.choices.empty() ? "." : " (" + sc.choices + ").";
        m.notes.push_back(when + ", " + g_you.name + " talked with " + him(w.male) + what + " " + He(w.male) + " ended " + sc.mood + ".");
    }
}

// What the roster record holds that is older than this session's own memory, with its age; and, for an NPC the mod
// brought back (respawn.h), that this is a reunion.
void rememberRecord(npc::Watch& w, const npc::Memory& mem, const roster::Record& rec, dlg::Mind& m) {
    std::vector<long long> known;
    for (auto& sc : mem.scenes) known.push_back(sc.wall);
    const long long t = static_cast<long long>(time(nullptr));
    for (const std::string& line : roster::memoryLines(rec, t, g_you.name, known)) m.notes.push_back(line);
    if (respawn::isRespawned(w.e)) {
        w.reunion = true;
        m.scene += " " + roster::reunionLine(rec, t, w.facts.street);
    }
}

// Word on the street: a stranger may have heard of what someone did nearby (not that it was you). gossip=1: the rumours
// that have travelled as far as this ped (chronicle.h); else the old rule (the same street, a quarter of the others).
void hearGossip(const npc::Watch& w, const npc::Memory& mem, dlg::Mind& m) {
    const Vector3 where = exists(w.e) ? vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false) : Vector3();
    const bool gossipy = mem.persona.find("gossipy") != std::string::npos;
    for (const std::string& r : chronicle::gossipFor(w.facts.street, where.x, where.y, exists(w.e), gossipy, w.e.a ^ w.e.b ^ w.model, 0))
        m.notes.push_back("Something " + std::string(he(w.male)) + " has heard around here: " + r + " Nobody told " + him(w.male) + " who it was.");
}

// The scene gets a number and a place, for the conversation log and the roster.
void startScene(npc::Watch& w, ULONGLONG now) {
    w.sceneId = convlog::nextScene(), w.sceneStartedAt = now;
    w.sceneTurns0 = w.turns;
    if (exists(w.e)) {
        const Vector3 at = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
        w.sceneX = at.x, w.sceneY = at.y, w.sceneZ = at.z;
    }
}

void logSceneStart(const npc::Watch& w, const dlg::Mind& m, const characters::Character* character, const std::vector<std::string>& heard,
                   const GameTalk& talk) {
    convlog::write(convlog::Event("scene_start")
                       .num("scene", w.sceneId)
                       .num("npc", w.number)
                       .num("record", w.recordId)
                       .flag("reunion", w.reunion)
                       .flag("resumed", w.resumed)
                       .str("you", g_you.name)
                       .str("npc_sex", w.male ? "male" : "female")
                       .str("persona", m.persona)
                       .str("job", m.job)
                       .str("story_character", character ? character->name : std::string())
                       .str("ped_model", live::modelName(w.model))
                       .str("voice", hex(w.voice))
                       .flag("scripted_menu", w.special)
                       .str("clock", scene::clock(w.facts.hour, w.facts.minute))
                       .str("street", w.facts.street)
                       .str("place", w.facts.place)
                       .flag("indoors", w.facts.indoors)
                       .str("mood", m.mood)
                       .str("context", m.scene)
                       .str("relation", m.relation)
                       .list("remembers", m.notes)
                       .list("heard", heard)
                       .num("game_talk_s_ago", talk.secondsAgo)
                       .list("game_lines", talk.log)
                       .num("lines", static_cast<long long>(m.lines.size()))
                       .list("acts_offered", std::vector<std::string>(dlg::kActs, dlg::kActs + dlg::kActCount))
                       .str("acts", !actor::g_settings.acts ? "off (acts=0): it only faces you"
                                    : w.special ? "never done: the game scripts this NPC"
                                                : "done in the game (unless the guards refuse one)"));
}

// The lines said in the last kOverheardMs around an NPC that the talk does not hold yet: the passers-by's own ambient
// lines (ambient.h) and the subtitles of the game's conversations (gamelines.h), each with how far its speaker is now.
// A speaker who is gone cannot be placed and is left out. Its own are taken at the scene's first turn only: what it says
// later is its answers.
constexpr ULONGLONG kOverheardMs = 60000;

std::vector<overheard::Line> linesAround(const npc::Watch& w, ULONGLONG after, bool first, ULONGLONG now) {
    std::vector<overheard::Line> out;
    const Vector3 at = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
    auto add = [&](const Entity& ped, const std::string& words, bool male, bool game, ULONGLONG when) {
        const bool own = ped == w.e;
        if (when <= after || (own && !first) || ped == npc::g_me || !ped.valid() || (!own && !exists(ped))) return;
        overheard::Line l;
        l.words = words, l.male = male, l.own = own, l.game = game, l.at = when;
        l.speaker = ped.a ^ (ped.b * 0x9E3779B97F4A7C15ull);
        if (!own) {
            const Vector3 p = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, ped, false);
            const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z;
            l.metres = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        out.push_back(std::move(l));
    };
    for (const ambient::Said& s : ambient::recent(now, kOverheardMs)) add(s.ped, s.words, s.male, false, s.at);
    // At the first turn the scene already quotes the game's exchange the NPC was in (addGameTalk).
    const std::vector<gamelines::Line> told = first ? gamelines::linesWith(w.e, now) : std::vector<gamelines::Line>();
    for (const gamelines::Line& g : gamelines::linesSince(now, kOverheardMs)) {
        const bool inScene = std::any_of(told.begin(), told.end(), [&](const gamelines::Line& t) { return t.at == g.at && t.text == g.text; });
        if (inScene || g.you || !g.speaker.valid() || !exists(g.speaker)) continue;
        add(g.speaker, g.text, vh::invoke<bool>(N::IS_PED_MALE, g.speaker), true, g.at);
    }
    return out;
}

// The scene's sentence about its own lines, without those the overheard block quotes in their place among the others'.
void dropSaid(npc::Watch& w, const std::vector<std::string>& ownWords) {
    if (w.saidNote.empty() || ownWords.empty()) return;
    std::vector<std::string> left = w.saidList;
    for (const std::string& words : ownWords) left.erase(std::remove(left.begin(), left.end(), "\"" + words + "\""), left.end());
    if (left.size() == w.saidList.size()) return;
    const bool quoted = std::any_of(left.begin(), left.end(), [](const std::string& s) { return s[0] == '"'; });
    const bool newest = !left.empty() && left.back() == w.saidList.back();
    const std::string note = overheard::saidSentence(w.male, g_you.name, left, quoted, newest);
    // The scene's message is not written yet, or the talk goes on from the last scene's and this one waits in `pending`.
    std::string& where = w.mind.messages.empty() ? w.mind.scene : w.mind.pending;
    if (const size_t p = where.find(w.saidNote); p != std::string::npos) where.replace(p, w.saidNote.size(), note);
    w.saidNote = note, w.saidList = std::move(left);
}

}  // namespace

std::string overheardAround(npc::Watch& w, ULONGLONG now) {
    if (!exists(w.e)) return std::string();
    npc::Memory& mem = npc::memoryOf(w.e);
    const bool first = w.turns - w.sceneTurns0 <= 1;
    std::vector<overheard::Line> lines = linesAround(w, mem.overheardTo, first, now);
    for (const overheard::Line& l : lines) mem.overheardTo = std::max<ULONGLONG>(mem.overheardTo, l.at);
    const overheard::Block b = overheard::compose(std::move(lines), w.male, g_you.name, first);
    if (b.text.empty()) return std::string();
    dropSaid(w, b.ownWords);
    logf("language model: NPC #%d overheard: %s", w.number, b.text.c_str());
    return b.text;
}

void ensureMind(npc::Watch& w, ULONGLONG now) {
    if (w.mindReady) return;
    w.mindReady = true;
    npc::Memory& mem = npc::memoryOf(w.e);
    // Long-term memory (OFF unless long_term_memory=1): the roster record of this NPC, if it has one.
    const roster::Record* rec = roster::g_settings.longTerm ? roster::find(w.recordId) : nullptr;
    forgetOld(w, mem, rec, now);
    choosePersona(w, mem, rec);
    // A story character (Lucia beside Jason) is who the game says, not an invented passer-by: it knows its own name and
    // what it is to you.
    const characters::Character* character = characters::find(w.voice, w.model);
    dlg::Mind& m = w.mind;
    m = dlg::Mind();
    w.saidNote.clear(), w.saidList.clear();
    castAs(w, mem, m, character);
    m.persona = mem.persona, m.male = w.male, m.mood = mem.mood;

    // The moment, and what it was saying or doing before you spoke to it.
    m.scene = scene::describe(w.facts, w.male);
    if (!character) m.job = describe::jobText(describe::model(live::modelName(w.model)));
    const std::vector<std::string> heard = heardForLog(w);
    addWhatItSaid(w, m, character != nullptr);
    const GameTalk talk = addGameTalk(w, m, now);
    if (m.job.empty() && !character) m.job = jobFromVoice(w.e);
    actor::observe(w, now);  // what it is doing right now, and what is around, as it was before it is touched
    m.lines = linesItHas(w.e);

    // What it remembers. A story character remembers across sessions (VoiceCity.memory.txt); a passer-by only while it
    // exists. This session's scenes with this ped come from its own memory: the chronicle gives only what is older (both
    // told it twice, then six times over three scenes).
    w.resumed = resumeTalk(w, mem, m, now);
    if (!w.resumed) mem.overheardTo = 0;  // a talk that starts afresh holds nothing of what was said around
    if (character) {
        const long long before = mem.scenes.empty() ? 0 : mem.scenes.front().wall;
        for (const std::string& n : chronicle::characterNotes(character->name, 6, 0, before))
            m.notes.push_back("Earlier, " + n + (n.back() == '.' ? "" : "."));
    }
    rememberScenes(w, mem, m, now, w.resumed);
    if (rec) rememberRecord(w, mem, *rec, m);
    if (std::string act = actor::lastActNote(w.e, now); !act.empty()) m.notes.push_back(act);
    if (!character && !w.special) hearGossip(w, mem, m);
    if (!w.prior.empty()) {
        std::string p;
        for (auto& x : w.prior) p += (p.empty() ? "" : ", ") + x;
        m.notes.push_back("The game's own memory of " + g_you.name + " in the last 10 minutes: " + p + ".");
    }

    logf("language model: NPC #%d is \"%s\" (mood %s, %zu lines)%s%s. %s", w.number, m.persona.c_str(), m.mood.c_str(), m.lines.size(),
         m.job.empty() ? "" : (", job: " + m.job).c_str(),
         w.resumed ? (", the talk goes on from its last " + std::to_string(m.messages.size()) + " messages").c_str() : "", m.scene.c_str());
    startScene(w, now);
    if (convlog::on()) logSceneStart(w, m, character, heard, talk);
}

static void logSceneEnd(npc::Watch* w, const std::string& gist, const char* why) {
    if (!w || !w->sceneId) return;
    if (convlog::on())
        convlog::write(convlog::Event("scene_end")
                           .num("scene", w->sceneId)
                           .num("npc", w->number)
                           .str("why", why)
                           .num("turns", w->turns)
                           .str("mood", w->mind.mood)
                           .num("seconds", static_cast<long long>((GetTickCount64() - w->sceneStartedAt) / 1000))
                           .str("gist", gist));
    w->sceneId = 0;
}

// The roster keeps the scene (OFF unless long_term_memory=1): the record is opened the first time an NPC is talked with.
static void keepInRoster(const Entity& e, npc::Watch& w, const npc::Memory& mem, const std::string& gist) {
    const long long t = static_cast<long long>(time(nullptr));
    roster::Record* rec = roster::find(w.recordId);
    if (!rec) {
        rec = &roster::open(w.model, w.speaker, w.voice, w.male, mem.persona, t);
        w.recordId = rec->id;
        npc::linkRecord(e, rec->id);
        logf("roster: NPC #%d is now record %u (%s)", w.number, rec->id, mem.persona.c_str());
    }
    roster::SceneSummary ss;
    ss.now = t, ss.turns = w.turns - w.sceneTurns0, ss.seconds = static_cast<long long>((GetTickCount64() - w.sceneStartedAt) / 1000);
    ss.gist = gist, ss.mood = w.mind.mood, ss.you = g_you.name, ss.male = w.male;
    ss.act = mem.lastActAt >= w.sceneStartedAt ? mem.lastAct : std::string();
    ss.where.set = true, ss.where.x = w.sceneX, ss.where.y = w.sceneY, ss.where.z = w.sceneZ;
    ss.where.hour = w.facts.hour, ss.where.indoors = w.facts.indoors, ss.where.street = w.facts.street, ss.where.place = w.facts.place;
    roster::closeScene(*rec, ss);
    roster::save();
}

void endScene(const Entity& npc) {
    npc::Watch* w = npc::find(npc);
    if (!w || w->sceneChoices.empty()) {
        const bool hadScene = w && w->sceneId;
        logSceneEnd(w, std::string(), "nothing was said");
        if (hadScene) w->mindReady = false;  // the next press starts a new scene (and a new line in the conversation log)
        // A talk that went on from its last scene and got no further is kept to go on from again.
        if (w && w->resumed && !w->mind.messages.empty()) {
            npc::Memory& mem = npc::memoryOf(npc);
            mem.talk = w->mind.messages, mem.talkEndedAt = GetTickCount64();
        }
        actor::end(npc);  // the talk button was pressed but nothing was said: it is let go
        return;
    }
    npc::Memory& mem = npc::memoryOf(npc);
    mem.mood = w->mind.mood;
    std::string gist = dlg::gist(w->mind, g_you);
    logSceneEnd(w, gist, exists(npc) ? "you moved on" : "the NPC is gone");
    mem.talk = w->mind.messages, mem.talkEndedAt = GetTickCount64();  // to go on from, if you speak to it again soon
    // A scene that went on from the last one replaces it: its messages hold both.
    const npc::Encounter enc{GetTickCount64(), w->sceneChoices, w->mind.mood, gist, static_cast<long long>(time(nullptr))};
    if (w->resumed && !mem.scenes.empty()) mem.scenes.back() = enc;
    else mem.scenes.push_back(enc);
    if (roster::g_settings.longTerm && w->turns > w->sceneTurns0) keepInRoster(npc, *w, mem, gist);
    if (mem.scenes.size() > 4) mem.scenes.erase(mem.scenes.begin());
    // What lasts beyond this session: a story character keeps what passed between you; the street hears of a gun.
    const characters::Character* c = characters::find(w->voice, w->model);
    if (c && !gist.empty()) chronicle::noteCharacter(c->name, g_you.name + " talked with " + (w->male ? "him" : "her") + ": " + gist);
    if (std::string inc = actor::incident(npc, g_you.male); !inc.empty() && !c) {
        chronicle::noteStreet(w->facts.street, inc, w->sceneX, w->sceneY, w->sceneX != 0 || w->sceneY != 0);
        logf("memory: the street will hear that %s (%s)", inc.c_str(), w->facts.street.empty() ? "no street named" : w->facts.street.c_str());
    }
    actor::end(npc);
    w->sceneChoices.clear();
    w->mindReady = false;
    w->modelChoices = false;
}

std::string youNameOf(const std::string& said) {
    for (int i = 0; i < dlg::kYouLineCount; i++) {
        std::string l = dlg::kYouLines[i].line;
        if (said == l || said == l + "_male" || said == l + "_female") return dlg::kYouLines[i].name;
    }
    return said;
}

}  // namespace mind
