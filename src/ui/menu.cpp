// The menu's look and behaviour. Everything animates: the panel slides in, the highlight glides between rows,
// switches slide their knob, toasts fade. Right-to-left languages mirror the whole layout.
#include "menu.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "../core/core.h"
#include "../render/gfx.h"
#include "lang.h"

namespace ui {
namespace {

std::vector<Page> g_pages;
struct Level { int page, sel; };
std::vector<Level> g_stack;
bool g_open;
float g_fade, g_hl = -1, g_scroll;
std::map<const void*, float> g_knobs;
Style g_style;
CardFn g_card;
std::function<void()> g_hud;

struct Toast { std::wstring text; wchar_t icon; ULONGLONG born; };
std::map<std::string, int> g_hotkeys;
const char* g_binding = nullptr;  // the item waiting for its hotkey
std::wstring g_query;
std::wstring g_lastQuery = L"\x1";
std::vector<std::string> g_favs;  // pinned items, by English label, in the order pinned
std::vector<Toast> g_toasts;

const std::vector<Theme> kThemes = {
    {"Royal purple", 0x7B2FF7FF, 0xF107A3FF}, {"Gold", 0xB8860BFF, 0xF5D76EFF}, {"Ocean", 0x00C6FFFF, 0x0072FFFF},
    {"Crimson", 0xFF416CFF, 0xFF4B2BFF},      {"Emerald", 0x11998EFF, 0x38EF7DFF}, {"Sunset", 0xF7971EFF, 0xFFD200FF},
    {"Ice", 0x83A4D4FF, 0xB6FBFFFF},          {"Vice", 0xFF0080FF, 0x00E5FFFF},
};

float k() { return g_style.scale / 100.f; }
uint32_t A(uint32_t c, float m) {
    uint32_t a = uint32_t(std::clamp((c & 255) * m, 0.f, 255.f));
    return (c & 0xFFFFFF00u) | a;
}
uint32_t alpha(uint32_t c, uint8_t a) { return (c & 0xFFFFFF00u) | a; }
float approach(float v, float target, float rate) { return v + (target - v) * std::min(1.f, rate); }

// ---- keys ------------------------------------------------------------------------------------------------------
struct Repeat { bool down; ULONGLONG next; int count; uint32_t seen; bool init; };
std::map<int, Repeat> g_rep;

// A press is the key going down since the last look: seen either by the sampler thread (taps shorter than a frame)
// or by this frame's own reading.
bool tapped(Repeat& r, int vk, bool d) {
    uint32_t c = jm::keyPresses(vk);
    bool hit = (r.init && c != r.seen) || (d && !r.down);
    r.seen = c, r.init = true;
    return hit;
}

bool pressedOnce(int vk) {
    bool d = jm::keyDown(vk);
    Repeat& r = g_rep[vk];
    bool hit = tapped(r, vk, d);
    r.down = d;
    return hit;
}

bool pressedRepeat(int vk) {
    bool d = jm::keyDown(vk);
    Repeat& r = g_rep[vk];
    ULONGLONG now = GetTickCount64();
    bool hit = false;
    if (tapped(r, vk, d)) hit = true, r.next = now + 380, r.count = 0;
    else if (d && now >= r.next) hit = true, r.count++, r.next = now + (r.count > 8 ? 35 : 80);
    r.down = d;
    return hit;
}

bool anyRepeat(int a, int b) {
    bool x = pressedRepeat(a), y = pressedRepeat(b);
    return x || y;
}
bool anyOnce(int a, int b) {
    bool x = pressedOnce(a), y = pressedOnce(b);
    return x || y;
}

const int kMenuKeys[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK, VK_NUMPAD8, VK_NUMPAD2, VK_NUMPAD4,
                         VK_NUMPAD6, VK_NUMPAD5, VK_NUMPAD0, VK_ESCAPE, VK_TAB, VK_PRIOR, VK_NEXT};

bool selectable(const Item& it) { return it.kind != Kind::Separator && it.kind != Kind::Info; }

Level& top() { return g_stack.back(); }
Page& cur() { return g_pages[top().page]; }

void moveSel(int dir) {
    auto& items = cur().items;
    if (items.empty()) return;
    int n = int(items.size()), s = top().sel;
    for (int i = 0; i < n; i++) {
        s = (s + dir + n) % n;
        if (selectable(items[s])) break;
    }
    top().sel = s;
}

void fixSel() {
    auto& items = cur().items;
    if (items.empty()) return;
    if (top().sel >= int(items.size())) top().sel = 0;
    if (!selectable(items[top().sel])) moveSel(1);
}

void change(Item& it, int dir) {
    if (!it.value) return;
    if (it.kind == Kind::Choice) {
        int n = it.max - it.min + 1;
        *it.value = it.min + ((*it.value - it.min + dir) % n + n) % n;
    } else {
        *it.value = std::clamp(*it.value + dir * it.step, it.min, it.max);
    }
    if (!it.applyOnEnter && it.run) it.run();
}

std::wstring lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}

// The search page: every item of every other page whose label (translated or English) holds the query.
void refreshSearch(Page& pg) {
    if (g_query == g_lastQuery) return;
    g_lastQuery = g_query;
    pg.items.clear();
    Item box;
    box.kind = Kind::Info, box.icon = 0xE721, box.raw = g_query.empty() ? T("Type to search") : g_query + L"_";
    pg.items.push_back(box);
    if (g_query.empty()) return;
    std::wstring q = lower(g_query);
    for (const Page& other : g_pages) {
        if (other.search || other.favs) continue;
        for (const Item& it : other.items) {
            if (it.kind == Kind::Separator || it.kind == Kind::Info || !*it.label) continue;
            std::wstring a = lower(T(it.label)), b = lower(jm::wide(it.label));
            if (a.find(q) == std::wstring::npos && b.find(q) == std::wstring::npos) continue;
            pg.items.push_back(it);
            if (pg.items.size() > 40) return;
        }
    }
}

// What a printable key types, in the keyboard layout of the game's window (Arabic typing works too).
std::wstring typed(int vk) {
    BYTE state[256] = {};
    if (jm::keyDown(VK_SHIFT)) state[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 1;
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    wchar_t buf[8] = {};
    int n = ToUnicodeEx(UINT(vk), MapVirtualKeyExW(UINT(vk), MAPVK_VK_TO_VSC, layout), state, buf, 8, 4, layout);
    return n > 0 ? std::wstring(buf, size_t(n)) : std::wstring();
}

void trigger(Item& it) {
    switch (it.kind) {
        case Kind::Toggle:
            if (it.flag) *it.flag = !*it.flag;
            if (it.run) it.run();
            notify((it.flag && *it.flag ? L"\u2714 " : L"\u2716 ") + T(it.label), it.icon);
            break;
        case Kind::Choice:
        case Kind::Number:
            change(it, 1);
            if (it.applyOnEnter && it.run) it.run();
            notify(T(it.label) + L": " + (it.show ? it.show(*it.value) : std::to_wstring(*it.value)), it.icon);
            break;
        case Kind::Action:
            if (it.run) it.run();
            break;
        default: break;
    }
}

Item* findItem(const char* label) {
    for (Page& pg : g_pages)
        if (!pg.search && !pg.favs)
            for (Item& it : pg.items)
                if (*it.label && !strcmp(it.label, label)) return &it;
    return nullptr;
}

bool pinned(const char* label) { return *label && std::find(g_favs.begin(), g_favs.end(), label) != g_favs.end(); }

// The favourites page: a live copy of every pinned item, so toggles and sliders work right there.
void refreshFavs(Page& pg) {
    pg.items.clear();
    for (const std::string& label : g_favs)
        if (Item* it = findItem(label.c_str())) pg.items.push_back(*it);
    if (pg.items.empty()) pg.items.push_back(info("Press Tab on any option to pin it here", 0xE734, [] { return std::wstring(); }));
}

void refreshFavsPages() {
    for (Page& pg : g_pages)
        if (pg.favs) refreshFavs(pg);
}

void togglePin(const Item& it) {
    if (!*it.label || it.kind == Kind::Separator || it.kind == Kind::Info) return;
    auto at = std::find(g_favs.begin(), g_favs.end(), it.label);
    if (at == g_favs.end()) g_favs.push_back(it.label), notify(lang::trf("Pinned: {}", T(it.label)), 0xE735);
    else g_favs.erase(at), notify(lang::trf("Unpinned: {}", T(it.label)), 0xE734);
    refreshFavsPages();
    fixSel();
}

void runHotkeys() {
    for (auto& [label, vk] : g_hotkeys)
        if (vk && vk != g_style.openKey && pressedOnce(vk))
            if (Item* it = findItem(label.c_str())) trigger(*it);
}

bool bindKey() {  // true while waiting for the key
    if (!g_binding) return false;
    jm::blockKeysThisFrame(kMenuKeys, int(std::size(kMenuKeys)));
    for (int vk = 8; vk < 255; vk++) {
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL ||
            vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU || vk == VK_RETURN)
            continue;
        if (!pressedOnce(vk)) continue;
        if (vk == VK_ESCAPE) {
            notify(T("Hotkey cancelled"), 0xE711);
        } else if (vk == VK_BACK || vk == VK_DELETE) {
            g_hotkeys.erase(g_binding);
            notify(T("Hotkey removed"), 0xE74D);
        } else if (vk == g_style.openKey) {
            notify(T("That key opens the menu"), 0xE7BA);
            continue;
        } else {
            g_hotkeys[g_binding] = vk;
            notify(lang::trf("Hotkey set: {}", keyName(vk)), 0xE765);
        }
        g_binding = nullptr;
        return true;
    }
    return true;
}

void input() {
    if (!jm::gameHasFocus()) return;
    jm::setOpenKey(g_style.openKey);
    if (bindKey()) return;
    bool searching = g_open && !g_stack.empty() && cur().search;
    if (!searching) runHotkeys();
    if (pressedOnce(g_style.openKey)) open(!g_open);
    if (!g_open) return;
    if (searching) {
        static int all[256];
        int n = 0;
        for (int vk = 1; vk < 255; vk++) all[n++] = vk;
        jm::blockKeysThisFrame(all, n);  // every key goes to the search box, none to the game
        for (int vk = 0x20; vk < 0xE5; vk++) {
            bool printable = vk == 0x20 || (vk >= 0x30 && vk <= 0x39) || (vk >= 0x41 && vk <= 0x5A) || (vk >= 0xBA && vk <= 0xE4);
            if (!printable || !pressedRepeat(vk)) continue;
            std::wstring t = typed(vk);
            if (!t.empty() && t[0] >= 0x20 && g_query.size() < 24) g_query += t;
        }
        if (pressedRepeat(VK_BACK)) {
            if (g_query.empty()) { g_stack.pop_back(); g_hl = -1; return; }
            g_query.pop_back();
        }
        refreshSearch(cur());
    } else {
        jm::blockKeysThisFrame(kMenuKeys, int(std::size(kMenuKeys)));
    }
    fixSel();
    auto& items = cur().items;
    bool flip = lang::rtl();
    if (anyRepeat(VK_UP, VK_NUMPAD8)) moveSel(-1);
    if (anyRepeat(VK_DOWN, VK_NUMPAD2)) moveSel(1);
    if (!items.empty() && pressedRepeat(VK_PRIOR)) top().sel = std::max(0, top().sel - 10), fixSel();
    if (!items.empty() && pressedRepeat(VK_NEXT)) top().sel = std::min(int(items.size()) - 1, top().sel + 10), fixSel();
    if (!searching && !items.empty() && pressedOnce(VK_TAB)) {
        togglePin(items[top().sel]);
        return;
    }
    if (items.empty()) {
        if (anyOnce(VK_BACK, VK_NUMPAD0)) {
            if (g_stack.size() > 1) g_stack.pop_back();
            else open(false);
        }
        return;
    }
    Item& it = items[top().sel];
    int lr = (anyRepeat(VK_RIGHT, VK_NUMPAD6) ? 1 : 0) - (anyRepeat(VK_LEFT, VK_NUMPAD4) ? 1 : 0);
    if (lr && flip) lr = -lr;
    if (lr && (it.kind == Kind::Choice || it.kind == Kind::Number)) change(it, lr);
    if (jm::keyDown(VK_SHIFT) && pressedOnce(VK_RETURN)) {
        if (*it.label && (it.kind == Kind::Toggle || it.kind == Kind::Action || it.kind == Kind::Choice || it.kind == Kind::Number)) {
            g_binding = it.label;
            notify(lang::trf("Press a key for: {}", T(it.label)), 0xE765);
        }
        return;
    }
    if (anyOnce(VK_RETURN, VK_NUMPAD5)) {
        switch (it.kind) {
            case Kind::Action: if (it.run) it.run(); break;
            case Kind::Toggle:
                if (it.flag) *it.flag = !*it.flag;
                if (it.run) it.run();
                break;
            case Kind::Choice:
            case Kind::Number: if (it.applyOnEnter && it.run) it.run(); break;
            case Kind::Link:
                if (it.page >= 0) {
                    g_stack.push_back({it.page, 0}), g_hl = -1, g_scroll = 0;
                    if (g_pages[it.page].search) g_query.clear(), g_lastQuery = L"\x1", refreshSearch(g_pages[it.page]);
                    if (g_pages[it.page].favs) refreshFavs(g_pages[it.page]);
                }
                break;
            default: break;
        }
    }
    if (searching) return;
    if (anyOnce(VK_BACK, VK_NUMPAD0)) {
        if (g_stack.size() > 1) g_stack.pop_back(), g_hl = -1;
        else open(false);
    }
}

// ---- drawing ---------------------------------------------------------------------------------------------------
std::wstring valueText(const Item& it) {
    if (!it.value) return L"";
    if (it.show) return it.show(*it.value);
    return std::to_wstring(*it.value);
}

void drawSwitch(float x, float y, float s, bool on, const void* id, float f, const Theme& th) {
    float& knob = g_knobs[id];
    knob = approach(knob, on ? 1.f : 0.f, 0.35f);
    float w = 42 * s, h = 22 * s;
    if (knob > 0.02f) gfx::gradient(x, y, w, h, A(th.a, f * knob), A(th.b, f * knob), true, h / 2);
    gfx::rect(x, y, w, h, A(0x3A3A4CFF, f * (1 - knob)), h / 2);
    gfx::outline(x, y, w, h, A(0xFFFFFF22, f), 1, h / 2);
    float kx = x + h / 2 + knob * (w - h);
    gfx::circle(kx, y + h / 2, h / 2 - 3 * s, A(on ? 0xFFFFFFFF : 0xB8B8C8FF, f));
}

void drawToasts(float f0) {
    (void)f0;
    ULONGLONG now = GetTickCount64();
    g_toasts.erase(std::remove_if(g_toasts.begin(), g_toasts.end(), [&](const Toast& t) { return now - t.born > 4200; }),
                   g_toasts.end());
    const Theme& th = kThemes[g_style.theme % kThemes.size()];
    float sw = 1080.f * gfx::screenAspect();
    float w = 400, h = 62, x = sw - w - 34, y = 34;
    bool rtl = lang::rtl();
    for (const Toast& t : g_toasts) {
        float age = float(now - t.born);
        float f = std::min({1.f, age / 220.f, (4200 - age) / 400.f});
        float slide = (1 - std::min(1.f, age / 260.f)) * 40;
        float tx = x + slide;
        gfx::shadow(tx, y, w, h, 12, 18, A(0x000000C0, f));
        gfx::rect(tx, y, w, h, A(0x101018F2, f), 12);
        gfx::gradient(rtl ? tx + w - 5 : tx, y, 5, h, A(th.a, f), A(th.b, f), false, 2);
        float ix = rtl ? tx + w - 52 : tx + 10;
        gfx::circle(ix + 21, y + h / 2, 17, A(alpha(th.a, 0x40), f));
        gfx::icon(t.icon ? t.icon : 0xE946, ix, y, 42, h, 17, A(0xFFFFFFFF, f));
        gfx::text(t.text, rtl ? tx + 14 : tx + 62, y, w - 80, h, 16, A(0xF2F2F8FF, f), rtl ? gfx::RIGHT : gfx::LEFT);
        // the time left, as a thin bar
        float left = std::clamp(1 - age / 4200.f, 0.f, 1.f);
        gfx::rect(tx + 10, y + h - 4, (w - 20) * left, 2, A(alpha(th.b, 0xA0), f), 1);
        y += h + 10;
    }
}

void drawMenu() {
    const Theme& th = kThemes[g_style.theme % kThemes.size()];
    const float s = k(), f = g_fade;
    const bool rtl = lang::rtl();
    const float W = 480 * s, headH = 132 * s, subH = 42 * s, rowH = 44 * s, footH = 70 * s, R = 18 * s;
    const float X = g_style.x + (1 - f) * -40 * (rtl ? -1 : 1), Y = 70;
    Page& pg = cur();
    auto& items = pg.items;
    int rows = std::clamp(g_style.rows, 5, 16);
    int n = int(items.size()), shown = std::min(n, rows);
    float listH = std::max(shown, 1) * rowH;
    float H = headH + subH + listH + footH;
    // mirrored x for a box at offset ox (from the leading edge) of width w
    auto mx = [&](float ox, float w) { return rtl ? X + W - ox - w : X + ox; };

    gfx::shadow(X, Y, W, H, R, 34 * s, A(0x000000E0, f));
    gfx::rect(X, Y, W, H, A(0x0C0C14F0, f), R);

    // header
    gfx::gradient(X, Y, W, headH, A(th.a, f), A(th.b, f), true, R);
    gfx::gradient(X, Y + headH - R, W, R, A(th.a, f), A(th.b, f), true, 0);
    gfx::clip(X, Y, W, headH);
    gfx::circle(mx(W - 60 * s, 0), Y + 18 * s, 120 * s, A(0xFFFFFF14, f));
    gfx::circle(mx(W - 10 * s, 0), Y + 120 * s, 80 * s, A(0xFFFFFF10, f));
    float t = float(GetTickCount64() % 4200) / 4200.f;
    float band = X - 140 * s + t * (W + 280 * s);
    gfx::gradient(band, Y, 70 * s, headH, A(0xFFFFFF00, f), A(0xFFFFFF30, f), true);
    gfx::gradient(band + 70 * s, Y, 70 * s, headH, A(0xFFFFFF30, f), A(0xFFFFFF00, f), true);
    gfx::gradient(X, Y + headH - 50 * s, W, 50 * s, A(0x00000000, f), A(0x00000040, f), false);
    gfx::unclip();
    // logo badge and title (the title stays Latin, so it is laid out left to right on both sides)
    float bx = mx(22 * s, 62 * s);
    gfx::circle(bx + 31 * s, Y + headH / 2, 31 * s, A(0x00000040, f));
    gfx::outline(bx, Y + headH / 2 - 31 * s, 62 * s, 62 * s, A(0xFFFFFF90, f), 2 * s, 31 * s);
    gfx::text(L"J", bx, Y + headH / 2 - 31 * s, 62 * s, 62 * s, 38 * s, A(0xFFFFFFFF, f), gfx::CENTER, gfx::TITLE, 700);
    float tw1 = gfx::textWidth(L"JOKER", 50 * s, gfx::TITLE, 700), tw2 = gfx::textWidth(L"MENU", 50 * s, gfx::TITLE, 300);
    float tx = rtl ? X + W - 100 * s - tw1 - tw2 - 8 * s : X + 100 * s;
    gfx::text(L"JOKER", tx, Y + 26 * s, tw1 + 4, 60 * s, 50 * s, A(0xFFFFFFFF, f), gfx::LEFT, gfx::TITLE, 700);
    gfx::text(L"MENU", tx + tw1 + 8 * s, Y + 26 * s, tw2 + 4, 60 * s, 50 * s, A(0xFFFFFFE0, f), gfx::LEFT, gfx::TITLE, 300);
    gfx::text(T("GTA VI · STORY MODE"), mx(100 * s, 340 * s), Y + 82 * s, 340 * s, 24 * s, 14 * s, A(0xFFFFFFC8, f),
              rtl ? gfx::RIGHT : gfx::LEFT, gfx::BODY, 600);

    // sub header: the page and where you are in it
    float sy = Y + headH;
    gfx::rect(X, sy, W, subH, A(0x08080EF5, f));
    gfx::icon(pg.icon, mx(14 * s, 28 * s), sy, 28 * s, subH, 16 * s, A(th.b, f));
    gfx::text(T(pg.title), mx(48 * s, 300 * s), sy, 300 * s, subH, 17 * s, A(0xFFFFFFFF, f), rtl ? gfx::RIGHT : gfx::LEFT,
              gfx::BODY, 600);
    int pos = 0, total = 0;
    for (int i = 0; i < n; i++)
        if (selectable(items[i])) total++, pos += i <= top().sel ? 1 : 0;
    gfx::text(std::to_wstring(pos) + L" / " + std::to_wstring(total), mx(W - 110 * s, 96 * s), sy, 96 * s, subH, 14 * s,
              A(0x9A9AB2FF, f), rtl ? gfx::LEFT : gfx::RIGHT);
    gfx::gradient(X, sy + subH - 2 * s, W, 2 * s, A(th.a, f), A(th.b, f), true);

    // rows
    float ly = sy + subH;
    int sel = n ? top().sel : 0;
    float targetScroll = std::clamp(float(sel - rows / 2), 0.f, float(std::max(0, n - rows)));
    g_scroll = approach(g_scroll, targetScroll, 0.3f);
    if (g_hl < 0) g_hl = float(sel);
    g_hl = approach(g_hl, float(sel), 0.32f);
    gfx::clip(X, ly, W, listH);
    if (n) {
        float hy = ly + (g_hl - g_scroll) * rowH;
        float hx = X + 8 * s, hw = W - 16 * s;
        gfx::gradient(hx, hy + 3 * s, hw, rowH - 6 * s, A(rtl ? alpha(th.a, 0x10) : alpha(th.a, 0x70), f),
                      A(rtl ? alpha(th.a, 0x70) : alpha(th.a, 0x10), f), true, 9 * s);
        gfx::gradient(mx(8 * s, 4 * s), hy + 9 * s, 4 * s, rowH - 18 * s, A(th.a, f), A(th.b, f), false, 2 * s);
    }
    int first = int(std::floor(g_scroll));
    for (int i = std::max(0, first - 1); i < std::min(n, first + rows + 2); i++) {
        Item& it = items[i];
        float ry = ly + (i - g_scroll) * rowH;
        bool on = i == sel;
        uint32_t txt = on ? 0xFFFFFFFF : 0xD4D4E0FF;
        if (it.kind == Kind::Separator) {
            gfx::text(T(it.label), mx(22 * s, W - 44 * s), ry + 8 * s, W - 44 * s, rowH - 8 * s, 13 * s, A(th.b, f),
                      rtl ? gfx::RIGHT : gfx::LEFT, gfx::BODY, 700);
            continue;
        }
        if (it.icon) gfx::icon(it.icon, mx(20 * s, 26 * s), ry, 26 * s, rowH, 17 * s, A(on ? th.b : 0x8E8EA8FF, f));
        float labelX = it.icon ? 56 * s : 22 * s;
        gfx::text(it.raw.empty() ? T(it.label) : it.raw, mx(labelX, 250 * s), ry, 250 * s, rowH, 17.5f * s, A(txt, f), rtl ? gfx::RIGHT : gfx::LEFT,
                  gfx::BODY, on ? 600 : 400);
        if (pinned(it.label) && !cur().favs) {
            float px = mx(labelX - 14 * s, 12 * s);  // a small gold star between the icon and the label
            gfx::icon(0xE735, px, ry, 12 * s, rowH, 9 * s, A(0xFFC857FF, f));
        }
        if (*it.label) {
            auto hk = g_hotkeys.find(it.label);
            if (hk != g_hotkeys.end()) {
                std::wstring kn = keyName(hk->second);
                float kw = gfx::textWidth(kn, 11 * s, gfx::BODY, 700) + 12 * s;
                float lw = std::min(gfx::textWidth(it.raw.empty() ? T(it.label) : it.raw, 17.5f * s, gfx::BODY, on ? 600 : 400), 240 * s);
                float kx = mx(labelX + lw + 8 * s, kw);
                gfx::rect(kx, ry + (rowH - 18 * s) / 2, kw, 18 * s, A(alpha(th.a, 0x50), f), 5 * s);
                gfx::text(kn, kx, ry + (rowH - 18 * s) / 2, kw, 18 * s, 11 * s, A(0xFFFFFFFF, f), gfx::CENTER, gfx::BODY, 700);
            }
        }
        switch (it.kind) {
            case Kind::Toggle:
                drawSwitch(mx(W - 66 * s, 42 * s), ry + (rowH - 22 * s) / 2, s, it.flag && *it.flag, it.flag, f, th);
                break;
            case Kind::Choice:
            case Kind::Number: {
                std::wstring v = valueText(it);
                float vw = 150 * s, vx = mx(W - 24 * s - vw, vw);
                gfx::icon(rtl ? 0xE76C : 0xE76B, vx, ry, 18 * s, rowH, 11 * s, A(on ? 0xFFFFFFFF : 0x6E6E88FF, f));
                gfx::icon(rtl ? 0xE76B : 0xE76C, vx + vw - 18 * s, ry, 18 * s, rowH, 11 * s, A(on ? 0xFFFFFFFF : 0x6E6E88FF, f));
                gfx::text(v, vx + 18 * s, ry, vw - 36 * s, rowH, 15.5f * s, A(on ? 0xFFFFFFFF : 0xB8B8CCFF, f), gfx::CENTER);
                if (it.kind == Kind::Number && it.max > it.min) {
                    float p = float(*it.value - it.min) / float(it.max - it.min);
                    float bw = vw - 50 * s, bx2 = vx + 25 * s, by = ry + rowH - 9 * s;
                    gfx::rect(bx2, by, bw, 3 * s, A(0xFFFFFF1A, f), 1.5f * s);
                    if (rtl) gfx::gradient(bx2 + bw * (1 - p), by, bw * p, 3 * s, A(th.b, f), A(th.a, f), true, 1.5f * s);
                    else gfx::gradient(bx2, by, bw * p, 3 * s, A(th.a, f), A(th.b, f), true, 1.5f * s);
                }
                break;
            }
            case Kind::Link:
                gfx::icon(rtl ? 0xE76B : 0xE76C, mx(W - 44 * s, 24 * s), ry, 24 * s, rowH, 12 * s, A(on ? 0xFFFFFFFF : 0x6E6E88FF, f));
                break;
            case Kind::Info:
                if (it.info) gfx::text(it.info(), mx(W - 224 * s, 200 * s), ry, 200 * s, rowH, 15.5f * s, A(0xE8E8F2FF, f),
                                       rtl ? gfx::LEFT : gfx::RIGHT, gfx::BODY, 600);
                break;
            default: break;
        }
        if (i + 1 < n && !on && i + 1 != sel)
            gfx::rect(X + 22 * s, ry + rowH - 1, W - 44 * s, 1, A(0xFFFFFF0C, f));
    }
    gfx::unclip();
    if (n > rows) {  // scroll bar
        float trackH = listH - 16 * s, thumbH = std::max(24 * s, trackH * rows / n);
        float ty = ly + 8 * s + (trackH - thumbH) * (g_scroll / float(n - rows));
        float sx = mx(W - 5 * s, 3 * s);
        gfx::rect(sx, ly + 8 * s, 3 * s, trackH, A(0xFFFFFF10, f), 1.5f * s);
        gfx::gradient(sx, ty, 3 * s, thumbH, A(th.a, f), A(th.b, f), false, 1.5f * s);
    }

    // footer: what the selected item does, and the keys
    float fy = ly + listH;
    gfx::rect(X, fy, W, footH - R, A(0x08080EF5, f));
    gfx::rect(X, fy, W, footH, A(0x08080EF5, f), R);
    gfx::gradient(X, fy, W, 2 * s, A(th.a, f), A(th.b, f), true);
    const char* desc = n ? items[sel].desc : "";
    gfx::icon(0xE946, mx(16 * s, 22 * s), fy + 8 * s, 22 * s, 30 * s, 13 * s, A(th.b, f));
    gfx::text(*desc ? T(desc) : T("Choose an option"), mx(44 * s, W - 60 * s), fy + 8 * s, W - 60 * s, 30 * s, 14.5f * s,
              A(0xC8C8D8FF, f), rtl ? gfx::RIGHT : gfx::LEFT);
    gfx::text(T(g_binding ? "Press a key · Esc: cancel · Delete: remove" : "Arrows: move · Enter: select · Tab: favourite · Shift+Enter: hotkey"), mx(16 * s, W - 32 * s), fy + 38 * s, W - 32 * s,
              24 * s, 12 * s, A(0x7A7A92FF, f), rtl ? gfx::RIGHT : gfx::LEFT);

    if (g_card && g_style.sidePanel) {
        float cw = 330 * s;
        float sw = 1080.f * gfx::screenAspect();
        float cx = X + W + 18 * s + cw <= sw ? X + W + 18 * s : X - cw - 18 * s;  // the side with room
        g_card(cx, Y + headH + subH, cw);
    }
}

}  // namespace

