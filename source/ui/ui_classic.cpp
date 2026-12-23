// TrophyNX app UI: the classic look (the original layout: game list + details side by side).
#include "ui.h"

// ---------------------------------------------------------------- classic look (the original layout, kept as an option)
void classicHeader(UI& ui) {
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


void classicGameList(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    c.fillRound(LIST_X, LIST_Y - 4, LIST_W, ROW_H * LIST_ROWS + 8, 14, C_PANEL);
    c.setClip(LIST_X, LIST_Y - 4, LIST_W, ROW_H * LIST_ROWS + 8);
    addHit(ui, LIST_X, LIST_Y - 4, LIST_W, ROW_H * LIST_ROWS + 8, touch::HIT_SCROLL, touch::SCROLL_GAMES, ROW_H);
    for (int r = 0; r < LIST_ROWS; r++) {
        int gi = ui.listScroll + r;
        if (gi >= (int)lib.games.size()) break;
        const Game& g = lib.games[gi];
        int y = LIST_Y + r * ROW_H;
        bool selected = gi == ui.sel;
        addHit(ui, LIST_X, y, LIST_W, ROW_H, touch::HIT_GAME, gi);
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

void classicDetails(UI& ui) {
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
        uint32_t fc;
        if (unlockSource(g) == UnlockSource::Hook) status = unlockLabel(g, false, fc);   // instead of "play-time only"
        if (g.hook >= HookState::Ready) {
            uint32_t hc;
            status = hookLabel(g.hook, hc) + (status.empty() ? "" : "  \xC2\xB7  ") + status;   // first: the save status can be long
            if (g.hook == HookState::Stale) scol = hc;
        }
    }
    uint32_t pillCol;
    std::string pillText = ui.sel != 0 ? supportLabel(supportLevel(g), true, pillCol) : "";
    int pillW = pillText.empty() ? 0 : ui.font.measure(13, pillText) + 16;
    int sw = ui.font.draw(c, x, LIST_Y + 104, 16, status, scol, DET_W - 48 - (pillW ? pillW + 12 : 0));
    if (pillW) drawSupportPill(ui, x + sw + 12 + pillW, LIST_Y + 114, supportLevel(g), C_PANEL);
    c.fillRect(DET_X + 16, CL_ACH_Y - 8, DET_W - 32, 1, C_LINE);

    c.setClip(DET_X, CL_ACH_Y - 6, DET_W, CL_ACH_H * CL_ACH_ROWS + 6);
    addHit(ui, DET_X, CL_ACH_Y - 6, DET_W, CL_ACH_H * CL_ACH_ROWS + 6, touch::HIT_SCROLL, touch::SCROLL_CLASSIC_ACH, CL_ACH_H);
    for (int r = 0; r < CL_ACH_ROWS; r++) {
        int ai = ui.achScroll + r;
        if (ai >= (int)ui.achView.size()) break;
        const Achievement& a = g.achs[ui.achView[ai]];
        int y = CL_ACH_Y + r * CL_ACH_H;
        addHit(ui, DET_X, y, DET_W, CL_ACH_H, touch::HIT_ACH, ai);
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
        int sp = scoutPill(ui, a, 0, 0, C_PANEL, true);
        if (sp) sp += 10;
        int nw = ui.font.draw(c, tx, y + 12, 21, name, a.unlocked ? C_TEXT : 0xFFC4C8D2, DET_W - (tx - DET_X) - rightW - 70 - sp);
        if (sp) scoutPill(ui, a, tx + nw + 10, y + 14, C_PANEL);
        nw += sp;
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

void classicFooter(UI& ui) {
    Canvas& c = ui.cv;
    c.fillRect(0, 668, 1280, 1, C_LINE);
    int x = 28;
    if (ui.debug) { buttonHint(ui, x, 680, "B", TR("hint.close_debug")); return; }
    if (ui.upd || ui.cap || ui.pset || ui.scout || ui.confirm) return;   // they show their own buttons
    if (ui.popup) buttonHint(ui, x, 680, "A", TR("hint.close"));
    else if (ui.screen == SCR_GAME) {
        if (ui.sel != 0) buttonHint(ui, x, 680, "A", TR("hint.scout"));
        buttonHint(ui, x, 680, "B", TR("hint.back_games"));
    }
    else { buttonHint(ui, x, 680, "A", TR("hint.open")); buttonHint(ui, x, 680, "B", TR("hint.exit")); }   // first: the row can be too long
    buttonHint(ui, x, 680, "Y", TR("hint.rescan_saves"));
    if (ui.sel == 0 && !(ui.screen == SCR_GAME)) buttonHint(ui, x, 680, "ZR", TR("hint.compat"));
    if (ui.sel != 0) buttonHint(ui, x, 680, "ZR", TR("hint.captures"));
    buttonHint(ui, x, 680, "X", TR("hint.debug"));
    buttonHint(ui, x, 680, "-", (ui.screen == SCR_GAME) ? TR("hint.relock") : (ui.sel == 0 ? TR("hint.relock_all") : TR("hint.relock_game")));
    if (ui.screen != SCR_GAME) buttonHint(ui, x, 680, "ZL", TR("hint.update"));
    std::string v = "v" APP_VERSION;
    int vx = 1256 - ui.font.measure(16, v);
    if (x < vx) ui.font.draw(c, vx, 684, 16, v, C_DIM);   // the hints come first (long in some languages)
}
