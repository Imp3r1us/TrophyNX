// In-game achievement popups. A worker thread opens a small managed display layer above the game
// (same technique as Tesla/Ultrahand overlays), slides the card in, holds it, slides it out and closes
// the layer again. If the layer can't be created, the popup falls back to an Ultrahand toast.
//
// Config (optional): sdmc:/switch/TrophyNX/popup.json
//   {"style": "custom" | "both" | "ultrahand" | "off", "theme": "dark" | "light",
//    "icon": "right" | "left", "duration_ms": 4000}
// Per-achievement art (optional): sdmc:/switch/TrophyNX/art/<TITLEID>/<achId>.png (or .jpg),
// otherwise the game's own icon, otherwise the app's trophy icon.
#include "popup.h"
#include "tnx_paths.h"
#include "store.h"
#include "i18n.h"
#include "popup_draw.h"
#include "popup_config.h"
#include "popup_cache.h"
#include "blocklinear.h"
#include "stackmark.h"
#include "heap.h"
#include "syslimits.h"
#include "sound.h"
#include <switch.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <deque>
#include <vector>
#include <sys/stat.h>
#include "cJSON.h"
#include "icon_jpg.h"   // the app icon (trophy), embedded: used when the game has no readable icon

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "stb_image.h"

extern "C" u64 __nx_vi_layer_id;

static const char* NOTIFY_DIR = TNX_SD TNX_ULTRAHAND_DIR "/notifications";

static void (*g_log)(const char*, ...) = nullptr;
#define PLOG(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)

static Mutex g_mtx;
static CondVar g_cv;
static std::deque<PopupRequest> g_queue;
static volatile bool g_busy = false;   // a popup is being shown (its layer buffers are allocated)
static Thread g_thread;
static bool g_threadOk = false;
// Watchdog state: the worker says what it is doing; the main loop checks it is not stuck (popupWatchdog).
static volatile const char* g_stage = nullptr;
static volatile u64 g_stageTick = 0;
static volatile bool g_stuck = false;
static void stage(const char* s) { g_stageTick = armGetSystemTick(); g_stage = s; heapTaskSample(); }
// Safety: layers currently open (must be 0 between popups) and "safe mode" (system close to its limits:
// no display layer at all, Ultrahand toast only), set by the main loop's health check.
static volatile int g_layersOpen = 0;
static volatile bool g_safe = false;
static volatile bool g_hold = false;
static const size_t POPUP_MIN_HEAP = 1100 * 1024;   // longest card ~0.95 MB (host/test: test_popup_mem) + cached icon
// The card and the sound live in our own heap; the display layer (vi) and the audio renderer only add a little to the
// system modules' memory. Only in a real emergency (below this much free in the memory they share) a toast instead.
static const long long POPUP_MIN_SYSTEM_FREE = 1LL * 1024 * 1024;

// ---------------------------------------------------------------- config
struct PopupConfig {
    PopupSettings s;                // popup.json as written by the app (include/popup_config.h)
    std::string style = "custom";   // Ultrahand toast only as fallback
    bool dark = true, iconLeft = false;
    int durationMs = 4000;          // classic card: whole popup
    bool durationSet = false;
    bool compact = false;           // "card": "compact" (small toast) or "classic" (text bar + medal)
    int corner = CORNER_TOP_LEFT;   // "position" (compact card)
    PopupOptions opts;
};

static PopupConfig loadConfig() {
    PopupConfig c;
    char path[128];
    snprintf(path, sizeof(path), "%s/popup.json", dataDir().c_str());
    FILE* f = fopen(path, "rb");
    if (f) {
        char buf[4096];
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[n] = 0;
        std::string warnings;
        if (!popupSettingsParse(buf, c.s, &warnings)) PLOG("popup.json: invalid JSON, using defaults");
        else if (!warnings.empty()) PLOG("popup.json: %s", warnings.c_str());
    }
    c.style = c.s.style;
    c.dark = c.s.classicDark;
    c.iconLeft = c.s.classicIconLeft;
    c.durationSet = c.s.durationMs > 0;
    c.durationMs = c.durationSet ? c.s.durationMs : 4000;
    c.compact = c.s.compact;
    c.corner = c.s.corner;
    c.opts.liveCheck = c.s.liveCheck;
    c.opts.progress = c.s.progress;
    return c;
}

