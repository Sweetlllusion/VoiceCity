// Voice City: a ViceHook plugin for street-NPC conversations. You talk to the NPC you face by holding Y and speaking; a language model decides what it answers, in its own voice, and the replies you can go on with
// take the place of the game's LT menu for as long as the conversation lasts.
//
// - Which NPC: the lock-on target, else the closest NPC in front of you on foot (targets.cpp).
// - Talk: hold LT on a locked-on NPC, then Y (or U on a keyboard with the lock), and speak, unless the game's menu on screen already has an option on
//   Y. Nothing else makes you talk, and until you do the game's own LT menu is not touched (turn.cpp, vox.cpp). Story
//   characters (characters.*) are talked to the same way; their menu stays the game's.
// - Conversation: the model gets the NPC's persona, the scene and what it remembers of you, and answers in free words
//   (the voice server speaks them in a clone of the NPC's voice) or one of its recorded lines, with its mood and
//   your two next replies, which fill the LT menu's slots (director.cpp, provider.cpp, model.cpp, ltmenu.cpp). When you
//   stop facing the NPC the menu goes and the game's own comes back.
// - Subtitles: for your character's recorded lines, the NPC's lines and your own words, shown when the voice starts.
// - Key O: a 30 s ViceHook trace, through ViceConsole.run (development).
//
// This file is the entry point: DllMain, the script fiber (scriptMain) and the frame (tick, one named step after
// another). The modules and how a turn runs through them: docs/architecture.md. Names of speech contexts come from
// VoiceCity.names.txt beside the plugin, when there is one. Log: VoiceCity.log.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string>

#include "actor.h"
#include "ambient.h"
#include "approach.h"
#include "audio.h"
#include "characters.h"
#include "chronicle.h"
#include "respawn.h"
#include "scene.h"
#include "roster.h"
#include "choices.h"
#include "config.h"
#include "convlog.h"
#include "game.h"
#include "gamelines.h"
#include "instance.h"
#include "live.h"
#include "llm.h"
#include "log.h"
#include "ltmenu.h"
#include "mind.h"
#include "names.h"
#include "migrate.h"
#include "model.h"
#include "npc.h"
#include "provider.h"
#include "reflect.h"
#include "remote.h"
#include "subtitle.h"
#include "targets.h"
#include "text.h"
#include "trace.h"
#include "turn.h"
#include "voices.h"
#include "vox.h"

using namespace game;
using namespace npc;

namespace {

bool g_wantTrace;                   // set by the key handler, done in the script fiber
std::atomic<bool> g_keyTalk{false};  // the U key is held
HMODULE g_module;                    // this copy of the plugin (instance.h: one copy runs per game)
int g_rank;                          // instance::kViceHookCopy or kInPlace
std::atomic<bool> g_aside{false};    // another copy runs: this one does nothing, keys included
constexpr DWORD kTalkKey = 'U';
constexpr BYTE kTriggerHeld = 100;   // a trigger counts as held past this (of 255)
constexpr WORD kPadY = 0x8000;       // XINPUT_GAMEPAD_Y

// What the frame keeps from one tick to the next.
struct Frame {
    Entity youFor;          // the character mind::makeYou was made for: made again when you switch
    bool voicesGiven = false;  // the first frame gave the peds nearby their voices back (voicesBackOnce)
    Entity lastSource[targets::Sources::kCount];  // what each target source named last
    Entity candidate;       // the ped in front, and since when: it counts once it has stayed a moment
    ULONGLONG candidateSince = 0;
    Entity sceneSeen;       // the scene's NPC, and when you last faced it
    ULONGLONG facedAt = 0;
    bool talking = false;   // push to talk is down
    Entity talkTarget;      // who the last recording was for: its answer comes after the button is up
    bool yWas = false;      // Y was held last frame: one log line per press
    ULONGLONG nextSweep = 0;   // when the memories of peds gone are next swept
    Speech mySpeech;        // what your character is saying
    ULONGLONG lastBusy = 0;  // the last time a scene, a turn or the voice was busy: reflection waits for quiet
};
Frame g_frame;

// The NPC you are after: the one you lock on to, else the one in front of you.
struct Wanted {
    Entity locked, want;
};

// You, for the model and for the words of your lines (the protagonist's voice), once per character.
void followYou(const Entity& me) {
    if (me == g_frame.youFor) return;
    g_frame.youFor = me;
    mind::makeYou(me);
}

// A hot reload (Insert) in the middle of a scene leaves its NPC with its voice at volume 0: the first frame gives every ped
// nearby its voice back (what the previous run's actor.cpp would have done at the end of the scene).
void voicesBackOnce(const Entity& me) {
    if (g_frame.voicesGiven || !actor::g_settings.hush) return;
    g_frame.voicesGiven = true;
    int n = 0;
    for (const Entity& e : live::nearbyPeds(me))
        if (exists(e)) vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, 1.0f), n++;
    logf("actor: %d peds nearby have their voices at full volume", n);
}

