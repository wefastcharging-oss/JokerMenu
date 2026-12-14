// JokerMenu core.
//
// How it works (all of this runs inside the game's process, loaded by the layer's mods folder):
//  1. A start thread waits for the layer to map the game image (the biggest module whose PDB is
//     game_*_master.pdb, or a *-image-* module of the layer), then binds the script functions by id: every handler
//     opens with `cmp dword [rcx+10h], 0` and jumps, for a negative argc, to a block that loads the function's own
//     64-bit id with `mov r64, imm64`. Reading that id back binds functions without an address table.
//     Adapted from ViceHook's src/core.cpp (MIT, (c) 2026 Ethan Aldrich, https://github.com/0x000NULL/vicehook;
//     third_party/LICENSE-ViceHook), as are the image search and the frame hook below.
//  2. PLAYER_PED_ID is called by almost every game script every frame, on the game's script threads. A detour on it
//     runs the menu once per frame (GET_FRAME_COUNT changes) as a fiber, inside one elected script thread: many
//     entity flags belong to the script thread that set them, so it must stay the same one.
#include "core.h"

#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "MinHook.h"
#include "invoker.h"

#pragma comment(lib, "psapi.lib")

namespace jm {
namespace {

struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc;
    int32_t retc;
};
using Handler = void (*)(NativeContext*);

std::wstring g_dir;
std::mutex g_logLock;
uint8_t* g_base;
std::unordered_map<uint64_t, Handler> g_natives;
ScriptMain g_main;

IMAGE_NT_HEADERS64* ntOf(uint8_t* b) {
    return reinterpret_cast<IMAGE_NT_HEADERS64*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew);
}

bool pdbIsGame(uint8_t* base) {
    __try {
        auto nt = ntOf(base);
        DWORD size = nt->OptionalHeader.SizeOfImage;
        auto& d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
        if (!d.VirtualAddress || uint64_t(d.VirtualAddress) + d.Size > size) return false;
        auto e = reinterpret_cast<IMAGE_DEBUG_DIRECTORY*>(base + d.VirtualAddress);
        for (DWORD i = 0; i < d.Size / sizeof(*e); i++, e++) {
            DWORD rva = e->AddressOfRawData, n = e->SizeOfData;
            if (e->Type != IMAGE_DEBUG_TYPE_CODEVIEW || !rva || n <= 24 || uint64_t(rva) + n > size) continue;
            if (memcmp(base + rva, "RSDS", 4) != 0) continue;
            const char* p = reinterpret_cast<const char*>(base + rva + 24);
            size_t len = strnlen(p, n - 24);
            const char* name = p + len;
            while (name > p && name[-1] != '\\' && name[-1] != '/') name--;
            size_t nl = len - (name - p);
            if (nl > 16 && _strnicmp(name, "game_", 5) == 0 && _stricmp(name + nl - 11, "_master.pdb") == 0) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

uint8_t* findGame(bool allowMain) {
    std::vector<HMODULE> mods(2048);
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(), DWORD(mods.size() * sizeof(HMODULE)), &need)) return nullptr;
    uint8_t* best = nullptr;
    DWORD bestSize = 0;
    auto exe = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    for (DWORD i = 0; i < std::min<DWORD>(need / sizeof(HMODULE), DWORD(mods.size())); i++) {
        auto b = reinterpret_cast<uint8_t*>(mods[i]);
        wchar_t name[MAX_PATH];
        if (!GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH)) continue;
        bool ok = pdbIsGame(b) || wcsstr(CharLowerW(name), L"-image-") != nullptr || (allowMain && b == exe);
        if (!ok) continue;
        DWORD size = ntOf(b)->OptionalHeader.SizeOfImage;
        if (size > bestSize) best = b, bestSize = size;
    }
    return bestSize >= (64u << 20) ? best : nullptr;
}

