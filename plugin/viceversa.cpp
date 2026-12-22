// Vice Versa: a ViceHook plugin for street-NPC conversations. You talk to the NPC you face by holding Y and speaking; a language model decides what it answers, in its own voice, and the replies you can go on with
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
// The modules:
//   text.h      the game's string hash, and the shape of a line's name
//   game.h      the natives, and the two shapes results are read into
//   targets.*   which NPC the game names as your target
//   npc.*       the watched NPCs, their speech
//   speech.*    which contexts a voice has, and how a line is asked for
//   choices.*   the dialogue's states, lines and replies (the fallback when the model is silent)
//   ltmenu.*    the LT menu's group and slots; whether the game's menu has a Y option
//   characters.*, names.h  Jason, Lucia and other story voices; names repaired in what the recogniser heard
//   mind.*      what the model knows of an NPC and of you
//   model.*     the requests to the model, and the answers
//   turn.*      a dialogue turn: what you said or picked, then the NPC's answer
//   vox.*       the microphone and the voice server
//   subtitle.*  the subtitles (the game's own renderer when ViceHook has it)
//   ambient.*   the words of what passers-by say by themselves, as subtitles and for the model
//   gamelines.* the words of the game's own conversations (its subtitles), given to their speakers, for the model
//   trace.*     ViceConsole.run, for a trace
// Names of speech contexts come from ViceVersa.names.txt beside the plugin, when there is one. Log: ViceVersa.log.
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
#include "roster.h"
#include "choices.h"
#include "config.h"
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