// Each target source's NPC is watched (npc.h). The NPC in front counts once it has stayed a moment, so walking through a
// crowd doesn't watch everyone.
Wanted readTargets(const Entity& me, ULONGLONG now) {
    Frame& f = g_frame;
    targets::Sources s = targets::readSources(vh::invoke<int>(N::GET_PLAYER_INDEX));
    const Entity front = targets::inFront(me);
    if (front != f.candidate) f.candidate = front, f.candidateSince = now;
    s.e[targets::kNearSource] = now - f.candidateSince >= targets::kNearSettleMs ? f.candidate : f.lastSource[targets::kNearSource];
    for (int i = 0; i < targets::Sources::kCount; i++) {
        Entity e = s.e[i];
        const bool ped = e.valid() && e != me && exists(e) && vh::invoke<bool>(N::IS_ENTITY_A_PED, e);
        if (!ped) e = Entity();
        if (e.valid()) watch(e, targets::kSourceNames[i], now);
        f.lastSource[i] = e;
    }
    Wanted w;
    w.locked = f.lastSource[targets::kLockSource];
    w.want = w.locked.valid() ? w.locked : f.lastSource[targets::kNearSource];
    return w;
}

// The conversation ends when you stop facing its NPC for a while: its memory is written, and the LT menu (which only
// exists during a conversation) goes, so the game's own menu comes back.
void endSceneWhenLeft(const Entity& want, ULONGLONG now) {
    Frame& f = g_frame;
    if (turn::g_sceneNpc != f.sceneSeen) f.sceneSeen = turn::g_sceneNpc, f.facedAt = now;
    if (turn::g_sceneNpc.valid()) {
        if (want == turn::g_sceneNpc) f.facedAt = now;
        if (!exists(turn::g_sceneNpc) || now - f.facedAt > turn::kSceneKeepMs) {
            mind::endScene(turn::g_sceneNpc);
            if (lt::g_lt.npc == turn::g_sceneNpc) lt::dropLt();
            turn::g_sceneNpc = Entity();
        }
    }
    if (lt::g_lt.npc.valid() && !exists(lt::g_lt.npc)) lt::dropLt();
}