size_t scanNatives() {
    auto nt = ntOf(g_base);
    auto& pd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    auto funcs = reinterpret_cast<RUNTIME_FUNCTION*>(g_base + pd.VirtualAddress);
    size_t count = pd.Size / sizeof(RUNTIME_FUNCTION);
    uint32_t t0 = 0, t1 = 0;
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (memcmp(sec[i].Name, ".text", 6) == 0) t0 = sec[i].VirtualAddress, t1 = t0 + sec[i].Misc.VirtualSize;
    if (!t1) return 0;
    std::unordered_map<uint64_t, int> seen;
    for (size_t i = 0; i < count; i++) {
        uint32_t begin = funcs[i].BeginAddress, end = funcs[i].EndAddress;
        if (begin < t0 || end > t1 || end - begin < 0x10) continue;
        uint8_t* f = g_base + begin;
        uint32_t len = std::min<uint32_t>(end - begin, 0x50);
        for (uint32_t o = 0; o + 4 <= len; o++) {
            if (f[o] != 0x83 || f[o + 1] != 0x79 || f[o + 2] != 0x10 || f[o + 3] != 0x00) continue;
            uint8_t* tgt = nullptr;
            for (uint32_t k = o + 4; k < o + 16 && k + 6 <= end - begin; k++) {
                if (f[k] == 0x78) { tgt = f + k + 2 + int8_t(f[k + 1]); break; }
                if (f[k] == 0x0F && f[k + 1] == 0x88) { tgt = f + k + 6 + *reinterpret_cast<int32_t*>(f + k + 2); break; }
            }
            if (!tgt || tgt < g_base + t0 || tgt + 24 > g_base + t1) break;
            for (int k = 0; k < 14; k++) {
                if ((tgt[k] == 0x48 || tgt[k] == 0x49) && tgt[k + 1] >= 0xB8 && tgt[k + 1] <= 0xBF) {
                    uint64_t id = *reinterpret_cast<uint64_t*>(tgt + k + 2);
                    if (++seen[id] == 1) g_natives[id] = reinterpret_cast<Handler>(f);
                    else g_natives.erase(id);  // two handlers claim it: never guess
                    break;
                }
            }
            break;
        }
    }
    return g_natives.size();
}

// ---- calls ---------------------------------------------------------------------------------------------------
CallFrame g_frame;
uint64_t g_ret[16];
std::unordered_map<uint64_t, int> g_faults;
DWORD g_tickThread;
void* g_tickFiber;
void* g_scriptFiber;
ULONGLONG g_wakeAt;
bool g_inScript, g_scriptDead;

int callGuarded(Handler h, NativeContext* c) {
    __try {
        h(c);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return int(GetExceptionCode());
    }
}

// ---- the tick -------------------------------------------------------------------------------------------------
constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull, kFrameCount = 0x030EFF3E882056A7ull,
                   kThisThread = 0x9410969FAAADA3CBull;
Handler g_origPed, g_frameCount, g_thisThread;
std::atomic<bool> g_busy{false};
int64_t g_lastFrame = -1, g_electStart = -1, g_chosen = -1, g_chosenSeen = 0;
struct Seen { int64_t id, frames, last; };
std::vector<Seen> g_seen;

int64_t callInt(Handler h) {
    uint64_t ret[4] = {};
    NativeContext c{nullptr, ret, 0, 1};
    if (callGuarded(h, &c)) return -1;
    return int64_t(int32_t(ret[0]));
}

bool elected(int64_t frame, int64_t thread) {
    if (g_chosen >= 0) {
        if (thread == g_chosen) { g_chosenSeen = frame; return true; }
        if (frame - g_chosenSeen < 90) return false;
        log("script thread %lld stopped: choosing another", (long long)g_chosen);
        g_chosen = -1;
        g_electStart = -1;
    }
    if (g_electStart < 0) { g_electStart = frame; g_seen.clear(); }
    auto it = std::find_if(g_seen.begin(), g_seen.end(), [&](const Seen& s) { return s.id == thread; });
    if (it == g_seen.end()) g_seen.push_back({thread, 1, frame});
    else if (it->last != frame) it->frames++, it->last = frame;
    if (frame - g_electStart < 60) return false;
    auto best = std::max_element(g_seen.begin(), g_seen.end(),
                                 [](const Seen& a, const Seen& b) { return a.frames != b.frames ? a.frames < b.frames : a.id > b.id; });
    g_chosen = best->id;
    g_chosenSeen = frame;
    log("menu runs in game script thread %lld", (long long)g_chosen);
    return g_chosen == thread;
}

void WINAPI scriptEntry(void*) {
    __try {
        g_main();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        log("menu script faulted (0x%08X) and stopped", GetExceptionCode());
    }
    g_scriptDead = true;
    for (;;) SwitchToFiber(g_tickFiber);
}

void onTick() {
    int64_t frame = callInt(g_frameCount);
    if (frame < 0 || frame == g_lastFrame) return;
    int64_t thread = callInt(g_thisThread);
    if (thread <= 0 || !elected(frame, thread)) return;
    g_lastFrame = frame;
    if (g_scriptDead || GetTickCount64() < g_wakeAt) return;
    g_tickFiber = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
    if (!g_tickFiber) return;
    if (!g_scriptFiber) g_scriptFiber = CreateFiber(1 << 20, scriptEntry, nullptr);
    if (!g_scriptFiber) return;
    g_tickThread = GetCurrentThreadId();
    g_inScript = true;
    SwitchToFiber(g_scriptFiber);
    g_inScript = false;
    g_tickThread = 0;
}

