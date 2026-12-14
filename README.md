# JokerMenu

منيو مودات لـ GTA VI (وضع القصة فقط) يعمل مع طبقات التشغيل على PC: **VODKA** و larp و darner.
مكتوب من الصفر بـ C++، رسم بـ Direct2D/DirectWrite، دعم كامل للعربية (حروف موصولة واتجاه من اليمين لليسار) و9 لغات.

A story-mode menu for GTA VI on PC under the Xbox layers (VODKA, larp, darner). Written from scratch in C++,
drawn with Direct2D/DirectWrite, with full right-to-left Arabic and nine languages.

## التثبيت / Install

1. انسخ محتوى `dist\mods\` إلى مجلد mods تبع VODKA: `%LOCALAPPDATA%\VODKA\mods\`
   - `JokerMenu.dll`
   - `JokerMenu\lang\*.txt`
2. شغّل اللعبة من VODKA، واضغط **F8** لفتح المنيو.

| الزر | الوظيفة |
|---|---|
| F8 | فتح وإغلاق (قابل للتغيير من الإعدادات) |
| ↑ ↓ / Num8 Num2 | تنقّل |
| ← → / Num4 Num6 | تغيير القيمة |
| Enter / Num5 | اختيار |
| Backspace / Num0 | رجوع |

الإعدادات تنحفظ في `mods\JokerMenu\JokerMenu.ini`، والسجل في `mods\JokerMenu.log`.

## اللغات / Languages

العربية، English، Türkçe، Français، Español، Deutsch، Русский، Português، Italiano، 简体中文.
لإضافة لغة: انسخ `lang/ar.txt` باسم رمز اللغة (مثل `fa.txt`)، غيّر سطر `language:` وترجم ما بعد ` = ` في كل سطر.

## البناء / Build

Visual Studio 2022 (C++), CMake, Ninja, Node.js: `build.bat`. Output: `dist\mods\`.
`build\JokerPreview.exe --dir dist\mods --lang ar` shows the menu over a stand-in window, without the game.

## How it works

- `src/core/core.cpp` finds the game image the layer maps, binds the game's script functions by the id each handler
  carries, and runs the menu once per frame as a fiber inside one game script thread (a detour on `PLAYER_PED_ID`).
- `src/core/input.cpp` keeps the menu's keys from the game while it is open (`GetAsyncKeyState`).
- `src/render/overlay.cpp` paints a click-through layered window over the game with Direct2D.
- `src/ui/` the menu engine and languages; `src/features/` the pages and what they do.
- `tools/gen_natives.js` makes `src/core/natives.gen.h` from the NativeDB for the names in `tools/natives.txt`.

Offline story mode only: it stays off if an anti-cheat module is in the process.

See [NOTICE.md](NOTICE.md) for third-party material.