// Push to talk: Y held with LT held on a locked-on NPC (U on a keyboard with the lock), unless the menu on screen is a
// game's own that already has an option on Y (a story character's): then Y is that option's. LT is a trigger (analog:
// past a third of the way is held). Talking starts only with LT held on a locked-on NPC (Y with LT up is the game's, or
// nothing; U on a keyboard needs the lock only). Once started it lasts until the button is up, even if the lock or LT
// slips meanwhile.
void pushToTalk(const VhPad& pad, bool havePad, const Entity& locked, ULONGLONG now) {
    Frame& f = g_frame;
    const bool yHeld = havePad && (pad.buttons & kPadY) != 0;
    const bool menuUp = havePad && pad.leftTrigger > kTriggerHeld;
    // Only a scripted NPC (a story character's, a mission's) keeps the game's own LT menu, so only its menu can have an
    // option on Y: the interaction ids are scanned for them (lt::scanTick, 2 ms a frame) only while one is locked on, and
    // lt::yOnMenu asks only the ids found. An ambient NPC's menu is ours, which has nothing on Y.
    const Watch* lockedWatch = locked.valid() ? find(locked) : nullptr;
    const bool gameMenu = lockedWatch && lockedWatch->special;
    lt::scanTick(now, gameMenu && !f.talking);
    // The keyboard's talk key is held to the same rule as Y: when the game's menu on screen has an option on Y, the
    // listener stays off.
    const bool keyHeld = g_keyTalk.load() && (f.talking || !gameMenu || !lt::yOnMenu(now));
    const Entity target = f.talking ? f.talkTarget : locked;
    bool yTalk = yHeld && (f.talking || (locked.valid() && menuUp));
    if (yTalk && !f.talking && gameMenu && lt::yOnMenu(now)) yTalk = false;  // the game's menu has an option on Y: Y is its
    const bool wantTalk = target.valid() && (yTalk || keyHeld);
    if (yHeld && !f.yWas)  // what a press found, so a press that does nothing says why
        logf("Y pressed: %s%s%s", !locked.valid() ? "no NPC locked on (nothing done)" : !menuUp ? "LT not held (nothing done)" : (wantTalk ? "talking" : "left to the game's menu (it has an option on Y)"),
             menuUp ? ", LT held" : "",
             gameMenu && wantTalk && !lt::scanWhole() ? " (the game's menu not yet wholly searched for an option on Y)" : "");
    f.yWas = yHeld;
    if (wantTalk == f.talking) return;
    f.talking = wantTalk;
    if (!wantTalk) {
        vox::talkUp();
        return;
    }
    f.talkTarget = target;
    if (Watch* w = find(target)) {  // its persona (and so its name) is made now, for the hint and for repairing what is heard
        mind::ensureMind(*w, now);
        actor::begin(*w, now);  // it stops, faces you and is hushed (what it was doing was read in ensureMind)
        vox::setHint(characters::hint(npc::nameOf(w->e)));
    }
    vox::talkDown();
}

// NPCs that are gone or long untargeted are forgotten; every 10 s, the memories of peds that no longer exist.
void forgetGone(ULONGLONG now) {
    for (size_t i = 0; i < g_watched.size();) {
        Watch& w = g_watched[i];
        if (!exists(w.e) || now - w.seen > kForgetMs) {
            mind::endScene(w.e);
            g_watched.erase(g_watched.begin() + static_cast<long>(i));
        } else {
            i++;
        }
    }
    if (now < g_frame.nextSweep) return;
    g_frame.nextSweep = now + 10000;
    g_memories.erase(std::remove_if(g_memories.begin(), g_memories.end(), [](const Memory& m) { return !exists(m.e); }),
                     g_memories.end());
}

// What you and each watched ped are saying. What a watched ped says on its own, before a scene, is kept for the model: its
// mouth's silent lines in a scene are not what it said. A mission's lines are a conversation of the game's: that it had
// one is kept too.
void listen(const Entity& me, ULONGLONG now) {
    speechOf(me, g_frame.mySpeech, "You");
    static const bool convKnown = nativeExists(N::IS_PED_IN_ANY_CONVERSATION);
    for (auto& w : g_watched) {
        const bool own = !actor::inScene(w.e);
        speechOf(w.e, w.speech, "", own ? &w.heard : nullptr);
        if (own && convKnown && exists(w.e) && vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, w.e, false)) w.gameTalkAt = now;
    }
}

