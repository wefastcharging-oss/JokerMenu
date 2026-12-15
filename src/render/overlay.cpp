// The overlay: a click-through, layered, topmost window over the game, painted with Direct2D into a premultiplied
// DIB and shown with UpdateLayeredWindow. The layers run the game borderless, so it shows above it. Only the box
// around what is drawn is painted, so a menu costs a menu-sized repaint, not a whole screen.
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <map>
#include <mutex>
#include <vector>

#include "../core/core.h"
#include "gfx.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace gfx {
namespace {

enum Kind : uint8_t { K_RECT, K_GRAD, K_OUTLINE, K_SHADOW, K_CIRCLE, K_LINE, K_TEXT, K_ICON, K_IMAGE, K_CLIP, K_UNCLIP, K_ARC };
struct Item {
    Kind kind;
    float x, y, w, h;
    uint32_t c1 = 0, c2 = 0;
    float a = 0, b = 0;  // radius / thickness / spread / opacity
    Align align = LEFT;
    Font font = BODY;
    int weight = 400;
    std::wstring s;
};

std::vector<Item> g_build;
std::mutex g_lock;
std::vector<Item> g_published;
bool g_dirty;
HANDLE g_wake;
std::atomic<float> g_aspect{16.f / 9.f};

IDWriteFactory* g_dw;  // shared factory: any thread
std::wstring g_iconFamily = L"Segoe MDL2 Assets";

const wchar_t* family(Font f) {
    switch (f) {
        case TITLE: return L"Bahnschrift";
        case ICONS: return g_iconFamily.c_str();
        default: return L"Segoe UI";
    }
}

bool rtlChar(wchar_t c) { return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF); }

void push(Item&& it) { g_build.push_back(std::move(it)); }

std::wstring resolve(const std::wstring& p) {
    if (p.size() > 2 && (p[1] == L':' || (p[0] == L'\\' && p[1] == L'\\'))) return p;
    return jm::modDir() + L"\\" + p;
}

// ---- overlay thread state ----------------------------------------------------------------------------------
ID2D1Factory* g_d2d;
ID2D1DCRenderTarget* g_rt;
ID2D1SolidColorBrush* g_brush;
IWICImagingFactory* g_wic;
std::map<std::wstring, ID2D1Bitmap*> g_bitmaps;  // null: the file can't be read
std::map<uint64_t, ID2D1GradientStopCollection*> g_stops;
std::map<uint64_t, IDWriteTextFormat*> g_formats;
HWND g_hwnd;
HDC g_memDC;
HBITMAP g_dib;
int g_dibW, g_dibH;
bool g_shown;

D2D1_COLOR_F col(uint32_t c) {
    return D2D1::ColorF(((c >> 24) & 255) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f);
}

template <typename T>
void release(T*& p) {
    if (p) p->Release(), p = nullptr;
}

void dropTargetResources() {
    for (auto& [k, v] : g_bitmaps) release(v);
    g_bitmaps.clear();
    for (auto& [k, v] : g_stops) release(v);
    g_stops.clear();
    release(g_brush);
    release(g_rt);
}

bool ensureTarget() {
    if (g_rt) return true;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(g_d2d->CreateDCRenderTarget(&props, &g_rt))) {
        props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        if (FAILED(g_d2d->CreateDCRenderTarget(&props, &g_rt))) return false;
    }
    g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    g_rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &g_brush);
    return g_brush != nullptr;
}

