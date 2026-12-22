// TrophyNX app UI: the Overview and Settings sections of the new look.
#include "ui.h"
#include "overlay_data.h"

static const char* TIER_KEYS[4] = {"tier.bronze", "tier.silver", "tier.gold", "tier.platinum"};

static const std::string DOT = " \xC2\xB7 ";

// ---------------------------------------------------------------- overview
OverviewItems overviewItems(const UI& ui) {
    const std::vector<Game>& g = ui.lib.games;
    OverviewItems it;
    for (int i = 1; i < (int)g.size(); i++) {
        it.recent.push_back(i);
        const int p = percent(g[i].unlocked, (int)g[i].achs.size());
        if (p >= 70 && p < 100) it.almost.push_back(i);
    }
    const auto last = [&](int a, int b) { return g[a].stats.lastPlayed != g[b].stats.lastPlayed ? g[a].stats.lastPlayed > g[b].stats.lastPlayed : a < b; };
    const auto near = [&](int a, int b) { return (double)g[a].unlocked / g[a].achs.size() > (double)g[b].unlocked / g[b].achs.size(); };
    const size_t r = std::min<size_t>(COLS, it.recent.size()), m = std::min<size_t>(2, it.almost.size());
    std::partial_sort(it.recent.begin(), it.recent.begin() + r, it.recent.end(), last);
    std::partial_sort(it.almost.begin(), it.almost.begin() + m, it.almost.end(), near);
    it.recent.resize(r);
    it.almost.resize(m);
    return it;
}

/// The best medal of the whole-library set: what the player is called.
static std::string collectorTitle(const Game& all) {
    const Achievement* best = nullptr;
    for (const Achievement& a : all.achs) if (a.unlocked && (!best || a.points > best->points)) best = &a;
    return best ? best->name : "";
}