// reflection=1: the model folds old notes while nothing else is going on.
void reflectWhenQuiet(ULONGLONG now) {
    Frame& f = g_frame;
    if (turn::g_turn.active || turn::g_sceneNpc.valid() || f.talking || vox::talking() || vox::speaking() || !f.lastBusy) f.lastBusy = now;
    const bool quiet = now - f.lastBusy > static_cast<ULONGLONG>(reflect::g_settings.idleSeconds) * 1000;
    reflect::tick(now, quiet && g_llmOn && now >= model::g_llmDownUntil, g_llmCfg.provider, g_llmCfg.apiKey, mind::g_you.name,
                  g_llmCfg.timeoutMs);
}

// What you said aloud: the NPC you spoke to answers (else the one you face). The recogniser writes an unusual name as the
// nearest word it knows ("Lucira"): the names that matter here are repaired first.
void answerHeard(const Entity& want, ULONGLONG now) {
    for (vox::Heard h; vox::takeHeard(h);) {
        Watch* answerer = find(g_frame.talkTarget);
        if (!answerer) answerer = find(want);
        if (!answerer || !exists(answerer->e)) {
            logf("voice: heard \"%s\", nobody to answer", h.text.c_str());
            continue;
        }
        std::string swaps;
        const std::string fixed = names::correct(h.text, characters::vocabulary(npc::nameOf(answerer->e)), &swaps);
        if (!swaps.empty()) logf("voice: names repaired in \"%s\": %s", h.text.c_str(), swaps.c_str());
        turn::spoke(*answerer, fixed, now);
    }
    if (std::string problem = vox::takeProblem(); !problem.empty()) logf("voice: %s", problem.c_str());
}

// One frame, from the script fiber: each step in the order the game needs (actor::tick before the audio of the frame
// starts; the subtitles last).
void tick() {
    const ULONGLONG now = GetTickCount64();
    const Ped me = vh::invoke<Ped>(N::PLAYER_PED_ID);
    if (!me.valid()) return;
    g_me = me;
    followYou(me);
    VhPad pad;
    const bool havePad = getPadState(&pad);
    voicesBackOnce(me);
    const Wanted t = readTargets(me, now);
    endSceneWhenLeft(t.want, now);
    pushToTalk(pad, havePad, t.locked, now);
    forgetGone(now);
    if (!turn::g_turn.active) model::drainModel();  // late answers
    if (int slot = lt::pollLt(now); slot >= 0) {   // a reply picked on the LT menu
        if (Watch* menuNpc = find(lt::g_lt.npc)) turn::choose(*menuNpc, slot, now);
    }
    turn::stepTurn(now);
    if (g_wantTrace) {
        g_wantTrace = false;
        trace::startTrace("trace key", now);
    }
    listen(me, now);
    respawn::tick(now);   // OFF unless long_term_memory=1 and respawn_npcs=1
    approach::tick(now);  // OFF unless speak_first=1 or arrival=1: an NPC that knows you speaks first, a respawned one walks up
    reflectWhenQuiet(now);
    actor::tick(now);  // facing, hush, mouth and where the voice comes from: before the audio of this frame starts
    vox::tick(now);
    answerHeard(t.want, now);
    remote::poll(now);
    gamelines::tick(me, now);  // the game's own subtitles taken since the last frame, given to their speakers
    ambient::tick(me, now);    // the words of what passers-by say by themselves
    ambient::probe(me, now);   // speech_probe=1: what ViceHook says of those lines, logged
    subtitle::draw(now);
}

// What the plugin costs the game per frame. A frame at 30 fps is 33 ms, and the plugin's share should stay far below
// one: once a minute at most, when a tick took more than kSlowTickMs, the log says the slowest and the mean
// ("frame: ..."), so a slow step shows in VoiceCity.log instead of as a stutter nobody can place.
struct TickCost {
    static constexpr double kSlowTickMs = 4.0;
    double slowest = 0, total = 0;
    unsigned frames = 0;
    ULONGLONG since = 0;

