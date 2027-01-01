// See subtitle.h.
#include "subtitle.h"

#include <algorithm>
#include <cmath>
#include <deque>

#include "game.h"
#include "log.h"
#include "main.h"
#include "sentences.h"

namespace subtitle {

namespace {

struct Item {
    std::string who, text;
    uint32_t whoColor;
    ULONGLONG durMs, queuedAt;
    bool ambient = false;  // a line of the game's own (ambient.h): the mod's lines go first
    uint32_t handle = 0;   // the game's renderer shows it (hudSubtitle's handle): the overlay draws nothing
    std::deque<std::pair<std::string, ULONGLONG>> then;  // split_subtitles: the pieces after `text`, each with its time
};
struct Waiting {
    std::function<bool()> started;
    Item item;
    ULONGLONG askedAt;
};
std::deque<Waiting> g_waiting;
std::deque<Item> g_queue;
Item g_cur;
bool g_has;
ULONGLONG g_since;

constexpr ULONGLONG kFadeMs = 220, kMaxWaitMs = 6000, kStartWaitMs = 3000;
constexpr float kSize = 0.026f;       // text height, as a fraction of the window's height
constexpr float kBottom = 0.885f;     // the box's bottom edge
constexpr int kMaxLines = 2;
constexpr double kBoxShare = 0.62;     // the widest a line may be, as a share of the window's width

// The window the game draws in: the overlay covers it, and the aspect ratio decides how wide a line may be.
double aspect() {
    static HWND w;
    static ULONGLONG at;
    ULONGLONG now = GetTickCount64();
    if (!w || now - at > 5000) {
        at = now;
        struct Ctx {
            HWND best = nullptr;
            long area = 0;
        } c;
        EnumWindows(
            [](HWND h, LPARAM p) -> BOOL {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
                RECT r;
                if (!GetClientRect(h, &r)) return TRUE;
                long a = (r.right - r.left) * (r.bottom - r.top);
                auto* c = reinterpret_cast<Ctx*>(p);
                if (a > c->area) c->area = a, c->best = h;
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&c));
        w = c.best;
    }
    RECT r;
    if (w && GetClientRect(w, &r) && r.bottom > 0) return static_cast<double>(r.right) / r.bottom;
    return 16.0 / 9.0;
}

HFONT font() {
    static HFONT f;
    if (!f) f = CreateFontW(-200, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI Semibold");
    return f;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

uint32_t withAlpha(uint32_t rgba, double k) {
    uint32_t a = static_cast<uint32_t>((rgba & 0xFF) * std::clamp(k, 0.0, 1.0));
    return (rgba & 0xFFFFFF00u) | a;
}

// The game's subtitle renderer, through ViceHook (0.14 and later; looked up, so an older ViceHook still loads the plugin).
using HudSubtitleFn = uint32_t (*)(const char*, int);
using HudSubtitleClearFn = BOOL (*)(uint32_t);
HudSubtitleFn g_hudSubtitle;
HudSubtitleClearFn g_hudSubtitleClear;
thread_local bool g_sending;  // the renderer is called on this thread: a game thread's line at that moment is not ours
bool g_gameFailedLogged;

void lookUp() {
    static bool done;
    if (done) return;
    done = true;
    if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll")) {
        g_hudSubtitle = reinterpret_cast<HudSubtitleFn>(GetProcAddress(vh, "hudSubtitle"));
        g_hudSubtitleClear = reinterpret_cast<HudSubtitleClearFn>(GetProcAddress(vh, "hudSubtitleClear"));
    }
    logf("subtitles: %s", !g_useGame ? "drawn by the mod (game_subtitles=0)"
                          : g_hudSubtitle ? "through the game's own renderer"
                                          : "drawn by the mod (this ViceHook has no hudSubtitle: 0.14 or later has)");
}

}  // namespace

std::string forGame(const std::string& who, const std::string& text, bool grey) {
    // The game's markup: "~COLOR_GREY~ ... ~s~" is how its text tables grey a line out (a radio advert's subtitle); a '~'
    // of the words themselves would open a token, so it goes.
    static const char kGrey[] = "~COLOR_GREY~", kEnd[] = "~s~";
    const size_t room = 511 - (grey ? sizeof(kGrey) - 1 + sizeof(kEnd) - 1 : 0);
    std::string s = who.empty() ? text : who + ": " + text;
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == '~') c = ' ';
    if (s.size() > room) {
        size_t n = room - 3;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
        s = s.substr(0, n) + "...";
    }
    return grey ? kGrey + s + kEnd : s;
}

namespace {

void stopCur() {
    if (g_has && g_cur.handle && g_hudSubtitleClear) g_hudSubtitleClear(g_cur.handle);
    g_cur.handle = 0;
}

void start(const Item& it, ULONGLONG now) {
    stopCur();
    g_cur = it, g_has = true, g_since = now;
    lookUp();
    if (g_useGame && g_hudSubtitle) {
        g_sending = true;
        g_cur.handle =
            g_hudSubtitle(forGame(it.who, it.text, it.ambient).c_str(), static_cast<int>(std::min<ULONGLONG>(it.durMs, 30000)));
        g_sending = false;
        if (!g_cur.handle && !g_gameFailedLogged) {
            g_gameFailedLogged = true;
            logf("subtitles: the game's renderer took no line (ViceHook.log says why): drawn by the mod when it doesn't");
        }
    }
}

}  // namespace

bool sendingOwn() { return g_sending; }

double measure(const std::string& utf8, double px) {
    static HDC dc;
    if (!dc) {
        dc = CreateCompatibleDC(nullptr);
        SelectObject(dc, font());
    }
    std::wstring w = widen(utf8);
    SIZE sz{};
    if (w.empty() || !GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &sz)) return utf8.size() * 0.46 * px;
    return sz.cx * px / 200.0 * 1.04;  // the face was made 200 px high; a little room for DirectWrite's differences
}

