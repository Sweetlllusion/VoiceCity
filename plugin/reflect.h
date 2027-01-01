// Reflection (reflection=1 in VoiceCity.llm.ini, OFF by default; needs long_term_memory=1): when an NPC's record holds many notes,
// the model folds the older ones into a single short summary note, instead of the oldest simply being dropped when the record is full
// (roster.h). It runs in the background, only while nothing else is going on (no scene, no turn, no microphone, a quiet half minute),
// on a request channel of its own so that it can never replace a turn's request in the language model's queue; the server has one slot,
// so a request in flight at the moment you speak delays that turn by a second or two, which is why it waits for quiet.
//
// Everything but the request itself is plain text work and is tested offline (llmtest, with its mock server).
#pragma once

#include <windows.h>

#include <string>

#include "provider.h"
#include "roster.h"

namespace reflect {

struct Settings {
    bool on = false;
    int minNotes = 7;       // a record with at least this many notes is a candidate
    int keepNewest = 3;     // the newest notes are kept as they are; the older ones are folded
    int idleSeconds = 45;   // nothing going on for this long before a request is sent
    int maxTokens = 140;    // the summary's length
};
inline Settings g_settings;

// Does this record have enough to fold? (notes >= minNotes, and at least three older than the newest keepNewest.)
bool wants(const roster::Record& r);
// The request: the system prompt, and the user message listing the notes that would be folded (oldest first, with their ages).
std::string systemPrompt();
std::string userPrompt(const roster::Record& r, const std::string& you, long long now);
// The model's reply as a note's text: one paragraph, no markdown or quotes, at most ~400 characters ("" when it is unusable).
std::string clean(const std::string& reply);
// Replaces the notes older than the newest keepNewest with one note holding `summary` (weight 3, dated by the newest it replaces).
// False when there is nothing to fold or the summary is empty.
bool apply(roster::Record& r, const std::string& summary);

// Every frame (cheap when nothing is to be done): sends a request when `idle` and a record wants one, and applies a finished one.
// `provider` and `apiKey` are the ones the dialogue uses; `you` is the player's name; `timeoutMs` bounds the request.
void tick(ULONGLONG now, bool idle, const ai::Provider& provider, const std::string& apiKey, const std::string& you, int timeoutMs);
// How many summaries were made since the plugin started (for the log and tests).
int made();
// A request is on its way.
bool pending();

}  // namespace reflect