// ---------------------------------------------------------------- Ultrahand toast
static std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}

static void ultrahandToast(const PopupRequest& r) {
    struct stat st;
    if (stat(TNX_SD TNX_ULTRAHAND_DIR, &st) != 0) { PLOG("popup: Ultrahand not installed, no toast"); return; }
    mkdir(NOTIFY_DIR, 0777);
    char path[160];
    snprintf(path, sizeof(path), "%s/TrophyNX-%llu.notify", NOTIFY_DIR, (unsigned long long)armGetSystemTick());
    std::string title = jsonEscape(r.kind == POPUP_PROGRESS ? TR("mod.uh.progress") : r.kind == POPUP_LIVE_CHECK ? TR("mod.uh.live")
                        : r.kind == POPUP_KNOWN ? TR("mod.uh.known") : r.kind == POPUP_NOTICE ? TR("mod.uh.notice") : TR("mod.uh.unlock"));
    std::string text = r.kind == POPUP_UNLOCK ? i18n::fmt("mod.uh.unlock_text", {{"title", r.title}, {"points", std::to_string(r.points)}, {"game", r.game}})
                                              : i18n::fmt("mod.uh.line_text", {{"title", r.title}, {"line", r.line}});
    std::string body = "{\"title\":\"" + title + "\",\"text\":\"" + jsonEscape(text) + "\",\"duration\":6000,\"priority\":30}";
    FILE* f = fopen(path, "wb");
    if (!f) { PLOG("popup: cannot write %s", path); return; }
    fwrite(body.data(), 1, body.size(), f);
    fclose(f);
    PLOG("popup: Ultrahand toast written");
}

void popupNotice(const char* textKey) {
    if (loadConfig().style == "off") return;
    struct stat st;
    if (stat(TNX_SD TNX_ULTRAHAND_DIR, &st) != 0) return;
    mkdir(NOTIFY_DIR, 0777);
    char path[160];
    snprintf(path, sizeof(path), "%s/TrophyNX-notice-%llu.notify", NOTIFY_DIR, (unsigned long long)armGetSystemTick());
    std::string body = "{\"title\":\"TrophyNX\",\"text\":\"" + jsonEscape(TR(textKey)) + "\",\"duration\":9000,\"priority\":20}";
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fwrite(body.data(), 1, body.size(), f);
    fclose(f);
    PLOG("notice: %s", textKey);
}

// ---------------------------------------------------------------- font + icons
static bool g_fontReady = false;

static bool ensureFont() {
    if (g_fontReady) return true;
    if (R_FAILED(plInitialize(PlServiceType_User))) { PLOG("popup: pl init failed"); return false; }
    PlFontData fd;
    if (R_FAILED(plGetSharedFontByType(&fd, PlSharedFontType_Standard)) || !popupFontInit((const uint8_t*)fd.address)) {
        PLOG("popup: system font unavailable");
        return false;
    }
    g_fontReady = true;   // pl stays open: the shared font memory must stay mapped
    return true;
}

static bool decodeTo(const uint8_t* data, int size, int side, PopupImage& out) {
    int w, h, n;
    uint8_t* px = stbi_load_from_memory(data, size, &w, &h, &n, 4);
    if (!px) return false;
    popupScaleImage(px, w, h, side, side, out);
    stbi_image_free(px);
    return true;
}

static int iconSide() { return POPUP_ICON_SIDE; }   // icon frame inner size, see popup_draw.cpp

static uint64_t g_iconTid = 0;
static PopupImage g_gameIcon;

