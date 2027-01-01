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
