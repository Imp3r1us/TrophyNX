// TrophyNX app UI: overlays: new unlocks, debug log, re-lock confirmation.
#include "ui.h"

void drawPopup(UI& ui) {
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


void drawDebug(UI& ui) {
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

void drawConfirm(UI& ui) {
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
