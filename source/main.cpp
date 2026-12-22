// TrophyNX app: start-up, the main loop (buttons) and drawAll(). The screens are in source/ui/.
#include "ui/ui.h"

static void drawAll(UI& ui) {
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    const bool sections = !ui.classic && ui.screen == SCR_LIBRARY;   // the new look's rail and what is beside it
    ui.cv.clear(ui.classic ? C_BG : theme::BG);
    ui.hits.clear();   // the screens add what can be tapped on this frame
    ui.iconBudget = plat::ticksMs() ? 1 : ICON_CACHE;   // no clock (PC): nothing to keep smooth, everything at once
    ui.iconsPending = false;
    if (ui.classic) { classicHeader(ui); classicGameList(ui); classicDetails(ui); }
    else if (sections) {
        drawRail(ui);
        if (ui.section == SEC_OVERVIEW) drawOverview(ui);
        else if (ui.section == SEC_SETTINGS) drawSettings(ui);
        else drawLibrary(ui);
        drawSectionFooter(ui);   // under the dialogs, which show their own buttons
    } else { drawGamePage(ui); drawGameFooter(ui); }
    if (ui.menu) drawMenu(ui);
    if (ui.achInfo) drawAchInfo(ui);
    if (ui.popup) drawPopup(ui);
    if (ui.debug) drawDebug(ui);
    if (ui.confirm) drawConfirm(ui);
    if (ui.shareAsk) drawShareAsk(ui);
    if (ui.upd) drawUpdate(ui);
    if (ui.cap) drawCaptures(ui);
    if (ui.scout) drawScout(ui);
    if (ui.pset) drawPopupSettings(ui);
    if (ui.classic) classicFooter(ui);
    else if (ui.popup || ui.debug) {   // over the page's own, which doesn't answer now
        const int x = sections ? RAIL_W : 0;
        ui.cv.fillRect(x, FOOTER_Y, 1280 - x, 720 - FOOTER_Y, theme::BG);
        actionFooter(ui, {ui.popup ? Action{"A", TR("hint.close")} : Action{"B", TR("hint.close_debug")}});
    }
    if (!ui.classic) drawToast(ui);
    else if (!ui.toast.empty()) {
        int tw = ui.font.measure(18, ui.toast) + 40;
        ui.cv.fillRound(640 - tw / 2, 616, tw, 40, 20, 0xFF2F3545);
        ui.font.draw(ui.cv, 640 - tw / 2 + 20, 625, 18, ui.toast, C_TEXT);
    }
    plat::endDraw();
}

// Long work: the shape of the library, what is being done and how far. The classic look keeps its logo screen.
void drawLoading(UI& ui, int done, int total) {
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    Canvas& c = ui.cv;
    std::string label = TR(ui.loadingKey);
    if (!strcmp(ui.loadingKey, "loading.reading") && !ui.lib.phase.empty()) label = ui.lib.phase;   // "Loading games" then "Checking saves"
    const std::string s = label + (total > 0 ? "  " + std::to_string(done) + " / " + std::to_string(total) : "");
    const double frac = total > 0 ? (double)done / total : 0;
    if (ui.classic) {
        c.clear(C_BG);
        c.fillCircle(640, 280, 56, 0xFF232733);
        drawTrophy(c, 640, 286, 68, C_GOLD);
        const std::string t = "TrophyNX";
        ui.font.draw(c, 640 - ui.font.measure(34, t) / 2, 360, 34, t, C_TEXT);
        ui.font.draw(c, 640 - ui.font.measure(19, s) / 2, 412, 19, s, C_SUB);
        progressBar(c, 440, 450, 400, 8, frac, C_GOLD);
    } else drawSkeleton(ui, s, frac);
    plat::endDraw();
}

void loadProgress(int done, int total, void* ctx) {
    UI* ui = (UI*)ctx;
    int pct = total > 0 ? done * 50 / total : 0;  // redraw at most ~50 times
    if (pct == ui->lastProgress && done != total) return;
    ui->lastProgress = pct;
    drawLoading(*ui, done, total);
}

