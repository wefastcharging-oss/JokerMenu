// Keys. The layers feed the game's pad from GetAsyncKeyState, so while the menu is open the keys it uses are answered
// "not pressed" to everyone but JokerMenu, which reads through the original function.
#include <atomic>

#include "MinHook.h"
#include "core.h"

#include <xinput.h>

namespace jm {
namespace {

using KeyFn = SHORT(WINAPI*)(int);
KeyFn g_orig = nullptr;
std::atomic<uint64_t> g_block[4];
std::atomic<ULONGLONG> g_blockAt{0};
thread_local bool t_ours = false;
std::atomic<uint32_t> g_presses[256];

// ---- gamepad ----------------------------------------------------------------------------------------------------
// An Xbox pad drives the menu like the keyboard: the d-pad is the arrows, A is Enter, B is Backspace, X is Shift+Enter
// (hotkey), and RB + d-pad left is the open key. While the menu is open those buttons are hidden from the game.
using PadFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
PadFn g_padOrig[3];
PadFn g_padRead;  // the first original found: what the sampler reads with
std::atomic<uint64_t> g_padKeys[4];  // the VKs the pad holds down right now
std::atomic<int> g_openVk{VK_F8};
constexpr WORD kMenuButtons = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT |
                              XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X |
                              XINPUT_GAMEPAD_Y;

bool menuHoldsInput() { return GetTickCount64() - g_blockAt.load() < 250; }

template <int N>
DWORD WINAPI hkPad(DWORD user, XINPUT_STATE* st) {
    DWORD r = g_padOrig[N](user, st);
    if (r == ERROR_SUCCESS && st && !t_ours && menuHoldsInput()) st->Gamepad.wButtons &= WORD(~kMenuButtons);
    return r;
}

void padToKeys(uint64_t out[4]) {
    if (!g_padRead) return;
    XINPUT_STATE st{};
    bool any = false;
    for (DWORD u = 0; u < 4 && !any; u++)
        if (g_padRead(u, &st) == ERROR_SUCCESS && st.Gamepad.wButtons) any = true;
    if (!any) return;
    WORD b = st.Gamepad.wButtons;
    auto set = [&](int vk) { out[vk >> 6] |= 1ull << (vk & 63); };
    bool rb = (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
    if (rb && (b & XINPUT_GAMEPAD_DPAD_LEFT)) { set(g_openVk.load()); return; }
    if (b & XINPUT_GAMEPAD_DPAD_UP) set(VK_UP);
    if (b & XINPUT_GAMEPAD_DPAD_DOWN) set(VK_DOWN);
    if (b & XINPUT_GAMEPAD_DPAD_LEFT) set(VK_LEFT);
    if (b & XINPUT_GAMEPAD_DPAD_RIGHT) set(VK_RIGHT);
    if (b & XINPUT_GAMEPAD_A) set(VK_RETURN);
    if (b & XINPUT_GAMEPAD_B) set(VK_BACK);
    if (b & XINPUT_GAMEPAD_X) set(VK_SHIFT), set(VK_RETURN);
    if (b & XINPUT_GAMEPAD_Y) set(VK_TAB);
}

bool padHolds(int vk) { return vk > 0 && vk < 256 && (g_padKeys[vk >> 6].load() & (1ull << (vk & 63))); }

void hookPads() {
    const wchar_t* dlls[3] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
    void* hooks[3] = {reinterpret_cast<void*>(&hkPad<0>), reinterpret_cast<void*>(&hkPad<1>), reinterpret_cast<void*>(&hkPad<2>)};
    for (int i = 0; i < 3; i++) {
        HMODULE m = GetModuleHandleW(dlls[i]);
        if (!m && i == 0) m = LoadLibraryW(dlls[i]);  // so the pad works even if the layer reads it some other way
        if (!m) continue;
        void* target = reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState"));
        if (!target) continue;
        if (MH_CreateHook(target, hooks[i], reinterpret_cast<void**>(&g_padOrig[i])) == MH_OK && MH_EnableHook(target) == MH_OK) {
            if (!g_padRead) g_padRead = g_padOrig[i];
        } else if (!g_padRead) {
            g_padRead = reinterpret_cast<PadFn>(target);
        }
    }
}

DWORD WINAPI sampleKeys(void*) {
    bool was[256] = {};
    for (;;) {
        t_ours = true;
        uint64_t pad[4] = {};
        padToKeys(pad);
        for (int i = 0; i < 4; i++) g_padKeys[i] = pad[i];
        for (int vk = 1; vk < 256; vk++) {
            bool d = ((g_orig ? g_orig : GetAsyncKeyState)(vk) & 0x8000) != 0 || (pad[vk >> 6] & (1ull << (vk & 63)));
            if (d && !was[vk]) g_presses[vk]++;
            was[vk] = d;
        }
        Sleep(4);
    }
}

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
    return r < 0 || padHolds(vk);
}

void setOpenKey(int vk) { g_openVk = vk; }

uint32_t keyPresses(int vk) { return vk > 0 && vk < 256 ? g_presses[vk].load() : 0; }

void blockKeysThisFrame(const int* vks, int n) {
    uint64_t b[4] = {};
    for (int i = 0; i < n; i++)
        if (vks[i] > 0 && vks[i] < 256) b[vks[i] >> 6] |= 1ull << (vks[i] & 63);
    for (int i = 0; i < 4; i++) g_block[i] = b[i];
    g_blockAt = GetTickCount64();
}

void inputInstall() {
    hookPads();
    if (HANDLE h = CreateThread(nullptr, 0, sampleKeys, nullptr, 0, nullptr)) CloseHandle(h);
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