IDWriteTextFormat* format(float size, Font f, int weight) {
    uint64_t key = (uint64_t(size * 16) << 24) | (uint64_t(f) << 16) | uint64_t(weight);
    auto it = g_formats.find(key);
    if (it != g_formats.end()) return it->second;
    IDWriteTextFormat* fmt = nullptr;
    g_dw->CreateTextFormat(family(f), nullptr, DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STYLE_NORMAL,
                           DWRITE_FONT_STRETCH_NORMAL, size, L"", &fmt);
    if (fmt) {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    g_formats[key] = fmt;
    return fmt;
}

ID2D1Bitmap* bitmap(const std::wstring& path) {
    auto it = g_bitmaps.find(path);
    if (it != g_bitmaps.end()) return it->second;
    ID2D1Bitmap* bmp = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    if (g_wic && SUCCEEDED(g_wic->CreateDecoderFromFilename(resolve(path).c_str(), nullptr, GENERIC_READ,
                                                            WICDecodeMetadataCacheOnLoad, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(g_wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeMedianCut)))
        g_rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
    release(conv);
    release(frame);
    release(dec);
    g_bitmaps[path] = bmp;
    return bmp;
}

ID2D1GradientStopCollection* stops(uint32_t a, uint32_t b) {
    uint64_t key = (uint64_t(a) << 32) | b;
    auto it = g_stops.find(key);
    if (it != g_stops.end()) return it->second;
    D2D1_GRADIENT_STOP st[2] = {{0.f, col(a)}, {1.f, col(b)}};
    ID2D1GradientStopCollection* c = nullptr;
    g_rt->CreateGradientStopCollection(st, 2, &c);
    g_stops[key] = c;
    return c;
}

void fill(const D2D1_RECT_F& r, float radius, ID2D1Brush* br) {
    if (radius > 0) g_rt->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), br);
    else g_rt->FillRectangle(r, br);
}

