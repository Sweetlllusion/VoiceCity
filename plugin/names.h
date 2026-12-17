// Names in what the speech-to-text heard. The server's model (Cohere Transcribe) takes no vocabulary hint, and it
// writes an unusual name as the nearest word it knows ("Lucira" for Lucia). The names that matter in a conversation
// are few and known (yours, the NPC's, a story character's), so a word that is one or two letters away from one of
// them, and starts like it, is taken to be that name. Header only: llmtest tests it.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace names {

inline std::string lower(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += static_cast<char>(tolower(c));
    return o;
}

inline int distance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++) prev[j] = static_cast<int>(j);
    for (size_t i = 1; i <= a.size(); i++) {
        cur[0] = static_cast<int>(i);
        for (size_t j = 1; j <= b.size(); j++) {
            int sub = prev[j - 1] + (a[i - 1] != b[j - 1]);
            cur[j] = std::min(std::min(prev[j] + 1, cur[j - 1] + 1), sub);
        }
        prev = cur;
    }
    return prev[b.size()];
}

// `text` with every word that is a near miss of one of `vocabulary` (first names, 4 letters or more) replaced by that name.
// A word of 4-6 letters may be one letter off, longer ones two; the first letter must agree. `changed` lists the swaps.
inline std::string correct(const std::string& text, const std::vector<std::string>& vocabulary, std::string* changed = nullptr) {
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (!isalpha(c) && c != '\'') {
            out += text[i++];
            continue;
        }
        size_t j = i;
        while (j < text.size() && (isalpha(static_cast<unsigned char>(text[j])) || text[j] == '\'')) j++;
        std::string word = text.substr(i, j - i), low = lower(word), best;
        if (low.size() >= 4)
            for (const std::string& n : vocabulary) {
                std::string ln = lower(n);
                if (ln.size() < 4 || ln[0] != low[0]) continue;
                if (ln == low) {
                    best.clear();
                    break;
                }
                int allowed = ln.size() <= 6 ? 1 : 2;
                if (distance(low, ln) <= allowed) best = n;
            }
        if (!best.empty()) {
            if (changed) *changed += (changed->empty() ? "" : ", ") + word + " -> " + best;
            out += best;
        } else {
            out += word;
        }
        i = j;
    }
    return out;
}

}  // namespace names
