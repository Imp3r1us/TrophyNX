#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include "achievements.h"
#include "platform.h"
#include "render.h"
#include "popup_config.h"
#include "popup_cache.h"

#include "version.h"
#include "scan.h"
#include "share.h"
#include "overlay_data.h"
#include "update.h"
#include "lists.h"
#include "captures.h"
#include "prefs.h"
#include "i18n.h"
#include "share_server.h"
#include "rules.h"

// ---------------------------------------------------------------- theme
static const uint32_t C_BG = 0xFF12141A, C_PANEL = 0xFF1B1E26, C_PANEL_HI = 0xFF272B36, C_LINE = 0xFF2E3340;
static const uint32_t C_TEXT = 0xFFEDEFF4, C_SUB = 0xFF9BA1AF, C_DIM = 0xFF5B6170;
static const uint32_t C_GOLD = 0xFFF2C14E, C_GREEN = 0xFF4CD08A, C_RED = 0xFFE5676B, C_TRACK = 0xFF2C303B;

static const uint32_t TIER_COLORS[4] = {0xFFCD8B4E, 0xFFC3CAD4, 0xFFF2C14E, 0xFF8FE3F5};
static const char* TIER_KEYS[4] = {"tier.bronze", "tier.silver", "tier.gold", "tier.platinum"};

// 0 bronze .. 3 platinum: the definition's "tier" if it has one, else from the points (same as the popup medal)
static int tierOf(const Achievement& a) {
    if (a.tier == "bronze") return 0;
    if (a.tier == "silver") return 1;
    if (a.tier == "gold") return 2;
    if (a.tier == "platinum") return 3;
    if (a.points <= 10) return 0;
    if (a.points <= 25) return 1;
    if (a.points <= 50) return 2;
    return 3;
}
static uint32_t tierColor(const Achievement& a) { return TIER_COLORS[tierOf(a)]; }

static uint32_t mixColor(uint32_t a, uint32_t b, float t) {   // t = 0 -> a, 1 -> b (opaque result)
    auto ch = [&](int s) { return (uint32_t)(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t + 0.5f) << s; };
    return 0xFF000000u | ch(16) | ch(8) | ch(0);
}

enum { SCR_LIBRARY = 0, SCR_GAME = 1 };
enum { SORT_FEATURED, SORT_RECENT, SORT_PROGRESS, SORT_PLAYTIME, SORT_NAME, SORT_COUNT };
static const char* SORT_KEYS[SORT_COUNT] = {"sort.featured", "sort.recent", "sort.progress", "sort.playtime", "sort.name"};
enum { FILT_ALL, FILT_UNLOCKED, FILT_LOCKED, FILT_COUNT };

struct UI {
    Canvas cv;
    Font font;
    Library lib;
    std::vector<Image> icons;
    std::vector<bool> iconTried;
    bool classic = false;     // the original layout (game list + details side by side), saved in theme.txt
    int iconSize = 68;        // grid icons (new look) or list icons (classic look)
    int listScroll = 0;       // classic look: first visible game in the list
    int screen = SCR_LIBRARY; // classic look: SCR_GAME = focus on the achievement list
    int sel = 0;              // index in lib.games of the selected game
    int sortMode = SORT_FEATURED;
    std::vector<int> order;   // lib.games indices in grid order (Overview first)
    int gridPos = 0, gridScroll = 0;   // position in `order`, first visible row
    int achFilter = FILT_ALL;
    std::vector<int> achView; // achievement indices of the selected game shown with the current filter
    int achSel = 0, achScroll = 0;     // position in achView
    int relockAch = -1;       // achievement index for confirm == 1
    int heroGi = -1;          // game whose large icon is in heroIcon
    Image heroIcon;
    uint32_t heroTint = 0;
    bool popup = false;
    bool debug = false;
    int confirm = 0;          // 0 none, 1 one achievement, 2 whole game, 3 everything
    bool shareAsk = false;    // after a compatibility scan: the games to share (share.h); nothing leaves without X
    ScanSummary shareSum;
    std::vector<char> shareSel;   // ticked, per shareSum.list entry
    int shareCur = 0, shareTop = 0;
    std::string toast;        // short message shown at the bottom after an action
    int debugScroll = 0;
    int lastProgress = -1;
    const char* loadingKey = "loading.reading";   // i18n key of the text under the logo while loading
    int upd = 0;              // update panel: 0 none, 1 check result, 2 install result
    UpdateInfo updInfo;
    std::string listsMsg;   // result of the achievement lists update (lists.h)
    bool listsRebuild = false;   // new lists were downloaded: read the library again once the update panel is closed
    bool updOk = false;
    std::string updResult;
    int cap = 0;              // save captures panel: 0 none, 1 panel, 2 sharing over Wi-Fi
    int capDelete = 0;        // - pressed once: press again to delete
    CaptureSettings capSet;
    std::vector<CaptureInfo> capList;
    ShareServer server;
    std::string shareIp, shareErr;
    bool pset = false;        // popup settings panel (right stick)
    int psSel = 0, psKind = 0;   // selected row, preview kind (unlock / progress / live check / already unlocked)
    PopupSettings ps;
    bool psChanged = false;
    Prefs prefs;              // prefs.json, edited in the same panel
    std::vector<i18n::LangInfo> langs;   // languages with a file (Settings: Language row)
    std::string langBefore;   // prefs.language when Settings was opened (restored by Cancel)
    bool prefsChanged = false;
    std::string psWarn, psKey;   // psKey: what the cached preview images show
    Image psBig, psMini;
    int psMiniX = 0, psMiniY = 0;
};

static const int SHARE_PORT = 8080;

static UI* g_ui = nullptr;

static std::string fmtInt(long long v) {
    std::string s = std::to_string(v), out;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; i--) {
        out.insert(out.begin(), s[i]);
        if (++n % 3 == 0 && i > 0 && s[i - 1] != '-') out.insert(out.begin(), ',');
    }
    return out;
}

static std::string fmtNum(double v) {
    if (fabs(v - llround(v)) < 0.05) return fmtInt(llround(v));
    char b[32];
    snprintf(b, sizeof(b), "%.1f", v);
    return b;
}

static const char* MONTH_KEYS[12] = {"date.month.1", "date.month.2", "date.month.3", "date.month.4", "date.month.5", "date.month.6",
                                     "date.month.7", "date.month.8", "date.month.9", "date.month.10", "date.month.11", "date.month.12"};

static std::string fmtDate(uint64_t t) {
    if (!t) return "";
    time_t tt = (time_t)t;
    struct tm* tmv = gmtime(&tt);
    if (!tmv) return "";
    char d[8];
    snprintf(d, sizeof(d), "%02d", tmv->tm_mday);
    return i18n::fmt("date.format", {{"day", d}, {"month", TR(MONTH_KEYS[tmv->tm_mon % 12])}, {"year", std::to_string(1900 + tmv->tm_year)}});
}

// ---------------------------------------------------------------- drawing helpers
static void drawTrophy(Canvas& c, float cx, float cy, float s, uint32_t col) {
    // cup
    c.fillRound(cx - s * 0.42f, cy - s * 0.5f, s * 0.84f, s * 0.55f, s * 0.22f, col);
    c.fillRect((int)(cx - s * 0.42f), (int)(cy - s * 0.5f), (int)(s * 0.84f), (int)(s * 0.2f), col);
    // handles
    c.ring(cx - s * 0.42f, cy - s * 0.3f, s * 0.2f, s * 0.08f, col);
    c.ring(cx + s * 0.42f, cy - s * 0.3f, s * 0.2f, s * 0.08f, col);
    // stem + base
    c.fillRect((int)(cx - s * 0.07f), (int)(cy + s * 0.02f), (int)(s * 0.14f), (int)(s * 0.22f), col);
    c.fillRound(cx - s * 0.3f, cy + s * 0.22f, s * 0.6f, s * 0.16f, s * 0.05f, col);
}

static void drawLock(Canvas& c, float cx, float cy, float s, uint32_t col) {
    c.ring(cx, cy - s * 0.12f, s * 0.22f, s * 0.08f, col);
    c.fillRound(cx - s * 0.3f, cy - s * 0.08f, s * 0.6f, s * 0.46f, s * 0.08f, col);
}

static void drawCheck(Canvas& c, float cx, float cy, float s, uint32_t col) {
    c.line(cx - s * 0.28f, cy + s * 0.02f, cx - s * 0.08f, cy + s * 0.22f, s * 0.12f, col);
    c.line(cx - s * 0.08f, cy + s * 0.22f, cx + s * 0.3f, cy - s * 0.2f, s * 0.12f, col);
}

static void progressBar(Canvas& c, int x, int y, int w, int h, double frac, uint32_t col) {
    frac = std::max(0.0, std::min(1.0, frac));
    c.fillRound((float)x, (float)y, (float)w, (float)h, h / 2.0f, C_TRACK);
    if (frac > 0) c.fillRound((float)x, (float)y, std::max((float)h, (float)(w * frac)), (float)h, h / 2.0f, col);
}

static void buttonHint(UI& ui, int& x, int y, const char* btn, const char* label) {
    Canvas& c = ui.cv;
    int tw = ui.font.measure(15, btn);
    int bw = std::max(26, tw + 14);   // round for one letter, a pill for "ZR", "L/R"...
    c.fillRound((float)x, (float)y, (float)bw, 26.f, 13.f, C_TEXT);
    ui.font.draw(c, x + bw / 2 - tw / 2, y + 4, 15, btn, C_BG);
    x += bw + 6;
    x += ui.font.draw(c, x, y + 2, 19, label, C_SUB) + 26;
}

// Clockwise arc from 12 o'clock covering `frac` of a ring, with round ends.
static void progressRing(Canvas& c, float cx, float cy, float r, float thick, double frac, uint32_t col) {
    c.ring(cx, cy, r, thick, C_TRACK);
    frac = std::max(0.0, std::min(1.0, frac));
    if (frac <= 0) return;
    const float PI2 = 6.2831853f;
    float end = (float)frac * PI2;
    int x0 = (int)floorf(cx - r - 1), x1 = (int)ceilf(cx + r + 1), y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
        float cov = std::min(r - d + 0.5f, d - (r - thick) + 0.5f);
        if (cov <= 0) continue;
        float a = atan2f(dx, -dy);
        if (a < 0) a += PI2;
        if (a <= end) c.blend(x, y, col, cov);
    }
    float mr = r - thick / 2;
    c.fillCircle(cx, cy - mr, thick / 2, col);
    c.fillCircle(cx + mr * sinf(end), cy - mr * cosf(end), thick / 2, col);
}

static std::string fmtHours(uint64_t ns) {
    double h = ns / 3.6e12;
    if (h < 1) return i18n::fmt("fmt.minutes", {{"n", std::to_string((int)(ns / 6e10))}});
    if (h < 10) return i18n::fmt("fmt.hours", {{"n", fmtNum(floor(h * 10) / 10)}});
    return i18n::fmt("fmt.hours", {{"n", fmtInt((long long)h)}});
}

static const int ICON = 68;   // game icon size in the library grid

static const Image* gameIcon(UI& ui, int gi) {
    if (gi <= 0) return nullptr;
    if ((int)ui.icons.size() != (int)ui.lib.games.size()) {
        ui.icons.assign(ui.lib.games.size(), Image());
        ui.iconTried.assign(ui.lib.games.size(), false);
    }
    if (!ui.iconTried[gi]) {
        ui.iconTried[gi] = true;
        decodeIcon(ui.lib.games[gi].iconJpeg, ui.iconSize, ui.icons[gi]);
    }
    return ui.icons[gi].valid() ? &ui.icons[gi] : nullptr;
}

// Large icon of the game page (one at a time) and its average colour, used to tint the page header.
static const Image* heroIcon(UI& ui, int gi) {
    if (gi <= 0) return nullptr;
    if (ui.heroGi != gi) {
        ui.heroGi = gi;
        ui.heroIcon = Image();
        ui.heroTint = 0;
        if (decodeIcon(ui.lib.games[gi].iconJpeg, 136, ui.heroIcon)) {
            uint64_t r = 0, g = 0, b = 0;
            for (uint32_t p : ui.heroIcon.px) { r += p & 255; g += (p >> 8) & 255; b += (p >> 16) & 255; }
            uint64_t n = ui.heroIcon.px.size();
            ui.heroTint = 0xFF000000u | (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n);
        }
    }
    return ui.heroIcon.valid() ? &ui.heroIcon : nullptr;
}

static void drawIconTile(UI& ui, int gi, int x, int y, int size, const Image* img) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[gi];
    float rad = size * 0.16f;
    if (gi == 0) {
        c.fillRound(x, y, size, size, rad, 0xFF3A3220);
        drawTrophy(c, x + size / 2.f, y + size * 0.54f, size * 0.58f, C_GOLD);
    } else if (img) {
        c.blitRounded(*img, x, y, rad, g.stats.launches == 0);
    } else {
        c.fillRound(x, y, size, size, rad, 0xFF343A4A);
        size_t i = 0;
        if (!g.name.empty()) decodeUtf8(g.name, i);
        std::string ch = g.name.substr(0, i);
        int fs = size * 4 / 10;
        ui.font.draw(c, x + size / 2 - ui.font.measure(fs, ch) / 2, y + size / 2 - fs * 6 / 10, fs, ch, C_SUB);
    }
}

struct TierCount { int got[4] = {0, 0, 0, 0}, all[4] = {0, 0, 0, 0}; };
static void addTiers(TierCount& t, const Game& g) {
    for (const Achievement& a : g.achs) {
        int k = tierOf(a);
        t.all[k]++;
        if (a.unlocked) t.got[k]++;
    }
}

static bool isComplete(const Game& g) { return !g.achs.empty() && g.unlocked == (int)g.achs.size(); }

// ---------------------------------------------------------------- lists
// Grid order for the current sort tab (Overview always first); keeps the selected game selected.
static void buildOrder(UI& ui) {
    const Library& lib = ui.lib;
    ui.order.clear();
    for (int i = 1; i < (int)lib.games.size(); i++) ui.order.push_back(i);
    auto frac = [&](int i) { const Game& g = lib.games[i]; return g.achs.empty() ? 0.0 : (double)g.unlocked / g.achs.size(); };
    auto lower = [](std::string s) { for (char& ch : s) if (ch >= 'A' && ch <= 'Z') ch += 32; return s; };
    std::vector<int>& o = ui.order;
    switch (ui.sortMode) {
        case SORT_RECENT:
            std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return lib.games[a].stats.lastPlayed > lib.games[b].stats.lastPlayed; });
            break;
        case SORT_PROGRESS:
            std::stable_sort(o.begin(), o.end(), [&](int a, int b) {
                double fa = frac(a), fb = frac(b);
                if (fa != fb) return fa > fb;
                return lib.games[a].unlocked > lib.games[b].unlocked;
            });
            break;
        case SORT_PLAYTIME:
            std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return lib.games[a].stats.playtimeNs > lib.games[b].stats.playtimeNs; });
            break;
        case SORT_NAME:
            std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return lower(lib.games[a].name) < lower(lib.games[b].name); });
            break;
        default: break;   // featured: the library's own order (games with a set first, then recently played)
    }
    o.insert(o.begin(), 0);
    ui.gridPos = 0;
    for (size_t i = 0; i < o.size(); i++) if (o[i] == ui.sel) ui.gridPos = (int)i;
}

