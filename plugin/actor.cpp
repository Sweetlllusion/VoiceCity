// See actor.h. The task calls and their arguments are the ones the ViceNET and ai-npcs mods run in the game (both read; ViceNET is
// MIT): TASK_TURN_PED_TO_FACE_ENTITY(ped, target, ms, 0, 0, 0), TASK_STAND_STILL(ped, ms), TASK_FLEE_PED(ped, target, 0, 0),
// TASK_COMBAT_PED(ped, target, 0, 0, 0, 0), TASK_HANDS_UP(ped, ms, target, -1, 0) and the follow call below.
#include "actor.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "audio.h"
#include "chronicle.h"
#include "config.h"
#include "convlog.h"
#include "describe.h"
#include "director.h"
#include "live.h"
#include "log.h"
#include "mind.h"
#include "scene.h"
#include "speech.h"
#include "text.h"
#include "voices.h"
#include "vox.h"

using namespace game;

namespace actor {
namespace {

constexpr ULONGLONG kIdleMs = 25000;     // a stage nobody touched for this long is over
constexpr ULONGLONG kFaceEveryMs = 1500;  // how often it is checked that the NPC still faces you
constexpr ULONGLONG kFollowMaxMs = 120000;  // a follower stops following after this
constexpr ULONGLONG kActCooldownMs = 8000;  // between two acts of the same NPC
constexpr float kLeaveDist = 18.f;         // you walked away this far: the scene is over

struct Take {
    uint32_t ctx;
    int take, ms;
    std::string name;  // the line's name ("greet_friendly"): the model's face is one, and its tone says which mood it fits
};

struct Stage {
    Entity e;
    int number = 0;
    bool scene = true;      // a conversation is on (else only a follow or an escape is being watched)
    bool special = false, seated = false, inVehicle = false, hadScenario = false, tasked = false;
    uint32_t scenario = 0;
    Vector3 home;
    ULONGLONG started = 0, touched = 0, faceNext = 0, loudUntil = 0, actAt = 0, followUntil = 0, placeNext = 0, lipNext = 0;
    std::string act;        // the last act done ("flee"), "" when none
    bool left = false;      // it walked or ran off: not to be called back
    bool following = false;
    std::vector<live::Fact> told;  // what the model was last told
    std::vector<Take> takes;       // its recorded lines, for the mouth
    bool takesBuilt = false, lipping = false;
    int lastTake = -1;
    std::string face, faceMood;    // the line the model chose for the words now playing, and their mood (setFace)
    int faceTurn = -1;             // the turn they belong to
    bool faceShown = false;        // the face line has played once for those words (then any line of the mood may)
    int mouthLogged = -1;          // the last turn whose mouth went to the conversation log, and how many takes of it
    int mouthTakes = 0;
    bool volumeQuiet = false;      // its voice volume is 0 now (so that it is given back)
    bool aimed = false, shot = false;  // you pointed a weapon at it / fired during the scene
    uint32_t aimedWith = 0;
    ULONGLONG emoteUntil = 0;      // a scenario of the model's choosing (smoke, drink, dance...) plays until then: no facing or standing meanwhile
};
std::vector<Stage> g_stages;

// What the NPC does with its body while the talk goes on, as the game's own scenarios (named like "stand_smoke": the hash is the
// game's joaat of the name, which holds for all 742 of ViceVersa.scenarios.txt). ViceNET starts them with the same native.
struct Emote {
    const char* act;
    const char* const names[4];  // one is drawn (dances vary), 0-terminated
    int ms;
};
const Emote kEmotes[] = {
    {"smoke", {"stand_smoke", nullptr}, 20000},
    {"drink", {"stand_drink", nullptr}, 12000},
    {"dance", {"stand_dance_hiphop_med", "stand_dance_latin_med", "stand_dance_rock_med", "stand_dance_techno_med"}, 12000},
    {"phone", {"stand_cellphone", nullptr}, 15000},
    {"cheer", {"stand_cheer", nullptr}, 6000},
    {"stretch", {"stand_stretch", nullptr}, 7000},
};
const Emote* emoteOf(const std::string& act) {
    for (const Emote& e : kEmotes)
        if (act == e.act) return &e;
    return nullptr;
}

Stage* stageOf(const Entity& e) {
    for (Stage& s : g_stages)
        if (s.e == e) return &s;
    return nullptr;
}

void setVolume(Stage& s, bool quiet) {
    if (s.volumeQuiet == quiet && !quiet) return;  // already as asked (the quiet one is asserted every frame)
    vh::invoke<void>(N::SET_PED_VOICE_VOLUME, s.e, quiet ? 0.0f : 1.0f);
    s.volumeQuiet = quiet;
}

bool isCop(const npc::Watch& w) {
    std::string g = w.facts.groupName;
    return g.find("police") != std::string::npos || g.find("SWAT") != std::string::npos || g.find("soldier") != std::string::npos ||
           g.find("security") != std::string::npos;
}

live::Who whoOf(const npc::Watch& w) {
    live::Who who;
    who.you = mind::g_you.name;
    who.youMale = mind::g_you.male;
    who.male = w.male;
    return who;
}

// The recorded lines the NPC's voice has, longest to shortest: what the mouth can play while our audio does.
void buildTakes(Stage& s, const npc::Watch& w) {
    s.takesBuilt = true;
    voices::Id id = voices::identify(s.e, false);
    if (!id.voice) return;
    for (const std::string& name : w.mind.lines) {
        const std::vector<voices::Take>* ts = voices::takes(id.voice, name);
        uint32_t ctx = speech::contextOf(s.e, name.c_str());
        if (!ts || !ctx) continue;
        for (const voices::Take& t : *ts)
            if (t.ms >= 400 && t.ms <= 9000) s.takes.push_back({ctx, t.take, t.ms, name});
    }
    std::sort(s.takes.begin(), s.takes.end(), [](const Take& a, const Take& b) { return a.ms < b.ms; });
    logf("actor: NPC #%d has %zu takes for its mouth", s.number, s.takes.size());
}

int takeKey(const Take& t) { return t.take * 1000 + static_cast<int>(t.ctx & 0xFF); }

// Which take to play while `left` ms of our audio remain, and why it was chosen. First the face the model chose for these words
// (once), then the lines whose tone is the mood's, then those that will do; never one that does not fit the mood. Among them the
// longest that fits the time left, else the shortest (it is stopped when our audio ends); not the same take twice running when
// there is another.
const Take* pickTake(Stage& s, ULONGLONG left, const std::string& mood, const char*& why) {
    auto choose = [&](auto&& ok) -> const Take* {
        size_t n = 0;
        for (const Take& t : s.takes) n += ok(t) ? 1 : 0;
        const Take *fit = nullptr, *shortest = nullptr;
        for (const Take& t : s.takes) {
            if (!ok(t) || (n > 1 && takeKey(t) == s.lastTake)) continue;
            if (!shortest) shortest = &t;
            if (static_cast<ULONGLONG>(t.ms) <= left + 250) fit = &t;  // sorted by length: the last that fits
        }
        return fit ? fit : shortest;
    };
    const Take* t = nullptr;
    if (!s.face.empty() && !s.faceShown && (t = choose([&](const Take& k) { return k.name == s.face; }))) {
        s.faceShown = true;
        why = "the model's face";
        return t;
    }
    if ((t = choose([&](const Take& k) { return k.name == s.face || dlg::toneFit(k.name, mood) == 0; }))) {
        why = "its tone is the mood's";
        return t;
    }
    if ((t = choose([&](const Take& k) { return dlg::toneFit(k.name, mood) == 1; }))) {
        why = "its tone will do for the mood";
        return t;
    }
    why = "no line of its fits the mood";
    return nullptr;
}

void stand(Stage& s, ULONGLONG ms) {
    vh::invoke<void>(N::TASK_STAND_STILL, s.e, static_cast<int>(ms));
    s.tasked = true;
}

void faceYou(Stage& s, const Entity& me, ULONGLONG ms) {
    vh::invoke<void>(N::TASK_TURN_PED_TO_FACE_ENTITY, s.e, me, static_cast<int>(ms), 0.f, 0.f, 0.f);
    s.tasked = true;
}

void resume(Stage& s) {
    if (!s.tasked || s.special || s.seated || s.inVehicle || !exists(s.e)) return;
    if (s.hadScenario) {  // back to what it was doing: the nearest scenario of its place
        vh::invoke<void>(N::TASK_USE_NEAREST_SCENARIO_TO_COORD, s.e, s.home, 4.0f, -1, false, true, false, false);
    } else {
        vh::invoke<void>(N::CLEAR_PED_TASKS, s.e, false, false);
        vh::invoke<void>(N::TASK_WANDER_STANDARD, s.e, 10.0f, 10);
    }
    vh::invoke<void>(N::SET_PED_KEEP_TASK, s.e, true);
    s.tasked = false;
}

}  // namespace

void observe(npc::Watch& w, ULONGLONG now) {
    if (!g_settings.liveContext) return;
    Stage* s = stageOf(w.e);
    if (!s) {
        g_stages.push_back(Stage());
        s = &g_stages.back();
        s->e = w.e, s->number = w.number, s->started = now, s->touched = now;
        s->special = w.special;
        s->home = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
    }
    live::Snapshot snap = live::read(w.e, npc::g_me);
    s->inVehicle = snap.inVehicle;
    s->hadScenario = snap.scenario;
    s->scenario = snap.scenarioHash;
    s->seated = snap.inVehicle || (snap.scenario && describe::scenarioSeated(snap.scenarioName)) || snap.swimming || snap.ragdoll;
    s->told = live::facts(snap, whoOf(w));
    if (snap.youAiming) s->aimed = true, s->aimedWith = snap.youWeapon;
    // The model's picture of the scene: what the ped is doing and what is around, as it was before the NPC was touched.
    std::string pic = live::picture(s->told);
    if (!pic.empty()) w.mind.scene += (w.mind.scene.empty() ? "" : " ") + pic;
    const std::string& name = live::modelName(w.model);
    if (!name.empty()) {
        std::string look = describe::lookText(describe::model(name), w.male);
        if (!look.empty() && w.facts.look.empty()) w.mind.scene += std::string(" By its clothes and build: ") + look + ".";
    }
    logf("actor: NPC #%d observed: %s%s%s", w.number, pic.c_str(), snap.scenarioName.empty() ? "" : " [scenario ", snap.scenarioName.empty() ? "" : (snap.scenarioName + "]").c_str());
}

void begin(npc::Watch& w, ULONGLONG now) {
    Stage* s = stageOf(w.e);
    if (!s) {  // no picture was made (live context off): the stage is made here
        g_stages.push_back(Stage());
        s = &g_stages.back();
        s->e = w.e, s->number = w.number, s->started = now;
        s->special = w.special;
        s->home = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
        live::Snapshot snap = live::read(w.e, npc::g_me);  // the model was told the scene already: this is where the news starts from
        s->inVehicle = snap.inVehicle;
        s->hadScenario = snap.scenario, s->scenario = snap.scenarioHash;
        s->seated = snap.inVehicle || (snap.scenario && describe::scenarioSeated(snap.scenarioName)) || snap.swimming || snap.ragdoll;
        s->told = live::facts(snap, whoOf(w));
    }
    s->scene = true, s->touched = now;
    s->special = w.special;
    if (g_settings.hush) {
        vh::invoke<void>(N::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, w.e, 0);
        setVolume(*s, true);
    }
    if (g_settings.acts && !s->special && !s->seated && !s->inVehicle && !s->left && !s->following) {
        faceYou(*s, npc::g_me, 2500);
        s->faceNext = now + kFaceEveryMs;
    }
}

bool inScene(const Entity& e) {
    Stage* s = stageOf(e);
    return s && s->scene;
}

void touch(const Entity& e, ULONGLONG now) {
    if (Stage* s = stageOf(e)) s->touched = now, s->scene = true;
}

void end(const Entity& e, ULONGLONG now) {
    (void)now;
    Stage* s = stageOf(e);
    if (!s) return;
    if (exists(e)) {
        if (s->lipping) vh::invoke<void>(N::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, e, 0);
        setVolume(*s, false);
        vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, 1.0f);
    }
    s->lipping = false, s->scene = false;
    if (!s->left && !s->following) resume(*s);
    if (!s->left && !s->following) g_stages.erase(g_stages.begin() + (s - g_stages.data()));
}