void drawText(const Item& it) {
    IDWriteTextFormat* fmt = format(it.a, it.font, it.weight);
    if (!fmt || it.s.empty()) return;
    IDWriteTextLayout* lay = nullptr;
    if (FAILED(g_dw->CreateTextLayout(it.s.c_str(), UINT32(it.s.size()), fmt, std::max(it.w, 1.f), std::max(it.h, 1.f), &lay)))
        return;
    bool rtl = it.font != ICONS && isRtl(it.s);
    lay->SetReadingDirection(rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
    DWRITE_TEXT_ALIGNMENT al = it.align == CENTER ? DWRITE_TEXT_ALIGNMENT_CENTER
                               : (it.align == LEFT) != rtl ? DWRITE_TEXT_ALIGNMENT_LEADING
                                                           : DWRITE_TEXT_ALIGNMENT_TRAILING;
    lay->SetTextAlignment(al);
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    IDWriteInlineObject* dots = nullptr;
    g_dw->CreateEllipsisTrimmingSign(fmt, &dots);
    lay->SetTrimming(&trim, dots);
    g_brush->SetColor(col(it.c1));
    g_rt->DrawTextLayout(D2D1::Point2F(it.x, it.y), lay, g_brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    release(dots);
    release(lay);
}

void paintItem(const Item& it) {
    D2D1_RECT_F r = D2D1::RectF(it.x, it.y, it.x + it.w, it.y + it.h);
    switch (it.kind) {
        case K_RECT:
            g_brush->SetColor(col(it.c1));
            fill(r, it.a, g_brush);
            break;
        case K_GRAD: {
            ID2D1GradientStopCollection* st = stops(it.c1, it.c2);
            ID2D1LinearGradientBrush* br = nullptr;
            D2D1_POINT_2F p0 = D2D1::Point2F(it.x, it.y);
            D2D1_POINT_2F p1 = it.b > 0 ? D2D1::Point2F(it.x + it.w, it.y) : D2D1::Point2F(it.x, it.y + it.h);
            if (st && SUCCEEDED(g_rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), st, &br)))
                fill(r, it.a, br);
            release(br);
            break;
        }
        case K_OUTLINE:
            g_brush->SetColor(col(it.c1));
            if (it.a > 0) g_rt->DrawRoundedRectangle(D2D1::RoundedRect(r, it.a, it.a), g_brush, it.b);
            else g_rt->DrawRectangle(r, g_brush, it.b);
            break;
        case K_SHADOW: {  // soft edge: layers of rounded rectangles, fading outwards
            const int steps = 10;
            float baseA = (it.c1 & 255) / 255.f;
            for (int i = steps; i >= 1; i--) {
                float t = float(i) / steps, grow = it.b * t;
                D2D1_COLOR_F c = col(it.c1);
                c.a = baseA * (1 - t) * (1 - t) / 2.2f;
                g_brush->SetColor(c);
                D2D1_RECT_F rr = D2D1::RectF(r.left - grow, r.top - grow * 0.6f, r.right + grow, r.bottom + grow * 1.3f);
                g_rt->FillRoundedRectangle(D2D1::RoundedRect(rr, it.a + grow, it.a + grow), g_brush);
            }
            break;
        }
        case K_CIRCLE:
            g_brush->SetColor(col(it.c1));
            g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(it.x, it.y), it.w, it.w), g_brush);
            break;
        case K_LINE:
            g_brush->SetColor(col(it.c1));
            g_rt->DrawLine(D2D1::Point2F(it.x, it.y), D2D1::Point2F(it.w, it.h), g_brush, it.a);
            break;
        case K_TEXT:
        case K_ICON:
            drawText(it);
            break;
        case K_IMAGE: {
            ID2D1Bitmap* bmp = bitmap(it.s);
            if (!bmp) break;
            D2D1_SIZE_F sz = bmp->GetSize();
            float h = it.h > 0 ? it.h : it.w * sz.height / std::max(sz.width, 1.f);
            D2D1_RECT_F dst = D2D1::RectF(it.x, it.y, it.x + it.w, it.y + h);
            if (it.a > 0) {
                ID2D1BitmapBrush* br = nullptr;
                g_rt->CreateBitmapBrush(bmp, &br);
                if (br) {
                    br->SetTransform(D2D1::Matrix3x2F::Scale(it.w / sz.width, h / sz.height) *
                                     D2D1::Matrix3x2F::Translation(it.x, it.y));
                    br->SetOpacity(it.b);
                    g_rt->FillRoundedRectangle(D2D1::RoundedRect(dst, it.a, it.a), br);
                    release(br);
                }
            } else {
                g_rt->DrawBitmap(bmp, dst, it.b, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
            break;
        }
        case K_ARC: {
            if (std::fabs(it.h) < 0.1f) break;
            ID2D1PathGeometry* geo = nullptr;
            ID2D1GeometrySink* sink = nullptr;
            if (FAILED(g_d2d->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) { release(geo); break; }
            auto pt = [&](float deg) {
                float a = (deg - 90.f) * 3.14159265f / 180.f;
                return D2D1::Point2F(it.x + it.w * std::cos(a), it.y + it.w * std::sin(a));
            };
            float sweep = std::clamp(it.h, -359.9f, 359.9f);
            sink->BeginFigure(pt(it.b), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(pt(it.b + sweep), D2D1::SizeF(it.w, it.w), 0.f,
                                          sweep >= 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                          std::fabs(sweep) > 180.f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            g_brush->SetColor(col(it.c1));
            ID2D1StrokeStyle* round = nullptr;
            g_d2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &round);
            g_rt->DrawGeometry(geo, g_brush, it.a, round);
            release(round);
            release(sink);
            release(geo);
            break;
        }
        case K_CLIP:
            g_rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
            break;
        case K_UNCLIP:
            g_rt->PopAxisAlignedClip();
            break;
    }
}

void hide() {
    if (g_shown) ShowWindow(g_hwnd, SW_HIDE), g_shown = false;
}

void paint(const std::vector<Item>& items) {
    HWND game = jm::gameWindow();
    if (items.empty() || !game || !jm::gameHasFocus() || IsIconic(game)) return hide();
    RECT cr;
    GetClientRect(game, &cr);
    POINT org{0, 0};
    ClientToScreen(game, &org);
    int cw = cr.right, ch = cr.bottom;
    if (cw < 64 || ch < 64) return hide();
    g_aspect = float(cw) / float(ch);
    float s = ch / 1080.f;
    // the box around everything drawn, in window pixels
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Item& it : items) {
        if (it.kind == K_CLIP || it.kind == K_UNCLIP) continue;
        float l = it.x, t = it.y, r = it.x + it.w, b = it.y + (it.h > 0 ? it.h : it.w);
        if (it.kind == K_CIRCLE || it.kind == K_ARC) l = it.x - it.w - it.a, t = it.y - it.w - it.a, r = it.x + it.w + it.a, b = it.y + it.w + it.a;
        else if (it.kind == K_CIRCLE) l = it.x - it.w, t = it.y - it.w, r = it.x + it.w, b = it.y + it.w;
        if (it.kind == K_LINE) l = std::min(it.x, it.w), r = std::max(it.x, it.w), t = std::min(it.y, it.h), b = std::max(it.y, it.h);
        if (it.kind == K_SHADOW) l -= it.b, t -= it.b, r += it.b, b += it.b * 1.4f;
        x0 = std::min(x0, l), y0 = std::min(y0, t), x1 = std::max(x1, r), y1 = std::max(y1, b);
    }
    int bx = std::max(0, int(x0 * s) - 2), by = std::max(0, int(y0 * s) - 2);
    int bw = std::min(cw, int(x1 * s) + 3) - bx, bh = std::min(ch, int(y1 * s) + 3) - by;
    if (bw <= 0 || bh <= 0) return hide();
    if (!ensureTarget()) return hide();
    if (bw != g_dibW || bh != g_dibH || !g_dib) {
        if (g_dib) DeleteObject(g_dib);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), bw, -bh, 1, 32, BI_RGB};
        void* bits = nullptr;
        g_dib = CreateDIBSection(g_memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!g_dib) return hide();
        SelectObject(g_memDC, g_dib);
        g_dibW = bw, g_dibH = bh;
    }
    RECT bind{0, 0, bw, bh};
    if (FAILED(g_rt->BindDC(g_memDC, &bind))) { dropTargetResources(); return hide(); }
    g_rt->BeginDraw();
    g_rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    g_rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(float(-bx), float(-by)));
    int clips = 0;
    for (const Item& it : items) {
        if (it.kind == K_CLIP) clips++;
        if (it.kind == K_UNCLIP) { if (!clips) continue; clips--; }
        paintItem(it);
    }
    while (clips--) g_rt->PopAxisAlignedClip();
    if (g_rt->EndDraw() == HRESULT(D2DERR_RECREATE_TARGET)) { dropTargetResources(); return; }
    POINT pos{org.x + bx, org.y + by}, zero{0, 0};
    SIZE size{bw, bh};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(g_hwnd, screen, &pos, &size, g_memDC, &zero, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
    if (!g_shown) {
        SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_shown = true;
    }
}