// The games first (the ones played last), then the figures, the latest unlocks and what is almost finished.
void drawOverview(UI& ui) {
    Canvas& c = ui.cv;
    const Library& lib = ui.lib;
    uint64_t ns = 0;
    int played = 0, completed = 0;
    for (size_t i = 1; i < lib.games.size(); i++) {
        ns += lib.games[i].stats.playtimeNs;
        played += lib.games[i].stats.launches > 0;
        completed += isComplete(lib.games[i]);
    }
    const OverviewItems it = overviewItems(ui);
    ui.ovSel = std::max(0, std::min(ui.ovSel, it.count() - 1));
    screenTitle(ui, TR("overview"), i18n::fmt("game.overview_meta", {{"played", std::to_string(played)}, {"time", fmtHours(ns)}, {"completed", std::to_string(completed)}}));
    const std::string title = collectorTitle(lib.games[0]);
    if (!title.empty()) {
        const int tw = std::min(320, ui.font.measure(theme::T_SMALL, title, SEMIBOLD)), x = CONTENT_X + CONTENT_W - tw - 36;
        c.fillRound(x, 44, tw + 36, 40, 20, theme::SURFACE);
        c.strokeRound(x, 44, tw + 36, 40, 20, 1, theme::BORDER_STRONG);
        text(ui, x + 18, 70, theme::T_SMALL, title, theme::GOLD, SEMIBOLD, tw + 2);
    }
    const int cardsY = 116;
    for (int i = 0; i < (int)it.recent.size(); i++) {
        const int x = CONTENT_X + i * CARD_PITCH;
        drawCard(ui, it.recent[i], x, cardsY, i == ui.ovSel);
        addHit(ui, x, cardsY, CARD_W, CARD_H, touch::HIT_OPTION, i);
    }
    if (it.recent.empty()) {
        textCenter(ui, CONTENT_X + CONTENT_W / 2, cardsY + 84, theme::T_SECTION, TR("library.empty"), theme::TEXT, SEMIBOLD);
        textCenter(ui, CONTENT_X + CONTENT_W / 2, cardsY + 116, theme::T_SMALL, TR("library.empty_help"), theme::TEXT2);
    }
    auto panel = [&](int x, int y, int w, int h) {
        c.fillRound(x, y, w, h, theme::R_CARD, theme::SURFACE);
        c.strokeRound(x, y, w, h, theme::R_CARD, 1, theme::BORDER);
    };
    // figures: a number and what it counts, side by side
    const std::string big[3] = {fmtInt(lib.totalPoints), fmtInt(lib.totalUnlocked) + " / " + fmtInt(lib.totalCount), fmtHours(ns)};
    const std::string small[3] = {TR("profile.points"), TR("overview.unlocked"), TR("overview.time")};
    const int sw = (CONTENT_W - 2 * 16) / 3, sy = 318, sh = 62;
    for (int i = 0; i < 3; i++) {
        const int x = CONTENT_X + i * (sw + 16);
        panel(x, sy, sw, sh);
        const int bw = text(ui, x + 20, sy + 41, theme::T_LOGO, big[i], theme::GOLD, BOLD);
        text(ui, x + 32 + bw, sy + 39, theme::T_SMALL, small[i], theme::TEXT2, REGULAR, sw - 44 - bw);
    }
    // latest unlocks
    const int y = 396, h = 240, lw = 560;
    panel(CONTENT_X, y, lw, h);
    text(ui, CONTENT_X + 24, y + 38, theme::T_SECTION, TR("profile.latest"), theme::TEXT, SEMIBOLD);
    struct Unlock { uint64_t t; const Game* g; const Achievement* a; };
    std::vector<Unlock> rec;
    for (const Game& g : lib.games) for (const Achievement& a : g.achs) if (a.unlocked && a.unlockTime) rec.push_back({a.unlockTime, &g, &a});
    const size_t shown = std::min<size_t>(3, rec.size());
    std::partial_sort(rec.begin(), rec.begin() + shown, rec.end(), [](const Unlock& a, const Unlock& b) { return a.t > b.t; });
    if (!shown) text(ui, CONTENT_X + 24, y + 82, theme::T_SMALL, TR("profile.nothing"), theme::TEXT2, REGULAR, lw - 48);
    for (size_t i = 0; i < shown; i++) {
        const int ry = y + 52 + (int)i * 60, tx = CONTENT_X + 80, tier = tierOf(*rec[i].a);
        if (i) c.fillRect(CONTENT_X + 24, ry, lw - 48, 1, theme::BORDER);
        c.fillCircle(CONTENT_X + 44, ry + 30, 19, mixColor(theme::SURFACE, theme::MEDALS[tier], 0.2f));
        drawTrophy(c, CONTENT_X + 44, ry + 32, 20, theme::MEDALS[tier]);
        const int dw = textRight(ui, CONTENT_X + lw - 24, ry + 36, theme::T_SMALL, fmtAgo(rec[i].t), theme::TEXT2);
        const int tw = CONTENT_X + lw - 24 - dw - 16 - tx;
        text(ui, tx, ry + 26, theme::T_BODY, rec[i].a->name, theme::TEXT, SEMIBOLD, tw);
        const std::string from = rec[i].g == &lib.games[0] ? std::string(TR("overview")) : rec[i].g->name;
        text(ui, tx, ry + 49, theme::T_SMALL, std::string(TR(TIER_KEYS[tier])) + DOT + from, theme::TEXT2, REGULAR, tw);
    }
    // games almost finished, then the achievements that count for the whole library
    const int rx = CONTENT_X + lw + 16, rw = CONTENT_W - lw - 16;
    panel(rx, y, rw, h);
    text(ui, rx + 24, y + 38, theme::T_SECTION, TR("overview.almost"), theme::TEXT, SEMIBOLD, rw - 48);
    int ry = y + 52;
    if (it.almost.empty()) { text(ui, rx + 24, ry + 28, theme::T_SMALL, TR("overview.almost_none"), theme::TEXT2, REGULAR, rw - 48); ry += 60; }
    for (int i = (int)it.recent.size(); i < it.count(); i++, ry += 60) {
        const int k = i - (int)it.recent.size();
        const Game& g = lib.games[k < (int)it.almost.size() ? it.almost[k] : 0];
        const uint32_t col = isComplete(g) ? theme::PLATINUM : theme::GOLD;
        if (i == ui.ovSel) {
            c.fillRound(rx + 10, ry + 1, rw - 20, 58, theme::R_TILE, theme::RAISED);
            c.strokeRound(rx + 10, ry + 1, rw - 20, 58, theme::R_TILE, theme::FOCUS, ui.railFocus ? theme::BORDER_STRONG : theme::GOLD);
        }
        const int vw = textRight(ui, rx + rw - 24, ry + 29, theme::T_SMALL, fmtInt(g.unlocked) + " / " + fmtInt((long long)g.achs.size()), theme::TEXT2);
        text(ui, rx + 24, ry + 29, theme::T_SMALL, k < (int)it.almost.size() ? g.name : std::string(TR("overview.library_set")), theme::TEXT, SEMIBOLD, rw - 64 - vw);
        bar(c, rx + 24, ry + 41, rw - 48, theme::BAR_H, g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size(), col);
        addHit(ui, rx, ry, rw, 60, touch::HIT_OPTION, i);
    }
}

