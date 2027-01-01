// The NPC as a body in the game while you talk to it: it stops and faces you, its own chatter is hushed so it does not talk
// over its answer, the mouth can move while the voice server's words play (a line of its own, with its voice at volume 0:
// the game plays the line's visemes and face; off by default, as in play the game still plays that line aloud under our
// words, so SET_PED_VOICE_VOLUME does not mute), the voice comes from where it stands (pan and gain), and what the model
// decides it does (walks off, runs, fights, follows, puts its hands up) is done with the game's tasks. It also remembers what
// it was doing before you spoke and what has changed since, for the model (live.h).
//
// With quiet_radius the people around you neither speak nor react on their own while a scene lasts (bystanders.h).
//
// A scene is a "stage": it starts when you press the talk button on an NPC (observe, begin) and ends when the conversation
// does (end), or after a quiet while. Scripted NPCs (a mission's, a story character) are never given tasks: only their voice
// is handled. Everything here is called from the script fiber. The switches are in VoiceCity.llm.ini (acts, lipsync,
// hush, positional, live_context).
#pragma once

#include <windows.h>

#include <string>

#include "game.h"
#include "npc.h"

namespace actor {

struct Settings {
    bool acts = true;          // the model's act is carried out (and the NPC stops and faces you)
    bool lipSync = false;      // a line of its own plays, voice turned down, while our voice does (heard: off by default)
    bool hush = true;          // its own chatter is silent while the scene lasts
    bool positional = true;    // the voice is panned and attenuated by where the NPC stands
    bool liveContext = true;   // the model is told what it is doing and what changes
    float quietRadius = 0;     // quiet_radius: metres around you where bystanders are silent while a scene lasts; 0: off
};
inline Settings g_settings;

// The state before the NPC is touched: reads what it is doing, now, and adds that to the model's picture of the scene.
// Called when a mind is made (the talk button), before begin().
void observe(npc::Watch& w, ULONGLONG now);
// You are talking to it: face you (unless it sits, is in a car, or is scripted), hush it. Safe to call again.
void begin(npc::Watch& w, ULONGLONG now);
// A turn is happening: the scene is alive.
void touch(const Entity& e, ULONGLONG now);
// The scene is over: the voice is given back, the NPC goes on with what it was doing (unless it left or follows you).
void end(const Entity& e);

// What changed around the pair since the model was last told, as "[Now: ...] " (empty when nothing did).
std::string news(npc::Watch& w);

// Does what the model decided (stay, walk_away, flee, fight, follow, stop_following, hands_up). Returns the act actually
// carried out ("stay" when it was refused by the guards), with the reason in `why`.
std::string perform(npc::Watch& w, const std::string& act, const std::string& mood, ULONGLONG now, std::string& why);

// The next recorded line the NPC says is heard at full volume for `ms`: it is the answer itself. `first`: what it says now is
// stopped (call before asking for the line); false only corrects the length once the line's own is known.
void loud(const Entity& e, ULONGLONG ms, ULONGLONG now, bool first = true);

// The free words of turn `turn` are about to play: the silent line of its own under them (its face and arms move as that line goes)
// is `face`, the line the model chose for how the words sound, else a line whose tone fits `mood` (dlg::toneFit). A line that does
// not fit the mood is never played under the words: a still mouth is better than an insult's gestures under a kind word.
void setFace(const Entity& e, const std::string& face, const std::string& mood, int turn);

// A scene is on with this NPC (its own chatter is not what it "said before you spoke": the silent lines of its mouth would pollute that).
bool inScene(const Entity& e);
// A bystander kept quiet now (quiet_radius): what it starts to say is cut off at once, so it is not a line it said.
bool quieted(const Entity& e);
// Every frame: facing, hush, lip sync, placement.
void tick(ULONGLONG now);

// What happened in this scene that people hear of ("a man pulled a pistol on a passer-by"), once; "" when nothing did.
std::string incident(const Entity& e, bool youMale);
// What the NPC did that the next scene should know ("It ran from you 3 minutes ago"), from its memory.
std::string lastActNote(const Entity& e, ULONGLONG now);

}  // namespace actor
