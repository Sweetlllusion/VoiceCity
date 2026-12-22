// Talking to the NPC with your own voice, and the NPC answering in words nobody recorded. The microphone is held
// open by a key (push to talk), what it heard goes to the voice server for speech-to-text, and a line of free
// text goes to the same server for text-to-speech in the NPC's voice (cloned from a few seconds of its own
// recordings), played by audio.h with a subtitle. Every request is made on a worker thread: the game never
// waits on the server. Nothing here decides what is said: turn.cpp does, with the language model.
#pragma once

#include <windows.h>

#include <string>

#include "game.h"
#include "speechapi.h"

namespace vox {

struct Settings {
    bool enabled = false;          // ViceVersa.voice.ini: enabled=1 (and a server to talk to)
    speechapi::Stt stt;            // the speech-to-text server and its dialect (speechapi.h)
    speechapi::Tts tts;            // the text-to-speech server and its dialect: another one, if the ini says so
    float volume = 1.0f;           // of the NPC's spoken lines
    int minMs = 350;               // a recording shorter than this is a slip of the key
    bool micOn = true;             // push to talk works (hold LT+RT, or U, with an NPC locked on: viceversa.cpp)
    bool ttsOn = true;             // free lines are spoken (else only shown)
    int hedgeMs = 3000;            // a line not back after this long is asked again on a second connection (0: never), when no other line is in flight
    int staleMs = 15000;           // a line asked for this long ago, with a later one waiting, is dropped (0: never)
    bool warmUp = true;            // a first short line is made at start, so the first real one is not slow (audiocpp)
    bool moodVoices = true;        // mood_voices: a line said in a mood is cloned from the voice's takes of that manner (ViceVersa.refs\moods)
};

inline Settings g_settings;

void load();                       // the settings and the audio devices, in the background
bool ready();                      // the voice server is configured and the audio is open
bool canSpeak();                   // free words can be spoken (text-to-speech is set up and on)
// This voice can actually be said: the server's voice library has it, or ViceVersa.refs has its reference. False
// means a free line would come out in a default voice (another person), so the NPC should use a recorded line.
bool canVoice(uint32_t voice, bool male);

// Push to talk, from the key handler (just flags) and the pad: the take is recorded between down and up.
// The names the next recording may hold (the NPC's, yours): sent to the speech-to-text as a hint.
void setHint(const std::string& names);
void talkDown();
void talkUp();
bool talking();                    // the microphone is open now
// Run every frame in the script fiber: starts and ends recordings, sends them, plays what came back.
void tick(ULONGLONG now);  // the only thing it draws is "Listening" while the microphone is open

struct Heard {
    std::string text;
    double ms = 0;     // length of the recording
    double sttMs = 0;  // how long the server took
};
// For tests (remote.cpp): a WAV file sent as if the microphone had recorded it, and words taken as if heard.
bool transcribeFile(const std::wstring& path);
void inject(const std::string& words);
// What the server made of a recording, once (oldest first).
bool takeHeard(Heard& h);
// A take that was lost (silence, too short, the server down): the reason, once. "" when none.
std::string takeProblem();

// `text` is said in the voice cloned from `voice`'s reference (a voice hash of the index; 0: the model's own
// voice, `male` picks the default one): the subtitle appears when the audio starts. Returns false at once when
// speech is not set up. `mood` (the model's: angry, friendly...): a clone copies the manner of its reference, so with
// mood_voices=1 the line is cloned from the voice's own takes of that manner, or of the nearest it has (dlg::moodClips;
// ViceVersa.refs\moods\<voice>.<manner>.wav, tools/build-data/make_refs.py --moods), sent along with the line.
bool speak(const std::string& who, const std::string& text, uint32_t voice, bool male, uint32_t whoColor = 0,
           const std::string& mood = std::string());
// A line is being made or played.
bool speaking();
// Who the words that follow are the voice of (the NPC whose mouth should move and whose voice is placed): set before speak().
void setSpeaker(const Entity& e);
// True while the voice server's audio for `e` is playing; `endsInMs` gets how much of it is left (including what is queued).
bool audibleFor(const Entity& e, ULONGLONG now, ULONGLONG& endsInMs);

}  // namespace vox
