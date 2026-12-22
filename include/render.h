/// @file render.h
/// Tiny software renderer: anti-aliased shapes, TrueType text (system font), icons.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;   ///< packed like the framebuffer (RGBA bytes)
    bool valid() const { return w > 0; }
};

/// Colors are given as 0xAARRGGBB.
class Canvas {
public:
    uint32_t* px = nullptr;
    int w = 1280, h = 720, stride = 1280;

    void setClip(int x, int y, int cw, int ch);
    void resetClip() { cx0 = 0; cy0 = 0; cx1 = w; cy1 = h; }
    void clear(uint32_t c);
    void fillRect(int x, int y, int rw, int rh, uint32_t c);
    void gradientV(int x, int y, int rw, int rh, uint32_t top, uint32_t bottom);
    void fillRound(float x, float y, float rw, float rh, float r, uint32_t c);
    void fillCircle(float cx, float cy, float r, uint32_t c);
    void ring(float cx, float cy, float r, float thick, uint32_t c);
    void line(float x0, float y0, float x1, float y1, float thick, uint32_t c);
    void blit(const Image& img, int x, int y, uint8_t alpha = 255, bool grayscale = false);
    void blitRounded(const Image& img, int x, int y, float radius, bool grayscale = false);
    void blitAlpha(const Image& img, int x, int y);   ///< uses each pixel's own alpha (rendered cards, not JPEG icons)
    void blend(int x, int y, uint32_t c, float cov);  ///< c = 0xAARRGGBB
    void blendRow(int x0, int x1, int y, uint32_t c);   ///< the same on a row's [x0, x1), already clipped
    /// Outline inside the rectangle (x, y, rw, rh), `thick` px wide, with rounded corners.
    void strokeRound(int x, int y, int rw, int rh, float r, int thick, uint32_t c);
    /// Top-left to bottom-right gradient (opaque, 256 steps computed once: no maths per pixel).
    void gradientDiag(int x, int y, int rw, int rh, uint32_t from, uint32_t to);
    /// Paints what is outside the rounded corners of the rectangle with `c` (clips what was drawn square).
    void cutCorners(int x, int y, int rw, int rh, float r, uint32_t c);
    /// Fades the rectangle to `c` from its top (untouched) to its bottom (all `c`).
    void fadeDown(int x, int y, int rw, int rh, uint32_t c);
    /// Copies an opaque image row by row; `over` shows through it when t < 1 (cross-fade, same size).
    void copy(const Image& img, int x, int y, const Image* over = nullptr, float t = 1);
    /// Draws into an image instead of the screen.
    void target(Image& img, int iw, int ih);
private:
    int cx0 = 0, cy0 = 0, cx1 = 1280, cy1 = 720;
};

/// The console's font has one weight: the heavier ones are made from it (glyphs widened once, then cached).
enum Weight { REGULAR = 0, SEMIBOLD = 1, BOLD = 2 };

class Font {
public:
    bool load(const uint8_t* data, size_t size, const uint8_t* extData = nullptr, size_t extSize = 0);
    /// Draws text with its top-left at (x, y). Returns the advance width.
    int draw(Canvas& c, int x, int y, int px, const std::string& text, uint32_t color, int maxWidth = -1, int weight = REGULAR);
    int measure(int px, const std::string& text, int weight = REGULAR);
    std::string ellipsize(int px, const std::string& text, int maxWidth, int weight = REGULAR);
    int ascent(int px);   ///< from the top of a line to its baseline
private:
    struct Glyph { int w = 0, h = 0, xoff = 0, yoff = 0; float advance = 0; std::vector<uint8_t> bmp; };
    struct Face { void* info = nullptr; bool ok = false; };
    Face faces[2];
    std::unordered_map<uint64_t, Glyph> cache;
    const Glyph& glyph(int px, uint32_t cp, int weight = REGULAR);
};

bool decodeIcon(const std::vector<uint8_t>& jpeg, int size, Image& out);
/// Two sizes from one decoding, and the icon's average colour (0xFFRRGGBB).
bool decodeIcon2(const std::vector<uint8_t>& jpeg, int size1, Image& out1, int size2, Image& out2, uint32_t& average);
bool decodeCompressedTitles(const uint8_t* langData, size_t langSize, std::vector<std::string>& names);
uint32_t decodeUtf8(const std::string& s, size_t& i);