// The game's icon, ready to draw: from <data>/cache/icons (39 KB, written by the app when it lists the games, or by
// the module itself the first time). Only when it is missing: the control data (144 KB) and a JPEG decode.
static const PopupImage* gameIcon(uint64_t tid) {
    if (tid == g_iconTid) return g_gameIcon.w ? &g_gameIcon : nullptr;
    g_iconTid = tid;
    g_gameIcon = PopupImage();
    const std::string cache = popupIconCachePath(dataDir(), tid);
    if (popupCacheRead(cache, 0, g_gameIcon, iconSide(), iconSide())) return &g_gameIcon;
    if (R_FAILED(nsInitialize())) return nullptr;
    NsApplicationControlData* ctl = new NsApplicationControlData;
    u64 sz = 0;
    if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, tid, ctl, sizeof(*ctl), &sz)) &&
        sz > sizeof(ctl->nacp)) {
        if (!decodeTo(ctl->icon, (int)(sz - sizeof(ctl->nacp)), iconSide(), g_gameIcon)) PLOG("popup: game icon decode failed");
    }
    delete ctl;
    nsExit();
    if (g_gameIcon.w) {
        if (popupCacheWrite(cache, 0, g_gameIcon)) PLOG("popup: game icon cached (%s)", cache.c_str());
        return &g_gameIcon;
    }
    decodeTo(icon_jpg, (int)icon_jpg_size, iconSide(), g_gameIcon);   // trophy icon, freed with the popup
    return g_gameIcon.w ? &g_gameIcon : nullptr;
}