void tick() {
    ULONGLONG now = GetTickCount64();
    Ped me = vh::invoke<Ped>(N::PLAYER_PED_ID);
    if (!me.valid()) return;
    g_me = me;
    static Entity youFor;  // you, for the model and for the words of your lines (the protagonist's voice), once per character
    if (me != youFor) {
        youFor = me;
        mind::makeYou(me);
    }
    VhPad pad;
    const bool havePad = getPadState(&pad);
    int player = vh::invoke<int>(N::GET_PLAYER_INDEX);

    // A hot reload (Insert) in the middle of a scene leaves its NPC with its voice at volume 0: the first frame gives every ped nearby its
    // voice back (what the previous run's actor.cpp would have done at the end of the scene).
    static bool voicesGiven;
    if (!voicesGiven && actor::g_settings.hush) {
        voicesGiven = true;
        int n = 0;
        for (const Entity& e : live::nearbyPeds(me))
            if (exists(e)) vh::invoke<void>(N::SET_PED_VOICE_VOLUME, e, 1.0f), n++;
        logf("actor: %d peds nearby have their voices at full volume", n);
    }

    // What each source named last, and the NPC one most recently named.
    static Entity lastSource[targets::Sources::kCount];
    targets::Sources s = targets::readSources(player);
    // The NPC in front counts once it has stayed a moment, so walking through a crowd doesn't watch everyone.
    static Entity candidate;
    static ULONGLONG candidateSince;
    Entity front = targets::inFront(me);
    if (front != candidate) candidate = front, candidateSince = now;
    s.e[targets::kNearSource] = now - candidateSince >= targets::kNearSettleMs ? candidate : lastSource[targets::kNearSource];
    for (int i = 0; i < targets::Sources::kCount; i++) {
        Entity e = s.e[i];
        bool ped = e.valid() && e != me && exists(e) && vh::invoke<bool>(N::IS_ENTITY_A_PED, e);
        if (!ped) e = Entity();
        if (e.valid()) watch(e, targets::kSourceNames[i], now);
        lastSource[i] = e;
    }
    const Entity locked = lastSource[targets::kLockSource];
    const Entity want = locked.valid() ? locked : lastSource[targets::kNearSource];

    // The conversation ends when you stop facing its NPC for a while: its memory is written, and the LT menu (which only
    // exists during a conversation) goes, so the game's own menu comes back.
    static Entity sceneSeen;
    static ULONGLONG facedAt;
    if (turn::g_sceneNpc != sceneSeen) sceneSeen = turn::g_sceneNpc, facedAt = now;
    if (turn::g_sceneNpc.valid()) {
        if (want == turn::g_sceneNpc) facedAt = now;
        if (!exists(turn::g_sceneNpc) || now - facedAt > turn::kSceneKeepMs) {
            mind::endScene(turn::g_sceneNpc);
            if (lt::g_lt.npc == turn::g_sceneNpc) lt::dropLt();
            turn::g_sceneNpc = Entity();
        }
    }
    if (lt::g_lt.npc.valid() && !exists(lt::g_lt.npc)) lt::dropLt();

    // Push to talk: Y held with LT held on a locked-on NPC (U on a keyboard with the lock), unless the menu on screen is a game's
    // own that already has an option on Y (a story character's): then Y is that option's. LT is a trigger (analog: past a third
    // of the way is held).
    static bool talking;
    static Entity talkTarget;  // who the last recording was for: its answer comes after the button is up
    // Talking starts only with LT held on a locked-on NPC (Y with LT up is the game's, or nothing; U on a keyboard needs the lock
    // only). Once started it lasts until the button is up, even if the lock or LT slips meanwhile.
    const bool yHeld = havePad && (pad.buttons & kPadY) != 0;
    const bool menuUp = havePad && pad.leftTrigger > kTriggerHeld;
    // The keyboard's talk key is held to the same rule as Y: when the game's menu on screen has an option on Y, the listener stays off.
    const bool keyHeld = g_keyTalk.load() && (talking || !lt::yOnMenu(now));
    const Entity target = talking ? talkTarget : locked;
    bool yTalk = yHeld && (talking || (locked.valid() && menuUp));
    if (yTalk && !talking && lt::yOnMenu(now)) yTalk = false;  // the game's menu on screen has an option on Y: Y is its
    const bool wantTalk = target.valid() && (yTalk || keyHeld);
    static bool yWas;  // one line per press of Y: what it found, so a press that does nothing says why
    if (yHeld && !yWas)
        logf("Y pressed: %s%s", !locked.valid() ? "no NPC locked on (nothing done)" : !menuUp ? "LT not held (nothing done)" : (wantTalk ? "talking" : "left to the game's menu (it has an option on Y)"),
             menuUp ? ", LT held" : "");
    yWas = yHeld;
    if (wantTalk != talking) {
        talking = wantTalk;
        if (wantTalk) {
            talkTarget = target;
            if (Watch* w = find(target)) {  // its persona (and so its name) is made now, for the hint and for repairing what is heard
                mind::ensureMind(*w, now);
                actor::begin(*w, now);  // it stops, faces you and is hushed (what it was doing was read in ensureMind)
                vox::setHint(characters::hint(npc::nameOf(w->e)));
            }
            vox::talkDown();
        } else {
            vox::talkUp();
        }
    }

    // Forget NPCs that are gone or long untargeted.
    for (size_t i = 0; i < g_watched.size();) {
        Watch& w = g_watched[i];
        if (!exists(w.e) || now - w.seen > kForgetMs) {
            mind::endScene(w.e);
            g_watched.erase(g_watched.begin() + static_cast<long>(i));
        } else {
            i++;
        }
    }
    // NPCs that no longer exist lose their memories.
    static ULONGLONG nextSweep;
    if (now >= nextSweep) {
        nextSweep = now + 10000;
        g_memories.erase(std::remove_if(g_memories.begin(), g_memories.end(),
                                        [](const Memory& m) { return !exists(m.e); }),
                         g_memories.end());
    }
    if (!turn::g_turn.active) model::drainModel();  // late answers

    if (int slot = lt::pollLt(now); slot >= 0) {
        if (Watch* menuNpc = find(lt::g_lt.npc)) turn::choose(*menuNpc, slot, now);
    }
    turn::stepTurn(now);
    if (g_wantTrace) {
        g_wantTrace = false;
        trace::startTrace("trace key", now);
    }

    static Speech mySpeech;  // what your character is saying (the log of contexts is not kept any more)
    speechOf(me, mySpeech, "You");
    // What a watched ped says on its own, before a scene: its mouth's silent lines in a scene are not what it said. A mission's
    // lines are a conversation of the game's (their words are not known to the mod): that it had one is kept, for the model.
    static const bool convKnown = nativeExists(N::IS_PED_IN_ANY_CONVERSATION);
    for (auto& w : g_watched) {
        const bool own = !actor::inScene(w.e);
        speechOf(w.e, w.speech, "", own ? &w.heard : nullptr);
        if (own && convKnown && exists(w.e) && vh::invoke<bool>(N::IS_PED_IN_ANY_CONVERSATION, w.e, false)) w.gameTalkAt = now;
    }

    respawn::tick(now);  // OFF unless long_term_memory=1 and respawn_npcs=1
    approach::tick(now);  // OFF unless speak_first=1 or arrival=1: an NPC that knows you speaks first, a respawned one walks up
    {  // reflection=1: the model folds old notes while nothing else is going on
        static ULONGLONG lastBusy;
        if (turn::g_turn.active || turn::g_sceneNpc.valid() || talking || vox::talking() || vox::speaking() || !lastBusy) lastBusy = now;
        const bool quiet = now - lastBusy > static_cast<ULONGLONG>(reflect::g_settings.idleSeconds) * 1000;
        reflect::tick(now, quiet && g_llmOn && now >= model::g_llmDownUntil, g_llmCfg.provider, g_llmCfg.apiKey, mind::g_you.name, g_llmCfg.timeoutMs);
    }
    actor::tick(now);  // facing, hush, mouth and where the voice comes from: before the audio of this frame starts
    vox::tick(now);
    for (vox::Heard h; vox::takeHeard(h);) {  // you spoke: the NPC you face answers
        Watch* answerer = find(talkTarget);
        if (!answerer) answerer = find(want);
        if (answerer && exists(answerer->e)) {
            // The recogniser writes an unusual name as the nearest word it knows ("Lucira"): repair the names that matter here.
            std::string fixed, swaps;
            fixed = names::correct(h.text, characters::vocabulary(npc::nameOf(answerer->e)), &swaps);
            if (!swaps.empty()) logf("voice: names repaired in \"%s\": %s", h.text.c_str(), swaps.c_str());
            turn::spoke(*answerer, fixed, now);
        } else {
            logf("voice: heard \"%s\", nobody to answer", h.text.c_str());
        }
    }
    if (std::string problem = vox::takeProblem(); !problem.empty()) logf("voice: %s", problem.c_str());
    remote::poll(now);
    gamelines::tick(me, now);  // the game's own subtitles taken since the last frame, given to their speakers
    ambient::tick(me, now);  // the words of what passers-by say by themselves
    subtitle::draw(now);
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
    logf("actor: acts %s, mouth %s, hush %s, positional voice %s, live context %s", a.acts ? "on" : "off", a.lipSync ? "on" : "off",
         a.hush ? "on" : "off", a.positional ? "on" : "off", a.liveContext ? "on" : "off");
}

