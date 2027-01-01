// VoiceCity.ambient.txt in memory: the words of each voice's ambient lines, looked up by voice, context name and take.
// No game, no thread: ambient.cpp reads the file on a thread of its own into its one Table; llmtest checks the parser
// (testAmbientFile).
//
// The file (tools/build-data/make_lines.py --ambient): "v <voice hex>" starts a voice, then one line per context or take,
// "<context name>\t<take>\t<ms>\t<text>". Take 0 holds a context's words whichever take plays; take N holds that take's
// own words, for a context whose takes differ. Context names are compared without case.
//
// About 400,000 lines: the table is two flat arrays (the words, and a sorted index into them), not a node per line, and is
// built in the file's own buffer.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ambientfile {

// What a context says in a voice. `ms`: how long its longest take runs.
struct Words {
    std::string text;
    int ms = 0;
};

// One take's own words, for a context whose takes differ.
struct Take {
    int take = 0;
    int ms = 0;
    std::string text;
};

// For the log of the speech probe (ambient.h): which of `takes` is as long as a line of `lengthMs` that the game is
// playing. Names the closest take, how far off it is and how far off the next one is: a match is only worth something
// when the first is small and the second is not.
std::string matchByLength(const std::vector<Take>& takes, int lengthMs);

// The recording a line plays, as ViceHook's pedSpeech names it: joaat of "<context name>_<take, 2 digits>"
// ("generic_greet_02"), the take numbered as in this file. The name carries the "_male" / "_female" of the ped's sex or
// not, as the file's names do.
struct Recorded {
    std::string name;  // the context name, sexed or not, that the recording is a take of
    int take = 0;      // 1..99; 0: not a take of this context (fight and pain sounds come from other banks)
};
Recorded recordedTake(uint32_t recording, const std::string& context, bool male);

class Table {
public:
    struct Counts {
        size_t lines = 0;   // contexts whose takes all say the same (take 0)
        size_t takes = 0;   // single takes (take N)
        size_t voices = 0;  // "v" lines
        size_t twice = 0;   // keys seen a second time: the first line is kept
    };
    // Builds the table from `text`, the whole file, whose buffer it keeps (a UTF-8 byte order mark and CRLF are fine;
    // a line without its four fields, or before any "v" line, is skipped). Returns false, and the table is left as it
    // was, when `stop` was set while it read.
    bool parse(std::string text, const std::atomic<bool>* stop = nullptr);
    const Counts& counts() const { return counts_; }
    // The file has this voice: what it lacks for the voice is not said.
    bool hasVoice(uint32_t voice) const;
    // The words of context `name`, take `take` (0: whichever take plays), in `voice`; empty when the file has none.
    Words find(uint32_t voice, const std::string& name, int take = 0) const;
    // The single takes the file has of context `name` in `voice`, by take number; none for a context whose takes agree.
    std::vector<Take> takes(uint32_t voice, const std::string& name) const;

private:
    struct Entry {
        uint64_t key;  // voice << 32 | the name's (and take's) hash
        uint32_t at;   // where "<ms>\t<text>" starts in blob_, NUL-ended
    };
    std::vector<Entry> index_;  // sorted by key
    std::string blob_;
    std::vector<uint32_t> voices_;  // sorted
    Counts counts_;
};

}  // namespace ambientfile
