// TrophyNX app UI: shared helpers (formatting, icons, small drawings, grid order, look, header, tabs, statuses).
#include "ui.h"
#include "patchcheck.h"

// 0 bronze .. 3 platinum: the definition's "tier" if it has one, else from the points (same as popupTierFor and ov::tierFor)
int tierOf(const Achievement& a) {
    if (a.tier == "bronze") return 0;
    if (a.tier == "silver") return 1;
    if (a.tier == "gold") return 2;
    if (a.tier == "platinum") return 3;
    if (a.points <= 10) return 0;
    if (a.points <= 25) return 1;
    if (a.points <= 50) return 2;
    return 3;
}
uint32_t tierColor(const Achievement& a) { return TIER_COLORS[tierOf(a)]; }

uint32_t mixColor(uint32_t a, uint32_t b, float t) {   // t = 0 -> a, 1 -> b (opaque result)
    auto ch = [&](int s) { return (uint32_t)(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t + 0.5f) << s; };
    return 0xFF000000u | ch(16) | ch(8) | ch(0);
}

std::string fmtInt(long long v) {
    std::string s = std::to_string(v), out;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; i--) {
        out.insert(out.begin(), s[i]);
        if (++n % 3 == 0 && i > 0 && s[i - 1] != '-') out.insert(0, TR("fmt.thousands"));
    }
    return out;
}

std::string fmtNum(double v) {
    if (fabs(v - llround(v)) < 0.05) return fmtInt(llround(v));
    char b[32];
    snprintf(b, sizeof(b), "%.1f", v);
    return b;
}

static const char* MONTH_KEYS[12] = {"date.month.1", "date.month.2", "date.month.3", "date.month.4", "date.month.5", "date.month.6",
                                     "date.month.7", "date.month.8", "date.month.9", "date.month.10", "date.month.11", "date.month.12"};

std::string fmtDate(uint64_t t) {
    if (!t) return "";
    time_t tt = (time_t)t;
    struct tm* tmv = gmtime(&tt);
    if (!tmv) return "";
    char d[8];
    snprintf(d, sizeof(d), "%02d", tmv->tm_mday);
    return i18n::fmt("date.format", {{"day", d}, {"month", TR(MONTH_KEYS[tmv->tm_mon % 12])}, {"year", std::to_string(1900 + tmv->tm_year)}});
}

std::string fmtDateShort(uint64_t t) {
    time_t tt = (time_t)t, now = (time_t)plat::now();
    struct tm* p = t ? gmtime(&tt) : nullptr;
    if (!p) return "";
    const struct tm d = *p;
    p = gmtime(&now);
    std::string s = i18n::fmt("date.short", {{"day", std::to_string(d.tm_mday)}, {"month", TR(MONTH_KEYS[d.tm_mon % 12])}});
    return p && p->tm_year == d.tm_year ? s : s + " " + std::to_string(1900 + d.tm_year);
}

int percent(int done, int total) {
    if (total <= 0) return 0;
    if (done >= total) return 100;
    return std::min(99, (int)lround(100.0 * done / total));
}
std::string fmtPercent(int pct) { return i18n::fmt("fmt.percent", {{"n", std::to_string(pct)}}); }

void viewChanged(UI& ui) {
    ui.viewGen++;
    ui.cards.assign(ui.lib.games.size(), CardText());
}