std::string news(npc::Watch& w, ULONGLONG now) {
    (void)now;
    if (!g_settings.liveContext) return std::string();
    Stage* s = stageOf(w.e);
    if (!s) return std::string();
    live::Snapshot snap = live::read(w.e, npc::g_me);
    std::vector<live::Fact> facts = live::facts(snap, whoOf(w));
    std::string n = live::news(s->told, facts);
    s->told = facts;
    if (snap.youAiming) s->aimed = true, s->aimedWith = snap.youWeapon;
    if (snap.youShooting) s->shot = true;
    s->inVehicle = snap.inVehicle;
    return n.empty() ? std::string() : "[Now: " + n + "] ";
}

std::string perform(npc::Watch& w, const std::string& wanted, const std::string& mood, ULONGLONG now, std::string& why) {
    why.clear();
    if (wanted == "stay" || wanted.empty()) return "stay";
    Stage* s = stageOf(w.e);
    if (!s) {
        g_stages.push_back(Stage());
        s = &g_stages.back();
        s->e = w.e, s->number = w.number, s->started = now, s->touched = now, s->special = w.special;
        s->home = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, w.e, false);
    }
    if (!g_settings.acts) return why = "acts are off", "stay";
    if (s->special) return why = "a scripted NPC is not given tasks", "stay";
    if (now - s->actAt < kActCooldownMs && s->actAt) return why = "it acted a moment ago", "stay";
    if (!exists(w.e)) return why = "it is gone", "stay";
    live::Snapshot snap = live::read(w.e, npc::g_me);
    const Entity me = npc::g_me;
    std::string act = wanted;
    const bool cop = isCop(w);
    const bool threatened = snap.youArmed && snap.youAiming;
    const bool friendly = dlg::kindMood(mood);
    const bool upset = mood == "angry" || mood == "annoyed";
    // What is believable (the model chose it; the game's facts have the last word).
    if (act == "fight") {
        if (cop) { /* a police officer in a fight is the game's own business: it arrests, it does not trade blows on a chat */
            act = "stay", why = "a police officer does not start a fight in a conversation";
        } else if (!upset) {
            act = "stay", why = "it is not angry enough to fight";
        } else if (threatened && !snap.armed) {
            act = "flee", why = "an unarmed person does not attack a stranger pointing a weapon at them";
        } else if (snap.inVehicle) {
            act = "stay", why = "it is in a vehicle";
        }
    }
    if (act == "follow") {
        if (cop || snap.inVehicle || s->seated || !friendly) act = "stay", why = cop ? "a police officer on duty does not follow" : snap.inVehicle ? "it is in a vehicle" : s->seated ? "it is sitting" : "it is not on friendly terms";
    }
    if (act == "hands_up") {
        if (!threatened && mood != "scared") act = "stay", why = "nothing threatens it";
        else if (snap.inVehicle) act = "stay", why = "it is in a vehicle";
    }
    if (emoteOf(act)) {  // a thing it does with its body: believable only when it is at ease and on its feet
        if (s->seated || snap.inVehicle) act = "stay", why = snap.inVehicle ? "it is in a vehicle" : "it is sitting or lying already";
        else if (threatened || snap.inCombat || snap.fleeing || mood == "scared" || mood == "angry") act = "stay", why = "it is not at ease";
        else if (cop && act != "phone" && act != "stretch") act = "stay", why = "a police officer on duty does not do that";
        else if (snap.phone && act != "phone") act = "stay", why = "it is on a call";
    }
    if ((act == "flee" || act == "walk_away") && snap.inVehicle) act = "stay", why = "it is in a vehicle";
    if (act == "stop_following" && !s->following) act = "stay", why = "it was not following";
    if (act == "stay") return "stay";

    s->actAt = now;
    s->act = act;
    s->tasked = true;
    if (act == "walk_away") {
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, false, false);
        vh::invoke<void>(N::TASK_WALK_AWAY, w.e, me);
        vh::invoke<void>(N::SET_PED_KEEP_TASK, w.e, true);
        s->left = true;
    } else if (act == "flee") {
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, true, false);
        vh::invoke<void>(N::TASK_FLEE_PED, w.e, me, 0, 0);
        vh::invoke<void>(N::SET_PED_KEEP_TASK, w.e, true);
        s->left = true;
    } else if (act == "fight") {
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, true, false);
        vh::invoke<void>(N::TASK_COMBAT_PED, w.e, me, 0, 0, 0, 0);
        vh::invoke<void>(N::SET_PED_KEEP_TASK, w.e, true);
        s->left = true;  // the game's combat owns it now
    } else if (act == "hands_up") {
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, false, false);
        vh::invoke<void>(N::TASK_HANDS_UP, w.e, 10000, me, -1, 0);
    } else if (act == "follow") {
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, false, false);
        Vector3 off;
        off.x = -1.1f, off.y = -1.1f;  // a step behind, to the side
        vh::invoke<void>(N::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, w.e, me, off, 1.6f, -1, 0.75f, true, false, false, false, false);
        s->following = true, s->followUntil = now + kFollowMaxMs;
    } else if (act == "stop_following") {
        s->following = false;
        resume(*s);
    } else if (const Emote* em = emoteOf(act)) {
        int n = 0;
        while (n < 4 && em->names[n]) n++;
        const char* name = em->names[(static_cast<size_t>(w.turns) + w.e.a) % static_cast<size_t>(n)];
        vh::invoke<void>(N::CLEAR_PED_TASKS, w.e, false, false);
        vh::invoke<void>(N::TASK_START_SCENARIO_IN_PLACE_HASH, w.e, text::joaat(name), em->ms, true, 0u, -1.0f, false);
        s->emoteUntil = now + static_cast<ULONGLONG>(em->ms) + 1500;
        logf("actor: NPC #%d plays the scenario %s for %d ms", w.number, name, em->ms);
    }
    logf("actor: NPC #%d does %s (the model said %s, mood %s)%s%s", w.number, act.c_str(), wanted.c_str(), mood.c_str(), why.empty() ? "" : ": ", why.c_str());
    npc::Memory& mem = npc::memoryOf(w.e);
    mem.lastAct = act, mem.lastActAt = now;
    return act;
}