void tickGuarded() {
    __try {
        onTick();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_tickThread = 0;
        g_inScript = false;
    }
}

void hkPlayerPedId(NativeContext* c) {
    bool idle = false;
    if (c->argc >= 0 && g_busy.compare_exchange_strong(idle, true)) {
        tickGuarded();
        g_busy = false;
    }
    g_origPed(c);
}

DWORD WINAPI startThread(void*) {
    size_t n = 0;
    bool allowMain = true;
    for (int i = 0;; i++) {
        if ((g_base = findGame(allowMain))) {
            n = scanNatives();
            if (n >= 1000) break;
            g_natives.clear();
            if (g_base == reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr))) allowMain = false;  // the layer's exe
            g_base = nullptr;
        }
        if (i > 6000) { log("the game image never appeared (10 minutes): JokerMenu stays off"); return 0; }
        Sleep(100);
    }
    if (GetModuleHandleW(L"BEClient_x64.dll") || GetModuleHandleW(L"EasyAntiCheat_x64.dll")) {
        log("anti-cheat in the process: JokerMenu is for offline story mode and stays off");
        return 0;
    }
    log("game image at %p, build %u, %zu script functions bound", g_base, ntOf(g_base)->FileHeader.TimeDateStamp, n);
    auto ped = g_natives.find(kPlayerPedId), fc = g_natives.find(kFrameCount), th = g_natives.find(kThisThread);
    if (ped == g_natives.end() || fc == g_natives.end() || th == g_natives.end()) {
        log("PLAYER_PED_ID / GET_FRAME_COUNT / GET_ID_OF_THIS_THREAD not found: JokerMenu stays off");
        return 0;
    }
    g_frameCount = fc->second;
    g_thisThread = th->second;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) { log("MinHook: %s", MH_StatusToString(st)); return 0; }
    void* target = reinterpret_cast<void*>(ped->second);
    st = MH_CreateHook(target, reinterpret_cast<void*>(&hkPlayerPedId), reinterpret_cast<void**>(&g_origPed));
    if (st == MH_OK) st = MH_EnableHook(target);
    if (st != MH_OK) { log("hooking the frame failed: %s", MH_StatusToString(st)); return 0; }
    ped->second = g_origPed;  // our own calls skip the detour
    inputInstall();
    log("ready");
    return 0;
}

}  // namespace

// ---- exports to the rest of JokerMenu --------------------------------------------------------------------------
CallFrame& frame() { return g_frame; }

uint64_t* invoke(uint64_t id) {
    memset(g_ret, 0, sizeof(g_ret));
    if (!g_inScript || GetCurrentThreadId() != g_tickThread) return g_ret;
    auto it = g_natives.find(id);
    if (it == g_natives.end()) return g_ret;
    int& faults = g_faults[id];
    if (faults >= 8) return g_ret;  // keeps faulting: leave it alone this session
    NativeContext c{g_frame.args, g_ret, g_frame.argc, 4};
    if (int code = callGuarded(it->second, &c)) {
        memset(g_ret, 0, sizeof(g_ret));
        if (++faults == 1 || faults == 8) log("function 0x%016llX faulted (0x%08X)%s", (unsigned long long)id, code,
                                              faults == 8 ? ": not called again" : "");
    } else {
        faults = 0;
    }
    return g_ret;
}

bool nativeBound(uint64_t id) { return g_natives.count(id) != 0; }
bool inScript() { return g_inScript; }

void wait(DWORD ms) {
    if (!g_inScript || !g_tickFiber) return;
    g_wakeAt = GetTickCount64() + ms;
    SwitchToFiber(g_tickFiber);
}

const std::wstring& modDir() { return g_dir; }

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

void log(const char* fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_logLock);
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_dir + L"\\JokerMenu.log").c_str(), L"a") == 0 && f) {
        fprintf(f, "[%02d:%02d:%02d] %s\n", t.wHour, t.wMinute, t.wSecond, line);
        fclose(f);
    }
}

void start(HMODULE self, ScriptMain main) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(self, path, MAX_PATH);
    g_dir = path;
    g_dir.resize(g_dir.find_last_of(L"\\/"));
    g_main = main;
    log("JokerMenu loaded from %s", utf8(g_dir).c_str());
    if (HANDLE h = CreateThread(nullptr, 0, startThread, nullptr, 0, nullptr)) CloseHandle(h);
}

}  // namespace jm
