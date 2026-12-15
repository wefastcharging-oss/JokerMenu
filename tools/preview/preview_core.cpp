// Stand-ins for the engine, so the menu can be drawn outside the game (the preview tool). Game calls return zeros.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "../../src/core/core.h"
#include "../../src/core/invoker.h"

HWND g_previewWindow;
std::wstring g_previewDir;

namespace jm {
static CallFrame g_frame;
static uint64_t g_ret[16];
CallFrame& frame() { return g_frame; }
uint64_t* invoke(uint64_t) { memset(g_ret, 0, sizeof(g_ret)); return g_ret; }
void log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); printf("\n"); }
const std::wstring& modDir() { return g_previewDir; }
std::string utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
bool nativeBound(uint64_t) { return false; }
void wait(DWORD) {}
bool inScript() { return true; }
void start(HMODULE, ScriptMain) {}
bool keyDown(int vk) { return GetForegroundWindow() == g_previewWindow && GetAsyncKeyState(vk) < 0; }
void blockKeysThisFrame(const int*, int) {}
uint32_t keyPresses(int) { return 0; }
void setOpenKey(int) {}
void inputInstall() {}
bool gameHasFocus() { return true; }
HWND gameWindow() { return g_previewWindow; }
}  // namespace jm
