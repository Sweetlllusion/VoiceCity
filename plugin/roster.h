// The roster: what outlives a session, per NPC. Two features that are written but OFF (both default 0 in VoiceCity.llm.ini):
//
//   long_term_memory=1   every NPC you finish a scene with gets a record in VoiceCity.roster.jsonl: who it is (model, voice,
//                        persona), where you met it, dated notes of what passed between you and how it felt. The next scene
//                        with that NPC tells the model, with the age of each note ("3 days ago...").
//   respawn_npcs=1       an NPC you spoke to for a long time (respawn_min_talk_seconds and respawn_min_turns) may be brought back
//                        later by the mod, out of sight, at a place that suits it, and then meets you as someone you know.
//
// The game gives an ambient ped no identity that survives its despawn, so a record can be matched to a ped in only two ways:
// the ped is one this mod spawned from the record (the sure way), or it stands within a few metres of where the record was
// made with the same model and the same voice (a shopkeeper, a bartender at his bar). Nothing else is guessed: a stranger is
// never taken for someone you know.
//
// Everything in this header is plain data and arithmetic (no game calls), so it is tested offline (llmtest). The game side is
// respawn.h. With both switches off nothing here reads or writes a file.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace roster {

struct Settings {
    bool longTerm = false;          // records are kept and told to the model
    bool respawn = false;           // a long interaction may bring the NPC back (needs longTerm)
    int minTalkSeconds = 120;       // a "long interaction": at least this long in all...
    int minTurns = 8;               // ...and at least this many turns
    int minAbsenceMinutes = 20;     // it is not brought back before this long after you last saw it (nor twice this close)
    int intervalMinutes = 5;        // how often the mod considers a respawn
    int chancePercent = 20;         // the chance, at each consideration, that one is brought back
    int maxRespawns = 3;            // per NPC
    int minDistance = 50, maxDistance = 220;  // metres from you: out of sight, and not so far you never meet it
    int matchRadius = 6;            // metres: how close to where it was met a ped must stand to be taken for the same one
    size_t maxNotes = 10;           // per record
    size_t maxRecords = 400;
    size_t maxSpots = 600;
};
inline Settings g_settings;

struct Note {
    long long at = 0;  // unix time
    std::string text;  // "Jason asked for a light and she said no. She ended amused."
    int weight = 1;    // what is dropped last when a record is full: 1 ordinary, 3 something that mattered (it ran, it fought)
};

struct Anchor {
    bool set = false;
    float x = 0, y = 0, z = 0;
    int hour = 12;
    bool indoors = false;
    std::string street, place;
};

struct Record {
    uint32_t id = 0;
    long long created = 0, lastSeen = 0, lastRespawn = 0;
    uint64_t model = 0;
    uint32_t speaker = 0, voice = 0;  // who the voice is, the key match() uses (voices::speaker); the voice identify() gave
    bool male = false;
    std::string persona, mood = "neutral";
    int scenes = 0, turns = 0, respawns = 0;
    long long talkSeconds = 0;
    std::vector<std::string> tags;  // "friendly", "fled", "fought", "scared"...
    Anchor anchor;                  // where it was last met
    std::vector<Note> notes;        // oldest first
    bool outInWorld = false;        // (not saved) a respawned ped of this record exists now
};

// A place where an ordinary person was seen standing outdoors: where a respawn may put someone.
struct Spot {
    float x = 0, y = 0, z = 0;
    int hour = 12;  // the hour it was seen
    bool indoors = false;
    std::string street, place;
    long long at = 0;
};

// What a scene gave: the roster's input at its end.
struct SceneSummary {
    long long now = 0;
    int turns = 0;
    long long seconds = 0;
    std::string gist, mood, act, you;  // the last act the NPC did because of the model ("flee"...), "" for none
    bool male = false;
    Anchor where;
};

