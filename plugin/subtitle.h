// Subtitles of our own: any line of text, wrapped, boxed and faded, at the bottom of the screen, drawn with
// ViceHook's overlay (one drawText call is one line, with no measuring, so the wrapping is ours).
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace subtitle {

// Shows `text` said by `who` (empty: no name). `durMs` 0: as long as it takes to read. Lines queue; a line that
// waits too long behind others is dropped, so a subtitle never lags a conversation.
void say(const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs = 0, uint32_t whoColor = 0);
// Like say, but the line is held back until `started()` says the speaker's voice is playing (checked every frame), so the
// words appear as the voice begins and not when the mod asked for it. A voice that has not started within kStartWaitMs
// never will (the game refused the line): the subtitle is dropped.
void sayWhen(std::function<bool()> started, const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs = 0,
             uint32_t whoColor = 0);
// Draws what is showing; call it every frame.
void draw(ULONGLONG now);
// What is showing (for tests and the overlay).
bool showing();

// Wraps `text` into lines of at most `maxPx` pixels of the face at `px` pixels high (the overlay's face:
// Segoe UI SemiBold), at most `maxLines` of them, with an ellipsis after the last when it overflows.
std::vector<std::string> wrap(const std::string& text, double px, double maxPx, int maxLines);
double measure(const std::string& utf8, double px);

}  // namespace subtitle
