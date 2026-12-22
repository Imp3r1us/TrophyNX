// TrophyNX app UI: a game's page (new look) and the footer of the new look.
#include "ui.h"


void drawGamePage(UI& ui) {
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
        if (g.hook >= HookState::Ready) {
            uint32_t hc;
            std::string label = g.hook == HookState::Stale ? std::string(TR("game.stale_patch")) : hookLabel(g.hook, hc);
            status = label + (status.empty() ? "" : "  \xC2\xB7  ") + status;   // first: the save status can be long
            if (g.hook == HookState::Stale) scol = C_GOLD;
        }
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
    int nScout = 0;
    for (const Achievement& a : g.achs) nScout += a.scout;
    if (nScout) tabs.push_back(i18n::fmt("filter.scout", {{"n", std::to_string(nScout)}}));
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
    addHit(ui, ACH_X, ACH_Y - 6, ACH_W, ACH_H * ACH_ROWS + 12, touch::HIT_SCROLL, touch::SCROLL_ACH, ACH_H);
    for (int r = 0; r < ACH_ROWS; r++) {
        int vi = ui.achScroll + r;
        if (vi >= (int)ui.achView.size()) break;
        const Achievement& a = g.achs[ui.achView[vi]];
        int ry = ACH_Y + r * ACH_H;
        bool selr = vi == ui.achSel;
        addHit(ui, ACH_X, ry, ACH_W, ACH_H, touch::HIT_ACH, vi);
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
        int sp = scoutPill(ui, a, 0, 0, rowBg, true);
        if (sp) sp += 10;
        int nw = ui.font.draw(c, ax, ry + 9, 19, a.name, a.unlocked ? C_TEXT : 0xFFC4C8D2, aw - (a.isNew ? ui.font.measure(15, TR("ach.new")) + 26 : 0) - sp);
        if (sp) scoutPill(ui, a, ax + nw + 10, ry + 11, rowBg);
        nw += sp;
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

void drawFooter(UI& ui) {
    Canvas& c = ui.cv;
    c.fillRect(0, 668, 1280, 1, C_LINE);
    int x = 28;
    if (ui.debug) { buttonHint(ui, x, 680, "B", TR("hint.close_debug")); buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    if (ui.upd || ui.cap || ui.pset || ui.scout) { buttonHint(ui, x, 680, "+", TR("hint.exit")); return; }
    bool game = ui.screen == SCR_GAME;
    if (ui.popup) buttonHint(ui, x, 680, "A", TR("hint.close"));
    else if (game) {
        if (ui.sel != 0) buttonHint(ui, x, 680, "A", TR("hint.scout"));
        buttonHint(ui, x, 680, "B", TR("hint.back")); buttonHint(ui, x, 680, "L/R", TR("hint.filter")); }
    else if (ui.sortMode == SORT_SCOUT) { buttonHint(ui, x, 680, "A", TR("hint.scout")); buttonHint(ui, x, 680, "L/R", TR("hint.sort")); }
    else { buttonHint(ui, x, 680, "A", TR("hint.open")); buttonHint(ui, x, 680, "L/R", TR("hint.sort")); }
    buttonHint(ui, x, 680, "Y", TR("hint.rescan"));
    if (ui.sel != 0) buttonHint(ui, x, 680, "ZR", TR("hint.captures"));
    else if (!game) buttonHint(ui, x, 680, "ZR", TR("hint.compat"));
    buttonHint(ui, x, 680, "X", TR("hint.debug"));
    buttonHint(ui, x, 680, "-", game ? TR("hint.relock") : (ui.sel == 0 ? TR("hint.relock_all") : TR("hint.relock_game")));
    if (!game) buttonHint(ui, x, 680, "ZL", TR("hint.update"));   // works here too, but there is no room to say so
    buttonHint(ui, x, 680, "+", TR("hint.exit"));
    std::string v = "v" APP_VERSION;
    int vx = 1256 - ui.font.measure(16, v);
    if (x < vx) ui.font.draw(c, vx, 684, 16, v, C_DIM);   // the hints come first (long in some languages)
}