// Files the live module reads instead of decoding pictures or making sounds while a game runs (popup_cache.h): every
// game's icon at the popup's size (only the missing ones: the first start after an update takes a moment) and the
// unlock sound of the current settings.
static void prepareModuleCache(UI& ui) {
    const std::string dir = plat::dataDir();
    int made = 0;
    for (const Game& g : ui.lib.games)
        if (g.id) {
            struct stat st;
            if (stat(popupIconCachePath(dir, g.id).c_str(), &st) == 0) continue;
            std::vector<uint8_t> own;   // the name came from the cache: the icon was not read
            if (g.iconJpeg.empty()) plat::gameIcon(g.id, own);
            const std::vector<uint8_t>& jpeg = g.iconJpeg.empty() ? own : g.iconJpeg;
            if (!jpeg.empty() && popupPrepareIcon(dir, g.id, jpeg.data(), jpeg.size(), true)) made++;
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
void applyNewLists(UI& ui) {
    ui.listsRebuild = false;
    ui.loadingKey = "loading.lists_apply";
    ui.lastProgress = -1;
    drawLoading(ui, 0, 0);
    uint64_t keepId = ui.sel >= 0 && ui.sel < (int)ui.lib.games.size() ? ui.lib.games[ui.sel].id : 0;
    buildLibrary(ui.lib, loadProgress, &ui, true);
    ui.sel = 0;
    for (size_t i = 0; i < ui.lib.games.size(); i++) if (ui.lib.games[i].id == keepId) ui.sel = (int)i;
    ui.icons.clear();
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
        ui.font.draw(ui.cv, 80, 400, 18, trOr("fatal.exit", "Press B to exit"), C_SUB);
        plat::endDraw();
        if (plat::buttonsDown() & plat::BTN_B) break;
        plat::sleepMs(16);
    }
}

void clampScroll(UI& ui) {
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
    if (ui.screen == SCR_LIBRARY && !ui.debug) ui.sel = n ? ui.order[ui.gridPos] : 0;   // else it may be the Overview
    const int row = ui.gridPos / COLS;   // the banner leaves room for one full row: the selected one
    if (row != ui.gridScroll) {
        const float from = ui.scrollFrom + (ui.gridScroll - ui.scrollFrom) * animPos(ui.scrollStart);
        ui.scrollFrom = std::max(row - 1.f, std::min(row + 1.f, from));   // a page: only the last row is seen moving
        ui.scrollStart = plat::ticksMs();
        ui.gridScroll = row;
    }
    int na = (int)ui.achView.size();
    ui.achSel = std::max(0, std::min(ui.achSel, std::max(0, na - 1)));
    if (ui.achSel < ui.achScroll) ui.achScroll = ui.achSel;
    if (ui.achSel >= ui.achScroll + ACH_ROWS) ui.achScroll = ui.achSel - ACH_ROWS + 1;
    ui.achScroll = std::max(0, std::min(ui.achScroll, std::max(0, na - ACH_ROWS)));
}

int main(int argc, char** argv) {
    static UI ui;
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
    std::string moved = migrateLegacyDir(plat::sdRoot() + TNX_LEGACY_DATA_DIR, plat::dataDir());
    std::string self = plat::selfPath(), oldNro = plat::sdRoot() + TNX_LEGACY_NRO;
    if (self.size() >= 12 && self.compare(self.size() - 12, 12, "TrophyNX.nro") == 0 && self != oldNro && pathExists(oldNro))
        remove(oldNro.c_str());   // installed by the old updater next to the old name: one app entry only
    ui.classic = savedClassic();   // which loading screen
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
            scoutlink::refreshPoints([] { return !plat::stopHeld(); });
            ui.loadingKey = "loading.reading";
        }
    }
    buildLibrary(ui.lib, loadProgress, &ui);
    prepareModuleCache(ui);
    plat::trace("main screen");
    plat::traceEnd();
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
    uint64_t repeatAt = 0;
    uint32_t lastHeld = 0;
    while (plat::poll()) {
        uint32_t down = plat::buttonsDown(), held = plat::buttonsHeld();
        // key repeat for the directions
        uint32_t dirs = held & (plat::BTN_UP | plat::BTN_DOWN | plat::BTN_LEFT | plat::BTN_RIGHT);
        const uint64_t now = plat::ticksMs();
        if (dirs && dirs == lastHeld) {
            if (now >= repeatAt) { down |= dirs; repeatAt = now + theme::REPEAT_MS; }
        } else repeatAt = now + theme::REPEAT_DELAY_MS;
        lastHeld = dirs;

        {   // the touch screen: a tap or a drag does what the buttons do
            int tx = 0, ty = 0;
            bool touching = plat::touch(tx, ty);
            touch::Event te = touch::update(ui.gesture, touching, tx, ty, ui.hits);
            bool moved = te.scroll && touchScroll(ui, te.scrollList, te.scroll);
            if (te.tap) {
                down |= touchTap(ui, te.x, te.y);
                moved = true;
            }
            if (moved) {
                clampScroll(ui);
                dirty = true;
                if (!ui.toast.empty()) ui.toast.clear();
            }
        }

        if (down && !ui.toast.empty()) { ui.toast.clear(); dirty = true; }
        if (ui.cap == 2 && ui.server.running() && ui.server.poll() > 0) dirty = true;   // a capture is being downloaded
        if (down) {
            dirty = true;
            handleButtons(ui, down);
            if (ui.quit) break;
        }
        if (!ui.classic && now) {   // the new look's messages go away by themselves
            if (ui.toast != ui.toastShown) {
                ui.toastShown = ui.toast;
                ui.toastUntil = now + 3000 + ui.toast.size() * 25;   // time to read the long ones
            } else if (!ui.toast.empty() && now >= ui.toastUntil) { ui.toast.clear(); ui.toastShown.clear(); dirty = true; }
        }
        if (!dirty) { plat::sleepMs(16); continue; }
        drawAll(ui);   // waits for the screen: no sleep needed
        dirty = ui.iconsPending || animPos(ui.heroStart) < 1 || animPos(ui.scrollStart) < 1;
    }
    plat::exit();
    return 0;
}