std::vector<std::string> wrap(const std::string& text, double px, double maxPx, int maxLines) {
    std::vector<std::string> words, lines;
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\n' || text[i] == '\t')) i++;
        size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\n' && text[j] != '\t') j++;
        if (j > i) words.push_back(text.substr(i, j - i));
        i = j;
    }
    std::string cur;
    size_t k = 0;
    for (; k < words.size(); k++) {
        std::string t = cur.empty() ? words[k] : cur + " " + words[k];
        if (cur.empty() || measure(t, px) <= maxPx) {
            cur = t;
            continue;
        }
        if (static_cast<int>(lines.size()) + 1 >= maxLines) break;  // this is the last line: it takes the rest
        lines.push_back(cur);
        cur = words[k];
    }
    if (k < words.size()) {  // overflow: fill the last line as far as it goes, then an ellipsis
        std::string t = cur;
        for (; k < words.size(); k++) {
            std::string n = t + " " + words[k];
            if (measure(n + "...", px) > maxPx) break;
            t = n;
        }
        cur = t + "...";
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

void say(const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs, uint32_t whoColor) {
    if (text.empty()) return;
    if (!durMs) durMs = std::clamp<ULONGLONG>(900 + text.size() * 62, 1800, 9000);
    g_queue.push_back({who, text, whoColor ? whoColor : 0xFFD479FF, durMs, now});
}

void sayWhen(std::function<bool()> started, const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs,
             uint32_t whoColor) {
    if (text.empty()) return;
    if (!durMs) durMs = std::clamp<ULONGLONG>(900 + text.size() * 62, 1800, 9000);
    g_waiting.push_back({std::move(started), {who, text, whoColor ? whoColor : 0xFFD479FF, durMs, now}, now});
}

void ambient(const std::string& who, const std::string& text, ULONGLONG now, ULONGLONG durMs) {
    if (text.empty() || !g_waiting.empty()) return;
    if (g_has && !g_cur.ambient && now - g_since < g_cur.durMs) return;  // the mod's line goes on
    for (const Item& q : g_queue)
        if (!q.ambient) return;
    g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [](const Item& q) { return q.ambient; }), g_queue.end());
    Item it{who, text, 0xC8C8C8FF, std::clamp<ULONGLONG>(durMs, 1500, 9000), now};
    it.ambient = true;
    if (g_split) {
        const std::vector<std::string> pieces = sentences::split(text);
        if (pieces.size() > 1) {
            const auto ms = sentences::times(pieces, durMs);
            it.text = pieces[0], it.durMs = ms[0];
            for (size_t i = 1; i < pieces.size(); i++) it.then.push_back({pieces[i], ms[i]});
        }
    }
    g_queue.push_back(it);
}

bool showing() { return g_has; }