// Achievements of the selected game shown with the current filter (unlocked: most recent first).
static void buildAchView(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.achView.clear();
    for (int i = 0; i < (int)g.achs.size(); i++) {
        if (ui.achFilter == FILT_ALL || (ui.achFilter == FILT_UNLOCKED) == g.achs[i].unlocked) ui.achView.push_back(i);
    }
    if (ui.achFilter == FILT_UNLOCKED)
        std::stable_sort(ui.achView.begin(), ui.achView.end(), [&](int a, int b) { return g.achs[a].unlockTime > g.achs[b].unlockTime; });
}

// ---------------------------------------------------------------- look (theme)
static std::string themePath() { return plat::dataDir() + "/theme.txt"; }

static void setLook(UI& ui, bool classic) {
    ui.classic = classic;
    ui.iconSize = classic ? 56 : 68;
    ui.icons.clear();   // decoded again at the new size
    ui.achFilter = FILT_ALL;   // the classic look has no filters
    ui.achSel = ui.achScroll = 0;
    buildAchView(ui);
    buildOrder(ui);     // new look: put the grid cursor on the selected game
}

static void loadLook(UI& ui) {
    std::vector<uint8_t> d;
    bool classic = readFile(themePath(), d) && std::string(d.begin(), d.end()).find("classic") == 0;
    setLook(ui, classic);
}

static bool saveLook(UI& ui) {
    makeDirs(plat::dataDir());
    return writeFile(themePath(), ui.classic ? "classic" : "new");
}

// Header chip that says how to switch look (press either stick)
static int chip(UI& ui, int x, int y, const char* btn, const char* label) {
    Canvas& c = ui.cv;
    int bw = ui.font.measure(13, btn) + 12, lw = ui.font.measure(15, label);
    int w = 6 + bw + 8 + lw + 12;
    c.fillRound(x, y, w, 28, 14, C_PANEL_HI);
    c.fillRound(x + 4, y + 4, bw, 20, 10, C_SUB);
    ui.font.draw(c, x + 4 + 6, y + 6, 13, btn, C_BG);
    ui.font.draw(c, x + 6 + bw + 8, y + 5, 15, label, C_TEXT);
    return w;
}

static void themeChip(UI& ui, int x, int y) {
    int w = chip(ui, x, y, "LS", ui.classic ? TR("look.new") : TR("look.classic"));
    chip(ui, x + w + 10, y, "RS", TR("chip.settings"));
}

// ---------------------------------------------------------------- screens
static void drawHeader(UI& ui) {
    Canvas& c = ui.cv;
    c.gradientV(0, 0, 1280, 76, 0xFF1F2330, C_BG);
    c.fillCircle(48, 38, 24, 0xFF2A2F3D);
    drawTrophy(c, 48, 40, 28, C_GOLD);
    int tw = ui.font.draw(c, 84, 18, 28, "TrophyNX", C_TEXT);
    themeChip(ui, 84 + tw + 24, 24);
    std::string user = ui.font.ellipsize(20, plat::userName(), 300);
    int uw = ui.font.measure(20, user);
    ui.font.draw(c, 1256 - uw, 24, 20, user, C_TEXT);
    // avatar: first letter of the user name
    float ax = 1256 - uw - 28;
    c.fillCircle(ax, 38, 18, C_PANEL_HI);
    size_t i = 0;
    std::string ini = user.empty() ? "?" : (decodeUtf8(user, i), user.substr(0, i));
    ui.font.draw(c, (int)ax - ui.font.measure(18, ini) / 2, 26, 18, ini, C_GOLD);
    c.fillRect(0, 76, 1280, 1, C_LINE);
}

// L [tab][tab][tab] R
static void drawTabs(UI& ui, int x, int y, const std::vector<std::string>& tabs, int sel) {
    Canvas& c = ui.cv;
    auto shoulder = [&](const char* t) {
        int tw = ui.font.measure(14, t);
        c.fillRound(x, y + 6, 30, 22, 7, C_LINE);
        ui.font.draw(c, x + 15 - tw / 2, y + 8, 14, t, C_SUB);
        x += 40;
    };
    shoulder("L");
    for (size_t i = 0; i < tabs.size(); i++) {
        int tw = ui.font.measure(17, tabs[i]), w = tw + 32;
        bool on = (int)i == sel;
        if (on) c.fillRound(x, y, w, 34, 17, C_GOLD);
        ui.font.draw(c, x + 16, y + 6, 17, tabs[i], on ? C_BG : C_SUB);
        x += w + 4;
    }
    x += 6;
    shoulder("R");
}

// Status line under the game name (also in the classic look).
static std::string overviewStatus(const Library& lib, uint32_t& scol) {
    if (!lib.loadErrors.empty()) { scol = C_RED; return TR("status.errors"); }
    scol = lib.liveTone > 0 ? C_GREEN : lib.liveTone < 0 ? C_RED : C_SUB;
    return i18n::fmt("status.live", {{"status", lib.liveStatus}});
}

static std::string gameStatus(const Game& g, uint32_t& scol) {
    if (g.hasDefinition && g.reader.empty()) return TR("status.themed");
    if (g.hasDefinition) {
        switch (g.saveStatus) {
            case SaveStatus::Ok: scol = C_GREEN; return TR("status.save_ok");
            case SaveStatus::NoSave: scol = C_GOLD; return TR("status.no_save");
            case SaveStatus::Unreadable: scol = C_RED; return TR("status.unreadable");
            case SaveStatus::NeedsKey: scol = C_GOLD; return TR("status.needs_key");
            default: return "";
        }
    }
    return TR("status.playtime_only");
}

// Support status (supportLevel): label and colour. Short labels go on the library cards; play-time-only games get none.
static const char* supportLabel(SupportLevel lv, bool shortForm, uint32_t& col) {
    switch (lv) {
        case SupportLevel::Tested: col = C_GREEN; return shortForm ? TR("support.short.tested") : TR("support.tested");
        case SupportLevel::NeedsTesting: col = C_GOLD; return shortForm ? TR("support.short.needs_testing") : TR("support.needs_testing");
        case SupportLevel::InProgress: col = 0xFF6FA8F5; return shortForm ? TR("support.short.in_progress") : TR("support.in_progress");
        case SupportLevel::Requested: col = 0xFFB59CF2; return shortForm ? TR("support.short.requested") : TR("support.requested");
        case SupportLevel::PlaytimeOnly: col = C_SUB; return shortForm ? "" : TR("support.playtime");
        default: col = C_SUB; return shortForm ? "" : TR("support.none");
    }
}

// The details the repository has for the game page: confirmed versions, reader, where it's tracked, known limits.
static std::string supportDetails(const Game& g, SupportLevel lv) {
    const std::string dot = "  \xC2\xB7  ";
    std::string out;
    auto add = [&](const std::string& s) { if (!s.empty()) out += (out.empty() ? "" : dot) + s; };
    if (lv == SupportLevel::Tested) {
        std::string vers;
        for (const SupportTest& t : g.support.tested)
            if (!t.evidence.empty() && !t.version.empty() && vers.find(t.version) == std::string::npos) vers += (vers.empty() ? "" : ", ") + t.version;
        add(vers.empty() ? std::string(TR("support.version_unknown")) : i18n::fmt("support.tested_on", {{"versions", vers}}));
    }
    if (!g.reader.empty()) add(i18n::fmt("support.reader", {{"reader", g.reader}}));
    if (lv != SupportLevel::Tested) add(g.support.ref);
    if (!g.support.limits.empty()) add(i18n::fmt("support.limits", {{"limits", g.support.limits}}));
    return out;
}

// Coloured status pill ending at `right`, vertically centred on cy. Returns its width (0 = nothing to show).
static int drawSupportPill(UI& ui, int right, int cy, SupportLevel lv, uint32_t bg) {
    uint32_t col;
    std::string s = supportLabel(lv, true, col);
    if (s.empty()) return 0;
    int w = ui.font.measure(13, s) + 16;
    ui.cv.fillRound(right - w, cy - 10, w, 20, 10, mixColor(bg, col, 0.2f));
    ui.font.draw(ui.cv, right - w + 8, cy - 9, 13, s, col);
    return w;
}

static const int GRID_X = 24, GRID_Y = 256, COLS = 3, CARD_W = 402, CARD_H = 92, GAP_X = 13, GAP_Y = 10, GRID_ROWS = 4;

