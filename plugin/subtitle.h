// Subtitles: any line of text at the bottom of the screen, one at a time. Shown by the game's own subtitle renderer when
// ViceHook has it (hudSubtitle, ViceHook 0.14 and later: they look like the game's and sit where its own do), else drawn
// with ViceHook's overlay: wrapped, boxed and faded here (one drawText call is one line, with no measuring).
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace subtitle {

// VoiceCity.voice.ini game_subtitles: 1 (the default) shows lines through the game's renderer when ViceHook has it, 0
// always draws them with the overlay.
inline bool g_useGame = true;
// VoiceCity.voice.ini split_subtitles: a long line of the game's own shows a sentence or two at a time (sentences.h).
inline bool g_split = false;
// True while this module hands a line to the game's renderer (gamelines.cpp must not take it for a line of the game's).
bool sendingOwn();

// Shows `text` said by `who` (empty: no name). `durMs` 0: as long as it takes to read. Lines queue; a line that
// waits too long behind others is dropped, so a subtitle never lags a conversation.
void say(const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs = 0, uint32_t whoColor = 0);
// Like say, but the line is held back until `started()` says the speaker's voice is playing (checked every frame), so the
// words appear as the voice begins and not when the mod asked for it. A voice that has not started within kStartWaitMs
// never will (the game refused the line): the subtitle is dropped.
void sayWhen(std::function<bool()> started, const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs = 0,
             uint32_t whoColor = 0);
// A line of the game's own that has no subtitle in the game (ambient.h): shown only while nothing of the mod's is showing
// or waiting, and given way to at once when one comes. In grey, as the game greys out a line that is not the scene's.
void ambient(const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs);
// The line as the game's renderer takes it: "Who: text", no control characters and no '~' (the game's markup), at most 511
// bytes (cut at a character); `grey` wraps it in the game's own grey, "~COLOR_GREY~...~s~".
std::string forGame(const std::string& who, const std::string& text, bool grey);
// Draws what is showing; call it every frame, from the script fiber.
void draw(ULONGLONG now);
// What is showing (for tests and the overlay).
bool showing();

// Wraps `text` into lines of at most `maxPx` pixels of the face at `px` pixels high (the overlay's face:
// Segoe UI SemiBold), at most `maxLines` of them, with an ellipsis after the last when it overflows.
std::vector<std::string> wrap(const std::string& text, double px, double maxPx, int maxLines);
double measure(const std::string& utf8, double px);

}  // namespace subtitle