    void add(double ms, ULONGLONG now) {
        if (!since) since = now;
        slowest = std::max(slowest, ms), total += ms, frames++;
        if (now - since < 60000) return;
        if (slowest > kSlowTickMs)
            logf("frame: the plugin's slowest frame of the last minute took %.1f ms (mean %.2f ms over %u frames)", slowest,
                 total / frames, frames);
        *this = TickCost();
        since = now;
    }
};

double nowMs() {
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return 1000.0 * static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
}

// The body of the NPC (actor.h) needs natives this game build may lack: each feature is on only when its natives are all there
// and the ini does not switch it off.
void setupActor() {
    auto all = [](std::initializer_list<uint64_t> ids, const char* what) {
        bool ok = true;
        for (uint64_t id : ids)
            if (!nativeExists(id)) {
                logf("native %016llx (%s) is not in this game build", static_cast<unsigned long long>(id), what);
                ok = false;
            }
        return ok;
    };
    actor::Settings& a = actor::g_settings;
    a.acts = g_llmCfg.acts && all({N::CLEAR_PED_TASKS, N::TASK_TURN_PED_TO_FACE_ENTITY, N::TASK_STAND_STILL, N::TASK_WALK_AWAY,
                                   N::TASK_FLEE_PED, N::TASK_COMBAT_PED, N::TASK_HANDS_UP, N::TASK_FOLLOW_TO_OFFSET_OF_ENTITY,
                                   N::TASK_WANDER_STANDARD, N::TASK_USE_NEAREST_SCENARIO_TO_COORD, N::SET_PED_KEEP_TASK,
                                   N::IS_PED_FACING_PED, N::IS_PED_WALKING, N::IS_PED_RUNNING}, "acts");
    const bool voice = all({N::SET_PED_VOICE_VOLUME, N::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, N::IS_ANY_SPEECH_PLAYING}, "voice");
    a.hush = g_llmCfg.hush && voice;
    a.lipSync = g_llmCfg.lipSync && voice;
    a.positional = g_llmCfg.positional && all({N::GET_FINAL_RENDERED_CAM_ROT, N::GET_ENTITY_HEADING}, "placement");
    a.liveContext = g_llmCfg.liveContext &&
                    all({N::IS_PED_USING_ANY_SCENARIO, N::GET_SCENARIO_TYPE_PED_IS_USING, N::IS_PED_RUNNING_MOBILE_PHONE_TASK,
                         N::IS_PED_SPRINTING, N::IS_PED_STILL, N::IS_PED_IN_COMBAT, N::IS_PED_FLEEING, N::IS_PED_RAGDOLL,
                         N::IS_PED_SWIMMING, N::IS_PED_DUCKING, N::IS_PED_SHOOTING, N::IS_PED_DRUNK,
                         N::IS_PLAYER_FREE_AIMING_AT_ENTITY, N::GET_PLAYER_WANTED_LEVEL, N::GET_PED_NEARBY_PEDS,
                         N::GET_PED_NEARBY_VEHICLES, N::GET_NEXT_WEATHER_TYPE_HASH_NAME, N::GET_PREV_WEATHER_TYPE_HASH_NAME},
                        "live context");
    scene::g_interiorNames = g_llmCfg.interiorNames;
    const bool quiet = all({N::STOP_PED_SPEAKING, N::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, N::IS_ENTITY_A_MISSION_ENTITY,
                            N::GET_PED_NEARBY_PEDS, N::IS_PED_IN_COMBAT, N::IS_PED_FLEEING}, "quiet bystanders");
    a.quietRadius = quiet && voice ? static_cast<float>(g_llmCfg.quietRadius) : 0.f;
    logf("actor: acts %s, mouth %s, hush %s, positional voice %s, live context %s, quiet radius %d m", a.acts ? "on" : "off",
         a.lipSync ? "on" : "off", a.hush ? "on" : "off", a.positional ? "on" : "off", a.liveContext ? "on" : "off",
         static_cast<int>(a.quietRadius));
}