void setFace(const Entity& e, const std::string& face, const std::string& mood, int turn) {
    Stage* s = stageOf(e);
    if (!s) return;
    s->face = face, s->faceMood = mood, s->faceTurn = turn, s->faceShown = false;
}

void loud(const Entity& e, ULONGLONG ms, ULONGLONG now, bool first) {
    Stage* s = stageOf(e);
    if (!s) return;
    s->loudUntil = now + ms;
    if (!first) return;  // only the length is corrected: what it is saying now is the line
    if (s->lipping) s->lipping = false;
    vh::invoke<void>(N::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, e, 0);
    vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, 1.0f);
    s->volumeQuiet = false;
}

void tick(ULONGLONG now) {
    const Entity me = npc::g_me;
    for (size_t i = 0; i < g_stages.size();) {
        Stage& s = g_stages[i];
        if (!exists(s.e)) {
            g_stages.erase(g_stages.begin() + static_cast<long>(i));
            continue;
        }
        // A follower stops after a while (or when told), an escaped one is left alone, a quiet scene ends.
        if (s.following && now > s.followUntil) {
            s.following = false;
            resume(s);
        }
        if (!s.scene) {
            if (!s.following && now - s.actAt > 60000) {
                g_stages.erase(g_stages.begin() + static_cast<long>(i));
                continue;
            }
            i++;
            continue;
        }
        npc::Watch* w = npc::find(s.e);
        Vector3 pp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, s.e, false), mp = vh::invoke<Vector3>(N::GET_ENTITY_COORDS, me, false);
        float d = std::sqrt((pp.x - mp.x) * (pp.x - mp.x) + (pp.y - mp.y) * (pp.y - mp.y));
        if (now - s.touched > kIdleMs || d > kLeaveDist || !w) {
            Entity e = s.e;
            end(e, now);
            if (i < g_stages.size() && g_stages[i].e == e) i++;  // kept as a follower or an escapee: on to the next
            continue;
        }
        const bool loudNow = now < s.loudUntil;
        ULONGLONG left = 0;
        const bool ours = vox::audibleFor(s.e, now, left);
        // The mouth: while our audio plays, a silent line of its own (its voice at volume 0) plays and the game moves its face.
        if (g_settings.lipSync && ours && !loudNow) {
            if (!s.takesBuilt) buildTakes(s, *w);
            s.lipping = true;
            if (!vh::invoke<bool>(N::IS_ANY_SPEECH_PLAYING, s.e) && now >= s.lipNext) {
                // The words now playing are this turn's when setFace said so; else (pieces spoken while the model still wrote) the
                // mood it had.
                const bool current = s.faceTurn == w->turns;
                if (!current) s.face.clear();
                const std::string mood = current && !s.faceMood.empty() ? s.faceMood : w->mind.mood;
                const char* why = "";
                const Take* t = pickTake(s, left, mood, why);
                s.lipNext = now + 150;
                bool played = false;
                if (t) {
                    vh::invoke<void>(N::SET_PED_VOICE_VOLUME, s.e, 0.0f);
                    s.volumeQuiet = true;
                    played = speech::playForMouth(s.e, t->ctx, t->take);
                    if (played) s.lastTake = takeKey(*t);
                } else {
                    s.lipNext = now + 1000;  // nothing fits: looked at again in a while (the mood may change), not every frame
                }
                if (convlog::on() && (played || s.mouthLogged != w->turns) && !(s.mouthLogged == w->turns && s.mouthTakes >= 6)) {
                    if (s.mouthLogged != w->turns) s.mouthLogged = w->turns, s.mouthTakes = 0;
                    s.mouthTakes++;
                    convlog::write(convlog::Event("mouth").num("scene", w->sceneId).num("npc", w->number).num("turn", w->turns)
                                       .str("line", played ? t->name : std::string()).num("take", played ? t->take : -1)
                                       .num("ms", played ? t->ms : 0).str("mood", mood).str("face", s.face).str("why", why));
                }
            }
        } else if (s.lipping) {
            vh::invoke<void>(N::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, s.e, 0);
            s.lipping = false;
        }
        // Its voice: silent for the whole scene but when one of its own recorded lines is the answer (and only while its mouth
        // plays when `hush` is off).
        {
            const bool wantQuiet = (g_settings.hush || s.lipping) && !loudNow;
            if (wantQuiet) {
                vh::invoke<void>(N::SET_PED_VOICE_VOLUME, s.e, 0.0f);
                s.volumeQuiet = true;
            } else if (s.volumeQuiet) {
                vh::invoke<void>(N::SET_PED_VOICE_VOLUME, s.e, 1.0f);
                s.volumeQuiet = false;
            }
        }
        // It keeps facing you.
        if (g_settings.acts && !s.special && !s.seated && !s.inVehicle && !s.left && !s.following && now >= s.faceNext && now >= s.emoteUntil) {
            s.faceNext = now + kFaceEveryMs;
            bool facing = vh::invoke<bool>(N::IS_PED_FACING_PED, s.e, me, 60.f);
            bool still = !vh::invoke<bool>(N::IS_PED_WALKING, s.e) && !vh::invoke<bool>(N::IS_PED_RUNNING, s.e);
            if (!facing) faceYou(s, me, 2000);
            else if (!still) stand(s, 3000);
        }
        // Its voice comes from where it stands.
        if (g_settings.positional && now >= s.placeNext) {
            s.placeNext = now + 80;
            float pan = 0, gain = 1;
            if (live::placement(me, s.e, pan, gain)) audio::setPlacement(pan, gain);
        }
        i++;
    }
}

