// JokerMenu engine.
//
// Three jobs, each in its own section below:
//   Locator  - waits for the layer to map the game, then picks the module that holds the script-function handlers.
//   Binder   - reads every handler's own 64-bit id out of its code, so functions are called by id, never by address.
//   Pump     - runs the menu once per game frame, as a fiber, on one of the game's own script threads.
#include "core.h"

#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "MinHook.h"
#include "invoker.h"

#pragma comment(lib, "psapi.lib")

namespace jm {
namespace {

struct Ctx {  // what a handler receives
    uint64_t* args;
    uint64_t* ret;
    int32_t argc;
    int32_t retc;
};
using Fn = void (*)(Ctx*);

std::wstring g_dir;
std::mutex g_logMutex;

// =====================================================================================================================
// Locator
// =====================================================================================================================
struct Image {
    uint8_t* base = nullptr;
    uint32_t size = 0;
    uint32_t codeLo = 0, codeHi = 0;  // the .text section, as RVAs
    const RUNTIME_FUNCTION* funcs = nullptr;
    size_t funcCount = 0;
};

bool describe(uint8_t* base, Image* out) {
    __try {
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
        Image im;
        im.base = base;
        im.size = nt->OptionalHeader.SizeOfImage;
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++)
            if (!strncmp(reinterpret_cast<const char*>(sec[i].Name), ".text", 8))
                im.codeLo = sec[i].VirtualAddress, im.codeHi = sec[i].VirtualAddress + sec[i].Misc.VirtualSize;
        const auto& ex = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        if (!im.codeHi || !ex.VirtualAddress || ex.VirtualAddress + ex.Size > im.size) return false;
        im.funcs = reinterpret_cast<const RUNTIME_FUNCTION*>(base + ex.VirtualAddress);
        im.funcCount = ex.Size / sizeof(RUNTIME_FUNCTION);
        *out = im;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Every module of 64 MB or more, biggest first: the game is by far the largest; the layer's own exe may be big too,
// which the Binder then rules out (it holds no handlers).
std::vector<Image> candidates() {
    std::vector<HMODULE> mods(4096);
    DWORD bytes = 0;
    std::vector<Image> out;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods.data(), DWORD(mods.size() * sizeof(HMODULE)), &bytes)) return out;
    mods.resize(std::min<size_t>(bytes / sizeof(HMODULE), mods.size()));
    for (HMODULE m : mods) {
        Image im;
        if (describe(reinterpret_cast<uint8_t*>(m), &im) && im.size >= (64u << 20)) out.push_back(im);
    }
    std::sort(out.begin(), out.end(), [](const Image& a, const Image& b) { return a.size > b.size; });
    return out;
}

// =====================================================================================================================
// Binder
// =====================================================================================================================
// A handler starts by testing its argument count, `cmp dword ptr [rcx+10h], 0` (83 79 10 00), and branches when it is
// negative (js rel8: 78 xx, or js rel32: 0F 88 xxxxxxxx) to a short block that loads the handler's id: a REX.W
// `mov r64, imm64` (48|49 B8+r, then 8 bytes).
struct Binder {
    std::unordered_map<uint64_t, Fn> byId;

    static const uint8_t* branchTarget(const uint8_t* p, const uint8_t* end) {
        for (const uint8_t* q = p; q < p + 12 && q + 6 <= end; q++) {
            if (q[0] == 0x78) return q + 2 + int8_t(q[1]);
            if (q[0] == 0x0F && q[1] == 0x88) return q + 6 + *reinterpret_cast<const int32_t*>(q + 2);
        }
        return nullptr;
    }

    static bool readId(const uint8_t* block, uint64_t* id) {
        for (int i = 0; i < 14; i++) {
            uint8_t rex = block[i], op = block[i + 1];
            if ((rex == 0x48 || rex == 0x49) && op >= 0xB8 && op <= 0xBF) {
                memcpy(id, block + i + 2, 8);
                return true;
            }
        }
        return false;
    }

