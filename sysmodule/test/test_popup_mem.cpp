// Host test for the live module's low-memory popup path:
//  1. band renders (popupRenderCardBand / popupRenderToastBand) give exactly the pixels of the full render;
//  2. blWriteRow writes the same bytes as libnx's linear -> block-linear conversion (copied below);
//  3. the memory a popup holds stays within its budget.
// g++ -std=gnu++17 -Isysmodule/include -Iinclude sysmodule/test/test_popup_mem.cpp sysmodule/source/blocklinear.cpp \
//     -DPOPUP_DRAW_STB_IMPL source/popup_draw.cpp -o /tmp/test_popup_mem && /tmp/test_popup_mem [font.ttf]
#include "blocklinear.h"
#include "popup_draw.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

static std::vector<uint8_t> readAll(const char* p) {
    std::vector<uint8_t> d;
    FILE* f = fopen(p, "rb");
    if (!f) return d;
    fseek(f, 0, SEEK_END); d.resize(ftell(f)); fseek(f, 0, SEEK_SET);
    if (fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
    fclose(f);
    return d;
}

// ---------------------------------------------------------------- libnx reference (nx/source/display/framebuffer.c,
// ISC license, copyright switchbrew): the conversion framebufferEnd does when a linear buffer is used.
typedef unsigned __int128 u128;
static void refGob(uint8_t* outgob, const uint8_t* ingob, uint32_t stride) {
    for (uint32_t i = 0; i < 32; i++) {
        const uint32_t y = ((i >> 1) & 0x06) | (i & 0x01);
        const uint32_t x = ((i << 3) & 0x10) | ((i << 1) & 0x20);
        memcpy(outgob, ingob + y * stride + x, sizeof(u128));
        outgob += sizeof(u128);
    }
}
static void refToBlocklinear(uint8_t* outbuf, const uint8_t* inbuf, uint32_t stride, uint32_t height, uint32_t log2) {
    const uint32_t gobs = 1U << log2, px = 8U << log2;
    const uint32_t wb = stride >> 6, hb = (height + px - 1) >> (3 + log2);
    uint8_t* outgob = outbuf;
    for (uint32_t by = 0; by < hb; by++)
        for (uint32_t bx = 0; bx < wb; bx++)
            for (uint32_t gy = 0; gy < gobs; gy++) {
                const uint32_t x = bx * 64, y = by * px + gy * 8;
                if (y < height) refGob(outgob, inbuf + y * stride + x, stride);
                outgob += 512;
            }
}

// framebufferCreate's sizes for an RGBA4444 buffer of w x h
static void fbSize(int w, int h, uint32_t& stride, uint32_t& fbBytes) {
    stride = ((uint32_t)w * 2 + 63) & ~63u;
    const uint32_t bh = 8u << BL_BLOCK_HEIGHT_LOG2;
    fbBytes = stride * (((uint32_t)h + bh - 1) & ~(bh - 1));
}

static void testBlockLinear() {
    std::mt19937 rng(7);
    const int sizes[][2] = {{720, 150}, {423, 150}, {693, 150}, {384, 94}, {64, 8}, {100, 129}, {1080, 300}};
    for (auto& sz : sizes) {
        uint32_t stride, bytes;
        fbSize(sz[0], sz[1], stride, bytes);
        const uint32_t h8 = ((uint32_t)sz[1] + 7) & ~7u;   // libnx's linear buffer: height rounded up to 8
        std::vector<uint8_t> lin((size_t)stride * h8, 0), ref(bytes, 0), got(bytes, 0);
        for (uint32_t y = 0; y < (uint32_t)sz[1]; y++)
            for (uint32_t x = 0; x < stride; x++) lin[(size_t)y * stride + x] = (uint8_t)rng();
        refToBlocklinear(ref.data(), lin.data(), stride, sz[1], BL_BLOCK_HEIGHT_LOG2);
        for (uint32_t y = 0; y < (uint32_t)sz[1]; y++) blWriteRow(got.data(), stride, y, &lin[(size_t)y * stride]);
        assert(ref == got);
    }
    printf("block-linear rows: same bytes as libnx\n");
}

// ---------------------------------------------------------------- band renders
static void assertBandsMatch(const PopupImage& full, int w, int bandRows,
                             const std::function<void(PopupImage&, int, int)>& band) {
    for (int y0 = 0; y0 < full.h; y0 += bandRows) {
        PopupImage b;
        band(b, y0, bandRows);
        assert(b.oy == y0 && b.w == w && b.h == std::min(bandRows, full.h - y0));
        for (int y = 0; y < b.h; y++) assert(!memcmp(&b.px[(size_t)y * b.w * 4], &full.px[((size_t)(y0 + y) * full.w) * 4], (size_t)w * 4));
    }
    // nothing is drawn right of w in the full render (except a fully transparent margin)
    for (int y = 0; y < full.h; y++)
        for (int x = w; x < full.w; x++) assert(full.px[((size_t)y * full.w + x) * 4 + 3] == 0);
}

static void testBands(bool font) {
    PopupImage icon;   // a 99 px icon, like the cached ones, and an odd-sized one (scaled while drawing)
    icon.w = icon.h = 99;
    icon.px.resize(99 * 99 * 4);
    for (size_t i = 0; i < icon.px.size(); i++) icon.px[i] = (uint8_t)(i * 37 + (i >> 7));
    PopupImage odd = icon;
    odd.w = odd.h = 64;
    odd.px.resize(64 * 64 * 4);
    const char* titles[] = {"Rise and Shine", "Hero of Hyrule - every achievement in the game, all of them, really", ""};
    int checked = 0;
    for (int dark = 0; dark < 2; dark++)
        for (int left = 0; left < 2; left++)
            for (int t = 0; t < 4; t++)
                for (const char* title : titles) {
                    PopupInfo pi;
                    pi.title = title;
                    pi.desc = "Find the Old Shirt in the Shrine of Resurrection";
                    pi.tier = t; pi.dark = dark; pi.iconLeft = left;
                    pi.icon = t == 1 ? nullptr : t == 2 ? &odd : &icon;
                    PopupImage full;
                    int cw = popupRenderCard(pi, full);
                    int w = popupCardWidth(pi);
                    assert(w >= cw && w <= full.w);
                    for (int rows : {16, 7, 150}) {
                        assertBandsMatch(full, w, rows, [&](PopupImage& b, int y0, int n) {
                            assert(popupRenderCardBand(pi, b, w, y0, n) == cw);
                        });
                        checked++;
                    }
                }
    for (float scale : {0.5f, 1.f, 1.37f, 2.5f})
        for (int iconOn = 0; iconOn < 2; iconOn++)
            for (int label = 0; label < 2; label++) {
                ToastStyle st;
                st.scale = scale; st.icon = iconOn; st.label = label;
                ToastInfo ti;
                ti.label = "ACHIEVEMENT UNLOCKED";
                ti.title = "A rather long achievement title that does not fit";
                ti.line = label ? "+25 pts" : "";
                ti.icon = scale == 1.f ? &icon : nullptr;
                PopupImage full;
                popupRenderToast(ti, full, st);
                int w, h;
                popupToastSize(st, w, h);
                assert(w == full.w && h == full.h);
                assertBandsMatch(full, w, 16, [&](PopupImage& b, int y0, int n) { popupRenderToastBand(ti, b, st, y0, n); });
                checked++;
            }
    printf("band renders: %d cases, same pixels as the full render%s\n", checked, font ? "" : " (no font: shapes only)");
}

// ---------------------------------------------------------------- budget
// What the module holds while a classic card is on screen: 2 framebuffers + the 16-bit card + one row + a band.
static size_t popupBytes(int cardW, int cardH, int bandRows) {
    uint32_t stride, fb;
    fbSize(cardW, cardH, stride, fb);
    return (size_t)fb * 2 + (size_t)cardW * cardH * 2 + stride + (size_t)cardW * bandRows * 4;
}

static void testBudget(bool font) {
    const int h = (int)(POPUP_H720 * POPUP_SCALE + 0.5f);
    PopupInfo shortCard, longCard;
    shortCard.title = "Hi";
    longCard.title = std::string(200, 'W');
    longCard.desc = std::string(200, 'W');
    const int ws = popupCardWidth(shortCard), wl = popupCardWidth(longCard);
    uint32_t oldStride, oldFb;   // before: the full canvas, libnx's linear copy and the 16-bit card while it slides
    fbSize(720, h, oldStride, oldFb);
    const size_t before = (size_t)oldFb * 2 + (size_t)oldStride * ((h + 7) & ~7) + (size_t)720 * h * 2;
    const size_t s = popupBytes(ws, h, 16), l = popupBytes(wl, h, 16);
    printf("classic card memory: %zu KB (short) / %zu KB (longest), was about %zu KB\n", s >> 10, l >> 10, before >> 10);
    if (font) assert(ws < wl);
    assert(s <= 640 * 1024 && l <= 1000 * 1024);
}

int main(int argc, char** argv) {
    testBlockLinear();
    const char* fontPath = argc > 1 ? argv[1] : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    std::vector<uint8_t> font = readAll(fontPath);
    bool haveFont = !font.empty() && popupFontInit(font.data());
    testBands(haveFont);
    testBudget(haveFont);
    printf("ok\n");
    return 0;
}
