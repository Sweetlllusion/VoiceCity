// What was being said around an NPC, as the language model is told it (overhear=1): the NPC's own lines and those of the
// people near it, oldest first, so that it reads as the conversation it may have been. Every line is told, whole; how far
// its speaker is goes with it, for the model to take it as close talk or as something farther off. The words are the
// game's, quoted into a prompt: they are cleaned. mind.cpp gathers them and measures the distances; nothing here calls
// the game.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace overheard {

constexpr float kBesideM = 4.f;  // right beside it: very likely whom it was talking with
constexpr float kNearM = 10.f;   // a few metres off: still close talk; past this, farther off
constexpr size_t kMaxLine = 2000;  // bytes of one line: no line of the game's is this long

struct Line {
    std::string words;     // as the game gave them
    uint64_t speaker = 0;  // any number that is the same for the same ped: two men are told apart by it
    bool male = false;
    bool own = false;      // the NPC itself said it (`metres` is then not looked at)
    bool game = false;     // a subtitle of the game's own conversations: maybe in the game's language
    float metres = 0;      // from the NPC, now
    uint64_t at = 0;       // when it was said
};

struct Block {
    std::string text;                   // "[Overheard ...] ", to put before the turn's message; "" when nobody else was heard
    std::vector<std::string> ownWords;  // the NPC's own lines that are in it, as given: not to be told a second time
};

// One line's words made safe to quote: no line breaks, no character that would end the quotation, the block or an answer's
// field, single spaces, and no more than `cap` bytes (cut between characters, with "..." when cut).
inline std::string clean(const std::string& words, size_t cap) {
    std::string out;
    for (char ch : words) {
        char c = ch;
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F || c == '|') c = ' ';
        else if (c == '"') c = '\'';
        else if (c == '[') c = '(';
        else if (c == ']') c = ')';
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() <= cap) return out;
    size_t n = cap;
    while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) n--;  // not inside a UTF-8 character
    out.resize(n);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + "...";
}

// 0: its own, 1: right beside, 2: a few metres off, 3: farther off.
inline int tierOf(const Line& l) {
    if (l.own) return 0;
    return l.metres <= kBesideM ? 1 : l.metres <= kNearM ? 2 : 3;
}

// The block for the lines gathered (in any order). `npcMale`, `you`: the NPC's sex and your character's name. `first`: the
// scene's first turn (what was said before you came), else what was said since the last one.
inline Block compose(std::vector<Line> lines, bool npcMale, const std::string& you, bool first) {
    const std::string he = npcMale ? "he" : "she", He = npcMale ? "He" : "She", him = npcMale ? "him" : "her";
    std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.at < b.at; });

    // The same words from the same speaker twice (the ambient lines and the subtitles both have them) are one line.
    struct Item {
        const Line* l;
        std::string words;
        int tier;
    };
    std::vector<Item> items;
    for (const Line& l : lines) {
        std::string words = clean(l.words, kMaxLine);
        if (words.empty()) continue;
        bool twice = false;
        for (const Item& i : items) twice = twice || (i.l->speaker == l.speaker && i.words == words);
        if (!twice) items.push_back({&l, std::move(words), tierOf(l)});
    }

    // Who said each: "a man", or "man 1" and "man 2" when there are two. No names: it may well not know them.
    std::vector<uint64_t> men, women;
    for (const Item& it : items) {
        if (it.l->own) continue;
        std::vector<uint64_t>& v = it.l->male ? men : women;
        if (std::find(v.begin(), v.end(), it.l->speaker) == v.end()) v.push_back(it.l->speaker);
    }
    if (men.empty() && women.empty()) return Block();  // only its own lines: the scene already tells them

    Block b;
    std::string body;
    bool game = false;
    for (const Item& it : items) {
        const Line& l = *it.l;
        game = game || l.game;
        if (l.own) {
            body += "\n- " + he + " " + (npcMale ? "himself" : "herself") + ": \"" + it.words + "\"";
            b.ownWords.push_back(l.words);
            continue;
        }
        const std::vector<uint64_t>& v = l.male ? men : women;
        std::string who = l.male ? "man" : "woman";
        if (v.size() > 1) who += " " + std::to_string(std::find(v.begin(), v.end(), l.speaker) - v.begin() + 1);
        else who = "a " + who;
        who += it.tier == 1 ? " right beside " + him : it.tier == 2 ? " a few metres off" : " farther off";
        body += "\n- " + who + ": \"" + it.words + "\"";
    }
    // What it may do with it depends on how near it was: close talk is its own business, talk farther off it only knows of.
    bool close = false, farOff = false;
    for (const Item& it : items) {
        if (it.l->own) continue;
        (it.tier == 3 ? farOff : close) = true;
    }
    std::string how;
    if (close)
        how += " What was said right beside " + him + " or a few metres off is close talk, which " + he + " may well have been part of: " +
               he + " may bring it up or react to it when it fits.";
    if (farOff)
        how += " What was said farther off, " + you + " most likely did not hear: " + he +
               " knows it was going on, but does not bring it up, quote it or hint at it on " + (npcMale ? "his" : "her") +
               " own, and speaks of it only if " + you + " asks about it.";
    b.text = "[Overheard around " + him + (first ? " just before this" : " since the last turn") + ", oldest first" +
             (game ? " (some perhaps quoted in another language; all were spoken in English)" : "") + ":" + body + "\n" + He +
             " heard this." + how + " None of it was said by " + you + ", nor to " + you + ".] ";
    return b;
}

// What the scene says of the NPC's own lines heard before you spoke: `said`, oldest first, each as it is worded ("\"Hey.\""
// or "something like a greeting"). `quoted`: some are its very words. `newest`: the last of them is the last thing it said.
inline std::string saidSentence(bool male, const std::string& you, const std::vector<std::string>& said, bool quoted, bool newest) {
    if (said.empty()) return std::string();
    const std::string he = male ? "he" : "she", He = male ? "He" : "She", him = male ? "him" : "her";
    std::string list;
    for (size_t i = 0; i < said.size(); i++) list += (i ? ", then " : "") + said[i];
    return " Just before " + you + " spoke to " + him + ", " + he + " had been heard saying " + list +
           (said.size() > 1 && newest ? " (the last one just now)" : "") + ". " + He + " knows " + he + " said " +
           (said.size() > 1 ? "them" : "it") + (quoted ? " in those words" : "") + ".";
}

}  // namespace overheard
