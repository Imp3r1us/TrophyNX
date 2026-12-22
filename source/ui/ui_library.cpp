// TrophyNX app UI: the library grid (new look).
#include "ui.h"

static const char* TIER_KEYS[4] = {"tier.bronze", "tier.silver", "tier.gold", "tier.platinum"};
static const char* SORT_KEYS[SORT_COUNT] = {"sort.featured", "sort.recent", "sort.progress", "sort.playtime", "sort.name", "sort.scout"};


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

void drawLibrary(UI& ui) {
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
    const bool scoutTab = ui.sortMode == SORT_SCOUT;
    if (scoutTab) {
        int hooked = 0;
        for (const Game& g : lib.games) hooked += g.hook == HookState::Installed || g.hook == HookState::Stale;
        st = i18n::plural("scout.hooked", hooked);
    }
    ui.font.draw(c, 1256 - ui.font.measure(16, st), 216, 16, st, C_SUB);

    int n = (int)ui.order.size();
    addHit(ui, 0, GRID_Y - GAP_Y / 2, 1280, GRID_ROWS * (CARD_H + GAP_Y), touch::HIT_SCROLL, touch::SCROLL_GRID, CARD_H + GAP_Y);
    for (int r = 0; r < GRID_ROWS; r++) for (int col = 0; col < COLS; col++) {
        int p = (ui.gridScroll + r) * COLS + col;
        if (p >= n) break;
        int gi = ui.order[p];
        const Game& g = lib.games[gi];
        int x = GRID_X + col * (CARD_W + GAP_X), y = GRID_Y + r * (CARD_H + GAP_Y);
        bool selected = p == ui.gridPos;
        addHit(ui, x - GAP_X / 2, y - GAP_Y / 2, CARD_W + GAP_X, CARD_H + GAP_Y, touch::HIT_GRID, p);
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
        if (g.hook >= HookState::Ready) {   // has a Scout hook
            uint32_t hc;
            hookLabel(g.hook, hc);
            float bx = ix + 3, by = iy + ICON - 3;
            c.fillCircle(bx, by, 12, selected ? C_PANEL_HI : C_PANEL);
            c.fillCircle(bx, by, 9.5f, hc);
            ui.font.draw(c, (int)bx - ui.font.measure(13, "S") / 2, (int)by - 9, 13, "S", C_BG);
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
        uint32_t subCol = C_SUB;
        if (scoutTab && gi != 0) sub = scoutSummary(g, subCol);
        int pill = gi == 0 || scoutTab ? 0 : drawSupportPill(ui, tx + tw, y + 47, supportLevel(g), selected ? C_PANEL_HI : C_PANEL);
        ui.font.draw(c, tx, y + 38, 15, sub, subCol, tw - (pill ? pill + 8 : 0));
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
