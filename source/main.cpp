// TrophyNX app: start-up, the main loop (buttons) and drawAll(). The screens are in source/ui/.
#include "ui/ui.h"
#include "ach_names.h"
#include "game_i18n.h"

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
    if (ui.shareAsk) drawShareAsk(ui);
    if (ui.report) drawReport(ui);
    if (ui.upd) drawUpdate(ui);
    if (ui.cap) drawCaptures(ui);
    if (ui.scout) drawScout(ui);
    if (ui.confirm) drawConfirm(ui);   // over Scout's tools too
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

// The achievements' names in the player's language, from Steam (ach_names.h): the games whose file is missing or old. At
// start-up once a day; `now`: the language was just chosen. Holding B leaves the rest for another time.
static void downloadNames(UI& ui, bool now) {
    const std::string code = i18n::current(), dir = plat::dataDir();
    if (achnames::steamLanguage(code).empty() || (!now && !achnames::checkDue(dir, code, plat::now()))) return;
    struct Todo { size_t game; long long app; std::vector<achnames::Want> want; };
    std::vector<Todo> todo;
    for (size_t i = 1; i < ui.lib.games.size(); i++) {
        const Game& g = ui.lib.games[i];
        Todo t = {i, g.steamApp, achnames::wanted(g)};
        if (t.want.empty()) continue;
        if (!t.app) t.app = scoutlink::names(g.id).app;   // a list made by Scout: the game chosen on Steam
        if (t.app && achnames::due(dir, code, g.id, t.want.size(), plat::now())) todo.push_back(std::move(t));
    }
    std::string err;
    if (todo.empty() || !plat::netInit(err) || plat::localIp().empty()) return;
    ui.loadingKey = "loading.names";
    int failed = 0;
    for (size_t i = 0; i < todo.size() && failed < 2; i++) {   // two in a row: Steam can't be reached
        drawLoading(ui, (int)i + 1, (int)todo.size());
        Game& g = ui.lib.games[todo[i].game];
        std::string why;
        auto fetch = [&](long long app, const std::string& lang, std::string& page) {
            const scoutlink::Net r = scoutlink::steamPage(app, lang, page, [] { return !plat::stopHeld(); }, why);
            return r == scoutlink::Net::Ok ? achnames::Page::Ok : r == scoutlink::Net::Cancelled ? achnames::Page::Cancelled : achnames::Page::Failed;
        };
        int texts = 0;
        const achnames::Page r = achnames::download(fetch, dir, code, g.id, todo[i].app, todo[i].want, plat::now(), texts);
        plat::trace("names (" + code + "): " + g.name + ": " + (r == achnames::Page::Ok ? std::to_string(texts) : r == achnames::Page::Cancelled ? "stopped" : "failed " + why));
        if (r == achnames::Page::Cancelled) break;
        failed = r == achnames::Page::Ok ? 0 : failed + 1;
        if (texts) { localizeGame(g); localizeAchs(g.id, g.hiddenAchs); }
    }
    achnames::checked(dir, code, plat::now());
    ui.loadingKey = "loading.reading";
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

// ---------------------------------------------------------------- touch screen
// A drag over a list scrolls it (the cursor stays on a visible row). Returns true when something moved.
static bool touchScroll(UI& ui, int list, int rows) {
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
        if (ui.report) return touch::scrollWindow(ui.repTop, ui.repCur, (int)ui.repList.size(), REPORT_ROWS, rows);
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
static uint32_t touchTap(UI& ui, int x, int y) {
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
        (ui.report ? ui.repSel : ui.achInfo ? ui.infoSel : ui.confirmSel) = v;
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
        (ui.report ? ui.repCur : ui.shareCur) = v;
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
            ui.loadingKey = "loading.reading";
        }
    }
    buildLibrary(ui.lib, loadProgress, &ui);
    prepareModuleCache(ui);
    downloadNames(ui, false);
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
        if (ui.pset) {
            if (down) dirty = true;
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
                    if (savePrefs(plat::dataDir(), ui.prefs)) {
                        if (ui.prefs.language != ui.langBefore) downloadNames(ui, true);
                        applyNewLists(ui);   // with the new names, for the overlay too
                        ui.toast = TR("toast.saved");
                    }
                    else ui.toast = TR("toast.prefs_write_fail");
                }
            }
        } else if (ui.confirm) {   // before Scout: it asks from there too
            if (down) { dirty = true; confirmInput(ui, down); }
            if (ui.quit) break;
        } else if (ui.scout) {
            if (down) { dirty = true; scoutInput(ui, down); viewChanged(ui); clampScroll(ui); }
        } else if (ui.cap == 3) {
            if (down) dirty = true;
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
        } else if (ui.cap == 2) {
            if (ui.server.running() && ui.server.poll() > 0) dirty = true;
            if (down & plat::BTN_B) { ui.server.stop(); plat::keepAwake(false); ui.cap = 1; ui.capList = listCaptures(plat::dataDir(), ui.lib.games[ui.sel].id); dirty = true; }
        } else if (ui.cap == 1) {
            if (down) dirty = true;
            const Game& g = ui.lib.games[ui.sel];
            if (down & plat::BTN_MINUS) {
                if (ui.capList.empty()) {}
                else if (ui.capDelete) {
                    int n = deleteCaptures(plat::dataDir(), g.id);
                    ui.capList.clear();
                    ui.capDelete = 0;
                    ui.toast = i18n::fmt("toast.captures_deleted", {{"n", std::to_string(n)}});
                } else ui.capDelete = 1;
            } else if (down) ui.capDelete = 0;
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
        } else if (ui.upd) {
            if (ui.upd == 1 && ui.updInfo.state == UpdateInfo::Available && (down & plat::BTN_A)) {
                ui.loadingKey = "loading.update_download";
                ui.lastProgress = -1;
                drawLoading(ui, 0, 0);
                ui.updOk = applyUpdate(ui.updInfo, loadProgress, &ui, ui.updResult);
                if (ui.updOk && ui.updInfo.appChanged) ui.listsRebuild = false;   // the app restarts and reads everything once: no scan now
                ui.upd = 2;
                dirty = true;
            } else if (ui.upd == 2 && ui.updInfo.appChanged && (down & plat::BTN_A)) {
                plat::relaunchSelf();
                break;
            } else if ((down & plat::BTN_B) && ui.upd == 2 && ui.updInfo.appChanged) {   // its own file is gone: the app can only close
                break;
            } else if (down & plat::BTN_B) {
                ui.upd = 0;
                dirty = true;
                if (ui.listsRebuild) applyNewLists(ui);
            }
        } else if (ui.report) {
            if (down) { dirty = true; reportInput(ui, down); }
        } else if (ui.shareAsk) {
            const std::vector<ScanGame>& list = ui.shareSum.list;
            int n = (int)list.size();
            if (down) dirty = true;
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
        } else if (ui.menu) {
            if (down) { dirty = true; menuInput(ui, down); clampScroll(ui); }
        } else if (ui.achInfo) {
            if (down) { dirty = true; achInfoInput(ui, down); }
        } else if (ui.popup) {
            if (down & (plat::BTN_A | plat::BTN_B)) { ui.popup = false; dirty = true; }
            else if ((down & plat::BTN_MINUS) && !ui.classic) { ui.popup = false; dirty = true; openRunningGame(ui); clampScroll(ui); }
        } else if (ui.debug) {
            if (down) {
                dirty = true;
                int n = (int)ui.lib.games[ui.sel].debug.size();
                if (down & (plat::BTN_B | plat::BTN_X)) { ui.debug = false; clampScroll(ui); }
                if (down & plat::BTN_UP) ui.debugScroll--;
                if (down & plat::BTN_DOWN) ui.debugScroll++;
                if (down & plat::BTN_L) ui.debugScroll -= DBG_LINES;
                if (down & plat::BTN_R) ui.debugScroll += DBG_LINES;
                ui.debugScroll = std::max(0, std::min(ui.debugScroll, std::max(0, n - DBG_LINES)));
            }
        } else if (down && !ui.classic && ui.screen == SCR_LIBRARY) {
            dirty = true;
            sectionInput(ui, down);
            clampScroll(ui);
        } else if (down && !ui.classic) {
            dirty = true;
            gameInput(ui, down);
            clampScroll(ui);
        } else if (down) {   // the classic look
            dirty = true;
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
            clampScroll(ui);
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
