// JokerMenu's drawing: a list built on the script thread every frame, painted by the overlay thread with
// Direct2D/DirectWrite into a click-through layered window above the game.
// Units are pixels of a 1920x1080 screen; the overlay scales them to the game window's real size.
#pragma once
#include <cstdint>
#include <string>

namespace gfx {

enum Font : uint8_t { BODY, TITLE, ICONS };
enum Align : uint8_t { LEFT, CENTER, RIGHT };

// rgba = 0xRRGGBBAA
void begin();
void end();  // hands the frame to the overlay thread

void rect(float x, float y, float w, float h, uint32_t rgba, float radius = 0);
void gradient(float x, float y, float w, float h, uint32_t from, uint32_t to, bool horizontal = true, float radius = 0);
void outline(float x, float y, float w, float h, uint32_t rgba, float thickness = 1, float radius = 0);
void shadow(float x, float y, float w, float h, float radius, float spread, uint32_t rgba);
void circle(float cx, float cy, float r, uint32_t rgba);
void line(float x1, float y1, float x2, float y2, uint32_t rgba, float thickness = 1);
// A ring segment around (cx, cy): angles in degrees, 0 = up, clockwise.
void arc(float cx, float cy, float r, float fromDeg, float sweepDeg, uint32_t rgba, float thickness);
// Text in the box (x, y, w, h), vertically centred. Arabic and other right-to-left text is shaped and laid out
// right to left by itself; align is where it sits in the box as seen on screen.
void text(const std::wstring& s, float x, float y, float w, float h, float size, uint32_t rgba, Align align = LEFT,
          Font font = BODY, int weight = 400);
void icon(wchar_t glyph, float x, float y, float w, float h, float size, uint32_t rgba);
// An image file (PNG, JPEG, ...); a relative path is relative to the mods folder. Missing files draw nothing.
void image(const std::wstring& path, float x, float y, float w, float h, float opacity = 1, float radius = 0);
bool imageExists(const std::wstring& path);
void clip(float x, float y, float w, float h);
void unclip();

float textWidth(const std::wstring& s, float size, Font font = BODY, int weight = 400);
bool isRtl(const std::wstring& s);

void startOverlay();
float screenAspect();  // the game window's width / height, 16/9 until known

}  // namespace gfx