// ---------------------------------------------------------------- settings
enum Row { ROW_LOOK, ROW_POPUPS, ROW_RESCAN, ROW_CAPTURES, ROW_COMPAT, ROW_UPDATE, ROW_DEBUG, ROW_RELOCK, ROW_ABOUT, ROW_COUNT };
struct RowDef { const char* group; const char* label; const char* help; };   // group: heading above the row
static const RowDef ROWS[ROW_COUNT] = {
    {"settings.appearance", "settings.look", "settings.look_help"},
    {nullptr, "settings.popups", "settings.popups_help"},
    {"settings.library", "hint.rescan_saves", "settings.rescan_help"},
    {nullptr, "hint.captures", nullptr},
    {nullptr, "hint.compat", "settings.compat_help"},
    {"settings.tools", "settings.update", "settings.update_help"},
    {nullptr, "settings.debug", "settings.debug_help"},
    {nullptr, "settings.relock_all", "confirm.note"},
    {"settings.about", "TrophyNX", nullptr},
};
static const int ROW_H64 = 64, GROUP_H = 44, SET_Y = 112;

int settingsCount(UI&) { return ROW_COUNT; }

void settingsActivate(UI& ui) {
    switch (ui.setSel) {
        case ROW_LOOK: actToggleLook(ui); break;
        case ROW_POPUPS: openPopupSettings(ui); break;
        case ROW_RESCAN: actRescan(ui); break;
        case ROW_CAPTURES: if (ui.sel > 0) openCaptures(ui); break;
        case ROW_COMPAT: actCompatScan(ui); break;
        case ROW_UPDATE: actCheckUpdate(ui); break;
        case ROW_DEBUG:   // the library's own log; a game's is on its page
            ui.sel = 0;
            ui.debug = true;
            ui.debugScroll = 0;
            break;
        case ROW_RELOCK: actConfirm(ui, CONFIRM_ALL); break;
        default: break;
    }
}

void drawSettings(UI& ui) {
    Canvas& c = ui.cv;
    screenTitle(ui, TR("chip.settings"), "");
    int ys[ROW_COUNT], total = 0;
    for (int i = 0; i < ROW_COUNT; i++) {
        if (ROWS[i].group) total += GROUP_H;
        ys[i] = total;
        total += ROW_H64;
    }
    const int view = FOOTER_Y - SET_Y;
    const int top = ys[ui.setSel] - (ROWS[ui.setSel].group ? GROUP_H : 8), bottom = ys[ui.setSel] + ROW_H64 + 8;
    if (top < ui.setScroll) ui.setScroll = top;
    if (bottom > ui.setScroll + view) ui.setScroll = bottom - view;
    ui.setScroll = std::max(0, std::min(ui.setScroll, total + 8 - view));
    c.setClip(RAIL_W, SET_Y, 1280 - RAIL_W, view);
    for (int i = 0; i < ROW_COUNT; i++) {
        const int y = SET_Y + ys[i] - ui.setScroll;
        if (ROWS[i].group) text(ui, CONTENT_X, y - 12, theme::T_BODY, TR(ROWS[i].group), theme::TEXT2, SEMIBOLD);
        if (y >= FOOTER_Y || y + ROW_H64 <= SET_Y) continue;
        const bool sel = i == ui.setSel, danger = i == ROW_RELOCK;
        c.fillRound(CONTENT_X, y, CONTENT_W, ROW_H64 - 6, theme::R_TILE, sel ? theme::RAISED : theme::SURFACE);
        if (sel) c.strokeRound(CONTENT_X, y, CONTENT_W, ROW_H64 - 6, theme::R_TILE, theme::FOCUS, ui.railFocus ? theme::BORDER_STRONG : theme::GOLD);
        std::string value, help = ROWS[i].help ? TR(ROWS[i].help) : "";
        if (i == ROW_LOOK) value = ui.classic ? TR("look.classic") : TR("look.new");
        if (i == ROW_POPUPS) value = TR("lang.name");
        if (i == ROW_CAPTURES) help = ui.sel > 0 ? ui.lib.games[ui.sel].name : TR("library.empty");
        uint32_t col = theme::TEXT2;
        if (i == ROW_ABOUT) { value = "v" APP_VERSION; help = overviewStatus(ui.lib, col); }
        const int vw = value.empty() ? 0 : textRight(ui, CONTENT_X + CONTENT_W - 24, y + 36, theme::T_SMALL, value, theme::GOLD, SEMIBOLD);
        text(ui, CONTENT_X + 24, y + 26, theme::T_BODY, ROWS[i].label == ROWS[ROW_ABOUT].label ? ROWS[i].label : TR(ROWS[i].label), danger ? theme::DANGER : theme::TEXT, SEMIBOLD);
        text(ui, CONTENT_X + 24, y + 48, theme::T_SMALL, help, theme::TEXT2, REGULAR, CONTENT_W - 48 - (vw ? vw + 24 : 0));
        const int t = std::max(y, SET_Y);
        addHit(ui, CONTENT_X, t, CONTENT_W, std::min(y + ROW_H64, FOOTER_Y) - t, touch::HIT_OPTION, i);
    }
    c.resetClip();
}