namespace {

// A line laid out for a window of aspect `asp`: its lines, and the box's width in "pixels" of a 1000 px high window. Kept
// until the line or the window changes: wrap() and measure() ask GDI about each word, too much to do every frame.
struct Layout {
    std::string who, text;
    double asp = 0;
    std::vector<std::string> lines;
    double boxPx = 0;
};

const Layout& layoutOf(const Item& it, double asp) {
    static Layout l;
    if (l.asp == asp && l.text == it.text && l.who == it.who) return l;
    const double px = kSize * 1000.0, maxPx = kBoxShare * asp * 1000.0;
    l.who = it.who, l.text = it.text, l.asp = asp;
    l.lines = wrap(it.text, px, maxPx, kMaxLines);
    double widest = 0;
    for (const std::string& s : l.lines) widest = std::max(widest, measure(s, px));
    l.boxPx = std::max(widest, it.who.empty() ? 0.0 : measure(it.who, px * 0.72));
    return l;
}

}  // namespace

void draw(ULONGLONG now) {
    // Lines waiting for their voice: once it plays they join the queue (timed from now), and one that never starts is dropped.
    for (auto it = g_waiting.begin(); it != g_waiting.end();) {
        if (it->started()) {
            it->item.queuedAt = now;
            g_queue.push_back(it->item);
            it = g_waiting.erase(it);
        } else if (now - it->askedAt > kStartWaitMs) {
            it = g_waiting.erase(it);
        } else {
            ++it;
        }
    }
    // A line shown in pieces goes on to its next one, unless a newer line waits to replace it.
    if (g_has && !g_cur.then.empty() && g_queue.empty() && now - g_since >= g_cur.durMs) {
        Item next = g_cur;
        next.text = next.then.front().first, next.durMs = next.then.front().second;
        next.then.pop_front();
        start(next, now);
    }
    // Advance: the current one ends after its time; a waiting one that has waited too long is dropped.
    if (g_has && now - g_since >= g_cur.durMs + kFadeMs) g_has = false, g_cur.handle = 0;  // the game took its own down
    while (!g_queue.empty() && now - g_queue.front().queuedAt > kMaxWaitMs && g_queue.size() > 1) g_queue.pop_front();
    // A line of the game's own waits for nothing: it goes when one of the mod's is waiting behind it, and is dropped when
    // it could not show soon after it was said.
    while (!g_queue.empty() && g_queue.front().ambient && (g_queue.size() > 1 || now - g_queue.front().queuedAt > 1500))
        g_queue.pop_front();
    if (!g_has && !g_queue.empty()) {
        start(g_queue.front(), now);
        g_queue.pop_front();
    }
    // A line that arrives while another shows replaces it once the other has been readable for a moment (at once when the
    // one showing is a line of the game's own and the new one is the mod's).
    if (g_has && !g_queue.empty() &&
        (now - g_since >= std::min<ULONGLONG>(g_cur.durMs, 1400) || (g_cur.ambient && !g_queue.front().ambient))) {
        start(g_queue.front(), now);
        g_queue.pop_front();
    }
    if (!g_has || g_cur.handle) return;  // nothing, or the game's renderer shows it

    ULONGLONG t = now - g_since;
    double k = 1.0;
    if (t < kFadeMs) k = static_cast<double>(t) / kFadeMs;
    else if (t > g_cur.durMs) k = 1.0 - static_cast<double>(t - g_cur.durMs) / kFadeMs;

    const double asp = aspect();
    const Layout& lay = layoutOf(g_cur, asp);  // in "pixels" of a 1000 px high window; shares carry over
    const bool hasWho = !g_cur.who.empty();

    float lineH = kSize * 1.31f, padX = 0.012f, padY = 0.008f;
    float whoH = hasWho ? kSize * 0.72f * 1.35f : 0;
    float h = lineH * static_cast<float>(lay.lines.size()) + whoH + padY * 2;
    float w = static_cast<float>(lay.boxPx / (asp * 1000.0)) + padX * 2;
    float x0 = 0.5f - w / 2, y0 = kBottom - h;
    drawRect(x0, y0, w, h, withAlpha(0x0A0C12D2, k));
    float y = y0 + padY;
    if (hasWho) {
        drawText(g_cur.who.c_str(), 0.5f, y, kSize * 0.72f, withAlpha(g_cur.whoColor, k), 1);
        y += whoH;
    }
    for (const std::string& l : lay.lines) {  // a line of the game's own in grey, as the game's renderer shows it
        drawText(l.c_str(), 0.5f, y, kSize, withAlpha(g_cur.ambient ? 0xB4B4B4FF : 0xFFFFFFFF, k), 1);
        y += lineH;
    }
}

}  // namespace subtitle
