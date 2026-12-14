// Keys. The layers feed the game's pad from GetAsyncKeyState, so while the menu is open the keys it uses are answered
// "not pressed" to everyone but JokerMenu, which reads through the original function.
#include <atomic>

#include "MinHook.h"
#include "core.h"

namespace jm {
namespace {

using KeyFn = SHORT(WINAPI*)(int);
KeyFn g_orig = nullptr;
std::atomic<uint64_t> g_block[4];
std::atomic<ULONGLONG> g_blockAt{0};
thread_local bool t_ours = false;

SHORT WINAPI hkKey(int vk) {
    SHORT r = g_orig(vk);
    if (t_ours || vk < 0 || vk > 255) return r;
    if (GetTickCount64() - g_blockAt.load() > 250) return r;  // the block lapses unless renewed every frame
    if (g_block[vk >> 6].load() & (1ull << (vk & 63))) return 0;
    return r;
}

BOOL CALLBACK findWindow(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"JokerMenuOverlay") == 0 || wcscmp(cls, L"ConsoleWindowClass") == 0) return TRUE;
    RECT rc;
    GetClientRect(h, &rc);
    auto* best = reinterpret_cast<std::pair<HWND, LONG>*>(lp);
    LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
    if (area > best->second) *best = {h, area};
    return TRUE;
}

}  // namespace

bool keyDown(int vk) {
    t_ours = true;
    SHORT r = (g_orig ? g_orig : GetAsyncKeyState)(vk);
    t_ours = false;
    return r < 0;
}

void blockKeysThisFrame(const int* vks, int n) {
    uint64_t b[4] = {};
    for (int i = 0; i < n; i++)
        if (vks[i] > 0 && vks[i] < 256) b[vks[i] >> 6] |= 1ull << (vks[i] & 63);
    for (int i = 0; i < 4; i++) g_block[i] = b[i];
    g_blockAt = GetTickCount64();
}

void inputInstall() {
    void* target = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState"));
    if (!target) return;
    if (MH_CreateHook(target, reinterpret_cast<void*>(&hkKey), reinterpret_cast<void**>(&g_orig)) != MH_OK ||
        MH_EnableHook(target) != MH_OK) {
        g_orig = nullptr;
        log("could not hook GetAsyncKeyState: the game will also see the menu's keys");
    }
}

HWND gameWindow() {
    static HWND cached;
    static ULONGLONG at;
    if (cached && IsWindow(cached) && GetTickCount64() - at < 2000) return cached;
    std::pair<HWND, LONG> best{nullptr, 0};
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&best));
    cached = best.first;
    at = GetTickCount64();
    return cached;
}

bool gameHasFocus() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}

}  // namespace jm
