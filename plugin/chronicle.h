// What outlives a play session: ViceVersa.memory.txt, one fact a line ("<kind><TAB><unix time><TAB><where><TAB><text>").
// Ambient passers-by despawn, so none of them remembers you from one session to the next, and this file does not pretend
// otherwise. It keeps two things instead:
//   - what the story characters (Lucia, Cal...) and you did together: their notes carry over, so the one who was told
//     something yesterday still knows it;
//   - what you did on the street that people hear of (a weapon pulled on a stranger, someone chased off): the next passer-by
//     may have heard a rumour of it, never knowing it was you unless the scene says so.
// Nothing here calls the game.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace chronicle {

// How long an NPC remembers you when you have not spoken to it since: ten minutes, for now (the ini's memory_minutes). Nothing older
// is told to the model: the rumours of the street and a story character's notes alike. The file keeps what it was told for the log.
inline constexpr long long kDefaultWindowSeconds = 600;
void setWindow(long long seconds);
long long window();

// Reads the file (a missing one is an empty memory). `path` is where it is kept and written.
void load(const std::wstring& path);
// "(3 hours ago)"-style wording for an age in seconds: "a moment ago", "2 hours ago", "yesterday", "5 days ago".
std::string ago(long long seconds);

// A fact about the street: where (the street's name, or ""), and what in the third person ("a man pulled a gun on a stranger").
// `x`, `y`: where the player stood (the gossip below spreads from there); `hasPos` false for none.
void noteStreet(const std::string& where, const std::string& text, float x = 0, float y = 0, bool hasPos = false);
// A fact the story character `name` keeps about you: what happened between you.
void noteCharacter(const std::string& name, const std::string& text);

// Up to two rumours for a passer-by standing on `where`: those from the same street always, others by `seed` (a quarter of the time),
// the memory window only (ten minutes), newest first: "Two hours ago, someone pulled a gun on a stranger near Ocean Drive."
std::vector<std::string> rumours(const std::string& where, uint64_t seed, long long now = 0);
// The story character's own notes within the memory window, oldest first, the last `max`: "4 minutes ago: Jason told her about the job."
// `before` (unix time, 0: none): only notes written before it (the scenes of this session are told from the NPC's own memory).
std::vector<std::string> characterNotes(const std::string& name, size_t max = 6, long long now = 0, long long before = 0);

// ---- gossip (gossip=1 in ViceVersa.llm.ini, OFF by default) ---------------------------------------------------------------
// Instead of "the same street always, the others a quarter of the time", a rumour spreads from where it happened: after `age` seconds it
// has reached 25 m + 0.6 m a second of it, up to `radius`. Whoever stands inside has probably heard it (a gossipy one nearly always, a
// far one rarely), and the farther it travelled, the less exact it is: near, the words as they were; further, "people are saying that
// ..."; furthest, only that there was trouble over by that street. The memory window still bounds how old a rumour can be.
struct Gossip {
    bool on = false;
    int radius = 400;  // metres: the farthest a rumour travels
};
inline Gossip g_gossip;
// How far a rumour of this age has travelled, in metres (never more than the radius).
float gossipReach(long long ageSeconds, int radius);
// How exactly the rumour reaches somebody `metres` from where it happened: 0 as it was, 1 hearsay, 2 only the street, -1 not at all.
int gossipTier(float metres, long long ageSeconds, int radius);
// Up to two rumours for a passer-by at (x, y) on `where`: the same arguments as rumours() plus the position (`hasPos`), and whether the
// passer-by is a gossip (hears more). Without the gossip switch this is rumours().
std::vector<std::string> gossipFor(const std::string& where, float x, float y, bool hasPos, bool gossipy, uint64_t seed, long long now = 0);

// For tests: forgets everything in memory (the file is untouched).
void clear();

}  // namespace chronicle
