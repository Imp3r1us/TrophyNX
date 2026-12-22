// The touch screen: drags scroll a list, taps press the button that does the same.
#include "ui.h"

// A drag over a list scrolls it (the cursor stays on a visible row). Returns true when something moved.
bool touchScroll(UI& ui, int list, int rows) {
    switch (list) {
    case touch::SCROLL_GRID: {
        int n = (int)ui.order.size();
        if (ui.classic || !n) return false;
        const int row = std::max(0, std::min((n - 1) / COLS, ui.gridPos / COLS + rows));
        if (row == ui.gridPos / COLS) return false;
        ui.gridPos = std::min(n - 1, row * COLS + ui.gridPos % COLS);
        ui.railFocus = false;
        return true;
    }
    case touch::SCROLL_ACH: return touch::scrollWindow(ui.achScroll, ui.achSel, (int)ui.achView.size(), ACH_ROWS, rows);
    case touch::SCROLL_GAMES: {
        int before = ui.sel;
        bool moved = touch::scrollWindow(ui.listScroll, ui.sel, (int)ui.lib.games.size(), LIST_ROWS, rows);
        if (ui.sel != before) { ui.achSel = ui.achScroll = 0; buildAchView(ui); }
        if (ui.screen != SCR_LIBRARY) { ui.screen = SCR_LIBRARY; moved = true; }
        return moved;
    }
    case touch::SCROLL_CLASSIC_ACH: {
        bool moved = touch::scrollWindow(ui.achScroll, ui.achSel, (int)ui.achView.size(), CL_ACH_ROWS, rows);
        if (ui.screen != SCR_GAME) { ui.screen = SCR_GAME; moved = true; }
        return moved;
    }
    case touch::SCROLL_SHARE:
        return ui.shareAsk && touch::scrollWindow(ui.shareTop, ui.shareCur, (int)ui.shareSum.list.size(), SHARE_ROWS, rows);
    case touch::SCROLL_CHANGES:
        return ui.cap == 3 && touch::scrollWindow(ui.capDiffTop, ui.capDiffSel, (int)ui.capDiff.changes.size(), CAPDIFF_ROWS, rows);
    case touch::SCROLL_SCOUT:
        if (!ui.scout) return false;
        if (ui.scoutSelect) {
            if (!touch::scrollWindow(ui.scoutTop, ui.scoutSel, ui.scoutCount, ui.scoutRows, rows)) return false;
            if (ui.scout == 5) {   // the memory search reads the values around its own selection
                scoutlink::memSelect(ui.scoutSel);
                ui.scoutView = scoutlink::memView();
            }
            return true;
        }
        ui.scoutTop += rows;   // text: clamped when drawn
        return true;
    case touch::SCROLL_DEBUG: {
        if (!ui.debug) return false;
        int n = (int)ui.lib.games[ui.sel].debug.size(), before = ui.debugScroll;
        ui.debugScroll = std::max(0, std::min(ui.debugScroll + rows, std::max(0, n - DBG_LINES)));
        return ui.debugScroll != before;
    }
    }
    return false;
}

// A tap: selects what is under the finger, or, on what is already selected and on the button hints, presses the
// button that does the same (returned, added to this frame's buttons).
uint32_t touchTap(UI& ui, int x, int y) {
    const touch::Hit* h = touch::tapTarget(ui.hits, x, y);
    if (!h) return 0;
    int v = h->value;
    switch (h->kind) {
    case touch::HIT_BUTTON: return (uint32_t)v;
    case touch::HIT_GRID:
        if (v < 0 || v >= (int)ui.order.size()) return 0;
        if (v == ui.gridPos) return plat::BTN_A;   // the selected game: open it
        ui.gridPos = v;
        ui.sel = ui.order[v];
        ui.railFocus = false;
        return 0;
    case touch::HIT_NAV:
        ui.railFocus = false;
        if (v != ui.section) setSection(ui, v);
        return 0;
    case touch::HIT_CHOICE:
        (ui.achInfo ? ui.infoSel : ui.confirmSel) = v;
        return plat::BTN_A;
    case touch::HIT_MENU:
        ui.menuCur = v;
        return plat::BTN_A;
    case touch::HIT_OPTION:
        ui.railFocus = false;
        {
            int& cur = ui.section == SEC_OVERVIEW ? ui.ovSel : ui.setSel;
            if (v == cur) return plat::BTN_A;
            cur = v;
        }
        return 0;
    case touch::HIT_TOOL:
        ui.toolFocus = true;
        ui.toolSel = v;
        return plat::BTN_A;
    case touch::HIT_ACH:
        if (ui.classic) ui.screen = SCR_GAME;
        else if (v == ui.achSel && !ui.toolFocus) return plat::BTN_A;   // its details
        ui.toolFocus = false;
        ui.achSel = v;
        return 0;
    case touch::HIT_GAME:
        if (v < 0 || v >= (int)ui.lib.games.size()) return 0;
        if (v == ui.sel && ui.screen != SCR_GAME) return plat::BTN_A;
        if (v != ui.sel) { ui.sel = v; ui.achSel = ui.achScroll = 0; buildAchView(ui); }
        ui.screen = SCR_LIBRARY;
        return 0;
    case touch::HIT_SHARE:
        ui.shareCur = v;
        return plat::BTN_A;   // tick / untick
    case touch::HIT_SETTING:
        if (v == ui.psSel) return plat::BTN_A;   // next value
        ui.psSel = v;
        return 0;
    case touch::HIT_SCOUT:
        if (ui.scout == 5 && !ui.scoutView.digits.empty()) {   // a digit: the first tap picks it, the next ones raise it
            if (v == ui.scoutView.caret) return plat::BTN_UP;
            scoutlink::memSelect(v);
            ui.scoutView = scoutlink::memView();
            ui.scoutSel = v;
            return 0;
        }
        if (v == ui.scoutSel) return plat::BTN_A;   // take this one
        ui.scoutSel = v;
        return 0;
    case touch::HIT_CHANGE:
        ui.capDiffSel = v;
        return 0;
    }
    return 0;
}