Item action(const char* l, const char* d, wchar_t ic, std::function<void()> run) {
    Item it;
    it.kind = Kind::Action, it.label = l, it.desc = d, it.icon = ic, it.run = std::move(run);
    return it;
}
Item toggle(const char* l, const char* d, wchar_t ic, bool* flag, std::function<void()> changed) {
    Item it;
    it.kind = Kind::Toggle, it.label = l, it.desc = d, it.icon = ic, it.flag = flag, it.run = std::move(changed);
    return it;
}
Item choice(const char* l, const char* d, wchar_t ic, int* v, std::vector<const char*> names, std::function<void()> changed,
            bool onEnter) {
    Item it;
    it.kind = Kind::Choice, it.label = l, it.desc = d, it.icon = ic, it.value = v, it.min = 0;
    it.max = int(names.size()) - 1, it.run = std::move(changed), it.applyOnEnter = onEnter;
    it.show = [names](int i) { return i >= 0 && i < int(names.size()) ? T(names[i]) : std::wstring(); };
    return it;
}
Item number(const char* l, const char* d, wchar_t ic, int* v, int mn, int mx, int step, std::function<std::wstring(int)> show,
            std::function<void()> changed, bool onEnter) {
    Item it;
    it.kind = Kind::Number, it.label = l, it.desc = d, it.icon = ic, it.value = v, it.min = mn, it.max = mx, it.step = step;
    it.show = std::move(show), it.run = std::move(changed), it.applyOnEnter = onEnter;
    return it;
}
Item link(const char* l, const char* d, wchar_t ic, int page) {
    Item it;
    it.kind = Kind::Link, it.label = l, it.desc = d, it.icon = ic, it.page = page;
    return it;
}
Item info(const char* l, wchar_t ic, std::function<std::wstring()> text) {
    Item it;
    it.kind = Kind::Info, it.label = l, it.icon = ic, it.info = std::move(text);
    return it;
}
Item separator(const char* l) {
    Item it;
    it.kind = Kind::Separator, it.label = l;
    return it;
}

