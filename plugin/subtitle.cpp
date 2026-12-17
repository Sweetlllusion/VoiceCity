// See subtitle.h.
#include "subtitle.h"

#include <algorithm>
#include <cmath>
#include <deque>

#include "game.h"
#include "main.h"

namespace subtitle {

namespace {

struct Item {
    std::string who, text;
    uint32_t whoColor;
    ULONGLONG durMs, queuedAt;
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

void start(const Item& it, ULONGLONG now) {
    g_cur = it, g_has = true, g_since = now;
}

}  // namespace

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

bool showing() { return g_has; }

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
    // Advance: the current one ends after its time; a waiting one that has waited too long is dropped.
    if (g_has && now - g_since >= g_cur.durMs + kFadeMs) g_has = false;
    while (!g_queue.empty() && now - g_queue.front().queuedAt > kMaxWaitMs && g_queue.size() > 1) g_queue.pop_front();
    if (!g_has && !g_queue.empty()) {
        start(g_queue.front(), now);
        g_queue.pop_front();
    }
    // A line that arrives while another shows replaces it once the other has been readable for a moment.
    if (g_has && !g_queue.empty() && now - g_since >= std::min<ULONGLONG>(g_cur.durMs, 1400)) {
        start(g_queue.front(), now);
        g_queue.pop_front();
    }
    if (!g_has) return;

    ULONGLONG t = now - g_since;
    double k = 1.0;
    if (t < kFadeMs) k = static_cast<double>(t) / kFadeMs;
    else if (t > g_cur.durMs) k = 1.0 - static_cast<double>(t - g_cur.durMs) / kFadeMs;

    double asp = aspect();
    double px = kSize * 1000.0;               // work in "pixels" of a 1000 px high window; shares carry over
    double maxPx = kBoxShare * asp * 1000.0;
    std::vector<std::string> lines = wrap(g_cur.text, px, maxPx, kMaxLines);
    double widest = 0;
    for (auto& l : lines) widest = std::max(widest, measure(l, px));
    double whoPx = px * 0.72;
    bool hasWho = !g_cur.who.empty();
    double whoW = hasWho ? measure(g_cur.who, whoPx) : 0;
    double boxPx = std::max(widest, whoW);

    float lineH = kSize * 1.31f, padX = 0.012f, padY = 0.008f;
    float whoH = hasWho ? kSize * 0.72f * 1.35f : 0;
    float h = lineH * static_cast<float>(lines.size()) + whoH + padY * 2;
    float w = static_cast<float>(boxPx / (asp * 1000.0)) + padX * 2;
    float x0 = 0.5f - w / 2, y0 = kBottom - h;
    drawRect(x0, y0, w, h, withAlpha(0x0A0C12D2, k));
    float y = y0 + padY;
    if (hasWho) {
        drawText(g_cur.who.c_str(), 0.5f, y, kSize * 0.72f, withAlpha(g_cur.whoColor, k), 1);
        y += whoH;
    }
    for (auto& l : lines) {
        drawText(l.c_str(), 0.5f, y, kSize, withAlpha(0xFFFFFFFF, k), 1);
        y += lineH;
    }
}

}  // namespace subtitle
