// The NPCs Voice City watches: what each one is, what it remembers of you, and where its dialogue stands. This
// list is the mod's state: the other modules read it through find().
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "director.h"
#include "game.h"
#include "scene.h"

namespace npc {

// The states the dialogue moves between (choices.cpp has the tables, and which choice leads where).
enum DialogueState { kStart, kFriendly, kWarm, kTense, kHostile, kCalmed, kScared, kStates };

constexpr int kMemoryTypes = 151;       // values of the per-ped player memory enum (read once, when an NPC is first watched)
constexpr ULONGLONG kForgetMs = 90000;  // stop watching an NPC this long after it was last a target
constexpr size_t kMaxWatched = 6;

struct Speech {
    uint32_t playing = 0;
};

struct Watch {
    Entity e;
    int number;
    ULONGLONG seen;  // last time a source named it
    uint32_t personality = 0;  // the ped's personality hash: its voice set follows it
    Speech speech;
    bool male = false;
    uint64_t model = 0;
    uint32_t voice = 0;              // the voice of the index it matched exactly (0: not known): what its persona is keyed by
    bool voiceOtherSex = false;      // every voice it matched is of the other sex: that voice's persona is somebody else's
    uint32_t speaker = 0;            // who its voice is, the same from ped to ped (voices::speaker of `voice`), 0: unknown
    scene::Facts facts;              // the moment it was first watched: clock, group, weapon, in a car, indoors
    std::vector<uint32_t> heard;     // the last few contexts it was heard saying on its own (most recent last)
    ULONGLONG gameTalkAt = 0;        // the last time the game had it in a conversation of its own (a mission's lines), 0: never seen
    std::vector<std::string> prior;  // the game's memories of you when it was first watched (named ones)
    int dstate = kStart;             // dialogue state
    int turns = 0;
    std::unordered_map<uint32_t, int> saidAt;  // dialogue line -> the turn it was said in
    dlg::Mind mind;                            // what the language model knows of it
    bool mindReady = false;
    bool resumed = false;       // this scene goes on from the messages of the last one (mind.cpp)
    bool modelChoices = false;  // the slots carry the model's choices (else the dialogue state's)
    dlg::Answer answer;         // the model's last answer
    std::string sceneChoices;   // the labels chosen in this scene, for its memory
    uint32_t recordId = 0;      // its roster record (roster.h), 0: none (long_term_memory is off, or it is a first meeting)
    bool reunion = false;       // brought back by the mod (respawn.h): the scene starts as a chance meeting
    float sceneX = 0, sceneY = 0, sceneZ = 0;  // where it stood when the scene began (the roster's anchor)
    int sceneTurns0 = 0;        // `turns` at the start of the scene
    int sceneId = 0;            // the conversation's number in VoiceCity.conversations.jsonl (0: none going)
    ULONGLONG sceneStartedAt = 0;
    bool special = false;       // scripted: it has options of its own on the LT menu, which the mod does not replace
    std::string specialWhy;
    std::string saidNote;       // what the scene says of its own lines heard before you spoke, as worded there (mind.cpp)
    std::vector<std::string> saidList;  // and those lines, each as worded in it
};

// Peds this mod made itself (remote `spawn`): scripted by definition, and no sign of options of their own.
inline std::vector<Entity> g_spawned;

// What an NPC keeps between scenes with the model, while it exists (also once no longer watched).
struct Encounter {
    ULONGLONG at;
    std::string choices, mood;  // "Talk, Mock, Provoke"; its mood at the end
    std::string gist;           // the last exchanges in words ("Jason asked for a light; she said no"), "" when none were
    long long wall = 0;         // unix time (the roster's notes are dated by it, so that the session's own are not told twice)
};
struct Memory {
    Entity e;
    std::string persona, mood = "neutral";
    std::vector<Encounter> scenes;
    std::string lastAct;     // what it last did because of the model ("flee", "walk_away"...): the next scene knows
    ULONGLONG lastActAt = 0;
    // The messages of its last scene with the model and when it ended: talked to again soon after (it walked off and you
    // followed), the talk goes on from them (mind.cpp) instead of from a summary.
    std::vector<dlg::Message> talk;
    ULONGLONG talkEndedAt = 0;
    ULONGLONG overheardTo = 0;  // overhear: the newest line said around it that the talk already holds (0: none)
};
constexpr size_t kMaxMemories = 200;

inline std::vector<Watch> g_watched;
inline std::vector<Memory> g_memories;
inline Ped g_me;

Watch* find(const Entity& e);
std::string tag(const Entity& e);
Memory& memoryOf(const Entity& e);
// The roster record (roster.h) a ped is linked to, 0 for none. A ped is linked when the mod brought it back, or when it stands where
// the record was made with the same model and voice.
uint32_t recordIdOf(const Entity& e);
void linkRecord(const Entity& e, uint32_t id);
// True while the ped's voice is playing (a line of its own, ours or the voice server's).
inline bool speaking(const Entity& e) { return vh::invoke<bool>(N::IS_ANY_SPEECH_PLAYING, e); }
// What the NPC is called in subtitles: the first name of its persona ("Ray Castillo, a bartender..." -> "Ray Castillo"), else "".
std::string nameOf(const Entity& e);
// Starts watching e, or notes that a source still names it. Invalidates Watch pointers.
void watch(const Entity& e, const char* source, ULONGLONG now);
// A watched NPC's voice looked at again (a mission gave it a voice of its own: gamelines.cpp). Its persona follows the new
// voice from its next scene.
void revoice(const Entity& e);
void speechOf(const Entity& e, Speech& s, const std::string& who, std::vector<uint32_t>* heard = nullptr);

}  // namespace npc
