// See chronicle.h.
#include "chronicle.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <ctime>

#include "textfile.h"

namespace chronicle {
namespace {

struct Line {
    std::string kind, where, text;
    long long at = 0;
    bool hasPos = false;  // where it happened ("x y" as a fifth field of the file): gossip spreads from there
    float x = 0, y = 0;
};

// The line as the file keeps it, with its line break (the position is an optional fifth field, so older files and older
// readers are untouched).
std::string lineOf(const Line& x) {
    std::string s = x.kind + "\t" + std::to_string(x.at) + "\t" + x.where + "\t" + x.text;
    if (x.hasPos) {
        char b[64];
        snprintf(b, sizeof(b), "\t%.1f %.1f", static_cast<double>(x.x), static_cast<double>(x.y));
        s += b;
    }
    return s + "\n";
}
std::vector<Line> g_lines;
std::wstring g_path;
constexpr size_t kMaxLines = 300, kKeepLines = 220;
long long g_window = kDefaultWindowSeconds;

long long nowOr(long long now) { return now ? now : static_cast<long long>(time(nullptr)); }

std::string clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

void append(const Line& l) {
    g_lines.push_back(l);
    if (g_path.empty()) return;
    if (g_lines.size() > kMaxLines) {  // the file again, with the newest lines only, all or nothing
        g_lines.erase(g_lines.begin(), g_lines.end() - static_cast<long>(kKeepLines));
        std::string text;
        for (const Line& x : g_lines) text += lineOf(x);
        textfile::writeFile(g_path, text);
        return;
    }
    FILE* f = _wfsopen(g_path.c_str(), L"ab", _SH_DENYNO);
    if (!f) return;
    const std::string line = lineOf(l);
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
}

}  // namespace

void clear() { g_lines.clear(); }

void setWindow(long long seconds) { g_window = seconds > 0 ? seconds : kDefaultWindowSeconds; }
long long window() { return g_window; }

void load(const std::wstring& path) {
    g_path = path;
    g_lines.clear();
    // "<kind>\t<unix time>\t<where>\t<text>[\t<x> <y>]" a line, as add() writes them.
    textfile::forEachLine(textfile::readFile(path), [](const std::string& line) {
        if (line.empty() || line[0] == '#') return;
        std::vector<std::string> p;
        for (size_t at = 0;;) {
            size_t t = line.find('\t', at);
            p.push_back(line.substr(at, t == std::string::npos ? std::string::npos : t - at));
            if (t == std::string::npos) break;
            at = t + 1;
        }
        if (p.size() < 4) return;
        Line l;
        l.kind = p[0], l.at = atoll(p[1].c_str()), l.where = p[2], l.text = p[3];
        if (p.size() >= 5) {
            float px = 0, py = 0;
            if (sscanf(p[4].c_str(), "%f %f", &px, &py) == 2) l.hasPos = true, l.x = px, l.y = py;
        }
        if (l.at > 0 && !l.text.empty()) g_lines.push_back(l);
    });
}

std::string ago(long long s) {
    if (s < 90) return "a moment ago";
    if (s < 3600) return std::to_string(s / 60) + " minutes ago";
    if (s < 5400) return "an hour ago";
    if (s < 22 * 3600) return std::to_string((s + 1800) / 3600) + " hours ago";
    if (s < 36 * 3600) return "yesterday";
    return std::to_string((s + 43200) / 86400) + " days ago";
}

void noteStreet(const std::string& where, const std::string& text, float x, float y, bool hasPos) {
    Line l;
    l.kind = "street", l.at = nowOr(0), l.where = clean(where), l.text = clean(text);
    l.hasPos = hasPos, l.x = x, l.y = y;
    append(l);
}

void noteCharacter(const std::string& name, const std::string& text) {
    Line l;
    l.kind = "char:" + clean(name), l.at = nowOr(0), l.text = clean(text);
    append(l);
}

std::vector<std::string> rumours(const std::string& where, uint64_t seed, long long now) {
    now = nowOr(now);
    std::vector<std::string> out;
    uint64_t s = seed * 0x9E3779B97F4A7C15ull;
    for (size_t i = g_lines.size(); i-- > 0 && out.size() < 2;) {
        const Line& l = g_lines[i];
        if (l.kind != "street" || now - l.at > g_window || now - l.at < 0) continue;
        bool here = !where.empty() && l.where == where;
        s ^= s >> 29, s *= 0xBF58476D1CE4E5B9ull, s ^= s >> 32;
        if (!here && (s % 4) != 0) continue;
        std::string t = ago(now - l.at) + ", " + l.text + (l.where.empty() || here ? "" : " near " + l.where) + ".";
        t[0] = static_cast<char>(toupper(static_cast<unsigned char>(t[0])));
        out.push_back(t);
    }
    return out;
}

float gossipReach(long long ageSeconds, int radius) {
    if (ageSeconds < 0) ageSeconds = 0;
    const float r = 25.f + 0.6f * static_cast<float>(ageSeconds);
    return r < static_cast<float>(radius) ? r : static_cast<float>(radius);
}

int gossipTier(float metres, long long ageSeconds, int radius) {
    if (metres < 0) return -1;
    const float reach = gossipReach(ageSeconds, radius);
    if (metres > reach) return -1;
    if (metres <= 60.f) return 0;
    return metres <= 200.f ? 1 : 2;
}

std::vector<std::string> gossipFor(const std::string& where, float x, float y, bool hasPos, bool gossipy, uint64_t seed, long long now) {
    if (!g_gossip.on) return rumours(where, seed, now);
    now = nowOr(now);
    std::vector<std::string> out;
    uint64_t s = seed * 0x9E3779B97F4A7C15ull;
    for (size_t i = g_lines.size(); i-- > 0 && out.size() < 2;) {
        const Line& l = g_lines[i];
        const long long age = now - l.at;
        if (l.kind != "street" || age > g_window || age < 0) continue;
        const bool sameStreet = !where.empty() && l.where == where;
        float metres;  // how far the rumour is from the one who may have heard it
        if (hasPos && l.hasPos) metres = std::sqrt((x - l.x) * (x - l.x) + (y - l.y) * (y - l.y));
        else metres = sameStreet ? 0.f : static_cast<float>(g_gossip.radius) * 0.8f;  // no coordinates: the street is all there is
        if (sameStreet && metres > 200.f) metres = 200.f;  // the same street is one place
        const int tier = gossipTier(metres, age, g_gossip.radius);
        if (tier < 0) continue;
        s ^= s >> 29, s *= 0xBF58476D1CE4E5B9ull, s ^= s >> 32;
        // The chance that this passer-by has heard: sure for those close, down to a third at the edge; a gossip hears more.
        double p = tier == 0 ? 1.0 : tier == 1 ? 0.6 : 0.35;
        if (gossipy) p = p * 1.6 > 1.0 ? 1.0 : p * 1.6;
        if (static_cast<double>(s % 1000) / 1000.0 >= p) continue;
        std::string t;
        const std::string place = l.where.empty() ? std::string() : (sameStreet ? std::string() : " near " + l.where);
        if (tier == 0) {
            t = ago(age) + ", " + l.text + place + ".";
        } else if (tier == 1) {
            t = ago(age) + ", people were saying that " + l.text + place + ", or something like it.";
        } else {
            t = ago(age) + ", there was talk of some kind of trouble" + (l.where.empty() ? std::string() : " over by " + l.where) + ".";
        }
        t[0] = static_cast<char>(toupper(static_cast<unsigned char>(t[0])));
        out.push_back(t);
    }
    return out;
}

std::vector<std::string> characterNotes(const std::string& name, size_t max, long long now, long long before) {
    now = nowOr(now);
    std::vector<std::string> out;
    const std::string kind = "char:" + name;
    for (size_t i = g_lines.size(); i-- > 0 && out.size() < max;) {
        const Line& l = g_lines[i];
        if (l.kind != kind || now - l.at > g_window || now - l.at < 0 || (before && l.at >= before)) continue;
        out.insert(out.begin(), ago(now - l.at) + ": " + l.text);
    }
    return out;
}

}  // namespace chronicle
