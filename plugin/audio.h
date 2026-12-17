// Sound in and out of the game process, through miniaudio (WASAPI): a WAV (what the voice server returns) played
// to the default output, and the default microphone recorded while a key is held. The game's own audio engine is
// not involved (it has no native to play a file), so these sounds are a second stream on the same device, which
// Windows mixes. Everything slow (opening a device, starting or stopping it) happens on a thread of ours, never in
// the game's script fiber.
#pragma once

#include <string>

namespace audio {

// Opens the output and the microphone in the background; safe to call more than once. `volume`: 0...1.5.
void start(float volume);
bool ready();
// Closes the devices and ends our thread (before ViceHook reloads the plugin: it is called on the Insert key and
// when the DLL detaches). Nothing plays or records afterwards.
void shutdown();
void setVolume(float volume);

// Plays a WAV (any rate, mono or stereo, PCM or float) now, over whatever plays. Returns its length in ms, or
// 0 with `err` set (not ready, not a WAV, too long).
// queue: not over what plays but right after the last queued sound (a line spoken in pieces runs on without a gap);
// startInMs gets how long from now the sound starts.
double play(const std::string& wav, std::string& err, bool queue = false, double* startInMs = nullptr);
bool playing();
void stopPlaying();
// Where the voice comes from, for what plays now and what plays next: pan -1 (left) ... 1 (right), gain 0...1 on top of the
// volume. The default, 0 and 1, is the plain stereo of before.
void setPlacement(float pan, float gain);

// The microphone, recorded while held: begin() opens it (on our thread, a moment), end() stops and hands the
// take back as a 16 kHz mono PCM16 WAV. `peak` is the loudest sample, 0...1: near 0 means nothing was heard.
bool beginRecording();
bool recording();
double recordedMs();  // so far
float level();        // 0...1, recent loudness of the input while recording
bool endRecording(std::string& wav, double& ms, float& peak, std::string& err);
void cancelRecording();

// The state of the output and the last sound, for the log.
std::string debugState();

// "Device name" the output / input resolved to, for the log (empty until ready).
std::string outputName();
std::string inputName();

}  // namespace audio