// Another copy of the plugin holds the game (instance.h): this one says so once and its script ends.
void standAside(const char* when) {
    g_aside = true;
    logf("another copy of Voice City runs in this game (%s; this one is %s)%s: this one stands aside. %s", instance::holder().c_str(),
         g_rank == instance::kViceHookCopy ? "a copy ViceHook made" : "loaded in place", when,
         g_rank == instance::kInPlace ? "The game's mod loader loads the .asi itself as well as ViceHook: with larp-more-better, set "
                                        "LARP_PLUGIN_HOST=ViceHook.dll so it leaves .asi plugins to ViceHook (docs/troubleshooting.md)."
                                      : "");
}

void scriptMain() {
    if (!instance::live(g_module)) return standAside("");
#ifdef VOICECITY_VERSION
    logf("Voice City started (version %s, ViceHook %06x, game build %u)", VOICECITY_VERSION, getHookVersion(), getGameVersion());
#else
    logf("Voice City started (ViceHook %06x, game build %u)", getHookVersion(), getGameVersion());
#endif
    const uint64_t used[] = {N::PLAY_PED_AMBIENT_SPEECH_NATIVE, N::SET_PLAYER_ACTION_PROMPT_LABEL,
                             N::ADD_INTERACTION_OPTION_FLAG, N::GRANT_INTERACTION, N::IS_INTERACTION_READY,
                             N::IS_INTERACTION_INACTIVE, N::IS_INTERACTION_DISABLED,
                             N::HAS_INTERACTION_TASK_STARTED, N::GET_HAS_INTERACTION_BEEN_COMPLETED,
                             N::GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION, N::GET_LOCAL_PLAYER_HOLD_INTERACTION_PROGRESS,
                             N::GET_LOCAL_PLAYER_INTERACTION_ACTIVE, N::DOES_CONTEXT_EXIST_FOR_THIS_PED,
                             N::GET_CLOSEST_PED, N::GET_ENTITY_COORDS, N::GET_ENTITY_FORWARD_VECTOR,
                             N::IS_PED_ON_FOOT, N::IS_PED_HUMAN, N::IS_PED_DEAD_OR_DYING,
                             N::DISABLE_PED_AMBIENT_INTERACTIONS, N::REGISTER_INTERACTION_GROUP,
                             N::UNREGISTER_INTERACTION_GROUP, N::IS_INTERACTION_GROUP_VALID,
                             N::GET_PLAYER_GROUP_OPTION_BY_NAME, N::ADD_INTERACTION_GROUP_FLAG, N::IS_PED_MALE};
    for (uint64_t id : used)
        if (!nativeExists(id)) {
            logf("native %016llx is not in this game build", static_cast<unsigned long long>(id));
            g_nativesOk = false;
        }
    srand(static_cast<unsigned>(GetTickCount64()));
    loadLlmConfig();
    setupActor();
    chronicle::load(g_dir + L"\\VoiceCity.memory.txt");
    if (roster::g_settings.longTerm) roster::load(g_dir + L"\\VoiceCity.roster.jsonl");  // OFF unless long_term_memory=1: no file is read or made
    voices::load();
    ambient::load();  // after voices::load, which reads its settings
    gamelines::start(g_module);  // the game's own subtitles, and its conversations in the log (ViceHook 0.27 or later)
    if (roster::g_settings.longTerm) roster::rekey(voices::speaker);  // records are found by speaker, made from their voice
    characters::load();
    vox::load();
    llm::configure({g_llmCfg.provider.baseUrl, ai::headers(g_llmCfg.provider, g_llmCfg.apiKey)},
                   g_llmCfg.timeoutMs);
    if (!g_llmCfg.apiKey.empty() && llm::inClear(g_llmCfg.provider.baseUrl))
        logf("llm: warning: the API key goes to %s unencrypted (http://), readable on the network between: use https://",
             g_llmCfg.provider.baseUrl.c_str());
    if (trace::runFileIsOurs()) trace::writeRunFile({"# Voice City: no trace running", "untrace"});  // a launch reruns the file
    TickCost cost;
    for (;;) {
        if (!instance::live(g_module)) {  // a better copy was loaded after this one started (ViceHook loaded its plugins late)
            audio::shutdown();
            return standAside(", loaded after this one had started");
        }
        const double t0 = nowMs();
        tick();
        cost.add(nowMs() - t0, GetTickCount64());
        WAIT(0);
    }
}