DWORD WINAPI overlayThread(void*) {
    // Crisp at any Windows scaling: this thread sees and paints real pixels, whatever the game's own DPI mode.
    using SetCtx = DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (auto set = reinterpret_cast<SetCtx>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext")))
        set(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic));
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2d))) {
        jm::log("Direct2D is not available: no overlay");
        return 0;
    }
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"JokerMenuOverlay";
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                             wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    HDC screen = GetDC(nullptr);
    g_memDC = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    std::vector<Item> items;
    for (;;) {
        MsgWaitForMultipleObjects(1, &g_wake, FALSE, 50, QS_ALLINPUT);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        bool changed;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            changed = g_dirty;
            if (changed) items = g_published, g_dirty = false;
        }
        if (changed || g_shown != (!items.empty() && jm::gameHasFocus())) paint(items);
    }
}

}  // namespace

// ---- script-thread API -------------------------------------------------------------------------------------------
void begin() { g_build.clear(); }

void end() {
    std::lock_guard<std::mutex> lock(g_lock);
    bool same = g_build.size() == g_published.size();
    for (size_t i = 0; same && i < g_build.size(); i++) {
        const Item &a = g_build[i], &b = g_published[i];
        same = a.kind == b.kind && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.c1 == b.c1 && a.c2 == b.c2 &&
               a.a == b.a && a.b == b.b && a.align == b.align && a.font == b.font && a.weight == b.weight && a.s == b.s;
    }
    if (same) return;
    g_published = g_build;
    g_dirty = true;
    if (g_wake) SetEvent(g_wake);
}