    size_t run(const Image& im) {
        byId.clear();
        std::unordered_set<uint64_t> twice;
        const uint8_t *lo = im.base + im.codeLo, *hi = im.base + im.codeHi;
        static const uint8_t kTest[4] = {0x83, 0x79, 0x10, 0x00};
        for (size_t i = 0; i < im.funcCount; i++) {
            const RUNTIME_FUNCTION& rf = im.funcs[i];
            if (rf.BeginAddress < im.codeLo || rf.EndAddress > im.codeHi || rf.EndAddress - rf.BeginAddress < 16) continue;
            const uint8_t* f = im.base + rf.BeginAddress;
            const uint8_t* fend = im.base + rf.EndAddress;
            const uint8_t* scanEnd = std::min(fend, f + 0x50);
            const uint8_t* at = std::search(f, scanEnd, kTest, kTest + 4);
            if (at == scanEnd) continue;
            const uint8_t* block = branchTarget(at + 4, fend);
            uint64_t id;
            if (!block || block < lo || block + 24 > hi || !readId(block, &id)) continue;
            if (twice.count(id)) continue;
            auto [it, fresh] = byId.emplace(id, reinterpret_cast<Fn>(const_cast<uint8_t*>(f)));
            if (!fresh) byId.erase(it), twice.insert(id);  // two handlers claim one id: trust neither
        }
        return byId.size();
    }
} g_bind;

// =====================================================================================================================
// Calls
// =====================================================================================================================
CallFrame g_call;
uint64_t g_ret[16];
std::unordered_map<uint64_t, int> g_strikes;  // faults in a row, per function

int guardedCall(Fn f, Ctx* c) {
    __try {
        f(c);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return int(GetExceptionCode());
    }
}

// =====================================================================================================================
// Pump
// =====================================================================================================================
// The game runs its scripts on job-system threads; nearly every script asks for PLAYER_PED_ID each frame. A detour on
// that handler gets a call on the game's update path, with a script thread current. The menu then runs once per frame
// (the frame counter moved), and always under the same script thread, because many entity flags belong to the script
// thread that set them. The owner is the thread seen on the most of the first 45 frames; it is replaced after 120
// frames without it.
constexpr uint64_t kIdPlayerPed = 0x6471F11FF69D8A77ull, kIdFrameCount = 0x030EFF3E882056A7ull,
                   kIdThisThread = 0x9410969FAAADA3CBull;

struct Pump {
    Fn original = nullptr, frameCount = nullptr, thisThread = nullptr;
    ScriptMain main = nullptr;
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    int64_t lastFrame = -1;
    // owner choice
    int64_t owner = -1, ownerSeen = 0, pollFrom = -1;
    std::vector<std::array<int64_t, 3>> tally;  // thread id, frames seen, last frame
    // the menu fiber
    void* host = nullptr;
    void* menu = nullptr;
    bool inMenu = false, menuDone = false;
    DWORD thread = 0;
    ULONGLONG resumeAt = 0;

    int64_t ask(Fn f) {
        uint64_t r[4] = {};
        Ctx c{nullptr, r, 0, 1};
        return guardedCall(f, &c) ? -1 : int64_t(int32_t(r[0]));
    }