int addPage(Page p) {
    g_pages.push_back(std::move(p));
    return int(g_pages.size()) - 1;
}
Page& page(int i) { return g_pages[i]; }
const std::vector<Theme>& themes() { return kThemes; }
Style& style() { return g_style; }
void setCard(CardFn fn) { g_card = std::move(fn); }
void setHud(std::function<void()> fn) { g_hud = std::move(fn); }

void notify(const std::wstring& text, wchar_t icon) {
    if (g_toasts.size() >= 5) g_toasts.erase(g_toasts.begin());
    g_toasts.push_back({text, icon, GetTickCount64()});
}

void open(bool on) {
    g_open = on;
    if (on && g_stack.empty() && !g_pages.empty()) g_stack.push_back({0, 0});
}
bool isOpen() { return g_open; }

void tick() {
    input();
    g_fade = approach(g_fade, g_open ? 1.f : 0.f, 0.25f);
    if (g_fade < 0.01f) g_fade = 0;
    gfx::begin();
    if (g_hud) g_hud();
    if (g_fade > 0 && !g_stack.empty()) drawMenu();
    drawToasts(1);
    gfx::end();
}

}  // namespace ui

namespace ui {
std::map<std::string, int>& hotkeys() { return g_hotkeys; }
std::vector<std::string>& favourites() { return g_favs; }
void setSearchText(const std::wstring& q) {
    g_query = q;
    if (!g_stack.empty()) refreshSearch(cur());
}
std::wstring keyName(int vk) {
    switch (vk) {
        case VK_MULTIPLY: return L"Num *";
        case VK_ADD: return L"Num +";
        case VK_SUBTRACT: return L"Num -";
        case VK_DIVIDE: return L"Num /";
        case VK_DECIMAL: return L"Num .";
        case VK_INSERT: return L"Insert";
        case VK_DELETE: return L"Delete";
        case VK_HOME: return L"Home";
        case VK_END: return L"End";
        case VK_PRIOR: return L"PgUp";
        case VK_NEXT: return L"PgDn";
        default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
    wchar_t name[32] = {};
    LONG sc = LONG(MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC)) << 16;
    if (GetKeyNameTextW(sc, name, 32) > 0) return name;
    return L"#" + std::to_wstring(vk);
}
void go(int pg, int sel) {
    open(true);
    g_stack.clear();
    g_stack.push_back({0, 0});
    if (pg > 0) g_stack.push_back({pg, sel});
    else g_stack.back().sel = sel;
    g_hl = -1;
}
}  // namespace ui
