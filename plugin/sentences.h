// A long line cut into the pieces its subtitle shows one after another: whole sentences, as many as fit a piece, and a
// sentence too long for one cut after a comma, else between words. No game: subtitle.cpp shows them, llmtest checks the
// cuts (testSentences).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sentences {

constexpr size_t kMaxPiece = 90;      // bytes: about a line of the game's subtitles
constexpr uint64_t kMinPieceMs = 900;  // a piece stays long enough to be seen

inline std::vector<std::string> split(const std::string& text, size_t max = kMaxPiece) {
    auto trimmed = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    // The sentences: each ends at . ! ? (with the quotes and dots that follow) before a space.
    std::vector<std::string> whole;
    size_t from = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '.' && text[i] != '!' && text[i] != '?') continue;
        size_t end = i + 1;
        while (end < text.size() && std::string(".!?\"')").find(text[end]) != std::string::npos) end++;
        if (end < text.size() && text[end] != ' ') continue;  // "3.5", "a.m."'s first dot
        whole.push_back(trimmed(text.substr(from, end - from)));
        from = end, i = end - 1;
    }
    if (from < text.size()) whole.push_back(trimmed(text.substr(from)));

    std::vector<std::string> out;
    for (std::string s : whole) {
        while (s.size() > max) {  // one sentence too long: after the last comma that fits, else the last space
            size_t cut = std::string::npos;
            for (size_t i = max; i-- > max / 3;)
                if ((s[i] == ',' || s[i] == ';' || s[i] == ':') && i + 1 < s.size() && s[i + 1] == ' ') {
                    cut = i + 1;
                    break;
                }
            if (cut == std::string::npos) cut = s.rfind(' ', max);
            if (cut == std::string::npos || cut == 0) break;  // one word longer than a piece stays whole
            out.push_back(trimmed(s.substr(0, cut)));
            s = trimmed(s.substr(cut));
        }
        if (s.empty()) continue;
        if (!out.empty() && out.back().size() + 1 + s.size() <= max) out.back() += " " + s;
        else out.push_back(s);
    }
    return out;
}

// How long each piece shows: the line's `totalMs` shared by length, which follows the voice closely enough, none shorter
// than kMinPieceMs.
inline std::vector<uint64_t> times(const std::vector<std::string>& pieces, uint64_t totalMs) {
    size_t bytes = 0;
    for (const std::string& p : pieces) bytes += p.size();
    std::vector<uint64_t> out;
    for (const std::string& p : pieces) out.push_back(std::max<uint64_t>(bytes ? totalMs * p.size() / bytes : 0, kMinPieceMs));
    return out;
}

}  // namespace sentences