// Another copy of the plugin holds the game (instance.h): this one says so once and its script ends.
void standAside(const char* when) {
    g_aside = true;
    logf("another copy of Vice Versa runs in this game (%s; this one is %s)%s: this one stands aside. %s", instance::holder().c_str(),
         g_rank == instance::kViceHookCopy ? "a copy ViceHook made" : "loaded in place", when,
         g_rank == instance::kInPlace ? "The game's mod loader loads the .asi itself as well as ViceHook: with larp-more-better, set "
                                        "LARP_PLUGIN_HOST=ViceHook.dll so it leaves .asi plugins to ViceHook (docs/troubleshooting.md)."
                                      : "");
}

void scriptMain() {
    if (!instance::live(g_module)) return standAside("");
#ifdef VICEVERSA_VERSION
    logf("Vice Versa started (version %s, ViceHook %06x, game build %u)", VICEVERSA_VERSION, getHookVersion(), getGameVersion());
#else
    logf("Vice Versa started (ViceHook %06x, game build %u)", getHookVersion(), getGameVersion());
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
    chronicle::load(g_dir + L"\\ViceVersa.memory.txt");
    if (roster::g_settings.longTerm) roster::load(g_dir + L"\\ViceVersa.roster.jsonl");  // OFF unless long_term_memory=1: no file is read or made
    voices::load();
    ambient::load();  // after voices::load, which reads its settings
    gamelines::start(g_module);  // the game's own subtitles, and its conversations in the log (ViceHook 0.27 or later)
    if (roster::g_settings.longTerm) roster::rekey(voices::speaker);  // records are found by speaker, made from their voice
    characters::load();
    vox::load();
    llm::configure({g_llmCfg.provider.baseUrl, ai::headers(g_llmCfg.provider, g_llmCfg.apiKey)},
                   g_llmCfg.timeoutMs);
    if (trace::runFileIsOurs()) trace::writeRunFile({"# Vice Versa: no trace running", "untrace"});  // a launch reruns the file
    for (;;) {
        if (!instance::live(g_module)) {  // a better copy was loaded after this one started (ViceHook loaded its plugins late)
            audio::shutdown();
            return standAside(", loaded after this one had started");
        }
        tick();
        WAIT(0);
    }
}

// Key presses ask the script fiber for something (no natives here: this runs on the script thread but outside the
// fiber). U is push to talk, held; it counts only while an NPC is locked on (tick). O starts a trace. Both are keys the loader
// maps to nothing.
void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (g_aside) return;
    if (key == VK_INSERT && !isUp) audio::shutdown(), ambient::shutdown();  // ViceHook is about to reload: our threads must stop
    if (key == kTalkKey) {
        g_keyTalk = !isUp;
        return;
    }
    if (isUp || wasDown) return;
    if (key == 'O') g_wantTrace = true;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(module, path, MAX_PATH);  // ViceHook answers with the mods folder path
        g_dir = path;
        g_dir.resize(g_dir.find_last_of(L"\\/"));
        const migrate::Result moved = migrate::legacyFiles(g_dir);  // before anything is read: the files of the old name (SpeechWatch.*) become ours
        g_log = _wfsopen((g_dir + L"\\ViceVersa.log").c_str(), L"a", _SH_DENYNO);
        g_module = module;
        g_rank = instance::isViceHookCopy(module) ? instance::kViceHookCopy : instance::kInPlace;
        instance::claim(module, g_rank);
        logf("---- Vice Versa loaded (%s)", g_rank == instance::kViceHookCopy ? "a copy ViceHook made" : "in place");
        for (const std::string& m : moved.moved) logf("migrated from the old name: %s", m.c_str());
        for (const std::string& m : moved.kept) logf("old file left alone: %s", m.c_str());
        if (moved.oldPlugin)
            logf("WARNING: the old plugin SpeechWatch.asi is still in this folder: two copies of the mod would both run. Delete it (scripts/migrate-from-speechwatch.ps1 does).");
        loadNames();
        loadTrace();
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
        instance::release(module);  // a reload's next copy claims the game again
        audio::shutdown();
        ambient::shutdown();
        llm::shutdown();
        if (g_log) fclose(g_log), g_log = nullptr;
    }
    return TRUE;
}