// An achievement's own art (art/<TITLEID>/<id>.png|jpg): decoded once, then read from <data>/cache/art (stamped with
// the source file's size and date, so a replaced picture is decoded again).
static bool achievementArt(const PopupRequest& r, PopupImage& out) {
    static const char* exts[2] = {"png", "jpg"};
    for (const char* e : exts) {
        char path[256];
        snprintf(path, sizeof(path), "%s/art/%016llX/%s.%s", dataDir().c_str(), (unsigned long long)r.titleId, r.achId.c_str(), e);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        const uint32_t stamp = popupCacheStamp((uint64_t)st.st_size, (uint64_t)st.st_mtime);
        const std::string cache = popupArtCachePath(dataDir(), r.titleId, r.achId);
        if (popupCacheRead(cache, stamp, out, iconSide(), iconSide())) return true;
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        bool ok = false;
        if (st.st_size > 0 && st.st_size < 4 * 1024 * 1024) {
            std::vector<uint8_t> data((size_t)st.st_size);
            ok = fread(data.data(), 1, data.size(), f) == data.size() && decodeTo(data.data(), (int)data.size(), iconSide(), out);
        }
        fclose(f);
        if (ok) {
            popupCacheWrite(cache, stamp, out);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- display layer
static Result addToLayerStack(ViLayer* layer, ViLayerStack stack) {   // IManagerDisplayService::AddToLayerStack
    const struct { u32 stack; u64 layerId; } in = {(u32)stack, layer->layer_id};
    return serviceDispatchIn(viGetSession_IManagerDisplayService(), 6000, in);
}

// The popup's display level: above games, below the maximum. At the maximum (255, what Tesla overlays use) the screen
// often leaves the layer out while every call succeeds and screenshots still show it (firmware 22.5, handheld, checked
// with numbered popups: 255 was often missed, 100 was seen each time, then 15 times out of 15 with this fix).
static const s32 POPUP_Z = 100;

struct Overlay {
    ViDisplay display = {};
    ViLayer layer = {};
    NWindow win = {};
    Framebuffer fb = {};
    int stage = 0;   // how far open() got, for close()

    bool open(int w, int h, int x, int y) {
        Result rc;
        ::stage("nv init");
        if (R_FAILED(rc = nvInitialize())) { PLOG("popup: nv init 0x%X", rc); return false; }
        stage = 1;
        ::stage("vi init");
        if (R_FAILED(rc = viInitialize(ViServiceType_Manager))) { PLOG("popup: vi init 0x%X", rc); return false; }
        stage = 2;
        if (R_FAILED(rc = viOpenDefaultDisplay(&display))) { PLOG("popup: open display 0x%X", rc); return false; }
        stage = 3;
        ::stage("create layer");
        if (R_FAILED(rc = viCreateManagedLayer(&display, (ViLayerFlags)0, 0, &__nx_vi_layer_id))) { PLOG("popup: managed layer 0x%X", rc); return false; }
        if (R_FAILED(rc = viCreateLayer(&display, &layer))) {
            PLOG("popup: create layer 0x%X", rc);
            layer.layer_id = __nx_vi_layer_id;   // the managed layer exists: destroy it, or vi keeps it forever
            viDestroyManagedLayer(&layer);
            __nx_vi_layer_id = 0;
            return false;
        }
        stage = 4;
        g_layersOpen++;
        viSetLayerScalingMode(&layer, ViScalingMode_FitToLayer);
        s32 z = 0;
        if (R_FAILED(viGetZOrderCountMax(&display, &z)) || z <= 0 || z > POPUP_Z) z = POPUP_Z;
        if (R_FAILED(rc = viSetLayerZ(&layer, z))) PLOG("popup: layer level %d 0x%X", (int)z, rc);
        // also in screenshots and recordings, like system notifications
        const ViLayerStack stacks[] = {ViLayerStack_Default, ViLayerStack_Screenshot, ViLayerStack_Recording,
                                       ViLayerStack_Arbitrary, ViLayerStack_LastFrame, ViLayerStack_Null,
                                       ViLayerStack_ApplicationForDebug, ViLayerStack_Lcd};
        for (ViLayerStack s : stacks) {
            if (R_FAILED(rc = addToLayerStack(&layer, s))) PLOG("popup: layer stack %d 0x%X", (int)s, rc);
        }
        if (R_FAILED(rc = viSetLayerSize(&layer, w, h)) || R_FAILED(rc = viSetLayerPosition(&layer, (float)x, (float)y))) {
            PLOG("popup: layer size/position 0x%X", rc); return false;
        }
        if (R_FAILED(rc = nwindowCreateFromLayer(&win, &layer))) { PLOG("popup: window 0x%X", rc); return false; }
        stage = 5;
        ::stage("framebuffer");
        if (R_FAILED(rc = framebufferCreate(&fb, &win, w, h, PIXEL_FORMAT_RGBA_4444, 2))) { PLOG("popup: framebuffer 0x%X", rc); return false; }
        stage = 6;
        // No framebufferMakeLinear: that is a second copy of the frame (and a conversion every frame). The rows are
        // written straight into the block-linear buffer instead (blocklinear.h).
        PLOG("popup: layer %llu open, %dx%d at %d,%d, z=%d", (unsigned long long)layer.layer_id, w, h, x, y, (int)z);
        return true;
    }

    void close() {
        if (stage >= 6) framebufferClose(&fb);
        if (stage >= 5) nwindowClose(&win);
        if (stage >= 4) { viDestroyManagedLayer(&layer); __nx_vi_layer_id = 0; g_layersOpen--; }
        if (stage >= 3) viCloseDisplay(&display);
        if (stage >= 2) viExit();
        if (stage >= 1) nvExit();
        stage = 0;
    }
};

static inline u16 to4444(const uint8_t* p) {   // r in the low nibble (same layout as Tesla's Color)
    return (u16)((p[0] >> 4) | ((p[1] >> 4) << 4) | ((p[2] >> 4) << 8) | ((p[3] >> 4) << 12));
}

static PopupText textOf(const PopupRequest& r) {
    PopupText t;
    t.kind = r.kind;
    t.title = r.title;
    t.desc = r.desc;
    t.game = r.game;
    t.line = r.line;
    t.points = r.points;
    t.tier = r.tier;
    t.hidden = r.hidden;
    return t;
}

static bool othersWaiting() {
    mutexLock(&g_mtx);
    bool w = !g_queue.empty();
    mutexUnlock(&g_mtx);
    return w;
}

// The card as 16-bit pixels (RGBA4444, w x h), rendered BAND_ROWS rows at a time: the straight-RGBA picture is never
// whole in memory (a classic card was 432 KB of it). band(img, y0, rows) renders rows [y0, y0 + rows).
static const int BAND_ROWS = 16;
template <class Band>
static bool renderCard16(std::vector<u16>& card, int w, int h, Band band) {
    card.assign((size_t)w * h, 0);
    PopupImage img;
    for (int y0 = 0; y0 < h; y0 += BAND_ROWS) {
        band(img, y0, BAND_ROWS);
        if (img.w != w || img.oy != y0 || img.h <= 0) return false;
        for (int y = 0; y < img.h && y0 + y < h; y++)
            for (int x = 0; x < w; x++) card[(size_t)(y0 + y) * w + x] = to4444(&img.px[((size_t)y * w + x) * 4]);
    }
    return true;
}

// One frame: each layer row is built in `row` (the framebuffer's stride, zero padded) by fill(rowPixels, y), then
// copied into the block-linear buffer.
template <class Fill>
static void drawFrame(Overlay& ov, int lh, std::vector<u16>& row, Fill fill) {
    u32 stride = 0;
    u8* fb = (u8*)framebufferBegin(&ov.fb, &stride);
    if (row.size() * 2 != stride) row.assign(stride / 2, 0);
    for (int y = 0; y < lh; y++) {
        memset(row.data(), 0, stride);
        fill(row.data(), y);
        blWriteRow(fb, stride, (u32)y, (const u8*)row.data());
    }
    framebufferEnd(&ov.fb);
}

// Compact toast: rendered once (360x70, kept as 16-bit), then each frame only copies it into the layer,
// shifted for the slide, with its alpha scaled for the fade. No allocation in the frame loop.
static bool showToast(const PopupRequest& r, const PopupConfig& cfg) {
    PopupImage art;
    ToastInfo info = popupToastTexts(textOf(r), cfg.s);
    info.icon = achievementArt(r, art) ? &art : gameIcon(r.titleId);
    const ToastStyle style = popupToastStyle(cfg.s);
    int cw, ch;   // the card at its chosen size ("size")
    popupToastSize(style, cw, ch);
    std::vector<u16> card;
    if (!renderCard16(card, cw, ch, [&](PopupImage& img, int y0, int n) { popupRenderToastBand(info, img, style, y0, n); }))
        return false;
    art = PopupImage();   // only the 16-bit card is needed from here
    int lx, ly, lw, lh;
    popupToastLayer(cfg.corner, cw, ch, lx, ly, lw, lh);
    Overlay ov;
    if (!ov.open(lw, lh, lx, ly)) { ov.close(); return false; }

    int hold = cfg.durationSet ? std::max(cfg.durationMs - TOAST_IN_MS - TOAST_OUT_MS, 1000) : TOAST_HOLD_MS;
    hold = popupHoldMs(hold, othersWaiting());   // a burst of unlocks: 1.7 s each
    const u64 total = (u64)(TOAST_IN_MS + hold + TOAST_OUT_MS), t0 = armGetSystemTick();
    int frames = 0;
    std::vector<u16> row;
    stage("first frame");
    while (true) {
        u64 t = armTicksToNs(armGetSystemTick() - t0) / 1000000;
        float v = popupToastShown(t, total);
        int cx = popupToastCardX(cfg.corner, v);
        int cy = popupToastCardY(cfg.corner, v);   // centered positions slide vertically
        u32 alpha = (u32)(v * 16 + 0.5f);   // 0..16, applied to each pixel's 4-bit alpha
        drawFrame(ov, lh, row, [&](u16* dstRow, int y) {
            if (y < cy || y - cy >= ch) return;
            const u16* src = &card[(size_t)(y - cy) * cw];
            u16* dst = dstRow + cx;
            int n = std::min(cw, lw - cx);
            if (alpha >= 16) memcpy(dst, src, (size_t)n * 2);
            else
                for (int x = 0; x < n; x++) {
                    u16 p = src[x];
                    dst[x] = (u16)((p & 0x0FFF) | ((((p >> 12) * alpha) >> 4) << 12));
                }
        });
        if (++frames == 3) stage("animating");
        if (t >= total) break;
    }
    stage("close layer");
    ov.close();
    PLOG("popup: toast shown, %d frames in %llu ms", frames, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    return true;
}

static bool showCustom(const PopupRequest& r, const PopupConfig& cfg) {
    stage("font");
    if (!ensureFont()) return false;
    stage("icon + render");
    if (cfg.compact) return showToast(r, cfg);
    PopupImage art;
    PopupInfo info;
    popupClassicTexts(textOf(r), info.title, info.desc);
    info.tier = r.tier;
    info.dark = cfg.dark;
    info.iconLeft = cfg.iconLeft;
    info.icon = achievementArt(r, art) ? &art : gameIcon(r.titleId);

    // Only as wide as the card really is (the canvas is 720 px, a card usually 420 to 700): the layer, its two
    // framebuffers and the 16-bit card shrink with it. Rendered in bands, kept as 16-bit, then only blitted.
    const int cw = popupCardWidth(info), ch = (int)lroundf(POPUP_H720 * POPUP_SCALE);
    int cardWidth = 0;
    std::vector<u16> card;
    if (!renderCard16(card, cw, ch, [&](PopupImage& img, int y0, int n) { cardWidth = popupRenderCardBand(info, img, cw, y0, n); }))
        return false;
    art = PopupImage();

    Overlay ov;   // re-created for every popup: confirmed working on hardware (0.3.1 log)
    if (!ov.open(cw, ch, 0, (int)(POPUP_Y720 * POPUP_SCALE + 0.5f))) { ov.close(); return false; }

    // a burst of unlocks: each card shorter, so the screen isn't busy for long
    const u64 dur = (u64)(othersWaiting() ? std::min(cfg.durationMs, 2200) : cfg.durationMs), t0 = armGetSystemTick();
    int frames = 0;
    std::vector<u16> row;
    stage("first frame");
    while (true) {
        u64 t = armTicksToNs(armGetSystemTick() - t0) / 1000000;
        float s = popupSlide(t, dur);
        int off = (int)((1.f - s) * (cardWidth + 8));   // card shifted left by off pixels
        drawFrame(ov, ch, row, [&](u16* dstRow, int y) {
            int vis = cw - off;
            if (vis > 0) memcpy(dstRow, &card[(size_t)y * cw + off], (size_t)vis * 2);
        });
        if (++frames == 3) stage("animating");   // a 3rd frame means the display really consumes ours
        if (t >= dur) break;
    }
    stage("close layer");
    ov.close();
    PLOG("popup: card shown, %d frames in %llu ms", frames,
         (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
    return true;
}

// ---------------------------------------------------------------- worker
static StackMark g_popupStack;
static const size_t POPUP_STACK = 0x10000;
const StackMark& popupStack() { return g_popupStack; }

static void worker(void*) {
    stackPaintHere(g_popupStack, POPUP_STACK);
    while (true) {
        mutexLock(&g_mtx);
        while (g_queue.empty()) condvarWait(&g_cv, &g_mtx);
        PopupRequest r = g_queue.front();
        g_queue.pop_front();
        g_busy = true;
        mutexUnlock(&g_mtx);
        for (int i = 0; g_hold && i < 120; i++) svcSleepThread(250000000ULL);   // launch/boot window (at most 30 s)

        PopupConfig cfg = loadConfig();
        PLOG("popup: %s (style %s, %s card, kind %d)", r.achId.c_str(), cfg.style.c_str(), cfg.compact ? "compact" : "classic", r.kind);
        if (cfg.style == "off") { g_busy = false; continue; }
        heapTaskBegin("popup");   // waits while a scan on close or a live save read has the memory
        // The unlock sound plays on its own thread while the card or toast is shown (achievements only, not the
        // progress / live check popups). It must leave room for the card: started after the heap is taken.
        long long sysFree = 0;
        // Both fresh: safe mode lags up to 10 s, and a game that starts opens about 85 sessions.
        const bool lowMemory = heapSystemFree(sysFree) && sysFree < POPUP_MIN_SYSTEM_FREE;
        long long sessions = 0, sessionsMax = 0;
        const bool lowSessions = heapSystemSessions(sessions, sessionsMax) && sessionsTight(sessions, sessionsMax, false);
        const bool lowSystem = g_safe || lowMemory || lowSessions;
        if (lowSessions && !g_safe) PLOG("popup: only %lld sessions left - toast, no display layer or sound", sessionsMax - sessions);
        if (lowMemory && !g_safe) PLOG("popup: only %lld KB of shared system memory free - toast, no display layer or sound", sysFree >> 10);
        const bool sound = r.kind == POPUP_UNLOCK && cfg.s.sound != "off" && !lowSystem;
        bool big = false;
        bool toastOnly = cfg.style == "ultrahand" || lowSystem;
        if (!toastOnly) {
            // The card (0.6 to 0.95 MB: two framebuffers as wide as the card and the 16-bit copy, rendered in bands)
            // takes the first 2 MB step of the heap region. Toast only if neither that nor the idle heap has room.
            big = heapAcquire("popup layer", HEAP_STEP_SIZE);   // ~0.6-0.95 MB: never the 4 MB step
            if (!big && heapFree() < POPUP_MIN_HEAP) {
                PLOG("popup: only %u KB free in the heap - Ultrahand toast instead", (unsigned)(heapFree() >> 10));
                toastOnly = true;
            }
        }
        if (sound) soundStart(cfg.s.sound, cfg.s.volume, r.tier, toastOnly ? 0 : POPUP_MIN_HEAP);
        if (toastOnly) {
            if (g_safe && cfg.style != "ultrahand") PLOG("popup: safe mode, toast instead of a display layer");
            ultrahandToast(r);
        } else {
            if (cfg.style == "both") ultrahandToast(r);
            if (!showCustom(r, cfg)) {
                PLOG("popup: custom popup failed for %s - Ultrahand toast instead", r.achId.c_str());
                if (cfg.style != "both") ultrahandToast(r);
            }
        }
        soundJoin();                 // the sound's buffer lives in the heap we may be about to shrink
        g_iconTid = 0;               // drop the cached icon: it would keep the big heap from shrinking
        g_gameIcon = PopupImage();
        if (big) heapRelease();
        heapTaskEnd();
        g_stage = nullptr;
        g_busy = false;
        svcSleepThread(300000000ULL);   // small gap between queued popups
    }
}

void popupStart(void (*logFn)(const char*, ...)) {
    g_log = logFn;
    soundSetLog(logFn);
    mutexInit(&g_mtx);
    condvarInit(&g_cv);
    // priority 44: above the scanning loop (49) so the animation stays smooth; core 3 (the only one allowed)
    Result rc = threadCreate(&g_thread, worker, nullptr, nullptr, POPUP_STACK, 44, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&g_thread);
    g_threadOk = R_SUCCEEDED(rc);
    if (!g_threadOk) PLOG("popup: thread start failed 0x%X - Ultrahand toasts only", rc);
}

void popupWatchdog() {
    const char* st = (const char*)g_stage;
    if (!st || g_stuck) return;
    u64 sec = armTicksToNs(armGetSystemTick() - g_stageTick) / 1000000000ULL;
    if (sec >= 20) {
        g_stuck = true;
        PLOG("popup: STUCK for %llu s at '%s' - Ultrahand toasts only from now on", (unsigned long long)sec, st);
    }
}

bool popupIdle() {
    if (!g_threadOk || g_stuck) return true;
    mutexLock(&g_mtx);
    bool idle = g_queue.empty() && !g_busy;
    mutexUnlock(&g_mtx);
    return idle;
}

int popupLayersOpen() { return g_layersOpen; }
PopupOptions popupOptions() { return loadConfig().opts; }
void popupSetSafeMode(bool on) { g_safe = on; }
void popupSetHold(bool on) { g_hold = on; }

void popupEnqueue(const PopupRequest& r) {
    if (!g_threadOk || g_stuck) { ultrahandToast(r); return; }
    mutexLock(&g_mtx);
    if (g_queue.size() < 32) g_queue.push_back(r);
    condvarWakeOne(&g_cv);
    mutexUnlock(&g_mtx);
}
