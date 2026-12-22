// What the model knows of an NPC and of you: the persona and mood kept between scenes, the notes of earlier
// ones, and the lines your character's voice has.
#include "mind.h"

#include <algorithm>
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

void ensureMind(npc::Watch& w, ULONGLONG now) {
    if (w.mindReady) return;
    w.mindReady = true;
    npc::Memory& mem = npc::memoryOf(w.e);
    // Long-term memory (OFF unless long_term_memory=1): the roster record of this NPC, if it has one.
    const roster::Record* rec = roster::g_settings.longTerm ? roster::find(w.recordId) : nullptr;
    // An NPC remembers you for ten minutes after the last time you spoke (chronicle::window()), no longer: what is older is gone, and
    // with it the mood it left in, and what it did about you.
    {
        const ULONGLONG keepMs = static_cast<ULONGLONG>(chronicle::window()) * 1000;
        const size_t before = mem.scenes.size();
        mem.scenes.erase(std::remove_if(mem.scenes.begin(), mem.scenes.end(), [&](const npc::Encounter& e) { return now - e.at > keepMs; }),
                         mem.scenes.end());
        if (mem.scenes.empty() && before) logf("memory: NPC #%d has forgotten you (%zu scenes older than %lld s)", w.number, before, chronicle::window());
        if (mem.scenes.empty()) mem.mood = rec ? rec->mood : std::string("neutral");  // (a roster record keeps how it ended, for good)
        if (mem.lastActAt && now - mem.lastActAt > keepMs) mem.lastAct.clear(), mem.lastActAt = 0;
    }
    // The persona comes from the voice when one was written for it (ViceVersa.personas.txt: what the voice's own takes
    // say about who it is), else from the game's word for the trade (a cop, a gang member: scene::Facts), else invented.
    if (mem.persona.empty() && rec) mem.persona = rec->persona;  // the same person as last time
    if (mem.persona.empty()) {
        // A voice whose every match is of the other sex is a wrong guess: its persona ("a dog walker in his forties") belongs to
        // somebody else, and the model would play a woman as that man. One is invented for this ped instead.
        if (!w.voiceOtherSex) mem.persona = voices::personaOf(w.voice);
        if (mem.persona.empty()) {
            // What the game files say of the ped's model (age, wealth, style) narrows the invention: a well-off tourist is not a retiree.
            describe::Model look = describe::model(live::modelName(w.model));
            const char* role = !w.facts.groupName.empty() ? w.facts.groupName.c_str() : (!look.trade.empty() ? look.trade.c_str() : nullptr);
            mem.persona = dlg::persona(w.e.a * 0x9E3779B97F4A7C15ull ^ w.e.b ^ w.model, w.male, role, look.age.c_str());
        }
        // What was measured of the voice (voices::factsOf: its age decade, the trades its words show) is not added: it was
        // looked up by the number GET_AMBIENT_VOICE_NAME_HASH gave, which never named a voice (natives.h), so it was never
        // in a game, and the measured age can contradict an invented one ("a tourist in her sixties (voice: in their 30s)").
    }
    // A story character (Lucia beside Jason) is who the game says, not an invented passer-by: it knows its own name and what it
    // is to you.
    const characters::Character* character = characters::find(w.voice, w.model);
    // What sets this ped apart from the others that share its voice: how it talks and what is on its mind (drawn from the ped itself).
    if (mem.persona.find("Manner:") == std::string::npos && !character)
        mem.persona += " " + dlg::manner(w.e.a * 0x9E3779B97F4A7C15ull ^ w.e.b ^ w.model, w.male);
    dlg::Mind& m = w.mind;
    m = dlg::Mind();
    if (character) {
        mem.persona = character->persona;
        m.relation = character->relation;
        for (std::string* s : {&mem.persona, &m.relation})  // a brief may name the player in either ("calls {you} Jay")
            for (size_t p; (p = s->find("{you}")) != std::string::npos;) s->replace(p, 5, g_you.name);
    }
    m.persona = mem.persona, m.male = w.male, m.mood = mem.mood;
    // The moment, and what it was saying before you spoke to it: its words when they are certain (ambient.h: its voice is
    // known for sure and every take of that line says the same), else what kind of line it was, from the context's name.
    m.scene = scene::describe(w.facts, w.male);
    if (!character) m.job = describe::jobText(describe::model(live::modelName(w.model)));
    // For the log: each context heard, by name (#hex when the mod does not know it), and its words when they are certain.
    std::vector<std::string> heardNames;
    for (uint32_t h : w.heard) {
        auto it = g_ctx.find(h);
        std::string e = it != g_ctx.end() ? it->second : "#" + hex(h);
        if (voices::certain(voices::known(w.e)))
            if (const ambient::Words x = ambient::words(w.voice, h, w.male); !x.text.empty()) e += ": \"" + x.text + "\"";
        heardNames.push_back(e);
    }
    if (!w.heard.empty()) {
        // What it said on its own before you spoke, in words (the last three, oldest first; the newest is what it said last):
        // it knows it said them, and may pick them up.
        std::vector<std::string> said;
        bool quoted = false;
        const bool sure = voices::certain(voices::known(w.e));
        for (size_t i = w.heard.size() > 3 ? w.heard.size() - 3 : 0; i < w.heard.size(); i++) {
            auto it = g_ctx.find(w.heard[i]);
            if (it == g_ctx.end()) continue;
            if (m.job.empty() && !character) m.job = dlg::jobOfContext(it->second);  // "bartender_welcome": she tends this bar
            std::string words = dlg::sayingWords(it->second);
            if (words.empty()) continue;  // a wordless sound
            const ambient::Words exact = sure ? ambient::words(w.voice, w.heard[i], w.male) : ambient::Words();
            if (!exact.text.empty()) words = "\"" + exact.text + "\"", quoted = true;
            else words = "something like " + words;
            if (said.empty() || said.back() != words) said.push_back(words);
        }
        if (!said.empty()) {
            std::string list;
            for (size_t i = 0; i < said.size(); i++) list += (i ? ", then " : "") + said[i];
            m.scene += " Just before " + g_you.name + " spoke to " + (w.male ? "him" : "her") + ", " + (w.male ? "he" : "she") +
                       " had been heard saying " + list + (said.size() > 1 ? " (the last one just now)" : "") + ". " +
                       (w.male ? "He" : "She") + " knows " + (w.male ? "he" : "she") + " said " + (said.size() > 1 ? "them" : "it") +
                       (quoted ? " in those words" : "") + ".";
        }
    }
    // A conversation of the game's own (a mission's lines, a scripted exchange) in the last few minutes: its words are not known
    // to the mod, but the model must not act as if they had never met when the player thanks them for what was said.
    const long long gameTalkS = w.gameTalkAt && now >= w.gameTalkAt ? static_cast<long long>((now - w.gameTalkAt) / 1000) : -1;
    // Its words, when the game showed them as subtitles (gamelines.h): the last of that exchange, who said each.
    const std::vector<gamelines::Line> gameLines = gamelines::linesWith(w.e, now);
    std::vector<std::string> gameLinesLog;
    for (const gamelines::Line& l : gameLines)
        gameLinesLog.push_back((l.speaker == w.e ? std::string("them") : l.you ? g_you.name : l.name.empty() ? "someone" : l.name) + ": " + l.text);
    if (!gameLines.empty()) {
        const char* he_ = w.male ? "he" : "she";
        const ULONGLONG ago = now - gameLines.back().at;
        std::string said;
        for (size_t i = gameLines.size() > 8 ? gameLines.size() - 8 : 0; i < gameLines.size(); i++) {
            const gamelines::Line& l = gameLines[i];
            said += std::string(" ") + (l.speaker == w.e ? (w.male ? "He" : "She") : l.you ? g_you.name : l.name.empty() ? "Someone else" : l.name) +
                    ": \"" + l.text + "\"";
        }
        m.scene += std::string(" ") + (ago < 60000 ? "Just before" : "A few minutes before") + ", " + he_ +
                   " was in an exchange that was part of something going on here. Its last words, as they were said:" + said + " " +
                   (w.male ? "He" : "She") + " remembers all of it and does not contradict it.";
    } else if (gameTalkS >= 0 && gameTalkS <= 300) {
        const bool withYou = std::find(w.prior.begin(), w.prior.end(), std::string("SpokeToPlayer")) != w.prior.end();
        const char* he_ = w.male ? "he" : "she";
        m.scene += std::string(" ") + (gameTalkS < 60 ? "Just before" : "A few minutes before") + ", " + he_ + " was talking" +
                   (withYou ? " with " + g_you.name : std::string()) +
                   ", in an exchange that was part of something going on here (the words are not known to you). If " + g_you.name +
                   " refers to it, go along with it naturally: " + he_ + " remembers saying it, and you do not invent what it was.";
    }
    // Its voice's own lines say its job when nothing else did: only a dancer's voice has "dancer_farewell", only a bartender's
    // "bartender_welcome". A persona drawn from a shared or misread voice can say otherwise (a dog walker tending the bar).
    if (m.job.empty() && !character)
        for (int i = 0; i < dlg::kJobProbeCount && m.job.empty(); i++)
            if (speech::contextOf(w.e, dlg::kJobProbes[i])) m.job = dlg::jobOfContext(dlg::kJobProbes[i]);
    actor::observe(w, now);  // what it is doing right now, and what is around, as it was before it is touched
    const char* other = g_you.male ? "_female" : "_male";
    for (int i = 0; i < dlg::kNpcLineCount; i++) {
        const char* l = dlg::kNpcLines[i];
        if (endsWith(l, other)) continue;  // said to someone of the other sex
        if ((strstr(l, "jason") && g_you.name != "Jason") || (strstr(l, "lucia") && g_you.name != "Lucia")) continue;
        if (speech::contextOf(w.e, l)) m.lines.push_back(l);
    }
    // A story character remembers across sessions (ViceVersa.memory.txt); a passer-by only while it exists.
    if (character)
        for (const std::string& n : chronicle::characterNotes(character->name))
            m.notes.push_back("Earlier, " + n + (n.back() == '.' ? "" : "."));
    for (auto& sc : mem.scenes) {
        ULONGLONG ago = (now - sc.at) / 60000;
        std::string when = ago < 1 ? "A moment ago" : std::to_string(ago) + (ago == 1 ? " minute ago" : " minutes ago");
        m.notes.push_back(when + ", " + g_you.name + " talked with " + (w.male ? "him" : "her") + " (" + sc.choices + "): " +
                          (sc.gist.empty() ? std::string() : sc.gist + ". ") + (w.male ? "He" : "She") + " ended " + sc.mood + ".");
    }
    if (rec) {  // what is older than this session's own memory, with its age; and, for an NPC the mod brought back, that this is a reunion
        std::vector<long long> known;
        for (auto& sc : mem.scenes) known.push_back(sc.wall);
        const long long t = static_cast<long long>(time(nullptr));
        for (const std::string& line : roster::memoryLines(*rec, t, g_you.name, known)) m.notes.push_back(line);
        if (respawn::isRespawned(w.e)) {
            w.reunion = true;
            m.scene += " " + roster::reunionLine(*rec, t, w.facts.street, g_you.name, w.male);
        }
    }
    if (std::string act = actor::lastActNote(w.e, now); !act.empty()) m.notes.push_back(act);
    if (!character && !w.special) {  // word on the street: a stranger may have heard of what someone did nearby (not that it was you)
        // gossip=1: the rumours that have travelled as far as this ped (chronicle.h); else the old rule (the same street, a quarter of the others)
        const Vector3 where = exists(w.e) ? vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false) : Vector3();
        const bool gossipy = mem.persona.find("gossipy") != std::string::npos;
        for (const std::string& r : chronicle::gossipFor(w.facts.street, where.x, where.y, exists(w.e), gossipy, w.e.a ^ w.e.b ^ w.model, 0))
            m.notes.push_back("Something " + std::string(w.male ? "he" : "she") + " has heard around here: " + r +
                              " Nobody told " + (w.male ? "him" : "her") + " who it was.");
    }
    if (!w.prior.empty()) {
        std::string p;
        for (auto& x : w.prior) p += (p.empty() ? "" : ", ") + x;
        m.notes.push_back("The game's own memory of " + g_you.name + " in the last 10 minutes: " + p + ".");
    }
    logf("language model: NPC #%d is \"%s\" (mood %s, %zu lines)%s. %s", w.number, m.persona.c_str(), m.mood.c_str(), m.lines.size(),
         m.job.empty() ? "" : (", job: " + m.job).c_str(), m.scene.c_str());
    w.sceneId = convlog::nextScene(), w.sceneStartedAt = now;
    w.sceneTurns0 = w.turns;
    if (exists(w.e)) {
        const Vector3 at = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
        w.sceneX = at.x, w.sceneY = at.y, w.sceneZ = at.z;
    }
    if (convlog::on())
        convlog::write(convlog::Event("scene_start")
                           .num("scene", w.sceneId)
                           .num("npc", w.number)
                           .num("record", w.recordId)
                           .flag("reunion", w.reunion)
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
                           .list("heard", heardNames)
                           .num("game_talk_s_ago", gameTalkS)
                           .list("game_lines", gameLinesLog)
                           .num("lines", static_cast<long long>(m.lines.size()))
                           .list("acts_offered", std::vector<std::string>(dlg::kActs, dlg::kActs + dlg::kActCount))
                           .str("acts", !actor::g_settings.acts ? "off (acts=0): it only faces you"
                                        : w.special ? "never done: the game scripts this NPC"
                                                    : "done in the game (unless the guards refuse one)"));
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

