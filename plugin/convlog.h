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
    // A value that is JSON already (a request body the mod built), put in as it is; text that is not an object or an array is
    // written as a string instead, so the line stays valid JSON.
    Event& raw(const char* key, const std::string& json);
    // The line, with its time and the session it belongs to ("2026-12-15T19:20:11.123", "20261215-192011").
    std::string json(const std::string& time, const std::string& session) const;

private:
    std::string type_, body_;
};

// Opens the log at `path` (appending) for this session; an empty path turns it off. Writes a "session" event. The files
// stay open between events, each line flushed as it is written.
void open(const std::wstring& path, const std::string& gameVersionNote);
// Closes the files and turns the log off (the plugin is unloading).
void close();
bool on();
// Writes the event now (does nothing while the log is off).
void write(const Event& e);
// A scene number, new for each conversation (a scene ends when the LT menu leaves the NPC, a quiet while, or the NPC goes).
int nextScene();

// The model's passes: ViceVersa.passes.jsonl, next to the conversation log and on when it is. One line a request to the model,
// with the whole request body as sent and the whole response as it came back (the key is a header, never in either). A turn
// event names its pass ("pass": the request's id); the launcher's Live tab opens it when you click the answer. The file is set
// aside as ViceVersa.passes.old.jsonl when it passes 32 MB at a session's start.
void writePass(const Event& e);
// ViceVersa.prompt.txt: the system prompt as last sent, written when it changes (the launcher's Prompts tab shows it).
void writePrompt(const std::string& system);

}  // namespace convlog