// ---- the file ---------------------------------------------------------------------------------------------------------
// Reads the file (a missing one is an empty roster) and remembers where to write it. An empty path keeps everything in memory.
void load(const std::wstring& path);
// Writes everything, all or nothing (textfile::writeFile). False when it could not: the file keeps what it had. Does
// nothing without a path.
bool save();
void clear();  // for tests: forgets everything in memory (the file is untouched)

// ---- records -------------------------------------------------------------------------------------------------------------
const std::vector<Record>& records();
Record* find(uint32_t id);
// A new record for an NPC (an id no record has had).
Record& open(uint64_t model, uint32_t speaker, uint32_t voice, bool male, const std::string& persona, long long now);
// Every record's speaker made again from its voice (voices::speaker, once the voice index is loaded): the files written
// before it hold the number GET_AMBIENT_VOICE_NAME_HASH gave in that field, which never named anyone (natives.h).
void rekey(uint32_t (*speakerOf)(uint32_t voice));
// Whether a record could be found for a ped of this model standing at (x, y, z): match() but for the speaker, which costs
// the ped's voice to know (a look first, before asking the game for it).
bool anyNear(uint64_t model, float x, float y, float z);
// The record of a ped standing at (x, y, z) with this model and speaker, if one was made within matchRadius of there and is not
// already out in the world as a respawned ped; 0 when none. Both model and speaker must be known (non-zero) and equal.
uint32_t match(uint64_t model, uint32_t speaker, float x, float y, float z);
// A scene ended: the stats, the mood, the tags, the anchor, and a dated note (what happened, how it ended); the oldest and lightest
// notes go when there are more than maxNotes.
void closeScene(Record& r, const SceneSummary& s);
void markOut(uint32_t id, bool out);

// What the model is told of this NPC from before: a line on how well you know each other, then the notes with their ages
// ("3 days ago, ..."). A note whose time is within 2 seconds of one of `known` is left out (the session's own memory has it).
std::vector<std::string> memoryLines(const Record& r, long long now, const std::string& you, const std::vector<long long>& known);
// "You have talked with her 5 times over 3 days, about 11 minutes in all." (what is known of how it stands), "" for a first meeting.
std::string relationship(const Record& r, long long now, const std::string& you, bool male);
// For an NPC brought back by the mod: "It is a chance meeting: you last saw each other 2 days ago on Ocean Drive; this is Collins Ave."
std::string reunionLine(const Record& r, long long now, const std::string& street);
// "2 days ago", "40 minutes ago" (chronicle::ago's wording, kept here so this file stands alone).
std::string ago(long long seconds);

// ---- respawn ----------------------------------------------------------------------------------------------------------------
// 0: this record is not to be brought back (too short a talk, too soon, out already, too many returns, not enough to go on);
// else a weight: how much more likely than an ordinary one (a friendly long talk counts for more than a tense one).
double respawnWeight(const Record& r, long long now);
// One record drawn among those with a weight, at random from `seed`; 0 when none qualifies.
uint32_t pickRecord(long long now, uint64_t seed);

const std::vector<Spot>& spots();
// Remembers a place outdoors where a person was seen (a spot within 8 m, seen within 2 hours of the same hour, is refreshed instead).
void noteSpot(const Spot& s);
// Where `r` could be put: an outdoors spot between minDistance and maxDistance of the player at (px, py, pz), measured on the
// ground (the height is not compared), not `blocked` (the game side says it is in view), preferring the record's own street and
// neighbourhood, an hour its kind of person is about, and the hour the spot was seen at. -1 when there is none.
int pickSpot(const Record& r, float px, float py, float pz, int hour, uint64_t seed, const std::function<bool(const Spot&)>& blocked);
// The hours (from, to; may wrap midnight) a kind of person is about, from their persona's words ("a bartender" -> evening to dawn);
// from == to when the persona says nothing.
void hoursOf(const std::string& persona, int& from, int& to);

}  // namespace roster
