// See ambientfile.h.
#include "ambientfile.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "text.h"

namespace ambientfile {
namespace {

uint32_t fnv(const char* s, size_t n, uint32_t h = 2166136261u) {
    for (size_t i = 0; i < n; i++) h = (h ^ static_cast<unsigned char>(tolower(static_cast<unsigned char>(s[i])))) * 16777619u;
    return h;
}

uint64_t keyOf(uint32_t voice, const char* name, size_t n, int take) {
    uint32_t h = fnv(name, n);
    if (take > 0) {
        char t[16];
        const int k = snprintf(t, sizeof(t), "#%d", take);
        h = fnv(t, static_cast<size_t>(k), h);
    }
    return static_cast<uint64_t>(voice) << 32 | h;
}

}  // namespace

// Each line is parsed where it lies, and its "<ms>\t<text>" is moved down to the front of the same buffer, NUL-ended:
// the buffer becomes blob_ and no line is copied twice. What is moved never passes the line being read, since it is
// part of that line and shorter than it.
bool Table::parse(std::string text, const std::atomic<bool>* stop) {
    std::vector<Entry> index;
    index.reserve(text.size() / 64);  // the file's lines are about 70 bytes
    std::vector<uint32_t> voices;
    Counts counts;
    char* s = text.data();
    const size_t size = text.size();
    size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0, out = 0;
    uint32_t voice = 0;
    while (at < size) {
        if (stop && *stop) return false;
        const char* nl = static_cast<const char*>(memchr(s + at, '\n', size - at));
        const size_t end = nl ? static_cast<size_t>(nl - s) : size;
        const char* line = s + at;
        const char* e = s + end;
        at = end + 1;
        if (e > line && e[-1] == '\r') e--;
        if (e - line > 2 && line[0] == 'v' && line[1] == ' ') {
            voice = static_cast<uint32_t>(strtoul(line + 2, nullptr, 16));
            voices.push_back(voice);
            counts.voices++;
            continue;
        }
        auto tab = [e](const char* from) { return from < e ? static_cast<const char*>(memchr(from, '\t', e - from)) : nullptr; };
        const char* a = tab(line);
        const char* b = a ? tab(a + 1) : nullptr;
        const char* c = b ? tab(b + 1) : nullptr;
        if (!voice || !c || c + 1 >= e) continue;  // no voice yet, or no words
        const int take = atoi(a + 1);
        index.push_back({keyOf(voice, line, static_cast<size_t>(a - line), take), static_cast<uint32_t>(out)});
        const size_t keep = static_cast<size_t>(e - (b + 1));
        memmove(s + out, b + 1, keep);
        out += keep;
        s[out++] = '\0';
        take > 0 ? counts.takes++ : counts.lines++;
    }
    text.resize(out);
    text.shrink_to_fit();
    std::stable_sort(index.begin(), index.end(), [](const Entry& x, const Entry& y) { return x.key < y.key; });
    const auto last = std::unique(index.begin(), index.end(), [](const Entry& x, const Entry& y) { return x.key == y.key; });
    counts.twice = static_cast<size_t>(index.end() - last);
    index.erase(last, index.end());
    index.shrink_to_fit();
    std::sort(voices.begin(), voices.end());
    voices.erase(std::unique(voices.begin(), voices.end()), voices.end());
    blob_ = std::move(text);
    index_ = std::move(index);
    voices_ = std::move(voices);
    counts_ = counts;
    return true;
}

bool Table::hasVoice(uint32_t voice) const { return std::binary_search(voices_.begin(), voices_.end(), voice); }

std::vector<Take> Table::takes(uint32_t voice, const std::string& name) const {
    std::vector<Take> out;
    for (int n = 1; n <= 99; n++) {  // take numbers have two digits in the game's labels, and some are left out
        const Words w = find(voice, name, n);
        if (!w.text.empty()) out.push_back({n, w.ms, w.text});
    }
    return out;
}

std::string matchByLength(const std::vector<Take>& takes, int lengthMs) {
    if (takes.empty()) return "no single takes";
    const Take* best = nullptr;
    int bestOff = 0, nextOff = -1;
    for (const Take& t : takes) {
        const int off = std::abs(t.ms - lengthMs);
        if (!best || off < bestOff) {
            nextOff = best ? bestOff : -1;
            best = &t, bestOff = off;
        } else if (nextOff < 0 || off < nextOff) {
            nextOff = off;
        }
    }
    std::string s = std::to_string(takes.size()) + " takes, closest is take " + std::to_string(best->take) + " (" +
                    std::to_string(best->ms) + " ms, off by " + std::to_string(bestOff) + " ms";
    if (nextOff >= 0) s += ", the next by " + std::to_string(nextOff) + " ms";
    return s + "): \"" + best->text + "\"";
}

Recorded recordedTake(uint32_t recording, const std::string& context, bool male) {
    const std::string sexed = context + (male ? "_male" : "_female");
    for (const std::string* name : {&context, &sexed}) {
        for (int n = 1; n <= 99; n++) {
            char tail[8];
            snprintf(tail, sizeof(tail), "_%02d", n);
            if (text::joaat((*name + tail).c_str()) == recording) return {*name, n};
        }
    }
    return {};
}

Words Table::find(uint32_t voice, const std::string& name, int take) const {
    const uint64_t k = keyOf(voice, name.data(), name.size(), take);
    const auto it = std::lower_bound(index_.begin(), index_.end(), k, [](const Entry& x, uint64_t v) { return x.key < v; });
    if (it == index_.end() || it->key != k) return {};
    const char* p = blob_.c_str() + it->at;
    Words w;
    w.ms = atoi(p);
    if (const char* tab = strchr(p, '\t')) w.text = tab + 1;
    return w;
}

}  // namespace ambientfile
