// The menu: pages of items, drawn with gfx and driven by the keyboard.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ui {

enum class Kind { Action, Toggle, Choice, Number, Link, Info, Separator };

struct Item {
    Kind kind = Kind::Action;
    const char* label = "";  // English; shown translated
    std::wstring raw;        // shown as it is instead (names the player chose)
    const char* desc = "";
    wchar_t icon = 0;        // a Segoe Fluent / MDL2 glyph
    bool* flag = nullptr;    // Toggle
    int* value = nullptr;    // Choice, Number
    int min = 0, max = 0, step = 1;
    std::function<std::wstring(int)> show;  // Choice / Number: the value's text
    std::function<std::wstring()> info;     // Info: the right-hand text, live
    std::function<void()> run;              // Action; Toggle and Choice/Number after a change
    int page = -1;                          // Link
    bool applyOnEnter = false;              // Choice/Number: change only on Enter, the value's run then
};

struct Page {
    const char* title;
    wchar_t icon;
    std::vector<Item> items;
    bool search = false;  // typing filters every item of every page into this one
    bool favs = false;    // shows the pinned items (Tab pins and unpins)
};

// builders
Item action(const char* label, const char* desc, wchar_t icon, std::function<void()> run);
Item toggle(const char* label, const char* desc, wchar_t icon, bool* flag, std::function<void()> changed = nullptr);
Item choice(const char* label, const char* desc, wchar_t icon, int* value, std::vector<const char*> names,
            std::function<void()> changed = nullptr, bool applyOnEnter = false);
Item number(const char* label, const char* desc, wchar_t icon, int* value, int min, int max, int step,
            std::function<std::wstring(int)> show, std::function<void()> changed = nullptr, bool applyOnEnter = false);
Item link(const char* label, const char* desc, wchar_t icon, int page);
Item info(const char* label, wchar_t icon, std::function<std::wstring()> text);
Item separator(const char* label);

int addPage(Page p);  // returns its index
Page& page(int index);

struct Theme {
    const char* name;
    uint32_t a, b;  // the accent gradient
};
const std::vector<Theme>& themes();

struct Style {
    int theme = 0;
    int x = 70;            // the panel's left edge, 1080p pixels
    int scale = 100;       // percent
    int rows = 10;         // visible rows
    int openKey = 0x77;    // F8
    bool sounds = false;
    bool sidePanel = true; // the live info card beside the menu
};
Style& style();

void notify(const std::wstring& text, wchar_t icon = 0xE946);  // toasts, top right

void open(bool on);
bool isOpen();
void tick();  // reads keys, draws; once per frame on the script thread

// The card beside the menu (live player stats); set by the features.
using CardFn = std::function<void(float x, float y, float w)>;
void setCard(CardFn fn);
// Drawn every frame under the menu, open or not (speedometer, crosshair...).
void setHud(std::function<void()> fn);

}  // namespace ui

namespace ui {
void go(int page, int sel);  // opens the menu on that page (the preview tool)
// Hotkeys: Shift+Enter on an item, then a key. Keyed by the item's English label.
std::map<std::string, int>& hotkeys();
// Favourites: Tab on an item pins it to the favourites page. Keyed by the item's English label.
std::vector<std::string>& favourites();
std::wstring keyName(int vk);
void setSearchText(const std::wstring& q);  // the preview tool
}
