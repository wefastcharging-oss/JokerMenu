// JokerMenu's engine: finds the game inside the layer (VODKA, larp, darner), binds its script functions, and runs the
// menu once per game frame on the game's own script thread.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace jm {

void log(const char* fmt, ...);
const std::wstring& modDir();  // the folder JokerMenu.dll is in (VODKA's mods folder)
std::string utf8(const std::wstring& w);
std::wstring wide(const std::string& s);

bool nativeBound(uint64_t id);
size_t nativeCount();
void wait(DWORD ms);  // gives the frame back to the game; only inside the menu script
bool inScript();

// Called once per game frame, inside the menu's fiber (see core.cpp).
using ScriptMain = void (*)();
void start(HMODULE self, ScriptMain main);

// Keys, read past any block the menu itself puts on the game (input.cpp).
bool keyDown(int vk);
void blockKeysThisFrame(const int* vks, int n);
void inputInstall();
bool gameHasFocus();
HWND gameWindow();

}  // namespace jm