std::string incident(const Entity& e, bool youMale) {
    Stage* s = stageOf(e);
    if (!s) return std::string();
    const char* who = youMale ? "a man" : "a woman";
    std::string wp = scene::weaponWords(s->aimedWith);
    std::string t;
    if (s->act == "fight") t = std::string(who) + " got into a fight with a passer-by";
    else if (s->shot) t = std::string(who) + " fired a weapon at a passer-by";
    else if (s->aimed) t = std::string(who) + " pulled " + (wp.empty() ? "a weapon" : wp) + " on a passer-by";
    else if (s->act == "flee") t = std::string(who) + " scared a passer-by into running away";
    s->aimed = s->shot = false;
    return t;
}

std::string lastActNote(const Entity& e, ULONGLONG now) {
    npc::Memory& mem = npc::memoryOf(e);
    if (mem.lastAct.empty()) return std::string();
    ULONGLONG ago = (now - mem.lastActAt) / 1000;
    if (ago > static_cast<ULONGLONG>(chronicle::window())) return std::string();  // forgotten with the rest
    std::string when = ago < 90 ? "a moment ago" : std::to_string(ago / 60) + " minutes ago";
    const std::string& a = mem.lastAct;
    if (a == "flee") return "It ran away from you " + when + ".";
    if (a == "walk_away") return "It walked away from you " + when + ".";
    if (a == "fight") return "It went for you " + when + ".";
    if (a == "hands_up") return "It put its hands up for you " + when + ".";
    if (a == "follow") return "It went along with you " + when + ".";
    if (a == "smoke") return "It lit a cigarette while you talked " + when + ".";
    if (a == "drink") return "It took a drink while you talked " + when + ".";
    if (a == "dance") return "It danced a few steps while you talked " + when + ".";
    if (a == "phone") return "It checked its phone while you talked " + when + ".";
    if (a == "cheer") return "It raised a cheer while you talked " + when + ".";
    return std::string();
}

}  // namespace actor
