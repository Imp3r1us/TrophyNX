// Which part of the screen gets the buttons, and the dialogs that have no file of their own.
#include "ui.h"

// Settings of the popups, the language and what is hidden: B saves, - puts everything back.
static void popupSettingsInput(UI& ui, uint32_t down) {
    std::vector<int> rows = psRows(ui.ps);
    int n = (int)rows.size();
    if (down & plat::BTN_UP) ui.psSel = (ui.psSel + n - 1) % n;
    if (down & plat::BTN_DOWN) ui.psSel = (ui.psSel + 1) % n;
    int dir = (down & (plat::BTN_RIGHT | plat::BTN_A)) ? 1 : (down & plat::BTN_LEFT) ? -1 : 0;
    if (dir && (rows[ui.psSel] == PS_HIDEGEN || rows[ui.psSel] == PS_HIDESCOUT || rows[ui.psSel] == PS_GAMEOFF || rows[ui.psSel] == PS_LANGUAGE)) {
        if (rows[ui.psSel] == PS_LANGUAGE) changeLanguage(ui, dir);
        else if (rows[ui.psSel] == PS_HIDEGEN) { ui.prefs.hideGeneric = !ui.prefs.hideGeneric; ui.prefsChanged = true; }
        else if (rows[ui.psSel] == PS_HIDESCOUT) { ui.prefs.hideScout = !ui.prefs.hideScout; ui.prefsChanged = true; }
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
}

// What changed between two recorded sessions.
static void captureDiffInput(UI& ui, uint32_t down) {
    int n = (int)ui.capDiff.changes.size();
    if (n && (down & plat::BTN_UP)) ui.capDiffSel = (ui.capDiffSel + n - 1) % n;
    if (n && (down & plat::BTN_DOWN)) ui.capDiffSel = (ui.capDiffSel + 1) % n;
    if (n && (down & plat::BTN_LEFT)) ui.capDiffSel = std::max(0, ui.capDiffSel - CAPDIFF_ROWS);
    if (n && (down & plat::BTN_RIGHT)) ui.capDiffSel = std::min(n - 1, ui.capDiffSel + CAPDIFF_ROWS);
    if (ui.capDiffSel < ui.capDiffTop) ui.capDiffTop = ui.capDiffSel;
    if (ui.capDiffSel >= ui.capDiffTop + CAPDIFF_ROWS) ui.capDiffTop = ui.capDiffSel - CAPDIFF_ROWS + 1;
    int pair = ui.capPair + ((down & plat::BTN_R) ? 1 : (down & plat::BTN_L) ? -1 : 0);
    if (pair != ui.capPair && pair >= 1 && pair < (int)ui.capList.size()) {
        ui.loadingKey = "loading.compare";
        drawLoading(ui, 0, 0);
        openCapDiff(ui, pair);
    }
    if (down & plat::BTN_B) { ui.cap = 1; ui.capDiff = DiffResult(); }
}

// Sharing the captures with a PC.
static void captureServerInput(UI& ui, uint32_t down) {
    if (down & plat::BTN_B) {
        ui.server.stop();
        plat::keepAwake(false);
        ui.cap = 1;
        ui.capList = listCaptures(plat::dataDir(), ui.lib.games[ui.sel].id);
    }
}

// Save captures of a game.
static void capturesInput(UI& ui, uint32_t down) {
    const Game& g = ui.lib.games[ui.sel];
    if (down & plat::BTN_MINUS) {
        if (ui.capList.empty()) {}
        else if (ui.capDelete) {
            int n = deleteCaptures(plat::dataDir(), g.id);
            ui.capList.clear();
            ui.capDelete = 0;
            ui.toast = i18n::fmt("toast.captures_deleted", {{"n", std::to_string(n)}});
        } else ui.capDelete = 1;
    } else ui.capDelete = 0;
    if (down & plat::BTN_A) {
        bool on = !captureEnabled(ui.capSet, g.id);
        setCaptureEnabled(ui.capSet, g.id, on);
        if (!saveCaptureSettings(plat::dataDir(), ui.capSet)) ui.toast = TR("toast.cap_write_fail");
        else ui.toast = on ? TR("toast.rec_on") : TR("toast.rec_off");
    }
    if ((down & plat::BTN_X) && ui.capList.size() >= 2) {   // the last session first
        ui.loadingKey = "loading.compare";
        drawLoading(ui, 0, 0);
        openCapDiff(ui, (int)ui.capList.size() - 1);
    }
    else if (down & plat::BTN_Y) startSharing(ui);
    else if (down & plat::BTN_B) ui.cap = 0;
}

// The update dialog. After an app update the running file is gone: it can only restart or close.
static void updateInput(UI& ui, uint32_t down) {
    if (ui.upd == 1 && ui.updInfo.state == UpdateInfo::Available && (down & plat::BTN_A)) {
        ui.loadingKey = "loading.update_download";
        ui.lastProgress = -1;
        drawLoading(ui, 0, 0);
        ui.updOk = applyUpdate(ui.updInfo, loadProgress, &ui, ui.updResult);
        if (ui.updOk && ui.updInfo.appChanged) ui.listsRebuild = false;   // the app restarts and reads everything once: no scan now
        ui.upd = 2;
    } else if (ui.upd == 2 && ui.updInfo.appChanged && (down & plat::BTN_A)) {
        plat::relaunchSelf();
        ui.quit = true;
    } else if ((down & plat::BTN_B) && ui.upd == 2 && ui.updInfo.appChanged) {   // its own file is gone: the app can only close
        ui.quit = true;
    } else if (down & plat::BTN_B) {
        ui.upd = 0;
        if (ui.listsRebuild) applyNewLists(ui);
    }
}

// Choosing the games whose saves are shared.
static void shareInput(UI& ui, uint32_t down) {
    const std::vector<ScanGame>& list = ui.shareSum.list;
    int n = (int)list.size();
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
    if (down & plat::BTN_X) {
        std::vector<ScanGame> pick;
        for (int i = 0; i < n; i++) if (ui.shareSel[i]) pick.push_back(list[i]);
        if (pick.empty()) ui.toast = TR("toast.share_none");
        else {
            ui.shareAsk = false;
            ui.loadingKey = "loading.share";
            ui.lastProgress = -1;
            drawLoading(ui, 0, (int)pick.size());
            ShareResult r = shareGames(pick, loadProgress, &ui);
            if (r.error.empty()) ui.toast = i18n::plural("toast.shared", r.sentGames);
            else if (r.sentGames) ui.toast = i18n::fmt("toast.share_partial", {{"sent", std::to_string(r.sentGames)}, {"error", r.error}});
            else ui.toast = i18n::fmt("toast.share_failed", {{"error", r.error}});
            ui.loadingKey = "loading.reading";
        }
    } else if (down & plat::BTN_B) ui.shareAsk = false;
}

// A game's technical log.
static void debugInput(UI& ui, uint32_t down) {
    const int n = (int)ui.lib.games[ui.sel].debug.size();
    if (down & (plat::BTN_B | plat::BTN_X)) { ui.debug = false; clampScroll(ui); }
    if (down & plat::BTN_UP) ui.debugScroll--;
    if (down & plat::BTN_DOWN) ui.debugScroll++;
    if (down & plat::BTN_L) ui.debugScroll -= DBG_LINES;
    if (down & plat::BTN_R) ui.debugScroll += DBG_LINES;
    ui.debugScroll = std::max(0, std::min(ui.debugScroll, std::max(0, n - DBG_LINES)));
}

// The classic look: the list of games, or the achievements of one.
static void classicInput(UI& ui, uint32_t down) {
    if (down & plat::BTN_RSTICK) openPopupSettings(ui);
    if (down & plat::BTN_Y) actRescan(ui);
    if (down & plat::BTN_ZR) {
        if (ui.sel != 0) openCaptures(ui);
        else if (ui.screen == SCR_LIBRARY) actCompatScan(ui);
    }
    if (down & plat::BTN_ZL) actCheckUpdate(ui);
    if (down & plat::BTN_MINUS) {
        const Game& g = ui.lib.games[ui.sel];
        if (ui.screen == SCR_GAME) {
            if (ui.achView.empty()) ui.toast = TR("toast.nothing_relock");
            else if (!g.achs[ui.achView[ui.achSel]].unlocked) ui.toast = TR("toast.still_locked");
            else { ui.relockAch = ui.achView[ui.achSel]; actConfirm(ui, CONFIRM_ACH); }
        } else actConfirm(ui, ui.sel == 0 ? CONFIRM_ALL : CONFIRM_GAME);
    } else if (down & plat::BTN_X) { ui.debug = true; ui.debugScroll = 0; }
    else if (down & plat::BTN_STICK) actToggleLook(ui);
    else {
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
            else if (down & plat::BTN_B) actConfirm(ui, CONFIRM_QUIT);
        } else {
            if (down & plat::BTN_UP) ui.achSel--;
            if (down & plat::BTN_DOWN) ui.achSel++;
            if (down & plat::BTN_L) ui.achSel -= CL_ACH_ROWS;
            if (down & plat::BTN_R) ui.achSel += CL_ACH_ROWS;
            if (down & (plat::BTN_B | plat::BTN_LEFT)) ui.screen = SCR_LIBRARY;
            else if ((down & plat::BTN_A) && ui.sel != 0) openScout(ui);
        }
        if (moved) { ui.achSel = ui.achScroll = 0; buildAchView(ui); }
    }
}

// The topmost thing on the screen takes the buttons. ui.quit: leave the app.
void handleButtons(UI& ui, uint32_t down) {
    if (ui.pset) popupSettingsInput(ui, down);
    else if (ui.scout) { scoutInput(ui, down); viewChanged(ui); clampScroll(ui); }
    else if (ui.cap == 3) captureDiffInput(ui, down);
    else if (ui.cap == 2) captureServerInput(ui, down);
    else if (ui.cap == 1) capturesInput(ui, down);
    else if (ui.upd) updateInput(ui, down);
    else if (ui.shareAsk) shareInput(ui, down);
    else if (ui.confirm) confirmInput(ui, down);
    else if (ui.menu) { menuInput(ui, down); clampScroll(ui); }
    else if (ui.achInfo) achInfoInput(ui, down);
    else if (ui.popup) { if (down & (plat::BTN_A | plat::BTN_B)) ui.popup = false; }
    else if (ui.debug) debugInput(ui, down);
    else {
        if (ui.classic) classicInput(ui, down);
        else if (ui.screen == SCR_LIBRARY) sectionInput(ui, down);
        else gameInput(ui, down);
        clampScroll(ui);
    }
}
