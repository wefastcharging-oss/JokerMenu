// JokerPreview: draws the menu over a stand-in game window, to look at it without the game.
//   JokerPreview.exe [--lang ar] [--page 1] [--sel 2] [--theme 0] [--shot out.bmp]
// With --shot it saves a screenshot of the window after a moment and exits.
#include <windows.h>

#include <cmath>
#include <string>

#include "../../src/core/core.h"
#include "../../src/features/features.h"
#include "../../src/render/gfx.h"
#include "../../src/ui/lang.h"
#include "../../src/ui/menu.h"

extern HWND g_previewWindow;
extern std::wstring g_previewDir;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) PostQuitMessage(0);
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        for (int y = 0; y < rc.bottom; y += 4) {  // a dusk sky, like the game behind the menu
            float t = float(y) / rc.bottom;
            HBRUSH b = CreateSolidBrush(RGB(int(40 + 180 * t), int(60 + 70 * t), int(120 - 40 * t)));
            RECT r{0, y, rc.right, y + 4};
            FillRect(dc, &r, b);
            DeleteObject(b);
        }
        EndPaint(h, &ps);
    }
    return DefWindowProcW(h, m, w, l);
}

static void saveShot(HWND h, const std::wstring& path) {
    RECT rc;
    GetClientRect(h, &rc);
    POINT o{0, 0};
    ClientToScreen(h, &o);
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, rc.right, rc.bottom);
    SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, rc.right, rc.bottom, screen, o.x, o.y, SRCCOPY | CAPTUREBLT);
    BITMAPINFOHEADER bi{sizeof(bi), rc.right, rc.bottom, 1, 24, BI_RGB};
    int stride = ((rc.right * 3 + 3) & ~3), size = stride * rc.bottom;
    std::string px(size, '\0');
    GetDIBits(mem, bmp, 0, rc.bottom, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, DWORD(sizeof(fh) + sizeof(bi) + size), 0, 0, DWORD(sizeof(fh) + sizeof(bi))};
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wr;
    WriteFile(f, &fh, sizeof(fh), &wr, nullptr);
    WriteFile(f, &bi, sizeof(bi), &wr, nullptr);
    WriteFile(f, px.data(), size, &wr, nullptr);
    CloseHandle(f);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::wstring langCode, shot, search;
    bool demo = false;
    int pg = 0, sel = 1, theme = -1;
    for (int i = 1; i + 1 < argc; i += 2) {
        std::wstring a = argv[i], v = argv[i + 1];
        if (a == L"--lang") langCode = v;
        else if (a == L"--page") pg = _wtoi(v.c_str());
        else if (a == L"--sel") sel = _wtoi(v.c_str());
        else if (a == L"--theme") theme = _wtoi(v.c_str());
        else if (a == L"--shot") shot = v;
        else if (a == L"--dir") g_previewDir = v;
        else if (a == L"--search") search = v;
        else if (a == L"--demo") demo = v == L"1";
    }
    if (g_previewDir.empty()) {
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(nullptr, p, MAX_PATH);
        g_previewDir = p;
        g_previewDir.resize(g_previewDir.find_last_of(L'\\'));
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"JokerPreviewGame";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    RECT r{0, 0, 1600, 900};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    g_previewWindow = CreateWindowW(wc.lpszClassName, L"JokerMenu preview (stand-in game)", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                    40, 40, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    SetForegroundWindow(g_previewWindow);
    gfx::startOverlay();
    feat::init();
    if (!langCode.empty()) lang::select(jm::utf8(langCode));
    if (theme >= 0) ui::style().theme = theme;
    ui::go(pg, sel);
    if (!search.empty()) ui::setSearchText(search);
    if (demo) feat::demo();
    ui::notify(T("JokerMenu is ready: press F8"), 0xE80F);
    ULONGLONG start = GetTickCount64();
    MSG m;
    for (;;) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return 0;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        feat::tick();
        ui::tick();
        if (!shot.empty() && GetTickCount64() - start > 1500) {
            saveShot(g_previewWindow, shot);
            return 0;
        }
        Sleep(16);
    }
}