// Key presses ask the script fiber for something (no natives here: this runs on the script thread but outside the
// fiber). U is push to talk, held; it counts only while an NPC is locked on (tick). O starts a trace. Both are keys the loader
// maps to nothing.
void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (g_aside) return;
    if (key == kTalkKey) {
        g_keyTalk = !isUp;
        return;
    }
    if (isUp || wasDown) return;
    if (key == 'O') g_wantTrace = true;
}

// ViceHook's reload (Insert, the console's `reload`) runs this on the script thread just before it frees this copy and
// loads the next (instance.h): the claim goes first, so the next copy runs; then our threads are told to stop. Each holds
// the DLL until it returns (std::thread, instance.h), so it is unmapped once none runs our code. It can't wait: it only asks.
void onUnload() {
    if (instance::live(g_module)) logf("ViceHook is reloading the plugins: this copy lets the next one run");
    instance::release(g_module);
    audio::shutdown();
    ambient::shutdown();
    llm::shutdown();
}

// unloadHandlerRegister came with ViceHook 0.10.0: looked up, so an older one still loads the plugin.
void registerUnload(HMODULE module) {
    using UnloadHandlerRegisterFn = void (*)(HMODULE, void (*)());
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    auto reg = vh ? reinterpret_cast<UnloadHandlerRegisterFn>(GetProcAddress(vh, "unloadHandlerRegister")) : nullptr;
    if (reg) reg(module, onUnload);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(module, path, MAX_PATH);  // ViceHook answers with the mods folder path
        g_dir = path;
        g_dir.resize(g_dir.find_last_of(L"\\/"));
        const migrate::Result moved = migrate::legacyFiles(g_dir);  // before anything is read: the files of the old names (ViceVersa.*, SpeechWatch.*) become ours
        g_log = _wfsopen((g_dir + L"\\VoiceCity.log").c_str(), L"a", _SH_DENYNO);
        g_module = module;
        g_rank = instance::isViceHookCopy(module) ? instance::kViceHookCopy : instance::kInPlace;
        const unsigned load = instance::viceHookLoad(module);
        instance::claim(module, g_rank, load);
        if (g_rank == instance::kViceHookCopy) logf("---- Voice City loaded (a copy ViceHook made, at its load %u)", load);
        else logf("---- Voice City loaded (in place)");
        for (const std::string& m : moved.moved) logf("migrated from the old name: %s", m.c_str());
        for (const std::string& m : moved.kept) logf("old file left alone: %s", m.c_str());
        for (const std::string& name : moved.oldPlugins)
            logf("WARNING: the old plugin %s is still in this folder: delete it (scripts/migrate-from-old-name.ps1 retires it).", name.c_str());
        loadNames();
        loadTrace();
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        registerUnload(module);
    } else if (reason == DLL_PROCESS_DETACH) {
        // After a reload this may come late, on the last of our threads to return (instance.h): what it does is safe
        // from any thread, and the claim it would give up went in onUnload already.
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
        instance::release(module);
        audio::shutdown();
        ambient::shutdown();
        llm::shutdown();
        convlog::close();
        if (g_log) fclose(g_log), g_log = nullptr;
    }
    return TRUE;
}