static void drawProfile(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    int x = 24, y = 88, w = 1232, h = 108;
    c.fillRound(x, y, w, h, 14, C_PANEL);

    // points and overall completion
    int pw = ui.font.draw(c, x + 24, y + 10, 40, fmtInt(lib.totalPoints), C_GOLD);
    ui.font.draw(c, x + 24 + pw + 8, y + 30, 18, TR("profile.points"), C_SUB);
    double frac = lib.totalCount ? (double)lib.totalUnlocked / lib.totalCount : 0;
    ui.font.draw(c, x + 24, y + 62, 16, i18n::fmt("profile.achievements", {{"unlocked", fmtInt(lib.totalUnlocked)}, {"total", fmtInt(lib.totalCount)}}), C_SUB);
    std::string pct = std::to_string((int)floor(frac * 100)) + "%";
    ui.font.draw(c, x + 354 - ui.font.measure(16, pct), y + 62, 16, pct, C_TEXT);
    progressBar(c, x + 24, y + 88, 330, 6, frac, C_GOLD);

    // medals by tier
    c.fillRect(x + 380, y + 20, 1, h - 40, C_LINE);
    TierCount t;
    for (const Game& g : lib.games) addTiers(t, g);
    for (int k = 0; k < 4; k++) {
        float mx = x + 424 + k * 104, my = y + h / 2.f;
        c.fillCircle(mx, my, 22, TIER_COLORS[k]);
        c.fillCircle(mx, my, 18, C_PANEL);
        drawTrophy(c, mx, my + 2, 22, TIER_COLORS[k]);
        ui.font.draw(c, (int)mx + 30, y + 28, 24, fmtInt(t.got[k]), C_TEXT);
        ui.font.draw(c, (int)mx + 30, y + 60, 14, TR(TIER_KEYS[k]), C_SUB);
    }

    // latest unlocks
    int lx = x + 846;
    c.fillRect(lx - 20, y + 20, 1, h - 40, C_LINE);
    ui.font.draw(c, lx, y + 12, 14, TR("profile.latest"), C_DIM);
    std::vector<std::pair<uint64_t, std::pair<int, int>>> rec;
    for (int gi = 0; gi < (int)lib.games.size(); gi++)
        for (int ai = 0; ai < (int)lib.games[gi].achs.size(); ai++) {
            const Achievement& a = lib.games[gi].achs[ai];
            if (a.unlocked && a.unlockTime) rec.push_back({a.unlockTime, {gi, ai}});
        }
    size_t shown = std::min<size_t>(2, rec.size());
    std::partial_sort(rec.begin(), rec.begin() + shown, rec.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (!shown) ui.font.draw(c, lx, y + 46, 17, TR("profile.nothing"), C_SUB);
    for (size_t i = 0; i < shown; i++) {
        const Game& g = lib.games[rec[i].second.first];
        const Achievement& a = g.achs[rec[i].second.second];
        int ey = y + 38 + (int)i * 32;
        uint32_t tc = tierColor(a);
        c.fillCircle(lx + 11, ey + 13, 11, tc);
        c.fillCircle(lx + 11, ey + 13, 8.5f, C_PANEL);
        drawTrophy(c, lx + 11, ey + 14, 11, tc);
        int nw = ui.font.draw(c, lx + 30, ey + 2, 17, a.name, C_TEXT, 200);
        ui.font.draw(c, lx + 30 + nw + 10, ey + 5, 14, g.name, C_DIM, x + w - 20 - (lx + 30 + nw + 10));
    }
}

static void drawLibrary(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    drawProfile(ui);
    std::vector<std::string> sortTabs;
    for (int i = 0; i < SORT_COUNT; i++) sortTabs.push_back(TR(SORT_KEYS[i]));
    drawTabs(ui, GRID_X, 208, sortTabs, ui.sortMode);
    int played = 0, completed = 0;
    uint64_t ns = 0;
    for (size_t i = 1; i < lib.games.size(); i++) {
        if (lib.games[i].stats.launches > 0) played++;
        if (isComplete(lib.games[i])) completed++;
        ns += lib.games[i].stats.playtimeNs;
    }
    std::string st = i18n::fmt("lib.stats", {{"games", std::to_string(lib.games.size() - 1)}, {"played", std::to_string(played)},
                                             {"time", fmtHours(ns)}, {"completed", std::to_string(completed)}});
    ui.font.draw(c, 1256 - ui.font.measure(16, st), 216, 16, st, C_SUB);

    int n = (int)ui.order.size();
    for (int r = 0; r < GRID_ROWS; r++) for (int col = 0; col < COLS; col++) {
        int p = (ui.gridScroll + r) * COLS + col;
        if (p >= n) break;
        int gi = ui.order[p];
        const Game& g = lib.games[gi];
        int x = GRID_X + col * (CARD_W + GAP_X), y = GRID_Y + r * (CARD_H + GAP_Y);
        bool selected = p == ui.gridPos;
        if (selected) {
            c.fillRound(x - 3, y - 3, CARD_W + 6, CARD_H + 6, 15, C_GOLD);
            c.fillRound(x, y, CARD_W, CARD_H, 12, C_PANEL_HI);
        } else c.fillRound(x, y, CARD_W, CARD_H, 12, C_PANEL);
        int ix = x + 12, iy = y + 12;
        drawIconTile(ui, gi, ix, iy, ICON, gameIcon(ui, gi));
        bool complete = isComplete(g);
        if (complete) {
            float bx = ix + ICON - 3, by = iy + ICON - 3;
            c.fillCircle(bx, by, 12, selected ? C_PANEL_HI : C_PANEL);
            c.fillCircle(bx, by, 9.5f, C_GREEN);
            drawCheck(c, bx, by, 15, C_BG);
        }
        int tx = ix + ICON + 14, tw = x + CARD_W - 16 - tx;
        bool played = gi == 0 || g.stats.launches > 0;
        ui.font.draw(c, tx, y + 11, 19, g.name, played ? C_TEXT : C_SUB, tw - (g.hasDefinition ? 26 : 0));
        if (g.hasDefinition) {   // has its own achievement set (not only play time)
            float bx = x + CARD_W - 24, by = y + 24;
            c.fillCircle(bx, by, 11, 0xFF3A3220);
            drawTrophy(c, bx, by + 1, 13, C_GOLD);
        }
        std::string sub;
        if (gi == 0) sub = TR("lib.overview_sub");
        else if (!g.stats.valid || g.stats.launches == 0) sub = TR("game.not_played");
        else sub = i18n::fmt("game.played_time", {{"time", fmtHours(g.stats.playtimeNs)}}) + (g.stats.lastPlayed ? "  \xC2\xB7  " + fmtDate(g.stats.lastPlayed) : "");
        int pill = gi == 0 ? 0 : drawSupportPill(ui, tx + tw, y + 47, supportLevel(g), selected ? C_PANEL_HI : C_PANEL);
        ui.font.draw(c, tx, y + 38, 15, sub, C_SUB, tw - (pill ? pill + 8 : 0));
        double frac = g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size();
        std::string cnt = std::to_string(g.unlocked) + " / " + std::to_string(g.achs.size());
        int cw = ui.font.measure(15, cnt);
        progressBar(c, tx, y + 70, tw - cw - 12, 6, frac, complete ? C_GREEN : C_GOLD);
        ui.font.draw(c, tx + tw - cw, y + 62, 15, cnt, complete ? C_GREEN : C_SUB);
    }
    int rows = (n + COLS - 1) / COLS;
    if (rows > GRID_ROWS) {
        int track = GRID_ROWS * (CARD_H + GAP_Y) - GAP_Y;
        int th = std::max(30, track * GRID_ROWS / rows);
        int ty = GRID_Y + (track - th) * ui.gridScroll / std::max(1, rows - GRID_ROWS);
        c.fillRound(1266, GRID_Y, 4, track, 2, C_TRACK);
        c.fillRound(1266, ty, 4, th, 2, C_DIM);
    }
}

static const int ACH_X = 24, ACH_W = 1232, ACH_Y = 320, ACH_H = 66, ACH_ROWS = 5;

static void drawGamePage(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    const Game& g = lib.games[ui.sel];
    bool complete = isComplete(g);
    double frac = g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size();

    // header card: icon, name, play stats, save status, medals, completion ring
    int x = 24, y = 88, w = 1232, h = 172;
    const Image* img = heroIcon(ui, ui.sel);
    c.fillRound(x, y, w, h, 16, img ? mixColor(C_PANEL, ui.heroTint, 0.22f) : C_PANEL);
    drawIconTile(ui, ui.sel, x + 18, y + 18, 136, img);
    int tx = x + 18 + 136 + 24, textW = x + w - 190 - tx;
    ui.font.draw(c, tx, y + 14, 30, g.name, C_TEXT, textW);

    std::string meta;
    const std::string dot = "  \xC2\xB7  ";
    if (ui.sel == 0) {
        int played = 0, completed = 0;
        uint64_t ns = 0;
        for (size_t i = 1; i < lib.games.size(); i++) {
            if (lib.games[i].stats.launches > 0) played++;
            if (isComplete(lib.games[i])) completed++;
            ns += lib.games[i].stats.playtimeNs;
        }
        meta = i18n::fmt("game.overview_meta", {{"played", std::to_string(played)}, {"time", fmtHours(ns)}, {"completed", std::to_string(completed)}});
    } else if (!g.stats.valid || g.stats.launches == 0) {
        meta = TR("game.not_played");
    } else {
        meta = i18n::fmt("game.played_time", {{"time", fmtHours(g.stats.playtimeNs)}}) + dot + i18n::plural("game.launches", g.stats.launches);
        if (g.stats.lastPlayed) meta += dot + i18n::fmt("game.last_played", {{"date", fmtDate(g.stats.lastPlayed)}});
    }
    ui.font.draw(c, tx, y + 56, 17, meta, C_SUB, textW);

    std::string status;
    uint32_t scol = C_SUB;
    if (ui.sel == 0) {
        status = overviewStatus(lib, scol);
    } else {
        status = gameStatus(g, scol);
    }
    ui.font.draw(c, tx, y + 80, 16, status, scol, textW);
    if (ui.sel != 0) {   // support status and what the repository knows about it (full text: X)
        SupportLevel lv = supportLevel(g);
        uint32_t col;
        std::string label = supportLabel(lv, false, col);
        int lw = ui.font.draw(c, tx, y + 102, 15, label, col, textW);
        std::string det = supportDetails(g, lv);
        if (!det.empty() && lw + 24 < textW)
            ui.font.draw(c, tx + lw + 12, y + 102, 15, "\xC2\xB7  " + det, C_DIM, textW - lw - 12);
    }

    TierCount t;
    addTiers(t, g);
    int px = tx;
    for (int k = 0; k < 4; k++) {
        if (!t.all[k]) continue;
        float mx = px + 13, my = y + 136;
        c.fillCircle(mx, my, 13, TIER_COLORS[k]);
        c.fillCircle(mx, my, 10, img ? mixColor(C_PANEL, ui.heroTint, 0.22f) : C_PANEL);
        drawTrophy(c, mx, my + 1, 13, TIER_COLORS[k]);
        std::string s = std::to_string(t.got[k]) + "/" + std::to_string(t.all[k]);
        px += 32 + ui.font.draw(c, px + 32, y + 125, 17, s, t.got[k] == t.all[k] ? TIER_COLORS[k] : C_TEXT) + 22;
    }
    ui.font.draw(c, px + 6, y + 126, 16, i18n::fmt("game.points", {{"points", fmtInt(g.points)}, {"max", fmtInt(g.maxPoints)}}), C_GOLD);

    float rcx = x + w - 96, rcy = y + h / 2.f;
    uint32_t rc = complete ? C_GREEN : C_GOLD;
    progressRing(c, rcx, rcy, 64, 10, frac, rc);
    std::string pct = std::to_string((int)floor(frac * 100)) + "%";
    ui.font.draw(c, (int)rcx - ui.font.measure(30, pct) / 2, (int)rcy - 26, 30, pct, rc);
    std::string cnt = std::to_string(g.unlocked) + " / " + std::to_string(g.achs.size());
    ui.font.draw(c, (int)rcx - ui.font.measure(15, cnt) / 2, (int)rcy + 12, 15, cnt, C_SUB);

    // filter tabs
    int nu = g.unlocked, na = (int)g.achs.size();
    std::vector<std::string> tabs = {i18n::fmt("filter.all", {{"n", std::to_string(na)}}), i18n::fmt("filter.unlocked", {{"n", std::to_string(nu)}}),
                                     i18n::fmt("filter.locked", {{"n", std::to_string(na - nu)}})};
    drawTabs(ui, ACH_X, 272, tabs, ui.achFilter);
    if (ui.achFilter == FILT_UNLOCKED && nu) ui.font.draw(c, 1256 - ui.font.measure(15, TR("game.recent_first")), 281, 15, TR("game.recent_first"), C_DIM);

    // achievement list
    c.fillRound(ACH_X, ACH_Y - 6, ACH_W, ACH_H * ACH_ROWS + 12, 14, C_PANEL);
    if (ui.achView.empty()) {
        const char* e = na == 0 ? TR("empty.none") : ui.achFilter == FILT_UNLOCKED ? TR("empty.unlocked") : TR("empty.all");
        ui.font.draw(c, 640 - ui.font.measure(19, e) / 2, ACH_Y + ACH_H * ACH_ROWS / 2 - 12, 19, e, C_SUB);
        return;
    }
    c.setClip(ACH_X, ACH_Y - 6, ACH_W, ACH_H * ACH_ROWS + 12);
    for (int r = 0; r < ACH_ROWS; r++) {
        int vi = ui.achScroll + r;
        if (vi >= (int)ui.achView.size()) break;
        const Achievement& a = g.achs[ui.achView[vi]];
        int ry = ACH_Y + r * ACH_H;
        bool selr = vi == ui.achSel;
        uint32_t rowBg = selr ? C_PANEL_HI : C_PANEL;
        if (selr) {
            c.fillRound(ACH_X + 8, ry + 1, ACH_W - 26, ACH_H - 2, 10, C_PANEL_HI);
            c.fillRound(ACH_X + 8, ry + 15, 4, ACH_H - 30, 2, C_GOLD);
        } else if (r > 0) c.fillRect(ACH_X + 92, ry, ACH_W - 116, 1, C_LINE);
        float bx = ACH_X + 50, by = ry + ACH_H / 2.f;
        uint32_t tc = tierColor(a);
        if (a.unlocked) {
            c.fillCircle(bx, by, 23, tc);
            c.fillCircle(bx, by, 19, rowBg);
            drawTrophy(c, bx, by + 2, 22, tc);
        } else {
            c.fillCircle(bx, by, 23, 0xFF2C303B);
            c.ring(bx, by, 23, 2, mixColor(rowBg, tc, 0.45f));   // which medal it will be
            drawLock(c, bx, by + 2, 22, C_DIM);
        }

        // right side: points pill, then date / progress
        int rx = ACH_X + ACH_W - 24;
        std::string pts = std::to_string(a.points);
        int ptw = std::max(54, ui.font.measure(15, pts) + 22);   // fixed width keeps the dates/progress aligned
        c.fillRound(rx - ptw, by - 13, ptw, 26, 13, a.unlocked ? mixColor(rowBg, tc, 0.22f) : C_TRACK);
        ui.font.draw(c, rx - ptw / 2 - ui.font.measure(15, pts) / 2, (int)by - 11, 15, pts, a.unlocked ? tc : C_DIM);
        int rx2 = rx - ptw - 20;
        int rightW = 230;
        if (a.unlocked) {
            std::string d = fmtDate(a.unlockTime);
            int dw = ui.font.measure(16, d);
            c.fillCircle(rx2 - dw - 14, by, 9, C_GREEN);
            drawCheck(c, rx2 - dw - 14, by, 15, C_BG);
            ui.font.draw(c, rx2 - dw, (int)by - 11, 16, d, C_GREEN);
        } else if (a.rule.showProgress && !a.hidden && a.rule.target > 0) {
            const Rule& rl = a.rule;
            double cur = std::min(a.value, rl.target) / rl.divisor, tgt = rl.target / rl.divisor;
            std::string p = fmtNum(floor(cur * 10) / 10) + " / " + fmtNum(tgt);
            ui.font.draw(c, rx2 - ui.font.measure(15, p), ry + 12, 15, p, C_TEXT);
            progressBar(c, rx2 - 170, ry + 40, 170, 6, a.value / rl.target, tc);
        } else {
            ui.font.draw(c, rx2 - ui.font.measure(16, TR("ach.locked")), (int)by - 11, 16, TR("ach.locked"), C_DIM);
        }

        int ax = ACH_X + 90, aw = rx - ptw - rightW - ax;
        std::string desc = (a.hidden && !a.unlocked) ? TR("ach.hidden") : a.desc;
        int nw = ui.font.draw(c, ax, ry + 9, 19, a.name, a.unlocked ? C_TEXT : 0xFFC4C8D2, aw - (a.isNew ? ui.font.measure(15, TR("ach.new")) + 26 : 0));
        if (a.isNew) {
            int nx = ax + nw + 10, bw = ui.font.measure(15, TR("ach.new")) + 16;
            c.fillRound(nx, ry + 10, bw, 22, 11, C_GOLD);
            ui.font.draw(c, nx + 8, ry + 12, 15, TR("ach.new"), C_BG);
        }
        ui.font.draw(c, ax, ry + 36, 16, desc, C_SUB, aw);
    }
    c.resetClip();
    int n = (int)ui.achView.size();
    if (n > ACH_ROWS) {
        int track = ACH_H * ACH_ROWS - 16;
        int th = std::max(30, track * ACH_ROWS / n);
        int ty = ACH_Y + 8 + (track - th) * ui.achScroll / std::max(1, n - ACH_ROWS);
        c.fillRound(ACH_X + ACH_W - 9, ty, 4, th, 2, C_DIM);
    }
}

static void drawFooter(UI& ui) {
    Canvas& c = ui.cv;
    c.fillRect(0, 668, 1280, 1, C_LINE);
    int x = 28;
    if (ui.debug) { buttonHint(ui, x, 680, "B", TR("hint.close_debug")); buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    if (ui.upd || ui.cap || ui.pset) { buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    bool game = ui.screen == SCR_GAME;
    if (ui.popup) buttonHint(ui, x, 680, "A", TR("hint.close"));
    else if (game) { buttonHint(ui, x, 680, "B", TR("hint.back")); buttonHint(ui, x, 680, "L/R", TR("hint.filter")); }
    else { buttonHint(ui, x, 680, "A", TR("hint.open")); buttonHint(ui, x, 680, "L/R", TR("hint.sort")); }
    buttonHint(ui, x, 680, "Y", TR("hint.rescan"));
    if (ui.sel != 0) buttonHint(ui, x, 680, "ZR", TR("hint.captures"));
    else if (!game) buttonHint(ui, x, 680, "ZR", TR("hint.compat"));
    buttonHint(ui, x, 680, "X", TR("hint.debug"));
    buttonHint(ui, x, 680, "-", game ? TR("hint.relock") : (ui.sel == 0 ? TR("hint.relock_all") : TR("hint.relock_game")));
    buttonHint(ui, x, 680, "ZL", TR("hint.update"));
    buttonHint(ui, x, 680, "+", TR("hint.exit"));
    std::string v = "v" APP_VERSION;
    ui.font.draw(c, 1256 - ui.font.measure(16, v), 684, 16, v, C_DIM);
}

// ---------------------------------------------------------------- classic look (the original layout, kept as an option)
static void classicHeader(UI& ui) {
    Canvas& c = ui.cv;
    c.gradientV(0, 0, 1280, 84, 0xFF1F2330, C_BG);
    c.fillCircle(52, 42, 26, 0xFF2A2F3D);
    drawTrophy(c, 52, 44, 30, C_GOLD);
    int tw = ui.font.draw(c, 92, 22, 30, "TrophyNX", C_TEXT);
    themeChip(ui, 92 + tw + 24, 24);
    std::string user = ui.font.ellipsize(22, plat::userName(), 300);
    int uw = ui.font.measure(22, user);
    ui.font.draw(c, 1256 - uw, 16, 22, user, C_TEXT);
    std::string stats = i18n::fmt("classic.stats", {{"unlocked", fmtInt(ui.lib.totalUnlocked)}, {"total", fmtInt(ui.lib.totalCount)}, {"points", fmtInt(ui.lib.totalPoints)}});
    int sw = ui.font.measure(18, stats);
    ui.font.draw(c, 1256 - sw, 46, 18, stats, C_GOLD);
    c.fillRect(0, 84, 1280, 1, C_LINE);
}

static const int LIST_X = 24, LIST_Y = 100, LIST_W = 420, ROW_H = 78, LIST_ROWS = 7;
static const int DET_X = 464, DET_W = 792, CL_ACH_Y = 236, CL_ACH_H = 84, CL_ACH_ROWS = 5;

static void classicGameList(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    c.fillRound(LIST_X, LIST_Y - 4, LIST_W, ROW_H * LIST_ROWS + 8, 14, C_PANEL);
    c.setClip(LIST_X, LIST_Y - 4, LIST_W, ROW_H * LIST_ROWS + 8);
    for (int r = 0; r < LIST_ROWS; r++) {
        int gi = ui.listScroll + r;
        if (gi >= (int)lib.games.size()) break;
        const Game& g = lib.games[gi];
        int y = LIST_Y + r * ROW_H;
        bool selected = gi == ui.sel;
        if (selected) {
            c.fillRound(LIST_X + 6, y + 2, LIST_W - 12, ROW_H - 4, 10, C_PANEL_HI);
            if (!(ui.screen == SCR_GAME)) c.fillRound(LIST_X + 6, y + 14, 4, ROW_H - 28, 2, C_GOLD);
        }
        int ix = LIST_X + 18, iy = y + 11;
        if (gi == 0) {
            c.fillRound(ix, iy, 56, 56, 12, 0xFF2F3545);
            drawTrophy(c, ix + 28, iy + 30, 34, C_GOLD);
        } else if (const Image* img = gameIcon(ui, gi)) {
            c.blitRounded(*img, ix, iy, 10, g.stats.launches == 0);
        } else {
            c.fillRound(ix, iy, 56, 56, 12, 0xFF343A4A);
            std::string ch = g.name.substr(0, 1);
            ui.font.draw(c, ix + 28 - ui.font.measure(26, ch) / 2, iy + 12, 26, ch, C_SUB);
        }
        int tx = ix + 70;
        ui.font.draw(c, tx, y + 12, 20, g.name, g.stats.launches > 0 || gi == 0 ? C_TEXT : C_SUB, LIST_W - (tx - LIST_X) - 16);
        double frac = g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size();
        progressBar(c, tx, y + 48, 200, 7, frac, frac >= 1 ? C_GREEN : C_GOLD);
        std::string cnt = std::to_string(g.unlocked) + "/" + std::to_string(g.achs.size());
        ui.font.draw(c, tx + 212, y + 41, 17, cnt, C_SUB);
        if (g.hasDefinition) {
            int bx = LIST_X + LIST_W - 30;
            c.fillCircle(bx, y + 52, 9, 0xFF3A3220);
            drawTrophy(c, bx, y + 53, 12, C_GOLD);
        }
    }
    c.resetClip();
    // scrollbar
    int n = (int)lib.games.size();
    if (n > LIST_ROWS) {
        int track = ROW_H * LIST_ROWS - 16;
        int th = std::max(30, track * LIST_ROWS / n);
        int ty = LIST_Y + 4 + (track - th) * ui.listScroll / std::max(1, n - LIST_ROWS);
        c.fillRound(LIST_X + LIST_W - 7, ty, 4, th, 2, C_DIM);
    }
}

static void classicDetails(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    const Game& g = lib.games[ui.sel];
    c.fillRound(DET_X, LIST_Y - 4, DET_W, ROW_H * LIST_ROWS + 8, 14, C_PANEL);

    int x = DET_X + 24;
    std::string title = ui.sel == 0 ? TR("overview") : g.name;
    ui.font.draw(c, x, LIST_Y + 12, 26, title, C_TEXT, DET_W - 200);

    std::string line = i18n::fmt("classic.of", {{"unlocked", std::to_string(g.unlocked)}, {"total", std::to_string(g.achs.size())},
                                                {"points", fmtInt(g.points)}, {"max", fmtInt(g.maxPoints)}});
    if (ui.sel == 0) {
        int played = 0;
        double hours = 0;
        for (size_t i = 1; i < lib.games.size(); i++) {
            if (lib.games[i].stats.launches > 0) played++;
            hours += lib.games[i].stats.playtimeNs / 3.6e12;
        }
        line += "   " + i18n::fmt("classic.games_played", {{"played", std::to_string(played)}, {"hours", fmtInt((long long)hours)}});
    } else if (g.stats.valid) {
        line += "   " + i18n::fmt("classic.hours_played", {{"hours", fmtNum(floor(g.stats.playtimeNs / 3.6e11) / 10.0)}});
    }
    ui.font.draw(c, x, LIST_Y + 50, 18, line, C_SUB, DET_W - 200);

    double frac = g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size();
    std::string pct = std::to_string((int)floor(frac * 100)) + "%";
    int pw = ui.font.measure(40, pct);
    ui.font.draw(c, DET_X + DET_W - 24 - pw, LIST_Y + 14, 40, pct, frac >= 1 ? C_GREEN : C_GOLD);
    progressBar(c, x, LIST_Y + 86, DET_W - 48, 8, frac, frac >= 1 ? C_GREEN : C_GOLD);

    // save status line
    std::string status;
    uint32_t scol = C_SUB;
    if (ui.sel == 0) {
        status = overviewStatus(lib, scol);
    } else {
        status = gameStatus(g, scol);
    }
    uint32_t pillCol;
    std::string pillText = ui.sel != 0 ? supportLabel(supportLevel(g), true, pillCol) : "";
    int pillW = pillText.empty() ? 0 : ui.font.measure(13, pillText) + 16;
    int sw = ui.font.draw(c, x, LIST_Y + 104, 16, status, scol, DET_W - 48 - (pillW ? pillW + 12 : 0));
    if (pillW) drawSupportPill(ui, x + sw + 12 + pillW, LIST_Y + 114, supportLevel(g), C_PANEL);
    c.fillRect(DET_X + 16, CL_ACH_Y - 8, DET_W - 32, 1, C_LINE);

    c.setClip(DET_X, CL_ACH_Y - 6, DET_W, CL_ACH_H * CL_ACH_ROWS + 6);
    for (int r = 0; r < CL_ACH_ROWS; r++) {
        int ai = ui.achScroll + r;
        if (ai >= (int)ui.achView.size()) break;
        const Achievement& a = g.achs[ui.achView[ai]];
        int y = CL_ACH_Y + r * CL_ACH_H;
        if ((ui.screen == SCR_GAME) && ai == ui.achSel) {
            c.fillRound(DET_X + 10, y, DET_W - 20, CL_ACH_H - 6, 10, C_PANEL_HI);
            c.fillRound(DET_X + 10, y + 14, 4, CL_ACH_H - 34, 2, C_GOLD);
        }
        float bx = DET_X + 52, by = y + 38;
        uint32_t tc = tierColor(a);
        if (a.unlocked) {
            c.fillCircle(bx, by, 27, tc);
            c.fillCircle(bx, by, 22, 0xFF1B1E26);
            drawTrophy(c, bx, by + 2, 26, tc);
        } else {
            c.fillCircle(bx, by, 27, 0xFF2C303B);
            drawLock(c, bx, by + 2, 26, C_DIM);
        }
        int tx = DET_X + 96;
        int rightW = 230;
        std::string name = a.name;
        std::string desc = (a.hidden && !a.unlocked) ? TR("ach.hidden") : a.desc;
        int nw = ui.font.draw(c, tx, y + 12, 21, name, a.unlocked ? C_TEXT : 0xFFC4C8D2, DET_W - (tx - DET_X) - rightW - 70);
        if (a.isNew) {
            int px = tx + nw + 10, bw = ui.font.measure(15, TR("ach.new")) + 16;
            c.fillRound(px, y + 13, bw, 22, 11, C_GOLD);
            ui.font.draw(c, px + 8, y + 15, 15, TR("ach.new"), C_BG);
        }
        ui.font.draw(c, tx, y + 44, 17, desc, C_SUB, DET_W - (tx - DET_X) - rightW - 10);

        int rx = DET_X + DET_W - 24;
        std::string pts = i18n::fmt("pts", {{"n", std::to_string(a.points)}});
        int ptw = ui.font.measure(16, pts);
        if (a.unlocked) {
            std::string d = fmtDate(a.unlockTime);
            int dw = ui.font.measure(17, d);
            c.fillCircle(rx - dw - 16, y + 24, 9, C_GREEN);
            drawCheck(c, rx - dw - 16, y + 24, 16, C_BG);
            ui.font.draw(c, rx - dw, y + 14, 17, d, C_GREEN);
            ui.font.draw(c, rx - ptw, y + 46, 16, pts, tc);
        } else {
            const Rule& rl = a.rule;
            if (rl.showProgress && !(a.hidden)) {
                double cur = std::min(a.value, rl.target) / rl.divisor, tgt = rl.target / rl.divisor;
                std::string p = fmtNum(floor(cur * 10) / 10) + " / " + fmtNum(tgt);
                int pw2 = ui.font.measure(17, p);
                ui.font.draw(c, rx - pw2, y + 12, 17, p, C_TEXT);
                progressBar(c, rx - 170, y + 38, 170, 6, rl.target > 0 ? a.value / rl.target : 0, tc);
            } else {
                ui.font.draw(c, rx - ui.font.measure(17, TR("ach.locked")), y + 12, 17, TR("ach.locked"), C_DIM);
            }
            ui.font.draw(c, rx - ptw, y + 52, 16, pts, C_DIM);
        }
    }
    c.resetClip();
    int n = (int)g.achs.size();
    if (n > CL_ACH_ROWS) {
        int track = CL_ACH_H * CL_ACH_ROWS - 12;
        int th = std::max(30, track * CL_ACH_ROWS / n);
        int ty = CL_ACH_Y + (track - th) * ui.achScroll / std::max(1, n - CL_ACH_ROWS);
        c.fillRound(DET_X + DET_W - 7, ty, 4, th, 2, C_DIM);
    }
}

static void classicFooter(UI& ui) {
    Canvas& c = ui.cv;
    c.fillRect(0, 668, 1280, 1, C_LINE);
    int x = 28;
    if (ui.debug) { buttonHint(ui, x, 680, "B", TR("hint.close_debug")); buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    if (ui.upd || ui.cap || ui.pset) { buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    if (ui.popup) buttonHint(ui, x, 680, "A", TR("hint.close"));
    else if (ui.screen == SCR_GAME) buttonHint(ui, x, 680, "B", TR("hint.back_games"));
    else buttonHint(ui, x, 680, "A", TR("hint.open"));
    buttonHint(ui, x, 680, "Y", TR("hint.rescan_saves"));
    if (ui.sel == 0 && !(ui.screen == SCR_GAME)) buttonHint(ui, x, 680, "ZR", TR("hint.compat"));
    if (ui.sel != 0) buttonHint(ui, x, 680, "ZR", TR("hint.captures"));
    buttonHint(ui, x, 680, "X", TR("hint.debug"));
    buttonHint(ui, x, 680, "-", (ui.screen == SCR_GAME) ? TR("hint.relock") : (ui.sel == 0 ? TR("hint.relock_all") : TR("hint.relock_game")));
    buttonHint(ui, x, 680, "ZL", TR("hint.update"));
    buttonHint(ui, x, 680, "+", TR("hint.exit"));
    std::string v = "v" APP_VERSION;
    ui.font.draw(c, 1256 - ui.font.measure(16, v), 684, 16, v, C_DIM);
}

static void drawPopup(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    int n = (int)lib.newlyUnlocked.size();
    int shown = std::min(n, 6);
    int h = 130 + shown * 62 + (n > shown ? 30 : 0);
    int w = 720, x = (1280 - w) / 2, y = (720 - h) / 2;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, C_GOLD);
    drawTrophy(c, x + 48, y + 52, 40, C_GOLD);
    std::string t = i18n::plural("popup.title", n);
    ui.font.draw(c, x + 84, y + 30, 28, t, C_TEXT);
    for (int i = 0; i < shown; i++) {
        const Game& g = lib.games[lib.newlyUnlocked[i].first];
        const Achievement& a = g.achs[lib.newlyUnlocked[i].second];
        int ry = y + 96 + i * 62;
        uint32_t tc = tierColor(a);
        c.fillCircle(x + 48, ry + 24, 20, tc);
        c.fillCircle(x + 48, ry + 24, 16, C_PANEL);
        drawTrophy(c, x + 48, ry + 26, 19, tc);
        ui.font.draw(c, x + 84, ry + 4, 20, a.name, C_TEXT, w - 220);
        ui.font.draw(c, x + 84, ry + 30, 16, lib.newlyUnlocked[i].first == 0 ? TR("overview") : g.name, C_SUB, w - 220);
        std::string p = "+" + std::to_string(a.points);
        ui.font.draw(c, x + w - 36 - ui.font.measure(20, p), ry + 12, 20, p, tc);
    }
    if (n > shown) ui.font.draw(c, x + 84, y + 96 + shown * 62, 17, i18n::fmt("popup.more", {{"n", std::to_string(n - shown)}}), C_SUB);
}

static const int DBG_LINES = 22;

static void drawDebug(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    c.fillRect(0, 0, 1280, 720, 0xC0000000);
    int x = 60, y = 40, w = 1160, h = 616;
    c.fillRound(x, y, w, h, 16, C_PANEL);
    c.fillRound(x, y, w, 5, 2, 0xFF8FE3F5);
    ui.font.draw(c, x + 24, y + 18, 24, i18n::fmt("debug.title", {{"name", ui.sel == 0 ? std::string(TR("overview")) : g.name}}), C_TEXT, w - 260);
    std::string hint = TR("debug.hint");
    ui.font.draw(c, x + w - 24 - ui.font.measure(15, hint), y + 26, 15, hint, C_SUB);
    c.fillRect(x + 16, y + 60, w - 32, 1, C_LINE);
    int n = (int)g.debug.size();
    for (int i = 0; i < DBG_LINES; i++) {
        int li = ui.debugScroll + i;
        if (li >= n) break;
        const std::string& l = g.debug[li];
        uint32_t col = C_TEXT;
        if (l.find("[MET]") != std::string::npos) col = C_GREEN;
        if (l.find("NEW UNLOCK") != std::string::npos || l.find("UNLOCKED") != std::string::npos) col = C_GOLD;
        if (l.find("not present") != std::string::npos || l.find("[not yet]") != std::string::npos) col = C_SUB;
        if (l.find("!!") != std::string::npos || l.find("ERROR") != std::string::npos || l.find("failed") != std::string::npos ||
            l.find("NOT RECOGNISED") != std::string::npos) col = C_RED;
        ui.font.draw(c, x + 28, y + 74 + i * 24, 17, l, col, w - 70);
    }
    if (n > DBG_LINES) {
        int track = DBG_LINES * 24;
        int th = std::max(30, track * DBG_LINES / n);
        int ty = y + 74 + (track - th) * ui.debugScroll / std::max(1, n - DBG_LINES);
        c.fillRound(x + w - 14, ty, 4, th, 2, C_DIM);
    }
}

static void drawConfirm(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    int w = 700, h = 230, x = (1280 - w) / 2, y = (720 - h) / 2;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, C_RED);
    std::string title, line1, line2;
    if (ui.confirm == 1) {
        title = TR("confirm.single");
        line1 = g.achs[ui.relockAch].name + "  (" + (ui.sel == 0 ? std::string(TR("overview")) : g.name) + ")";
    } else if (ui.confirm == 2) {
        title = TR("confirm.game");
        line1 = i18n::fmt("confirm.game_line", {{"name", g.name}, {"n", std::to_string(g.unlocked)}});
    } else {
        title = TR("confirm.all");
        line1 = i18n::fmt("confirm.all_line", {{"n", std::to_string(ui.lib.totalUnlocked)}});
    }
    line2 = TR("confirm.note");
    ui.font.draw(c, x + 32, y + 32, 26, title, C_TEXT, w - 64);
    ui.font.draw(c, x + 32, y + 82, 19, line1, C_GOLD, w - 64);
    ui.font.draw(c, x + 32, y + 116, 17, line2, C_SUB, w - 64);
    int bx = x + 32;
    buttonHint(ui, bx, y + 170, "A", TR("hint.relock"));
    buttonHint(ui, bx, y + 170, "B", TR("hint.cancel"));
}

static std::string fmtSize(uint64_t b);

static const int SHARE_ROWS = 11;

// Text wrapped to the width (never cut with "..."): returns the y below it.
static int drawWrapped(UI& ui, int x, int y, int px, const std::string& text, uint32_t color, int w, int lineH, size_t maxLines) {
    for (const std::string& line : ov::wrap(text, w, [&](const std::string& s) { return ui.font.measure(px, s); }, maxLines)) {
        ui.font.draw(ui.cv, x, y, px, line, color);
        y += lineH;
    }
    return y;
}

static bool shareTooBig(const ScanGame& g) { return g.bytes > SHARE_BATCH_BYTES; }

static void openShareList(UI& ui, const ScanSummary& sum) {
    ui.shareSum = sum;
    ui.shareSel.assign(sum.list.size(), 0);
    for (size_t i = 0; i < sum.list.size(); i++) ui.shareSel[i] = !shareTooBig(sum.list[i]);
    ui.shareCur = ui.shareTop = 0;
    ui.shareAsk = true;
}

// After a compatibility scan (ZR): the games with a save, ticked to share; what is sent and what for. Only + sends.
static void drawShareAsk(UI& ui) {
    Canvas& c = ui.cv;
    const std::vector<ScanGame>& list = ui.shareSum.list;
    c.fillRect(0, 0, 1280, 720, 0xC8000000);
    const int w = 1040, h = 660, x = (1280 - w) / 2, y = 30;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, 0xFF38BDF8);
    ui.font.draw(c, x + 32, y + 24, 26, TR("share.title"), C_TEXT, w - 64);
    int ty = drawWrapped(ui, x + 32, y + 66, 16, TR("share.info"), C_SUB, w - 64, 22, 4);
    ty = drawWrapped(ui, x + 32, ty + 4, 14, TR("share.private"), C_DIM, w - 64, 19, 2);
    int ly = ty + 12;
    uint64_t selBytes = 0;
    int selGames = 0;
    for (size_t i = 0; i < list.size(); i++) if (ui.shareSel[i]) { selBytes += list[i].bytes; selGames++; }
    for (int r = 0; r < SHARE_ROWS && ui.shareTop + r < (int)list.size(); r++) {
        int i = ui.shareTop + r, ry = ly + r * 30;
        const ScanGame& g = list[i];
        bool big = shareTooBig(g), cur = i == ui.shareCur;
        if (cur) c.fillRound(x + 22, ry - 4, w - 44, 29, 8, C_PANEL_HI);
        c.fillRound(x + 34, ry + 1, 18, 18, 4, big ? C_LINE : C_DIM);
        c.fillRound(x + 36, ry + 3, 14, 14, 3, C_PANEL);
        if (ui.shareSel[i]) c.fillRound(x + 38, ry + 5, 10, 10, 2, C_GREEN);
        std::string right = (big ? std::string(TR("share.too_big")) + "  " : "") + g.verdict + "  " + fmtSize(g.bytes);
        int rw = ui.font.measure(15, right);
        ui.font.draw(c, x + 64, ry, 17, g.name, big ? C_DIM : cur ? C_TEXT : C_SUB, w - 64 - 32 - rw - 24);
        ui.font.draw(c, x + w - 32 - rw, ry + 2, 15, right, big ? C_DIM : C_SUB);
    }
    if ((int)list.size() > SHARE_ROWS) {   // scroll bar
        int track = SHARE_ROWS * 30, th = std::max(20, track * SHARE_ROWS / (int)list.size());
        int sy = ly + (track - th) * ui.shareTop / std::max(1, (int)list.size() - SHARE_ROWS);
        c.fillRound(x + w - 14, sy, 4, th, 2, C_DIM);
    }
    ui.font.draw(c, x + 32, y + h - 86, 17, i18n::fmt("share.selected", {{"n", std::to_string(selGames)}, {"total", std::to_string(list.size())},
                                                                       {"size", fmtSize(selBytes)}}), C_GOLD, w - 64);
    int bx = x + 32;
    buttonHint(ui, bx, y + h - 50, "X", TR("hint.share"));
    buttonHint(ui, bx, y + h - 50, "A", TR("hint.tick"));
    buttonHint(ui, bx, y + h - 50, "Y", TR("hint.all_none"));
    buttonHint(ui, bx, y + h - 50, "B", TR("hint.not_now"));
}

static std::string fmtSize(uint64_t b) {
    char t[32];
    if (b >= 1024 * 1024) snprintf(t, sizeof(t), "%.1f MB", b / 1048576.0);
    else snprintf(t, sizeof(t), "%llu KB", (unsigned long long)((b + 1023) / 1024));
    return t;
}

static std::string fileLabel(const std::string& path) {
    if (path == "switch/TrophyNX.nro") return TR("update.file_app");
    if (path.find("/exefs.nsp") != std::string::npos) return TR("update.file_module");
    size_t s = path.find_last_of('/');
    return s == std::string::npos ? path : path.substr(s + 1);
}

static void drawUpdate(UI& ui) {
    Canvas& c = ui.cv;
    const UpdateInfo& u = ui.updInfo;
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    // room for "What's new" (CHANGELOG.md bullets) when an update is available
    size_t notes = (ui.upd != 2 && u.state == UpdateInfo::Available) ? u.notes.size() : 0;
    if (notes > 7) notes = 7;
    int w = 960, h = 380 + (notes ? 34 + 34 * (int)notes : 0), x = (1280 - w) / 2, y = (720 - h) / 2 - 20;
    if (h > 680) h = 680;
    if (y < 10) y = 10;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    std::string title;
    uint32_t accent = C_GOLD;
    std::vector<std::pair<std::string, uint32_t>> lines;   // text, colour ('\n' splits)
    std::vector<std::pair<const char*, const char*>> btns;
    std::string build = (u.fromRelease ? i18n::fmt("update.release", {{"version", u.source.substr(u.source.find(' ') + 1)}})
                                       : (u.commit.empty() ? std::string("") : i18n::fmt("update.test_build", {{"commit", u.commit.substr(0, 7)}}))) +
                        (u.date.empty() ? "" : "  ·  " + u.date);
    if (ui.upd == 2) {
        title = ui.updOk ? TR("update.installed") : TR("update.failed");
        accent = ui.updOk ? C_GREEN : C_RED;
        lines.push_back({ui.updResult, C_TEXT});
        if (u.appChanged) {   // the app released its own file to replace it: it has to restart
            lines.push_back({ui.updOk ? TR("update.restart_ok") : TR("update.restart_fail"), C_SUB});
            btns.push_back({"A", TR("update.btn_restart")});
            btns.push_back({"+", TR("hint.exit")});
        } else btns.push_back({"B", TR("hint.close")});
    } else if (u.state == UpdateInfo::Error) {
        title = TR("update.check_failed");
        accent = C_RED;
        lines.push_back({u.error, C_TEXT});
        btns.push_back({"B", TR("hint.close")});
    } else if (u.state == UpdateInfo::UpToDate) {
        title = TR("update.uptodate");
        accent = C_GREEN;
        lines.push_back({build, C_SUB});
        if (!u.message.empty()) lines.push_back({u.message, C_SUB});
        btns.push_back({"B", TR("hint.close")});
    } else {
        title = TR("update.available");
        lines.push_back({build, C_GOLD});
        if (!u.message.empty()) lines.push_back({u.message, C_TEXT});
        std::string vers;
        if (!u.appVersion.empty()) vers = i18n::fmt("update.ver_app", {{"version", u.appVersion}});
        if (!u.moduleVersion.empty()) vers += (vers.empty() ? "" : "  ·  ") + i18n::fmt("update.ver_module", {{"version", u.moduleVersion}});
        if (!vers.empty()) lines.push_back({vers, C_SUB});
        if (notes) {
            lines.push_back({TR("update.whats_new"), C_GOLD});
            for (size_t i = 0; i < notes; i++) lines.push_back({"\xC2\xB7 " + u.notes[i], C_TEXT});
        }
        std::string ch;
        for (const UpdateFile& f : u.files)
            if (f.changed) ch += (ch.empty() ? "" : ", ") + fileLabel(f.path) + " (" + fmtSize(f.size) + ")";
        lines.push_back({i18n::fmt("update.changes", {{"list", ch}}), C_SUB});
        if (u.moduleChanged) lines.push_back({TR("update.module_restart"), C_SUB});
        lines.push_back({TR("update.lists_note"), C_SUB});
        btns.push_back({"A", TR("update.btn_update")});
        btns.push_back({"B", TR("update.btn_lists")});
    }
    if (ui.upd == 1 && !ui.listsMsg.empty()) lines.push_back({ui.listsMsg, C_SUB});
    c.fillRound(x, y, w, 6, 3, accent);
    ui.font.draw(c, x + 32, y + 30, 26, title, C_TEXT, w - 64);
    int ly = y + 84;
    for (auto& l : lines) {
        size_t a = 0;
        while (a <= l.first.size() && ly < y + h - 70) {
            size_t b = l.first.find('\n', a);
            std::string part = l.first.substr(a, b == std::string::npos ? std::string::npos : b - a);
            ui.font.draw(c, x + 32, ly, 18, part, l.second, w - 64);
            ly += 30;
            if (b == std::string::npos) break;
            a = b + 1;
        }
        ly += 4;
    }
    int bx = x + 32;
    for (auto& b : btns) buttonHint(ui, bx, y + h - 50, b.first, b.second);
}

static void openCaptures(UI& ui) {
    ui.capSet = loadCaptureSettings(plat::dataDir());
    ui.capList = listCaptures(plat::dataDir(), ui.lib.games[ui.sel].id);
    ui.capDelete = 0;
    ui.cap = 1;
}

static void startSharing(UI& ui) {
    ui.shareErr.clear();
    ui.shareIp.clear();
    std::string err;
    if (!plat::netInit(err)) { ui.shareErr = err; ui.cap = 2; return; }
    ui.shareIp = plat::localIp();
    if (ui.shareIp.empty()) { ui.shareErr = TR("cap.no_network"); ui.cap = 2; return; }
    ui.server.dataDir = plat::dataDir();
    ui.server.pagePath = plat::romfsDir() + "/savelab.html";
    ui.server.names.clear();
    for (size_t i = 1; i < ui.lib.games.size(); i++) ui.server.names[ui.lib.games[i].id] = ui.lib.games[i].name;
    ui.server.requests = 0;
    ui.server.bytesSent = 0;
    ui.server.lastPath.clear();
    if (!ui.server.start(SHARE_PORT, err)) ui.shareErr = i18n::fmt("cap.server_fail", {{"error", err}});
    else plat::keepAwake(true);
    ui.cap = 2;
}

static void drawCaptures(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    int w = 900, h = 440, x = (1280 - w) / 2, y = (720 - h) / 2 - 20;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    int bx = x + 32;
    if (ui.cap == 2) {
        bool ok = ui.shareErr.empty();
        c.fillRound(x, y, w, 6, 3, ok ? C_GREEN : C_RED);
        ui.font.draw(c, x + 32, y + 30, 26, ok ? TR("cap.sharing") : TR("cap.unavailable"), C_TEXT, w - 64);
        if (!ok) {
            ui.font.draw(c, x + 32, y + 90, 19, ui.shareErr, C_RED, w - 64);
        } else {
            ui.font.draw(c, x + 32, y + 88, 19, TR("cap.open_on"), C_SUB, w - 64);
            std::string url = "http://" + ui.shareIp + ":" + std::to_string(SHARE_PORT);
            ui.font.draw(c, x + 32, y + 126, 40, url, C_GOLD, w - 64);
            ui.font.draw(c, x + 32, y + 196, 18, TR("cap.savelab"), C_TEXT, w - 64);
            ui.font.draw(c, x + 32, y + 226, 18, TR("cap.type_exact"), C_SUB, w - 64);
            std::string st = i18n::fmt("cap.files_sent", {{"n", std::to_string(ui.server.requests)}, {"size", fmtSize(ui.server.bytesSent)}});
            ui.font.draw(c, x + 32, y + 290, 18, st, C_GREEN, w - 64);
            if (!ui.server.lastPath.empty()) ui.font.draw(c, x + 32, y + 318, 15, i18n::fmt("cap.last_file", {{"path", ui.server.lastPath}}), C_DIM, w - 64);
        }
        buttonHint(ui, bx, y + h - 50, "B", ok ? TR("cap.stop_sharing") : TR("hint.back"));
        return;
    }
    bool on = captureEnabled(ui.capSet, g.id);
    c.fillRound(x, y, w, 6, 3, on ? C_GREEN : 0xFF8FE3F5);
    ui.font.draw(c, x + 32, y + 30, 26, i18n::fmt("cap.title", {{"game", g.name}}), C_TEXT, w - 64);
    ui.font.draw(c, x + 32, y + 84, 21, on ? TR("cap.rec_on") : TR("cap.rec_off"), on ? C_GREEN : C_SUB);
    uint64_t bytes = 0;
    for (const CaptureInfo& ci : ui.capList) bytes += ci.bytes;
    std::string n = ui.capList.empty() ? std::string(TR("cap.none"))
                                        : i18n::plural("cap.summary", (long long)ui.capList.size(),
                                                       {{"size", fmtSize(bytes)}, {"date", fmtDate(ui.capList.back().time)}, {"keep", std::to_string(ui.capSet.keep)}});
    ui.font.draw(c, x + 32, y + 120, 18, n, C_TEXT, w - 64);
    const char* lines[] = {TR("cap.help.1"), TR("cap.help.2"), TR("cap.help.3"), TR("cap.help.4")};
    for (int i = 0; i < 4; i++) ui.font.draw(c, x + 32, y + 168 + i * 28, 17, lines[i], C_SUB, w - 64);
    if (ui.capDelete) ui.font.draw(c, x + 32, y + 300, 18, TR("cap.delete_confirm"), C_RED, w - 64);
    buttonHint(ui, bx, y + h - 50, "A", on ? TR("cap.btn_stop") : TR("cap.btn_start"));
    buttonHint(ui, bx, y + h - 50, "Y", TR("cap.btn_share"));
    if (!ui.capList.empty()) buttonHint(ui, bx, y + h - 50, "-", TR("cap.btn_delete"));
    buttonHint(ui, bx, y + h - 50, "B", TR("hint.close"));
}

// ---------------------------------------------------------------- popup settings (right stick)
// Edits popup.json, which the live module reads before every popup. The preview is drawn by the module's own
// renderer (source/popup_draw.cpp), so it is exactly what appears in game.
enum { PS_CARD, PS_SHOW, PS_DURATION, PS_LIVE, PS_PROGRESS, PS_POSITION, PS_CTHEME, PS_ACCENT, PS_OPACITY, PS_BORDER,
       PS_ICON, PS_LABEL, PS_THEME, PS_ICONSIDE, PS_SIZE, PS_SOUND, PS_VOLUME, PS_HIDEGEN, PS_GAMEOFF, PS_LANGUAGE };
static const char* PS_STYLES[] = {"custom", "both", "ultrahand", "off"};
static const char* PS_KINDS[] = {"set.kind.unlock", "set.kind.progress", "set.kind.live", "set.kind.known"};
static const int PS_GENERAL = 10;                          // rows before the card's own section
static const int MINI_W = 512, MINI_H = 288;              // the TV in the preview (1920x1080 scaled down)

static std::string popupJsonPath() { return plat::dataDir() + "/popup.json"; }

static std::vector<int> psRows(const PopupSettings& s) {
    std::vector<int> r = {PS_CARD, PS_SHOW, PS_DURATION, PS_LIVE, PS_PROGRESS, PS_SOUND, PS_VOLUME, PS_HIDEGEN, PS_GAMEOFF, PS_LANGUAGE};
    if (s.compact) r.insert(r.end(), {PS_SIZE, PS_POSITION, PS_CTHEME, PS_ACCENT, PS_OPACITY, PS_BORDER, PS_ICON, PS_LABEL});
    else r.insert(r.end(), {PS_THEME, PS_ICONSIDE});
    return r;
}

static const char* psLabel(int row) {
    switch (row) {
        case PS_CARD: return TR("set.row.card");
        case PS_SHOW: return TR("set.row.show");
        case PS_DURATION: return TR("set.row.duration");
        case PS_LIVE: return TR("set.row.live");
        case PS_PROGRESS: return TR("set.row.progress");
        case PS_SOUND: return TR("set.row.sound");
        case PS_VOLUME: return TR("set.row.volume");
        case PS_HIDEGEN: return TR("set.row.hidegen");
        case PS_GAMEOFF: return TR("set.row.gameoff");
        case PS_POSITION: return TR("set.row.position");
        case PS_SIZE: return TR("set.row.size");
        case PS_CTHEME: return TR("set.row.ctheme");
        case PS_ACCENT: return TR("set.row.accent");
        case PS_OPACITY: return TR("set.row.opacity");
        case PS_BORDER: return TR("set.row.border");
        case PS_ICON: return TR("set.row.icon");
        case PS_LABEL: return TR("set.row.label");
        case PS_THEME: return TR("set.row.theme");
        case PS_LANGUAGE: return TR("set.row.language");
        default: return TR("set.row.iconside");
    }
}

static const char* psHelp(int row) {
    switch (row) {
        case PS_CARD: return TR("set.help.card");
        case PS_SHOW: return TR("set.help.show");
        case PS_DURATION: return TR("set.help.duration");
        case PS_LIVE: return TR("set.help.live");
        case PS_PROGRESS: return TR("set.help.progress");
        case PS_SOUND: return TR("set.help.sound");
        case PS_VOLUME: return TR("set.help.volume");
        case PS_HIDEGEN: return TR("set.help.hidegen");
        case PS_GAMEOFF: return TR("set.help.gameoff");
        case PS_POSITION: return TR("set.help.position");
        case PS_SIZE: return TR("set.help.size");
        case PS_CTHEME: return TR("set.help.ctheme");
        case PS_ACCENT: return TR("set.help.accent");
        case PS_OPACITY: return TR("set.help.opacity");
        case PS_BORDER: return TR("set.help.border");
        case PS_ICON: return TR("set.help.icon");
        case PS_LABEL: return TR("set.help.label");
        case PS_THEME: return TR("set.help.theme");
        case PS_LANGUAGE: return TR("set.help.language");
        default: return TR("set.help.iconside");
    }
}

static std::string psOnOff(bool b) { return b ? TR("common.on") : TR("common.off"); }

static std::string psValue(const PopupSettings& s, int row) {
    switch (row) {
        case PS_CARD: return s.compact ? TR("set.val.compact") : TR("set.val.classic");
        case PS_SHOW: return popupStyleLabel(s.style);
        case PS_DURATION:
            if (!s.durationMs) return i18n::fmt("set.val.auto", {{"s", s.compact ? "3.3" : "4"}});
            return i18n::fmt("set.val.seconds", {{"s", fmtNum(s.durationMs / 1000.0)}});
        case PS_LIVE: return psOnOff(s.liveCheck);
        case PS_PROGRESS: return s.progress ? TR("set.val.every") : TR("set.val.unlocks_only");
        case PS_SOUND:
            for (const NamedOption& o : popupSounds()) if (s.sound == o.name) return TR(o.label);
            return s.sound;
        case PS_VOLUME: return i18n::fmt("set.val.percent", {{"n", std::to_string(s.volume)}});
        case PS_POSITION: return popupCornerLabel(s.corner);
        case PS_SIZE:
            for (const NamedSize& z : popupToastSizes()) if (s.size == z.name) return TR(z.label);
            return s.size;
        case PS_CTHEME:
            for (const NamedColor& t : popupToastThemes()) if (s.toastTheme == t.name) return TR(t.label);
            return s.toastTheme;
        case PS_ACCENT:
            for (const NamedColor& a : popupAccents()) if (s.accent == a.name) return TR(a.label);
            return s.accent;
        case PS_OPACITY: return i18n::fmt("set.val.percent", {{"n", std::to_string(s.opacity)}});
        case PS_BORDER: return psOnOff(s.border);
        case PS_ICON: return psOnOff(s.icon);
        case PS_LABEL: return psOnOff(s.label);
        case PS_THEME: return s.classicDark ? TR("color.dark") : TR("color.light");
        default: return s.classicIconLeft ? TR("set.val.left") : TR("set.val.right");
    }
}

static int psCycle(int i, int n, int dir) { return ((i + dir) % n + n) % n; }

// "Auto (Français)" or the language's own name.
static std::string languageLabel(const UI& ui) {
    std::string pref = ui.prefs.language;
    std::string shown = pref.empty() ? i18n::resolve("") : pref;
    for (const i18n::LangInfo& l : ui.langs) if (l.code == shown) shown = l.name;
    return pref.empty() ? i18n::fmt("set.val.auto_lang", {{"name", shown}}) : shown;
}

// Cycles Auto, then each language file, and switches the app to it at once.
static void changeLanguage(UI& ui, int dir) {
    std::vector<std::string> opts = {""};
    for (const i18n::LangInfo& l : ui.langs) opts.push_back(l.code);
    int i = 0;
    for (size_t k = 0; k < opts.size(); k++) if (opts[k] == ui.prefs.language) i = (int)k;
    ui.prefs.language = opts[psCycle(i, (int)opts.size(), dir)];
    i18n::select(ui.prefs.language);
    ui.psKey.clear();   // the preview texts are drawn again in the new language
    ui.prefsChanged = true;
}

static void psChange(PopupSettings& s, int row, int dir) {
    switch (row) {
        case PS_CARD: s.compact = !s.compact; break;
        case PS_SHOW: {
            int i = 0;
            for (int k = 0; k < 4; k++) if (s.style == PS_STYLES[k]) i = k;
            s.style = PS_STYLES[psCycle(i, 4, dir)];
            break;
        }
        case PS_DURATION: {
            const std::vector<int>& d = popupDurations();
            int i = 0;
            for (size_t k = 0; k < d.size(); k++) if (d[k] == s.durationMs) i = (int)k;
            s.durationMs = d[psCycle(i, (int)d.size(), dir)];
            break;
        }
        case PS_LIVE: s.liveCheck = !s.liveCheck; break;
        case PS_PROGRESS: s.progress = !s.progress; break;
        case PS_SOUND: {
            const auto& o = popupSounds();
            int i = 0;
            for (int k = 0; k < (int)o.size(); k++) if (s.sound == o[k].name) i = k;
            s.sound = o[psCycle(i, (int)o.size(), dir)].name;
            break;
        }
        case PS_VOLUME: s.volume = std::min(100, std::max(0, s.volume + dir * 10)); break;
        case PS_POSITION: {   // left to right, top row then bottom row
            static const int ORDER[] = {CORNER_TOP_LEFT, CORNER_TOP_CENTER, CORNER_TOP_RIGHT,
                                        CORNER_BOTTOM_LEFT, CORNER_BOTTOM_CENTER, CORNER_BOTTOM_RIGHT};
            int i = 0;
            for (int k = 0; k < 6; k++) if (ORDER[k] == s.corner) i = k;
            s.corner = ORDER[psCycle(i, 6, dir)];
            break;
        }
        case PS_SIZE: {
            const std::vector<NamedSize>& z = popupToastSizes();
            int i = 0;
            for (size_t k = 0; k < z.size(); k++) if (s.size == z[k].name) i = (int)k;
            s.size = z[psCycle(i, (int)z.size(), dir)].name;
            break;
        }
        case PS_CTHEME: {
            const std::vector<NamedColor>& t = popupToastThemes();
            int i = 0;
            for (size_t k = 0; k < t.size(); k++) if (s.toastTheme == t[k].name) i = (int)k;
            s.toastTheme = t[psCycle(i, (int)t.size(), dir)].name;
            break;
        }
        case PS_ACCENT: {
            const std::vector<NamedColor>& a = popupAccents();
            int i = 0;
            for (size_t k = 0; k < a.size(); k++) if (s.accent == a[k].name) i = (int)k;
            s.accent = a[psCycle(i, (int)a.size(), dir)].name;
            break;
        }
        case PS_OPACITY: s.opacity = std::max(50, std::min(100, s.opacity + 5 * dir)); break;
        case PS_BORDER: s.border = !s.border; break;
        case PS_ICON: s.icon = !s.icon; break;
        case PS_LABEL: s.label = !s.label; break;
        case PS_THEME: s.classicDark = !s.classicDark; break;
        default: s.classicIconLeft = !s.classicIconLeft; break;
    }
}

static Image psToImage(const PopupImage& p) {   // straight RGBA8 -> the canvas' packed RGBA
    Image im;
    im.w = p.w;
    im.h = p.h;
    im.px.resize((size_t)p.w * p.h);
    for (size_t i = 0; i < im.px.size(); i++) {
        const uint8_t* s = &p.px[i * 4];
        im.px[i] = (uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16) | ((uint32_t)s[3] << 24);
    }
    return im;
}

static PopupImage psFromImage(const Image& im) {
    PopupImage p;
    p.w = im.w;
    p.h = im.h;
    p.px.resize((size_t)im.w * im.h * 4);
    for (size_t i = 0; i < im.px.size(); i++) {
        uint32_t v = im.px[i];
        p.px[i * 4] = v & 255; p.px[i * 4 + 1] = (v >> 8) & 255; p.px[i * 4 + 2] = (v >> 16) & 255; p.px[i * 4 + 3] = v >> 24;
    }
    return p;
}

// A sample popup of the selected game (its first achievement, or one with a counter for "Progress").
static PopupText psSample(UI& ui, int kind) {
    PopupText t;
    t.kind = kind;
    const Game* g = ui.sel > 0 ? &ui.lib.games[ui.sel] : nullptr;
    t.game = g ? g->name : "Hades";
    const Achievement* a = nullptr;
    if (g)
        for (const Achievement& x : g->achs)
            if (kind != POPUP_PROGRESS || (x.rule.showProgress && x.rule.target > 1 && !x.hidden)) { a = &x; break; }
    if (a) {
        t.title = a->name; t.desc = a->desc; t.points = a->points; t.tier = tierOf(*a); t.hidden = a->hidden;
    } else {
        t.title = kind == POPUP_PROGRESS ? "Pet Cerberus" : "Escaped Tartarus";
        t.desc = kind == POPUP_PROGRESS ? "Pet Cerberus 10 times" : "Clear Tartarus";
        t.points = 10;
    }
    if (kind == POPUP_PROGRESS) {
        if (a) {
            double tgt = a->rule.target / a->rule.divisor;
            t.line = fmtNum(std::floor(tgt / 2)) + " / " + fmtNum(tgt);
        } else t.line = "5 / 10";
    } else if (kind == POPUP_LIVE_CHECK) {
        int n = g ? (int)g->achs.size() : 41, met = g ? g->unlocked : 3;
        t.line = i18n::fmt("pop.live_line", {{"met", std::to_string(met)}, {"total", std::to_string(n)}, {"ms", "80"}});
    } else if (kind == POPUP_KNOWN) t.line = TR("pop.met_in_save");
    return t;
}

static void psRenderPreview(UI& ui) {
    std::string key = popupSettingsJson(ui.ps) + std::to_string(ui.psKind) + "/" + std::to_string(ui.sel);
    if (key == ui.psKey) return;
    ui.psKey = key;
    PopupText t = psSample(ui, ui.psKind);
    PopupImage icon;
    const Image* gi = ui.sel > 0 ? gameIcon(ui, ui.sel) : nullptr;
    if (gi && gi->valid()) icon = psFromImage(*gi);
    PopupImage card;
    int x, y;
    if (ui.ps.compact) {
        ToastInfo ti = popupToastTexts(t, ui.ps);
        ti.icon = icon.w ? &icon : nullptr;
        popupRenderToast(ti, card, popupToastStyle(ui.ps));
        int lw, lh;
        popupToastLayer(ui.ps.corner, card.w, card.h, x, y, lw, lh);
        x += popupToastCardX(ui.ps.corner, 1.f);
        y += popupToastCardY(ui.ps.corner, 1.f);
        PopupImage s;   // its real size on this 720p screen (the layer is in 1080p pixels)
        popupScaleImage(card.px.data(), card.w, card.h, card.w * 2 / 3, card.h * 2 / 3, s);
        ui.psBig = psToImage(s);
    } else {
        PopupInfo pi;
        popupClassicTexts(t, pi.title, pi.desc);
        pi.tier = t.tier;
        pi.dark = ui.ps.classicDark;
        pi.iconLeft = ui.ps.classicIconLeft;
        pi.icon = icon.w ? &icon : nullptr;
        popupRenderCard(pi, card);
        x = 0;
        y = (int)(POPUP_Y720 * POPUP_SCALE + 0.5f);
        PopupImage s;
        popupScaleImage(card.px.data(), card.w, card.h, card.w * 2 / 3, card.h * 2 / 3, s);   // its real size on 720p
        ui.psBig = psToImage(s);
    }
    const float k = MINI_W / 1920.f;
    PopupImage m;
    popupScaleImage(card.px.data(), card.w, card.h, std::max(1, (int)lroundf(card.w * k)), std::max(1, (int)lroundf(card.h * k)), m);
    ui.psMini = psToImage(m);
    ui.psMiniX = (int)lroundf(x * k);
    ui.psMiniY = (int)lroundf(y * k);
}

static void openPopupSettings(UI& ui) {
    ui.ps = PopupSettings();
    ui.psWarn.clear();
    std::vector<uint8_t> b;
    if (readFile(popupJsonPath(), b)) {
        b.push_back(0);
        if (!popupSettingsParse((const char*)b.data(), ui.ps, &ui.psWarn)) {
            ui.ps = PopupSettings();
            ui.psWarn = TR("set.warn_invalid");
        }
    }
    ui.psSel = 0;
    ui.psChanged = false;
    ui.prefs = loadPrefs(plat::dataDir());
    ui.langBefore = ui.prefs.language;
    ui.langs = i18n::available();
    ui.prefsChanged = false;
    ui.psKey.clear();
    ui.pset = true;
}

static void drawPopupSettings(UI& ui) {
    Canvas& c = ui.cv;
    psRenderPreview(ui);
    c.fillRect(0, 0, 1280, 720, 0xC8000000);
    const int x = 40, y = 26, w = 1200, h = 636;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, 0xFF38BDF8);
    ui.font.draw(c, x + 32, y + 24, 26, TR("set.title"), C_TEXT);
    ui.font.draw(c, x + 32, y + 62, 16, TR("set.subtitle"), C_SUB, 560);

    // settings list
    std::vector<int> rows = psRows(ui.ps);
    int ry = y + 104;
    const int step = rows.size() > 15 ? 22 : rows.size() > 13 ? 26 : 30;   // compact card: 15 rows must end above the help line
    for (size_t i = 0; i < rows.size(); i++) {
        if ((int)i == PS_GENERAL) {   // the card's own section
            ry += 8;
            ui.font.draw(c, x + 36, ry, 14, ui.ps.compact ? TR("set.compact_card") : TR("set.classic_card"), C_DIM);
            ry += 24;
        }
        bool sel = (int)i == ui.psSel;
        if (sel) c.fillRound(x + 22, ry - 5, 588, step - 1, 8, C_PANEL_HI);
        ui.font.draw(c, x + 36, ry, 17, psLabel(rows[i]), sel ? C_TEXT : C_SUB);
        std::string v = rows[i] == PS_HIDEGEN ? std::string(ui.prefs.hideGeneric ? TR("set.val.hidden") : TR("set.val.shown"))
                      : rows[i] == PS_GAMEOFF ? std::string(ui.sel == 0 ? TR("set.val.pick_game") : ui.lib.games[ui.sel].off ? TR("common.off") : TR("common.on"))
                      : rows[i] == PS_LANGUAGE ? languageLabel(ui)
                      : psValue(ui.ps, rows[i]);
        int vx = x + 596 - ui.font.measure(17, v) - (sel ? 22 : 0);
        if (rows[i] == PS_ACCENT || rows[i] == PS_CTHEME) {   // colour swatch
            uint32_t col = rows[i] == PS_ACCENT ? popupAccent(ui.ps, TIER_GOLD, false) : 0;
            if (rows[i] == PS_ACCENT && ui.ps.accent == "tier") col = ACCENT_CYAN;
            if (rows[i] == PS_CTHEME)
                for (const NamedColor& t : popupToastThemes()) if (ui.ps.toastTheme == t.name) col = t.rgb;
            c.fillCircle(vx - 14, ry + 11, 7, 0xFF000000 | col);
            c.ring(vx - 14, ry + 11, 7, 1, 0x40FFFFFF);
        }
        ui.font.draw(c, vx, ry, 17, v, sel ? C_GOLD : C_TEXT);
        if (sel) {
            ui.font.draw(c, vx - (rows[i] == PS_ACCENT || rows[i] == PS_CTHEME ? 40 : 18), ry, 17, "<", C_DIM);
            ui.font.draw(c, x + 584, ry, 17, ">", C_DIM);
        }
        ry += step;
    }
    if (ui.psSel >= 0 && ui.psSel < (int)rows.size())
        ui.font.draw(c, x + 32, y + h - 104, 15, psHelp(rows[ui.psSel]), C_SUB, 580);
    if (!ui.psWarn.empty()) ui.font.draw(c, x + 32, y + h - 80, 14, ui.psWarn, C_RED, 580);

    // preview: the TV with the card where it appears, then the card itself
    const int px = x + 648, py = y + 104;
    ui.font.draw(c, px, py - 34, 17, i18n::fmt("set.preview", {{"kind", TR(PS_KINDS[ui.psKind])}}), C_TEXT);
    c.fillRound(px - 6, py - 6, MINI_W + 12, MINI_H + 12, 10, 0xFF0B0C10);
    c.gradientV(px, py, MINI_W, MINI_H, 0xFF3B6EA5, 0xFF7FB07A);   // a bright game scene
    c.fillRect(px, py + MINI_H - 70, MINI_W, 70, 0xFF4F7A3E);
    c.fillCircle(px + 400, py + 70, 26, 0xFFF6E7A6);
    c.blitAlpha(ui.psMini, px + ui.psMiniX, py + ui.psMiniY);
    int cy = py + MINI_H + 28;
    ui.font.draw(c, px, cy, 14, TR("set.real_size"), C_DIM);
    cy += 24;
    c.gradientV(px - 6, cy - 6, MINI_W + 12, ui.psBig.h + 12, 0xFF2B3A55, 0xFF41573C);
    c.blitAlpha(ui.psBig, px, cy);

    int bx = x + 32;
    buttonHint(ui, bx, y + h - 46, "A", TR("hint.change"));
    buttonHint(ui, bx, y + h - 46, "Y", TR("hint.next_preview"));
    buttonHint(ui, bx, y + h - 46, "X", TR("hint.defaults"));
    buttonHint(ui, bx, y + h - 46, "-", TR("hint.cancel"));
    buttonHint(ui, bx, y + h - 46, "B", (ui.psChanged || ui.prefsChanged) ? TR("hint.save_close") : TR("hint.close"));
}

static void drawAll(UI& ui) {
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    ui.cv.clear(C_BG);
    if (ui.classic) { classicHeader(ui); classicGameList(ui); classicDetails(ui); }
    else {
        drawHeader(ui);
        if (ui.screen == SCR_GAME) drawGamePage(ui);
        else drawLibrary(ui);
    }
    if (ui.popup) drawPopup(ui);
    if (ui.debug) drawDebug(ui);
    if (ui.confirm) drawConfirm(ui);
    if (ui.shareAsk) drawShareAsk(ui);
    if (ui.upd) drawUpdate(ui);
    if (ui.cap) drawCaptures(ui);
    if (ui.pset) drawPopupSettings(ui);
    if (ui.classic) classicFooter(ui);
    else drawFooter(ui);
    if (!ui.toast.empty()) {
        int tw = ui.font.measure(18, ui.toast) + 40;
        ui.cv.fillRound(640 - tw / 2, 616, tw, 40, 20, 0xFF2F3545);
        ui.font.draw(ui.cv, 640 - tw / 2 + 20, 625, 18, ui.toast, C_TEXT);
    }
    plat::endDraw();
}

static void drawLoading(UI& ui, int done, int total) {
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    Canvas& c = ui.cv;
    c.clear(C_BG);
    c.fillCircle(640, 280, 56, 0xFF232733);
    drawTrophy(c, 640, 286, 68, C_GOLD);
    std::string t = "TrophyNX";
    ui.font.draw(c, 640 - ui.font.measure(34, t) / 2, 360, 34, t, C_TEXT);
    std::string label = TR(ui.loadingKey);
    if (!strcmp(ui.loadingKey, "loading.reading") && !ui.lib.phase.empty()) label = ui.lib.phase;   // "Loading games" then "Checking saves"
    std::string s = label + (total > 0 ? "  " + std::to_string(done) + " / " + std::to_string(total) : "");
    ui.font.draw(c, 640 - ui.font.measure(19, s) / 2, 412, 19, s, C_SUB);
    progressBar(c, 440, 450, 400, 8, total > 0 ? (double)done / total : 0, C_GOLD);
    plat::endDraw();
}

static void onProgress(int done, int total, void* ctx) {
    UI* ui = (UI*)ctx;
    int pct = total > 0 ? done * 50 / total : 0;  // redraw at most ~50 times
    if (pct == ui->lastProgress && done != total) return;
    ui->lastProgress = pct;
    drawLoading(*ui, done, total);
}

static void clampScroll(UI& ui);

// Files the live module reads instead of decoding pictures or making sounds while a game runs (popup_cache.h): every
// game's icon at the popup's size (only the missing ones: the first start after an update takes a moment) and the
// unlock sound of the current settings.
static void prepareModuleCache(UI& ui) {
    const std::string dir = plat::dataDir();
    int made = 0;
    for (const Game& g : ui.lib.games)
        if (g.id && !g.iconJpeg.empty()) {
            struct stat st;
            if (stat(popupIconCachePath(dir, g.id).c_str(), &st) == 0) continue;
            if (popupPrepareIcon(dir, g.id, g.iconJpeg.data(), g.iconJpeg.size(), true)) made++;
        }
    PopupSettings ps;
    std::vector<uint8_t> b;
    if (readFile(popupJsonPath(), b)) {
        b.push_back(0);
        if (!popupSettingsParse((const char*)b.data(), ps, nullptr)) ps = PopupSettings();
    }
    popupPrepareSounds(dir, ps.sound, ps.volume);
    plat::trace("module cache: " + std::to_string(made) + " icons written");
}

// New achievement lists arrived: read the library again with them. The games are the same, so only lists and saves are read.
static void applyNewLists(UI& ui) {
    ui.listsRebuild = false;
    ui.loadingKey = "loading.lists_apply";
    ui.lastProgress = -1;
    drawLoading(ui, 0, 0);
    uint64_t keepId = ui.sel >= 0 && ui.sel < (int)ui.lib.games.size() ? ui.lib.games[ui.sel].id : 0;
    buildLibrary(ui.lib, onProgress, &ui, true);
    ui.sel = 0;
    for (size_t i = 0; i < ui.lib.games.size(); i++) if (ui.lib.games[i].id == keepId) ui.sel = (int)i;
    ui.icons.clear();
    ui.heroGi = -1;
    buildOrder(ui);
    buildAchView(ui);
    clampScroll(ui);
    ui.popup = !ui.lib.newlyUnlocked.empty();
    ui.loadingKey = "loading.reading";
}

// The language files may not be readable when the app fails to start: fall back to the English text.
static const char* trOr(const char* key, const char* en) {
    const char* t = TR(key);
    return strcmp(t, key) ? t : en;
}

static void showFatal(UI& ui, const std::string& msg) {
    while (plat::poll()) {
        int stride;
        ui.cv.px = plat::beginDraw(stride);
        if (!ui.cv.px) break;
        ui.cv.stride = stride;
        ui.cv.resetClip();
        ui.cv.clear(C_BG);
        ui.font.draw(ui.cv, 80, 300, 28, trOr("fatal.title", "TrophyNX could not start"), C_TEXT);
        ui.font.draw(ui.cv, 80, 350, 20, msg, C_RED);
        ui.font.draw(ui.cv, 80, 400, 18, trOr("fatal.exit", "Press + to exit"), C_SUB);
        plat::endDraw();
        if (plat::buttonsDown() & (plat::BTN_PLUS | plat::BTN_B)) break;
        plat::sleepMs(16);
    }
}

static void clampScroll(UI& ui) {
    if (ui.classic) {
        int n = (int)ui.lib.games.size();
        ui.sel = std::max(0, std::min(ui.sel, n - 1));
        if (ui.sel < ui.listScroll) ui.listScroll = ui.sel;
        if (ui.sel >= ui.listScroll + LIST_ROWS) ui.listScroll = ui.sel - LIST_ROWS + 1;
        int na = (int)ui.achView.size();
        ui.achSel = std::max(0, std::min(ui.achSel, std::max(0, na - 1)));
        if (ui.achSel < ui.achScroll) ui.achScroll = ui.achSel;
        if (ui.achSel >= ui.achScroll + CL_ACH_ROWS) ui.achScroll = ui.achSel - CL_ACH_ROWS + 1;
        ui.achScroll = std::max(0, std::min(ui.achScroll, std::max(0, na - CL_ACH_ROWS)));
        return;
    }
    int n = (int)ui.order.size();
    ui.gridPos = std::max(0, std::min(ui.gridPos, n - 1));
    ui.sel = ui.order[ui.gridPos];
    int row = ui.gridPos / COLS, rows = (n + COLS - 1) / COLS;
    if (row < ui.gridScroll) ui.gridScroll = row;
    if (row >= ui.gridScroll + GRID_ROWS) ui.gridScroll = row - GRID_ROWS + 1;
    ui.gridScroll = std::max(0, std::min(ui.gridScroll, std::max(0, rows - GRID_ROWS)));
    int na = (int)ui.achView.size();
    ui.achSel = std::max(0, std::min(ui.achSel, std::max(0, na - 1)));
    if (ui.achSel < ui.achScroll) ui.achScroll = ui.achSel;
    if (ui.achSel >= ui.achScroll + ACH_ROWS) ui.achScroll = ui.achSel - ACH_ROWS + 1;
    ui.achScroll = std::max(0, std::min(ui.achScroll, std::max(0, na - ACH_ROWS)));
}

int main(int argc, char** argv) {
    static UI ui;
    g_ui = &ui;
    if (argc > 0 && argv[0]) plat::setSelfPath(argv[0]);   // hbloader passes the .nro path
    std::string err;
    plat::trace("start");
    bool ok = plat::init(err);
    plat::trace(ok ? "init: ok" : "init failed: " + err);
    const uint8_t *f0 = nullptr, *f1 = nullptr;
    size_t s0 = 0, s1 = 0;
    plat::fontData(0, &f0, &s0);
    plat::fontData(1, &f1, &s1);
    if (f0) ui.font.load(f0, s0, f1, s1);
    if (f0) popupFontInit(f0);   // the popup settings preview uses the live module's renderer
    i18n::setBuiltinDir(plat::romfsDir() + "/lang");
    i18n::setUserDir(plat::dataDir() + "/lang");
    i18n::select(loadPrefs(plat::dataDir()).language);
    if (!ok) {
        if (err != "No user selected.") showFatal(ui, err);
        plat::exit();
        return 0;
    }

    // The app was called "Switch Achievements" before 0.9.0: keep the unlocks, settings and token
    std::string moved = migrateLegacyDir(plat::sdRoot() + "switch/SwitchAchievements", plat::dataDir());
    std::string self = plat::selfPath(), oldNro = plat::sdRoot() + "switch/SwitchAchievements.nro";
    if (self.size() >= 12 && self.compare(self.size() - 12, 12, "TrophyNX.nro") == 0 && self != oldNro && pathExists(oldNro))
        remove(oldNro.c_str());   // installed by the old updater next to the old name: one app entry only
    plat::trace("first frame");
    drawLoading(ui, 0, 0);
    std::string listsToast;
    {   // newer achievement lists, at most once a day, only when the console is online
        std::string nerr;
        if (listsCheckDue(plat::dataDir(), plat::now()) && plat::netInit(nerr) && !plat::localIp().empty()) {
            plat::trace("achievement lists");
            ui.loadingKey = "loading.lists_check";
            drawLoading(ui, 0, 0);
            ListsResult lr = updateAchievementLists();
            if (lr.updated) listsToast = lr.message;
            ui.loadingKey = "loading.reading";
        }
    }
    buildLibrary(ui.lib, onProgress, &ui);
    prepareModuleCache(ui);
    plat::trace("main screen");
    if (!moved.empty()) ui.toast = TR("toast.renamed");
    else if (!listsToast.empty()) ui.toast = listsToast;
    ui.popup = !ui.lib.newlyUnlocked.empty();
    loadLook(ui);
    clampScroll(ui);
    if (!ui.lib.loadErrors.empty()) {
        makeDirs(plat::dataDir());
        writeFile(plat::dataDir() + "/definition_errors.txt", ui.lib.loadErrors);
    }

    bool dirty = true;
    int holdFrames = 0;
    uint32_t lastHeld = 0;
    while (plat::poll()) {
        uint32_t down = plat::buttonsDown(), held = plat::buttonsHeld();
        // key repeat for up/down
        uint32_t dirs = held & (plat::BTN_UP | plat::BTN_DOWN | plat::BTN_LEFT | plat::BTN_RIGHT);
        if (dirs && dirs == lastHeld) {
            if (++holdFrames > 24 && holdFrames % 5 == 0) down |= dirs;
        } else holdFrames = 0;
        lastHeld = dirs;

        if (down & plat::BTN_PLUS) break;
        if (down && !ui.toast.empty()) { ui.toast.clear(); dirty = true; }
        if (ui.pset) {
            if (down) dirty = true;
            std::vector<int> rows = psRows(ui.ps);
            int n = (int)rows.size();
            if (down & plat::BTN_UP) ui.psSel = (ui.psSel + n - 1) % n;
            if (down & plat::BTN_DOWN) ui.psSel = (ui.psSel + 1) % n;
            int dir = (down & (plat::BTN_RIGHT | plat::BTN_A)) ? 1 : (down & plat::BTN_LEFT) ? -1 : 0;
            if (dir && (rows[ui.psSel] == PS_HIDEGEN || rows[ui.psSel] == PS_GAMEOFF || rows[ui.psSel] == PS_LANGUAGE)) {
                if (rows[ui.psSel] == PS_LANGUAGE) changeLanguage(ui, dir);
                else if (rows[ui.psSel] == PS_HIDEGEN) { ui.prefs.hideGeneric = !ui.prefs.hideGeneric; ui.prefsChanged = true; }
                else if (ui.sel != 0) {
                    uint64_t id = ui.lib.games[ui.sel].id;
                    setGameOff(ui.prefs, id, !gameOff(ui.prefs, id));
                    ui.lib.games[ui.sel].off = gameOff(ui.prefs, id);
                    ui.prefsChanged = true;
                }
            } else if (dir) {
                psChange(ui.ps, rows[ui.psSel], dir);
                ui.psChanged = true;
                ui.psSel = std::min(ui.psSel, (int)psRows(ui.ps).size() - 1);   // the card's section changed size
            }
            if (down & plat::BTN_Y) ui.psKind = (ui.psKind + 1) % 4;
            if (down & plat::BTN_X) { ui.ps = PopupSettings(); ui.psChanged = true; ui.psSel = 0; ui.toast = TR("toast.defaults"); }
            if (down & plat::BTN_MINUS) {
                ui.pset = false;
                if (ui.prefs.language != ui.langBefore) i18n::select(ui.langBefore);
                ui.toast = TR("toast.unchanged");
                if (ui.prefsChanged) { Prefs old = loadPrefs(plat::dataDir()); for (Game& g : ui.lib.games) g.off = gameOff(old, g.id); }
            }
            else if (down & plat::BTN_B) {
                ui.pset = false;
                if (ui.psChanged) {
                    makeDirs(plat::dataDir());
                    ui.toast = writeFile(popupJsonPath(), popupSettingsJson(ui.ps)) ? TR("toast.popup_saved") : TR("toast.popup_write_fail");
                    popupPrepareSounds(plat::dataDir(), ui.ps.sound, ui.ps.volume);   // the module streams it from the SD card
                }
                if (ui.prefsChanged) {
                    if (savePrefs(plat::dataDir(), ui.prefs)) { applyNewLists(ui); ui.toast = TR("toast.saved"); }
                    else ui.toast = TR("toast.prefs_write_fail");
                }
            }
        } else if (ui.cap == 2) {
            if (ui.server.running() && ui.server.poll() > 0) dirty = true;
            if (down & plat::BTN_B) { ui.server.stop(); plat::keepAwake(false); ui.cap = 1; ui.capList = listCaptures(plat::dataDir(), ui.lib.games[ui.sel].id); dirty = true; }
        } else if (ui.cap == 1) {
            if (down) dirty = true;
            const Game& g = ui.lib.games[ui.sel];
            if (down & plat::BTN_MINUS) {
                if (ui.capList.empty()) {}
                else if (ui.capDelete) {
                    int n = deleteCaptures(plat::dataDir(), g.id);
                    ui.capList.clear();
                    ui.capDelete = 0;
                    ui.toast = i18n::fmt("toast.captures_deleted", {{"n", std::to_string(n)}});
                } else ui.capDelete = 1;
            } else if (down) ui.capDelete = 0;
            if (down & plat::BTN_A) {
                bool on = !captureEnabled(ui.capSet, g.id);
                setCaptureEnabled(ui.capSet, g.id, on);
                if (!saveCaptureSettings(plat::dataDir(), ui.capSet)) ui.toast = TR("toast.cap_write_fail");
                else ui.toast = on ? TR("toast.rec_on") : TR("toast.rec_off");
            }
            if (down & plat::BTN_Y) startSharing(ui);
            else if (down & plat::BTN_B) ui.cap = 0;
        } else if (ui.upd) {
            if (ui.upd == 1 && ui.updInfo.state == UpdateInfo::Available && (down & plat::BTN_A)) {
                ui.loadingKey = "loading.update_download";
                ui.lastProgress = -1;
                drawLoading(ui, 0, 0);
                ui.updOk = applyUpdate(ui.updInfo, onProgress, &ui, ui.updResult);
                if (ui.updOk && ui.updInfo.appChanged) ui.listsRebuild = false;   // the app restarts and reads everything once: no scan now
                ui.upd = 2;
                dirty = true;
            } else if (ui.upd == 2 && ui.updInfo.appChanged && (down & plat::BTN_A)) {
                plat::relaunchSelf();
                break;
            } else if ((down & plat::BTN_B) && !(ui.upd == 2 && ui.updInfo.appChanged)) {
                ui.upd = 0;
                dirty = true;
                if (ui.listsRebuild) applyNewLists(ui);
            }
        } else if (ui.shareAsk) {
            const std::vector<ScanGame>& list = ui.shareSum.list;
            int n = (int)list.size();
            if (down) dirty = true;
            if (n && (down & plat::BTN_UP)) ui.shareCur = (ui.shareCur + n - 1) % n;
            if (n && (down & plat::BTN_DOWN)) ui.shareCur = (ui.shareCur + 1) % n;
            if (down & plat::BTN_L) ui.shareCur = std::max(0, ui.shareCur - SHARE_ROWS);
            if (down & plat::BTN_R) ui.shareCur = std::min(std::max(0, n - 1), ui.shareCur + SHARE_ROWS);
            if (ui.shareCur < ui.shareTop) ui.shareTop = ui.shareCur;
            if (ui.shareCur >= ui.shareTop + SHARE_ROWS) ui.shareTop = ui.shareCur - SHARE_ROWS + 1;
            if (n && (down & plat::BTN_A) && !shareTooBig(list[ui.shareCur])) ui.shareSel[ui.shareCur] = !ui.shareSel[ui.shareCur];
            if (down & plat::BTN_Y) {   // all / none
                bool any = false;
                for (char s : ui.shareSel) any = any || s;
                for (int i = 0; i < n; i++) ui.shareSel[i] = !any && !shareTooBig(list[i]);
            }
            if (down & plat::BTN_X) {   // not +: + quits the app
                std::vector<ScanGame> pick;
                for (int i = 0; i < n; i++) if (ui.shareSel[i]) pick.push_back(list[i]);
                if (pick.empty()) ui.toast = TR("toast.share_none");
                else {
                    ui.shareAsk = false;
                    ui.loadingKey = "loading.share";
                    ui.lastProgress = -1;
                    drawLoading(ui, 0, (int)pick.size());
                    ShareResult r = shareGames(pick, onProgress, &ui);
                    if (r.error.empty()) ui.toast = i18n::plural("toast.shared", r.sentGames);
                    else if (r.sentGames) ui.toast = i18n::fmt("toast.share_partial", {{"sent", std::to_string(r.sentGames)}, {"error", r.error}});
                    else ui.toast = i18n::fmt("toast.share_failed", {{"error", r.error}});
                    ui.loadingKey = "loading.reading";
                }
            } else if (down & plat::BTN_B) ui.shareAsk = false;
        } else if (ui.confirm) {
            if (down & plat::BTN_A) {
                int n = 0;
                if (ui.confirm == 1) n = relockAchievements(ui.lib, ui.sel, ui.relockAch);
                else if (ui.confirm == 2) n = relockAchievements(ui.lib, ui.sel, -1);
                else n = relockAchievements(ui.lib, -1, -1);
                ui.toast = i18n::plural("toast.relocked", n);
                ui.confirm = 0;
                buildAchView(ui);
                clampScroll(ui);
                dirty = true;
            } else if (down & plat::BTN_B) { ui.confirm = 0; dirty = true; }
        } else if (ui.popup) {
            if (down & (plat::BTN_A | plat::BTN_B)) { ui.popup = false; dirty = true; }
        } else if (ui.debug) {
            if (down) {
                dirty = true;
                int n = (int)ui.lib.games[ui.sel].debug.size();
                if (down & (plat::BTN_B | plat::BTN_X)) ui.debug = false;
                if (down & plat::BTN_UP) ui.debugScroll--;
                if (down & plat::BTN_DOWN) ui.debugScroll++;
                if (down & plat::BTN_L) ui.debugScroll -= DBG_LINES;
                if (down & plat::BTN_R) ui.debugScroll += DBG_LINES;
                ui.debugScroll = std::max(0, std::min(ui.debugScroll, std::max(0, n - DBG_LINES)));
            }
        } else if (down) {
            dirty = true;
            if (down & plat::BTN_RSTICK) openPopupSettings(ui);
            if (down & plat::BTN_Y) {
                ui.loadingKey = "loading.rescan";
                ui.lastProgress = -1;
                uint64_t keepId = ui.lib.games[ui.sel].id;
                rescanLibrary(ui.lib, onProgress, &ui);
                ui.icons.clear();   // order may have changed
                ui.heroGi = -1;
                for (size_t i = 0; i < ui.lib.games.size(); i++) if (ui.lib.games[i].id == keepId) ui.sel = (int)i;
                buildOrder(ui);
                buildAchView(ui);
                ui.popup = !ui.lib.newlyUnlocked.empty();
            }
            if (down & plat::BTN_ZR) {
                if (ui.sel != 0) openCaptures(ui);
                else if (ui.screen == SCR_LIBRARY) {
                    ui.loadingKey = "loading.compat";
                    ui.lastProgress = -1;
                    ScanSummary sum;
                    if (runCompatibilityScan(ui.lib, onProgress, &ui, sum)) {
                        ui.toast = i18n::fmt("toast.compat", {{"checked", std::to_string(sum.withSave)}, {"draftable", std::to_string(sum.draftable)},
                                                              {"text", std::to_string(sum.text)}, {"binary", std::to_string(sum.binary)}});
                        if (!sum.list.empty() && !shareUrl().empty()) openShareList(ui, sum);
                    } else ui.toast = i18n::fmt("toast.scan_failed", {{"error", sum.error}});
                }
            }
            if (down & plat::BTN_ZL) {
                ui.loadingKey = "loading.update_check";
                drawLoading(ui, 0, 0);
                ui.updInfo = checkForUpdate();
                ui.loadingKey = "loading.lists_check";
                drawLoading(ui, 0, 0);
                ListsResult lr = updateAchievementLists();
                ui.listsMsg = lr.message;
                ui.listsRebuild = lr.changed;   // new or removed lists: the library is read again when the panel is closed
                ui.loadingKey = "loading.reading";
                ui.upd = 1;
            }
            if (down & plat::BTN_MINUS) {
                const Game& g = ui.lib.games[ui.sel];
                if (ui.screen == SCR_GAME) {
                    if (ui.achView.empty()) ui.toast = TR("toast.nothing_relock");
                    else if (!g.achs[ui.achView[ui.achSel]].unlocked) ui.toast = TR("toast.still_locked");
                    else { ui.relockAch = ui.achView[ui.achSel]; ui.confirm = 1; }
                } else ui.confirm = ui.sel == 0 ? 3 : 2;
            } else if (down & plat::BTN_X) { ui.debug = true; ui.debugScroll = 0; }
            else if (down & plat::BTN_STICK) {
                setLook(ui, !ui.classic);
                ui.screen = SCR_LIBRARY;
                ui.toast = i18n::fmt("toast.look", {{"look", ui.classic ? TR("look.classic") : TR("look.new")}});
                if (!saveLook(ui)) ui.toast = TR("toast.theme_fail");
            } else if (ui.classic) {
                bool moved = false;
                if (ui.screen != SCR_GAME) {
                    int before = ui.sel;
                    if (down & plat::BTN_UP) ui.sel--;
                    if (down & plat::BTN_DOWN) ui.sel++;
                    if (down & plat::BTN_L) ui.sel -= LIST_ROWS;
                    if (down & plat::BTN_R) ui.sel += LIST_ROWS;
                    ui.sel = std::max(0, std::min(ui.sel, (int)ui.lib.games.size() - 1));
                    moved = ui.sel != before;
                    if (down & (plat::BTN_A | plat::BTN_RIGHT)) ui.screen = SCR_GAME;
                } else {
                    if (down & plat::BTN_UP) ui.achSel--;
                    if (down & plat::BTN_DOWN) ui.achSel++;
                    if (down & plat::BTN_L) ui.achSel -= CL_ACH_ROWS;
                    if (down & plat::BTN_R) ui.achSel += CL_ACH_ROWS;
                    if (down & (plat::BTN_B | plat::BTN_LEFT)) ui.screen = SCR_LIBRARY;
                }
                if (moved) { ui.achSel = ui.achScroll = 0; buildAchView(ui); }
            } else if (ui.screen == SCR_LIBRARY) {
                int n = (int)ui.order.size(), p = ui.gridPos;
                if ((down & plat::BTN_LEFT) && p > 0) p--;
                if ((down & plat::BTN_RIGHT) && p < n - 1) p++;
                if ((down & plat::BTN_UP) && p >= COLS) p -= COLS;
                if (down & plat::BTN_DOWN) {
                    if (p + COLS < n) p += COLS;
                    else if (p / COLS < (n - 1) / COLS) p = n - 1;   // last row is shorter: go to its last game
                }
                if (p != ui.gridPos) { ui.gridPos = p; ui.sel = ui.order[p]; }
                if (down & (plat::BTN_L | plat::BTN_R)) {
                    ui.sortMode = (ui.sortMode + ((down & plat::BTN_R) ? 1 : SORT_COUNT - 1)) % SORT_COUNT;
                    buildOrder(ui);
                    ui.gridScroll = 0;
                }
                if (down & plat::BTN_A) {
                    ui.screen = SCR_GAME;
                    ui.achFilter = FILT_ALL;
                    ui.achSel = ui.achScroll = 0;
                    buildAchView(ui);
                }
            } else {
                if (down & plat::BTN_UP) ui.achSel--;
                if (down & plat::BTN_DOWN) ui.achSel++;
                if (down & plat::BTN_LEFT) ui.achSel -= ACH_ROWS;
                if (down & plat::BTN_RIGHT) ui.achSel += ACH_ROWS;
                if (down & (plat::BTN_L | plat::BTN_R)) {
                    ui.achFilter = (ui.achFilter + ((down & plat::BTN_R) ? 1 : FILT_COUNT - 1)) % FILT_COUNT;
                    ui.achSel = ui.achScroll = 0;
                    buildAchView(ui);
                }
                if (down & plat::BTN_B) ui.screen = SCR_LIBRARY;
            }
            clampScroll(ui);
        }
        if (dirty) { drawAll(ui); dirty = false; }
        plat::sleepMs(16);
    }
    plat::exit();
    return 0;
}
