// The conversation log: ViceVersa.conversations.jsonl, one JSON object a line, one line per event of a conversation with an NPC
// (a scene starts, a turn is played, an act is done or refused, the scene ends). It is for reading what happened during or after a
// run: who the NPC was and where, what you said, what it answered and how, how long the model took, what it decided to do. The
// readable form is tools\conversations.py. It does not replace ViceVersa.log (the engine's own account) or ViceVersa.dialogue.txt
// (one line a turn). Nothing here calls the game.
#pragma once

#include <string>
#include <vector>

namespace convlog {

// One event, built field by field. Fields keep the order they are added in.
class Event {
public:
    explicit Event(const char* type);
    Event& str(const char* key, const std::string& value);
    Event& num(const char* key, long long value);
    Event& real(const char* key, double value);
    Event& flag(const char* key, bool value);
    Event& list(const char* key, const std::vector<std::string>& values);
    // The line, with its time and the session it belongs to ("2026-12-15T19:20:11.123", "20261215-192011").
    std::string json(const std::string& time, const std::string& session) const;

private:
    std::string type_, body_;
};

// Opens the log at `path` (appending) for this session; an empty path turns it off. Writes a "session" event.
void open(const std::wstring& path, const std::string& gameVersionNote);
bool on();
// Writes the event now (does nothing while the log is off).
void write(const Event& e);
// A scene number, new for each conversation (a scene ends when the LT menu leaves the NPC, a quiet while, or the NPC goes).
int nextScene();

}  // namespace convlog
