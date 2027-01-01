// When an ambient line starts, as seen from two places that may disagree by a few frames: the game's native
// (GET_PLAYING_SPEECH_CONTEXT) and ViceHook's pedSpeech, which alone names the recording. A line starts when the native
// says so; with exact_lines it then waits a moment for pedSpeech's report of it, and is handed on without one when none
// comes. No game: ambient.cpp reads both, llmtest checks the timing (testAmbientLine).
#pragma once

#include <cstdint>
#include <vector>

namespace ambientline {

constexpr uint64_t kWaitMs = 500;  // how long a line waits for its report

// What pedSpeech says a ped is playing; line 0: nothing.
struct Report {
    uint32_t line = 0;       // the context's hash
    uint32_t recording = 0;  // the hash of the recording's name
    uint32_t voice = 0;
    uint32_t play = 0;  // another number: another line has started
};

struct Line {
    uint32_t ctx = 0;
    uint64_t at = 0;  // when it was first seen
    Report report;    // line 0: none came
};

// What is kept of one ped from look to look.
struct Ped {
    uint32_t ctx = 0;  // what the native said at the last look
    Line waiting;      // ctx 0: no line waits
    uint32_t play = 0;        // the last report used, so that it is not taken for the next line's
    bool used = false;        // `play` holds one
    bool reported = false;    // the latest line came with its report
};

// One look at a ped: `ctx` from the native (0: silent), `report` from pedSpeech. `wait`: pedSpeech is being read, so a
// line may wait for it. The lines to act on now are appended to `out`, each one once.
inline void look(Ped& p, uint32_t ctx, const Report& report, bool wait, uint64_t now, std::vector<Line>& out) {
    auto fresh = [&] { return report.line && (!p.used || report.play != p.play); };
    auto finish = [&](bool with) {
        if (with) p.waiting.report = report, p.play = report.play, p.used = true;
        p.reported = with;
        out.push_back(p.waiting);
        p.waiting = {};
    };
    if (p.waiting.ctx && fresh() && report.line == p.waiting.ctx) finish(true);
    // Another context, or the same one again with no silence seen in between: pedSpeech tells that by its play number.
    const bool started =
        ctx && (ctx != p.ctx || (!p.waiting.ctx && p.reported && fresh() && report.line == ctx));
    p.ctx = ctx;
    if (started) {
        if (p.waiting.ctx) finish(false);
        p.waiting = {ctx, now, {}};
        p.reported = false;
    }
    if (!p.waiting.ctx) return;
    if (fresh() && report.line == p.waiting.ctx) finish(true);
    else if (!wait || now - p.waiting.at >= kWaitMs) finish(false);
}

}  // namespace ambientline