// ---------------------------------------------------------------- drawing helpers
void drawTrophy(Canvas& c, float cx, float cy, float s, uint32_t col) {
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

void drawLock(Canvas& c, float cx, float cy, float s, uint32_t col) {
    c.ring(cx, cy - s * 0.12f, s * 0.22f, s * 0.08f, col);
    c.fillRound(cx - s * 0.3f, cy - s * 0.08f, s * 0.6f, s * 0.46f, s * 0.08f, col);
}

void drawCheck(Canvas& c, float cx, float cy, float s, uint32_t col) {
    c.line(cx - s * 0.28f, cy + s * 0.02f, cx - s * 0.08f, cy + s * 0.22f, s * 0.12f, col);
    c.line(cx - s * 0.08f, cy + s * 0.22f, cx + s * 0.3f, cy - s * 0.2f, s * 0.12f, col);
}

void progressBar(Canvas& c, int x, int y, int w, int h, double frac, uint32_t col) {
    frac = std::max(0.0, std::min(1.0, frac));
    c.fillRound((float)x, (float)y, (float)w, (float)h, h / 2.0f, C_TRACK);
    if (frac > 0) c.fillRound((float)x, (float)y, std::max((float)h, (float)(w * frac)), (float)h, h / 2.0f, col);
}

void buttonHint(UI& ui, int& x, int y, const char* btn, const char* label) {
    Canvas& c = ui.cv;
    int tw = ui.font.measure(15, btn);
    int bw = std::max(26, tw + 14);   // round for one letter, a pill for "ZR", "L/R"...
    c.fillRound((float)x, (float)y, (float)bw, 26.f, 13.f, C_TEXT);
    ui.font.draw(c, x + bw / 2 - tw / 2, y + 4, 15, btn, C_BG);
    int x0 = x;
    x += bw + 6;
    x += ui.font.draw(c, x, y + 2, 19, label, C_SUB) + 26;
    if (!strcmp(btn, "L/R")) {   // two halves: the pill's left half is L, the rest R
        addHit(ui, x0 - 8, y - 10, bw / 2 + 8, 46, touch::HIT_BUTTON, plat::BTN_L);
        addHit(ui, x0 + bw / 2, y - 10, x - 18 - x0 - bw / 2, 46, touch::HIT_BUTTON, plat::BTN_R);
    } else if (uint32_t b = hintButton(btn)) addHit(ui, x0 - 8, y - 10, x - 18 - x0 + 8, 46, touch::HIT_BUTTON, b);
}

uint32_t hintButton(const char* btn) {
    static const struct { const char* name; uint32_t mask; } names[] = {
        {"A", plat::BTN_A}, {"B", plat::BTN_B}, {"X", plat::BTN_X}, {"Y", plat::BTN_Y},
        {"-", plat::BTN_MINUS}, {"L", plat::BTN_L}, {"R", plat::BTN_R}, {"ZL", plat::BTN_ZL}, {"ZR", plat::BTN_ZR},
        {"L/R", plat::BTN_R}, {"LS", plat::BTN_STICK}, {"RS", plat::BTN_RSTICK}};
    for (const auto& n : names) if (!strcmp(btn, n.name)) return n.mask;
    return 0;
}

void addHit(UI& ui, int x, int y, int w, int h, int kind, int value, int step) {
    if (w <= 0 || h <= 0) return;
    touch::Hit hit;
    hit.x = x; hit.y = y; hit.w = w; hit.h = h;
    hit.kind = kind; hit.value = value; hit.step = step;
    ui.hits.push_back(hit);
}

void modalHits(UI& ui) {
    ui.hits.clear();
    addHit(ui, 0, 0, 1280, 720, touch::HIT_BLOCK, 0);
}

// Clockwise arc from 12 o'clock covering `frac` of a ring, with round ends.
void progressRing(Canvas& c, float cx, float cy, float r, float thick, double frac, uint32_t col) {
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

std::string fmtHours(uint64_t ns) {
    double h = ns / 3.6e12;
    if (h < 1) return i18n::fmt("fmt.minutes", {{"n", std::to_string((int)(ns / 6e10))}});
    if (h < 10) return i18n::fmt("fmt.hours", {{"n", fmtNum(floor(h * 10) / 10)}});
    return i18n::fmt("fmt.hours", {{"n", fmtInt((long long)h)}});
}


// The JPEG is read from the console the first time it is shown (most names come from the cache at start).
static const std::vector<uint8_t>& iconOf(UI& ui, int gi) {
    Game& g = ui.lib.games[gi];
    if (g.iconJpeg.empty() && g.id) plat::gameIcon(g.id, g.iconJpeg);
    return g.iconJpeg;
}

const Image* gameIcon(UI& ui, int gi) {
    if (gi <= 0) return nullptr;
    if ((int)ui.icons.size() != (int)ui.lib.games.size()) {
        ui.icons.assign(ui.lib.games.size(), Image());
        ui.iconTried.assign(ui.lib.games.size(), false);
    }
    if (!ui.iconTried[gi]) {
        ui.iconTried[gi] = true;
        decodeIcon(iconOf(ui, gi), ui.iconSize, ui.icons[gi]);
    }
    return ui.icons[gi].valid() ? &ui.icons[gi] : nullptr;
}

// Large icon of the game page (one at a time) and its average colour, used to tint the page header.
const Image* heroIcon(UI& ui, int gi) {
    if (gi <= 0) return nullptr;
    if (ui.heroGi != gi) {
        ui.heroGi = gi;
        ui.heroIcon = Image();
        ui.heroTint = 0;
        if (decodeIcon(iconOf(ui, gi), 136, ui.heroIcon)) {
            uint64_t r = 0, g = 0, b = 0;
            for (uint32_t p : ui.heroIcon.px) { r += p & 255; g += (p >> 8) & 255; b += (p >> 16) & 255; }
            uint64_t n = ui.heroIcon.px.size();
            ui.heroTint = 0xFF000000u | (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n);
        }
    }
    return ui.heroIcon.valid() ? &ui.heroIcon : nullptr;
}

void drawIconTile(UI& ui, int gi, int x, int y, int size, const Image* img) {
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

void addTiers(TierCount& t, const Game& g) {
    for (const Achievement& a : g.achs) {
        int k = tierOf(a);
        t.all[k]++;
        if (a.unlocked) t.got[k]++;
    }
}

bool isComplete(const Game& g) { return !g.achs.empty() && g.unlocked == (int)g.achs.size(); }

// ---------------------------------------------------------------- lists
// Grid order for the current sort (the Overview has its own section); keeps the selected game selected.
void buildOrder(UI& ui) {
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
        case SORT_SCOUT:   // what needs doing first: out of date, not installed, then the installed ones
            std::stable_sort(o.begin(), o.end(), [&](int a, int b) {
                static const int RANK[] = {4, 3, 1, 2, 0};   // HookState order
                return RANK[(int)lib.games[a].hook] < RANK[(int)lib.games[b].hook];
            });
            break;
        default: break;   // featured: the library's own order (games with a set first, then recently played)
    }
    ui.gridPos = 0;
    for (size_t i = 0; i < o.size(); i++) if (o[i] == ui.sel) ui.gridPos = (int)i;
    ui.scrollStart = 0;
    viewChanged(ui);
}

// Achievements of the selected game shown with the current filter (unlocked: most recent first).
void buildAchView(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.achView.clear();
    for (int i = 0; i < (int)g.achs.size(); i++) {
        if (ui.achFilter == FILT_SCOUT) { if (g.achs[i].scout) ui.achView.push_back(i); continue; }
        if (ui.achFilter == FILT_ALL || (ui.achFilter == FILT_UNLOCKED) == g.achs[i].unlocked) ui.achView.push_back(i);
    }
    if (ui.achFilter == FILT_UNLOCKED)
        std::stable_sort(ui.achView.begin(), ui.achView.end(), [&](int a, int b) { return g.achs[a].unlockTime > g.achs[b].unlockTime; });
}

// ---------------------------------------------------------------- look (theme)
static std::string themePath() { return plat::dataDir() + "/theme.txt"; }

void setLook(UI& ui, bool classic) {
    ui.classic = classic;
    ui.iconSize = classic ? 56 : 68;
    ui.icons.clear();   // decoded again at the new size
    ui.achFilter = FILT_ALL;   // the classic look has no filters
    ui.achSel = ui.achScroll = 0;
    buildAchView(ui);
    buildOrder(ui);     // new look: put the grid cursor on the selected game
}

void loadLook(UI& ui) {
    std::vector<uint8_t> d;
    bool classic = readFile(themePath(), d) && std::string(d.begin(), d.end()).find("classic") == 0;
    setLook(ui, classic);
}

bool saveLook(UI& ui) {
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
    addHit(ui, x - 4, y - 10, w + 8, 48, touch::HIT_BUTTON, hintButton(btn));
    return w;
}

void themeChip(UI& ui, int x, int y) {
    int w = chip(ui, x, y, "LS", ui.classic ? TR("look.new") : TR("look.classic"));
    chip(ui, x + w + 10, y, "RS", TR("chip.settings"));
}

// ---------------------------------------------------------------- screens
void drawHeader(UI& ui) {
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
void drawTabs(UI& ui, int x, int y, const std::vector<std::string>& tabs, int sel) {
    Canvas& c = ui.cv;
    auto shoulder = [&](const char* t) {
        int tw = ui.font.measure(14, t);
        c.fillRound(x, y + 6, 30, 22, 7, C_LINE);
        ui.font.draw(c, x + 15 - tw / 2, y + 8, 14, t, C_SUB);
        addHit(ui, x - 6, y - 4, 42, 42, touch::HIT_BUTTON, hintButton(t));
        x += 40;
    };
    shoulder("L");
    for (size_t i = 0; i < tabs.size(); i++) {
        int tw = ui.font.measure(17, tabs[i]), w = tw + 32;
        bool on = (int)i == sel;
        if (on) c.fillRound(x, y, w, 34, 17, C_GOLD);
        ui.font.draw(c, x + 16, y + 6, 17, tabs[i], on ? C_BG : C_SUB);
        addHit(ui, x, y - 4, w + 4, 42, touch::HIT_TAB, (int)i);
        x += w + 4;
    }
    x += 6;
    shoulder("R");
}

// Status line under the game name (also in the classic look).
std::string overviewStatus(const Library& lib, uint32_t& scol) {
    if (!lib.loadErrors.empty()) { scol = C_RED; return TR("status.errors"); }
    scol = lib.liveTone > 0 ? C_GREEN : lib.liveTone < 0 ? C_RED : C_SUB;
    return i18n::fmt("status.live", {{"status", lib.liveStatus}});
}

std::string gameStatus(const Game& g, uint32_t& scol) {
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
const char* supportLabel(SupportLevel lv, bool shortForm, uint32_t& col) {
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
std::string supportDetails(const Game& g, SupportLevel lv) {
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
int drawSupportPill(UI& ui, int right, int cy, SupportLevel lv, uint32_t bg) {
    uint32_t col;
    std::string s = supportLabel(lv, true, col);
    if (s.empty()) return 0;
    int w = ui.font.measure(13, s) + 16;
    ui.cv.fillRound(right - w, cy - 10, w, 20, 10, mixColor(bg, col, 0.2f));
    ui.font.draw(ui.cv, right - w + 8, cy - 9, 13, s, col);
    return w;
}