    bool mine(int64_t frame, int64_t tid) {
        if (owner >= 0) {
            if (tid == owner) { ownerSeen = frame; return true; }
            if (frame - ownerSeen <= 120) return false;
            log("script thread %lld went quiet: choosing again", (long long)owner);
            owner = -1, pollFrom = -1;
        }
        if (pollFrom < 0) pollFrom = frame, tally.clear();
        auto row = std::find_if(tally.begin(), tally.end(), [&](const auto& t) { return t[0] == tid; });
        if (row == tally.end()) tally.push_back({tid, 1, frame});
        else if ((*row)[2] != frame) (*row)[1]++, (*row)[2] = frame;
        if (frame - pollFrom < 45) return false;
        auto best = std::max_element(tally.begin(), tally.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
        owner = (*best)[0], ownerSeen = frame;
        log("menu runs under script thread %lld (%lld of %lld frames)", (long long)owner, (long long)(*best)[1],
            (long long)(frame - pollFrom));
        return tid == owner;
    }

    static void WINAPI fiberMain(void* self) {
        auto p = static_cast<Pump*>(self);
        p->runMenu();
        p->menuDone = true;
        for (;;) SwitchToFiber(p->host);
    }
    void runMenu() {
        __try {
            main();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            log("the menu faulted (0x%08X) and stopped", GetExceptionCode());
        }
    }

    void frame() {
        int64_t f = ask(frameCount);
        if (f < 0 || f == lastFrame) return;
        int64_t tid = ask(thisThread);
        if (tid <= 0 || !mine(f, tid)) return;
        lastFrame = f;
        if (menuDone || GetTickCount64() < resumeAt) return;
        host = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
        if (!host) return;
        if (!menu && !(menu = CreateFiber(1 << 20, fiberMain, this))) return;
        thread = GetCurrentThreadId();
        inMenu = true;
        SwitchToFiber(menu);
        inMenu = false;
        thread = 0;
    }

    void frameGuarded() {
        __try {
            frame();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            inMenu = false, thread = 0;
        }
    }
} g_pump;

void detourPlayerPed(Ctx* c) {
    if (c->argc >= 0 && !g_pump.busy.test_and_set()) {
        g_pump.frameGuarded();
        g_pump.busy.clear();
    }
    g_pump.original(c);
}

DWORD WINAPI boot(void*) {
    size_t bound = 0;
    uint8_t* game = nullptr;
    for (int tries = 0; !game; tries++) {
        for (const Image& im : candidates()) {
            if ((bound = g_bind.run(im)) >= 1000) { game = im.base; break; }
        }
        if (game) break;
        if (tries > 6000) { log("no game image after 10 minutes: JokerMenu stays off"); return 0; }
        Sleep(100);
    }
    for (const wchar_t* ac : {L"BEClient_x64.dll", L"EasyAntiCheat_x64.dll", L"EasyAntiCheat.dll"})
        if (GetModuleHandleW(ac)) { log("anti-cheat present: JokerMenu is for offline story mode and stays off"); return 0; }
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(game + reinterpret_cast<IMAGE_DOS_HEADER*>(game)->e_lfanew);
    log("game at %p, build %u: %zu script functions bound", game, nt->FileHeader.TimeDateStamp, bound);
    auto need = [](uint64_t id) { auto it = g_bind.byId.find(id); return it == g_bind.byId.end() ? nullptr : it->second; };
    Fn ped = need(kIdPlayerPed);
    g_pump.frameCount = need(kIdFrameCount);
    g_pump.thisThread = need(kIdThisThread);
    if (!ped || !g_pump.frameCount || !g_pump.thisThread) { log("the frame functions are missing: JokerMenu stays off"); return 0; }
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) { log("hook library: %s", MH_StatusToString(st)); return 0; }
    st = MH_CreateHook(reinterpret_cast<void*>(ped), reinterpret_cast<void*>(&detourPlayerPed),
                       reinterpret_cast<void**>(&g_pump.original));
    if (st == MH_OK) st = MH_EnableHook(reinterpret_cast<void*>(ped));
    if (st != MH_OK) { log("frame hook: %s", MH_StatusToString(st)); return 0; }
    g_bind.byId[kIdPlayerPed] = g_pump.original;  // the menu's own calls go straight to the game
    inputInstall();
    log("ready");
    return 0;
}

}  // namespace

// =====================================================================================================================
// What the rest of JokerMenu uses
// =====================================================================================================================
CallFrame& frame() { return g_call; }

uint64_t* invoke(uint64_t id) {
    memset(g_ret, 0, sizeof(g_ret));
    if (!g_pump.inMenu || GetCurrentThreadId() != g_pump.thread) return g_ret;
    auto it = g_bind.byId.find(id);
    if (it == g_bind.byId.end()) return g_ret;
    int& strikes = g_strikes[id];
    if (strikes >= 3) return g_ret;
    Ctx c{g_call.args, g_ret, g_call.argc, 4};
    if (int code = guardedCall(it->second, &c)) {
        memset(g_ret, 0, sizeof(g_ret));
        if (++strikes == 1 || strikes == 3)
            log("game function %016llX faulted (%08X)%s", (unsigned long long)id, code, strikes == 3 ? ", now left alone" : "");
    } else {
        strikes = 0;
    }
    return g_ret;
}

bool nativeBound(uint64_t id) { return g_bind.byId.count(id) != 0; }
size_t nativeCount() { return g_bind.byId.size(); }
bool inScript() { return g_pump.inMenu; }

void wait(DWORD ms) {
    if (!g_pump.inMenu || !g_pump.host) return;
    g_pump.resumeAt = GetTickCount64() + ms;
    SwitchToFiber(g_pump.host);
}

const std::wstring& modDir() { return g_dir; }

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

void log(const char* fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_logMutex);
    FILE* f = nullptr;
    if (!_wfopen_s(&f, (g_dir + L"\\JokerMenu.log").c_str(), L"a") && f) {
        fprintf(f, "[%02d:%02d:%02d.%03d] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, text);
        fclose(f);
    }
}

void start(HMODULE self, ScriptMain main) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(self, path, MAX_PATH);
    g_dir = path;
    g_dir.erase(g_dir.find_last_of(L"\\/"));
    g_pump.main = main;
    log("JokerMenu loaded from %s", utf8(g_dir).c_str());
    if (HANDLE h = CreateThread(nullptr, 0, boot, nullptr, 0, nullptr)) CloseHandle(h);
}

}  // namespace jm