void endScene(const Entity& npc) {
    npc::Watch* w = npc::find(npc);
    if (!w || w->sceneChoices.empty()) {
        const bool hadScene = w && w->sceneId;
        logSceneEnd(w, std::string(), "nothing was said");
        if (hadScene) w->mindReady = false;  // the next press starts a new scene (and a new line in the conversation log)
        actor::end(npc, GetTickCount64());  // the talk button was pressed but nothing was said: it is let go
        return;
    }
    npc::Memory& mem = npc::memoryOf(npc);
    mem.mood = w->mind.mood;
    std::string gist = dlg::gist(w->mind, g_you);
    logSceneEnd(w, gist, exists(npc) ? "you moved on" : "the NPC is gone");
    mem.scenes.push_back({GetTickCount64(), w->sceneChoices, w->mind.mood, gist, static_cast<long long>(time(nullptr))});
    if (roster::g_settings.longTerm && w->turns > w->sceneTurns0) {  // a long-term record of this NPC (OFF unless long_term_memory=1)
        const long long t = static_cast<long long>(time(nullptr));
        roster::Record* rec = roster::find(w->recordId);
        if (!rec) {
            rec = &roster::open(w->model, w->speaker, w->voice, w->male, mem.persona, t);
            w->recordId = rec->id;
            npc::linkRecord(npc, rec->id);
            logf("roster: NPC #%d is now record %u (%s)", w->number, rec->id, mem.persona.c_str());
        }
        roster::SceneSummary ss;
        ss.now = t, ss.turns = w->turns - w->sceneTurns0, ss.seconds = static_cast<long long>((GetTickCount64() - w->sceneStartedAt) / 1000);
        ss.gist = gist, ss.mood = w->mind.mood, ss.you = g_you.name, ss.male = w->male;
        ss.act = mem.lastActAt >= w->sceneStartedAt ? mem.lastAct : std::string();
        ss.where.set = true, ss.where.x = w->sceneX, ss.where.y = w->sceneY, ss.where.z = w->sceneZ;
        ss.where.hour = w->facts.hour, ss.where.indoors = w->facts.indoors, ss.where.street = w->facts.street, ss.where.place = w->facts.place;
        roster::closeScene(*rec, ss);
        roster::save();
    }
    if (mem.scenes.size() > 4) mem.scenes.erase(mem.scenes.begin());
    // What lasts beyond this session: a story character keeps what passed between you; the street hears of a gun.
    const characters::Character* c = characters::find(w->voice, w->model);
    if (c && !gist.empty()) chronicle::noteCharacter(c->name, g_you.name + " talked with " + (w->male ? "him" : "her") + ": " + gist);
    if (std::string inc = actor::incident(npc, g_you.male); !inc.empty() && !c) {
        chronicle::noteStreet(w->facts.street, inc, w->sceneX, w->sceneY, w->sceneX != 0 || w->sceneY != 0);
        logf("memory: the street will hear that %s (%s)", inc.c_str(), w->facts.street.empty() ? "no street named" : w->facts.street.c_str());
    }
    actor::end(npc, GetTickCount64());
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