void rect(float x, float y, float w, float h, uint32_t c, float r) { push({K_RECT, x, y, w, h, c, 0, r}); }
void gradient(float x, float y, float w, float h, uint32_t a, uint32_t b, bool horiz, float r) {
    push({K_GRAD, x, y, w, h, a, b, r, horiz ? 1.f : 0.f});
}
void outline(float x, float y, float w, float h, uint32_t c, float t, float r) { push({K_OUTLINE, x, y, w, h, c, 0, r, t}); }
void shadow(float x, float y, float w, float h, float r, float spread, uint32_t c) {
    push({K_SHADOW, x, y, w, h, c, 0, r, spread});
}
void arc(float cx, float cy, float r, float from, float sweep, uint32_t c, float t) {
    push({K_ARC, cx, cy, r, sweep, c, 0, t, from});
}
void circle(float cx, float cy, float r, uint32_t c) { push({K_CIRCLE, cx, cy, r, r, c}); }
void line(float x1, float y1, float x2, float y2, uint32_t c, float t) { push({K_LINE, x1, y1, x2, y2, c, 0, t}); }
void text(const std::wstring& s, float x, float y, float w, float h, float size, uint32_t c, Align al, Font f, int weight) {
    Item it{K_TEXT, x, y, w, h, c, 0, size};
    it.align = al, it.font = f, it.weight = weight, it.s = s;
    push(std::move(it));
}
void icon(wchar_t g, float x, float y, float w, float h, float size, uint32_t c) {
    Item it{K_ICON, x, y, w, h, c, 0, size};
    it.align = CENTER, it.font = ICONS, it.s = std::wstring(1, g);
    push(std::move(it));
}
void image(const std::wstring& path, float x, float y, float w, float h, float opacity, float radius) {
    Item it{K_IMAGE, x, y, w, h, 0, 0, radius, opacity};
    it.s = path;
    push(std::move(it));
}
bool imageExists(const std::wstring& path) {
    static std::map<std::wstring, std::pair<bool, ULONGLONG>> cache;
    auto& e = cache[path];
    if (GetTickCount64() - e.second > 3000) e = {GetFileAttributesW(resolve(path).c_str()) != INVALID_FILE_ATTRIBUTES, GetTickCount64()};
    return e.first;
}
void clip(float x, float y, float w, float h) { push({K_CLIP, x, y, w, h}); }
void unclip() { push({K_UNCLIP, 0, 0, 0, 0}); }

bool isRtl(const std::wstring& s) {
    for (wchar_t c : s)
        if (rtlChar(c)) return true;
    return false;
}

float textWidth(const std::wstring& s, float size, Font f, int weight) {
    if (!g_dw || s.empty()) return 0;
    IDWriteTextFormat* fmt = nullptr;
    g_dw->CreateTextFormat(family(f), nullptr, DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STYLE_NORMAL,
                           DWRITE_FONT_STRETCH_NORMAL, size, L"", &fmt);
    if (!fmt) return 0;
    IDWriteTextLayout* lay = nullptr;
    float w = 0;
    if (SUCCEEDED(g_dw->CreateTextLayout(s.c_str(), UINT32(s.size()), fmt, 10000, 200, &lay))) {
        DWRITE_TEXT_METRICS m;
        if (SUCCEEDED(lay->GetMetrics(&m))) w = m.widthIncludingTrailingWhitespace;
        lay->Release();
    }
    fmt->Release();
    return w;
}

float screenAspect() { return g_aspect; }

void startOverlay() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&g_dw)))) {
        jm::log("DirectWrite is not available: no overlay");
        return;
    }
    IDWriteFontCollection* fonts = nullptr;
    if (SUCCEEDED(g_dw->GetSystemFontCollection(&fonts))) {
        UINT32 idx;
        BOOL found = FALSE;
        if (SUCCEEDED(fonts->FindFamilyName(L"Segoe Fluent Icons", &idx, &found)) && found) g_iconFamily = L"Segoe Fluent Icons";
        fonts->Release();
    }
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE h = CreateThread(nullptr, 0, overlayThread, nullptr, 0, nullptr)) CloseHandle(h);
}

}  // namespace gfx
