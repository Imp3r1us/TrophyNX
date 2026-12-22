// TrophyNX app UI: overlays: new unlocks, debug log, re-lock confirmation, save sharing.
#include "ui.h"
#include "overlay_data.h"

void drawPopup(UI& ui) {
    Canvas& c = ui.cv;
    Library& lib = ui.lib;
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    modalHits(ui);
    addHit(ui, 0, 0, 1280, 660, touch::HIT_BUTTON, plat::BTN_A);   // a tap anywhere closes it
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
    modalHits(ui);
    addHit(ui, x, y, w, h, touch::HIT_SCROLL, touch::SCROLL_DEBUG, 24);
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

// Cancel on the left, the action on the right; confirmInput() gives the focus to Cancel when something would be lost.
void drawConfirm(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    const bool quit = ui.confirm == CONFIRM_QUIT;
    const uint32_t accent = quit ? theme::GOLD : theme::DANGER;
    std::string title, line1, line2 = quit ? "" : TR("confirm.note");
    if (quit) { title = TR("confirm.quit"); line1 = TR("confirm.quit_line"); }
    else if (ui.confirm == CONFIRM_ACH) {
        title = TR("confirm.single");
        line1 = g.achs[ui.relockAch].name + "  (" + (ui.sel == 0 ? std::string(TR("overview")) : g.name) + ")";
    } else if (ui.confirm == CONFIRM_GAME) {
        title = TR("confirm.game");
        line1 = i18n::fmt("confirm.game_line", {{"name", g.name}, {"n", std::to_string(g.unlocked)}});
    } else {
        title = TR("confirm.all");
        line1 = i18n::fmt("confirm.all_line", {{"n", std::to_string(ui.lib.totalUnlocked)}});
    }
    const std::vector<std::string> note = ov::wrap(line2, 696, [&](const std::string& t) { return ui.font.measure(theme::T_SMALL, t); }, 3);
    int x, y;
    const int w = 760, h = 210 + (quit ? 0 : 12 + (int)note.size() * 26);
    modalFrame(ui, w, h, accent, x, y);
    text(ui, x + 32, y + 56, theme::T_SECTION, title, theme::TEXT, SEMIBOLD, w - 64);
    text(ui, x + 32, y + 94, theme::T_SMALL, line1, quit ? theme::TEXT2 : theme::TEXT, REGULAR, w - 64);
    if (!quit) for (size_t i = 0; i < note.size(); i++) text(ui, x + 32, y + 128 + (int)i * 26, theme::T_SMALL, note[i], theme::TEXT2);
    const std::string labels[2] = {TR("hint.cancel"), quit ? TR("hint.exit") : TR("hint.relock")};
    int bx = x + 32;
    for (int i = 0; i < 2; i++) {
        const bool sel = ui.confirmSel == i;
        const int by = y + h - 80, bw = ui.font.measure(theme::T_BODY, labels[i], SEMIBOLD) + 60;
        const uint32_t bg = i == 1 && sel ? accent : theme::RAISED;
        c.fillRound(bx, by, bw, 48, 24, bg);
        if (sel) c.strokeRound(bx - 5, by - 5, bw + 10, 58, 29, theme::FOCUS, i ? accent : theme::GOLD);
        text(ui, bx + 30, by + 31, theme::T_BODY, labels[i], i == 0 ? theme::TEXT : sel ? theme::GOLD_TEXT : accent, SEMIBOLD);
        addHit(ui, bx - 6, by - 6, bw + 12, 60, touch::HIT_CHOICE, i);
        bx += bw + 24;
    }
}

// Text wrapped to the width (never cut with "..."): returns the y below it.
static int drawWrapped(UI& ui, int x, int y, int px, const std::string& text, uint32_t color, int w, int lineH, size_t maxLines) {
    for (const std::string& line : ov::wrap(text, w, [&](const std::string& s) { return ui.font.measure(px, s); }, maxLines)) {
        ui.font.draw(ui.cv, x, y, px, line, color);
        y += lineH;
    }
    return y;
}

bool shareTooBig(const ScanGame& g) { return g.bytes > SHARE_BATCH_BYTES; }

void openShareList(UI& ui, const ScanSummary& sum) {
    ui.shareSum = sum;
    ui.shareSel.assign(sum.list.size(), 0);
    for (size_t i = 0; i < sum.list.size(); i++) ui.shareSel[i] = !shareTooBig(sum.list[i]);
    ui.shareCur = ui.shareTop = 0;
    ui.shareAsk = true;
}

void drawShareAsk(UI& ui) {
    Canvas& c = ui.cv;
    const std::vector<ScanGame>& list = ui.shareSum.list;
    c.fillRect(0, 0, 1280, 720, 0xC8000000);
    const int w = 1040, h = 660, x = (1280 - w) / 2, y = 30;
    modalHits(ui);
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, 0xFF38BDF8);
    ui.font.draw(c, x + 32, y + 24, 26, TR("share.title"), C_TEXT, w - 64);
    int ty = drawWrapped(ui, x + 32, y + 66, 16, TR("share.info"), C_SUB, w - 64, 22, 4);
    ty = drawWrapped(ui, x + 32, ty + 4, 14, TR("share.private"), C_DIM, w - 64, 19, 2);
    int ly = ty + 12;
    uint64_t selBytes = 0;
    int selGames = 0;
    for (size_t i = 0; i < list.size(); i++) if (ui.shareSel[i]) { selBytes += list[i].bytes; selGames++; }
    addHit(ui, x, ly - 4, w, SHARE_ROWS * 30, touch::HIT_SCROLL, touch::SCROLL_SHARE, 30);
    for (int r = 0; r < SHARE_ROWS && ui.shareTop + r < (int)list.size(); r++) {
        int i = ui.shareTop + r, ry = ly + r * 30;
        addHit(ui, x + 22, ry - 4, w - 44, 30, touch::HIT_SHARE, i);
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
