// TrophyNX app UI: the buttons of the new look. This is the one place that says what they do.
//
//                A             B                 X            Y       L / R             ZL / ZR
//   Overview     open          to the Library    -            Scout   section           -
//   Library      open          quit (asks)       sort         Scout   section           3 rows up / down
//   Recent       open          to the Library    -            Scout   section           3 rows up / down
//   Scout        open Scout    to the Library    -            Scout   section           3 rows up / down
//   Settings     open/change   to the Library    -            -       section           -
//   the rail     go in         as the section    -            -       section           -
//   Game page    details/open  to the section    filter       Scout   previous / next   8 rows up / down
//   Scout panel  main action   close / cancel    other choice tools   -                 -       (ui_scout.cpp)
//   Menus        apply         close             -            -       -                 -
//   Dialogs      the focused   cancel            -            -       -                 -
//                button
//
//   - opens the running game's achievements (what its hook recorded) from every section and game page; the footer shows it
//   when TrophyNX was opened from the album over a game.
//
//   Directions move the focus: left from the first column goes to the rail, right comes back; on a game's page, right
//   goes to the tools and left to the achievements. + is never read: the platform layer doesn't even report it. A
//   button that does something is written on the screen (the footer; next to the sort for ZL / ZR; the scroll bar on a
//   game's page). The classic look keeps its own buttons (main.cpp, classicFooter).
#include "ui.h"

static bool isGrid(const UI& ui) { return ui.section == SEC_LIBRARY || ui.section == SEC_RECENT || ui.section == SEC_SCOUT; }

void setSection(UI& ui, int section) {
    ui.section = section;
    const int mode = section == SEC_RECENT ? SORT_RECENT : section == SEC_SCOUT ? SORT_SCOUT : ui.librarySort;
    if (mode != ui.sortMode && isGrid(ui)) {
        ui.sortMode = mode;
        buildOrder(ui);
    } else viewChanged(ui);   // the cards say something else in Scout
    clampScroll(ui);
    ui.scrollFrom = ui.gridScroll;   // another list: no scrolling from the last one
    ui.scrollStart = 0;
}

void applySort(UI& ui, int mode) {
    ui.librarySort = mode;
    setSection(ui, SEC_LIBRARY);
}

/// Puts the library's cursor on a game (0: the achievements of the whole library) and selects it.
static void selectGame(UI& ui, int gi) {
    ui.sel = gi;
    for (size_t i = 0; i < ui.order.size(); i++) if (ui.order[i] == gi) ui.gridPos = (int)i;
}

void openGamePage(UI& ui) {
    ui.screen = SCR_GAME;
    ui.achFilter = FILT_ALL;
    ui.achSel = ui.achScroll = 0;
    ui.toolFocus = ui.achInfo = false;
    ui.toolSel = 0;
    const Game& g = ui.lib.games[ui.sel];
    ui.canSend = ui.sel && g.saveStatus == SaveStatus::Unreadable && g.sdSaveDir.empty() && !shareUrl().empty();
    loadReportTool(ui);
    loadNamesToShare(ui);
    ui.canLogs = !shareUrl().empty();
    ui.logsSent.clear();
    loadSteamDetails(ui);
    buildAchView(ui);
}

// ---------------------------------------------------------------- menus
std::vector<int> menuItems(const UI& ui) {
    std::vector<int> v;
    if (ui.menu == MENU_SORT) for (int i = 0; i < SORT_COUNT; i++) v.push_back(i);
    if (ui.menu == MENU_HIDDEN) for (int i = 0; i < (int)ui.lib.games[ui.sel].hiddenAchs.size(); i++) v.push_back(i);
    if (ui.menu != MENU_FILTER) return v;
    const std::vector<Achievement>& as = ui.lib.games[ui.sel].achs;
    for (int f = 0; f < FILT_COUNT; f++)
        if (f != FILT_SCOUT || std::any_of(as.begin(), as.end(), [](const Achievement& a) { return a.scout; })) v.push_back(f);
    return v;
}

void openMenu(UI& ui, int menu) {
    ui.menu = menu;
    ui.menuCur = 0;
    const std::vector<int> items = menuItems(ui);
    if (menu == MENU_HIDDEN) return;   // nothing is chosen yet
    const int now = menu == MENU_SORT ? ui.librarySort : ui.achFilter;
    for (size_t i = 0; i < items.size(); i++) if (items[i] == now) ui.menuCur = (int)i;
}

void menuInput(UI& ui, uint32_t down) {
    const std::vector<int> items = menuItems(ui);
    const int n = (int)items.size(), menu = ui.menu;
    if (down & plat::BTN_UP) ui.menuCur = (ui.menuCur + n - 1) % n;
    if (down & plat::BTN_DOWN) ui.menuCur = (ui.menuCur + 1) % n;
    if (menu == MENU_HIDDEN && (down & plat::BTN_X)) {   // it is a real one after all
        const Achievement& s = ui.lib.games[ui.sel].hiddenAchs[items[ui.menuCur]];
        ui.menu = MENU_NONE;
        openLink(ui, s.id, s.name);
        return;
    }
    if (down & (plat::BTN_A | plat::BTN_B)) ui.menu = MENU_NONE;
    if ((down & plat::BTN_B) || !(down & plat::BTN_A)) return;
    if (menu == MENU_SORT) { applySort(ui, items[ui.menuCur]); return; }
    if (menu == MENU_HIDDEN) {
        const int cur = ui.menuCur;
        actHide(ui, std::string(ui.lib.games[ui.sel].hiddenAchs[items[cur]].id), false);
        const int left = (int)ui.lib.games[ui.sel].hiddenAchs.size();
        if (left) { ui.menu = MENU_HIDDEN; ui.menuCur = std::min(cur, left - 1); }   // the next one
        return;
    }
    ui.achFilter = items[ui.menuCur];
    ui.achSel = ui.achScroll = 0;
    ui.toolFocus = false;
    buildAchView(ui);
}

// ---------------------------------------------------------------- sections
static void moveGrid(UI& ui, uint32_t down) {
    const int n = (int)ui.order.size();
    int p = ui.gridPos;
    if (down & plat::BTN_LEFT) {
        if (p % COLS == 0) { ui.railFocus = true; return; }
        p--;
    }
    if ((down & plat::BTN_RIGHT) && p % COLS < COLS - 1 && p < n - 1) p++;
    int rows = ((down & plat::BTN_DOWN) ? 1 : 0) - ((down & plat::BTN_UP) ? 1 : 0);
    if (down & plat::BTN_ZR) rows = GRID_PAGE_ROWS;
    if (down & plat::BTN_ZL) rows = -GRID_PAGE_ROWS;
    if (rows) {   // stops at both ends; the last row can be shorter: its last game then
        const int last = (n - 1) / COLS, row = std::max(0, std::min(last, p / COLS + rows));
        if (row != p / COLS) p = std::min(n - 1, row * COLS + p % COLS);
    }
    ui.gridPos = p;
}

/// The game of the Overview's focused item, 0 for the whole-library set.
static int overviewGame(const UI& ui) {
    const OverviewItems it = overviewItems(ui);
    const int r = (int)it.recent.size(), i = ui.ovSel;
    return i < r ? it.recent[i] : i < r + (int)it.almost.size() ? it.almost[i - r] : 0;
}

// The recent games in a row, then a column under them: the games almost finished and the whole-library set.
static void moveOverview(UI& ui, uint32_t down) {
    const OverviewItems it = overviewItems(ui);
    const int r = (int)it.recent.size(), n = it.count();
    int& s = ui.ovSel;
    s = std::max(0, std::min(s, n - 1));
    if (s < r) {
        if (down & plat::BTN_LEFT) { if (s) s--; else ui.railFocus = true; }
        else if ((down & plat::BTN_RIGHT) && s < r - 1) s++;
        else if (down & plat::BTN_DOWN) s = r;
    } else if (down & plat::BTN_LEFT) ui.railFocus = true;
    else if (down & plat::BTN_UP) s = s > r ? s - 1 : r ? r - 1 : s;
    else if ((down & plat::BTN_DOWN) && s < n - 1) s++;
}

static void quitOrLibrary(UI& ui) {
    if (ui.section == SEC_LIBRARY) actConfirm(ui, CONFIRM_QUIT);
    else { setSection(ui, SEC_LIBRARY); ui.railFocus = false; }
}

void sectionInput(UI& ui, uint32_t down) {
    if (down & plat::BTN_MINUS) { openRunningGame(ui); return; }
    if (down & (plat::BTN_L | plat::BTN_R)) {
        setSection(ui, (ui.section + ((down & plat::BTN_R) ? 1 : SEC_COUNT - 1)) % SEC_COUNT);
        return;
    }
    if (down & plat::BTN_B) { quitOrLibrary(ui); return; }
    if (ui.railFocus) {
        if (down & (plat::BTN_A | plat::BTN_RIGHT)) ui.railFocus = false;
        else if ((down & plat::BTN_UP) && ui.section > 0) setSection(ui, ui.section - 1);
        else if ((down & plat::BTN_DOWN) && ui.section < SEC_COUNT - 1) setSection(ui, ui.section + 1);
        return;
    }
    if (isGrid(ui)) {
        if (ui.order.empty()) {
            if (down & plat::BTN_A) actRescan(ui);
            else if (down & plat::BTN_LEFT) ui.railFocus = true;
            return;
        }
        if ((down & plat::BTN_X) && ui.section == SEC_LIBRARY) openMenu(ui, MENU_SORT);
        else if ((down & plat::BTN_Y) || ((down & plat::BTN_A) && ui.section == SEC_SCOUT)) openScout(ui);
        else if (down & plat::BTN_A) openGamePage(ui);
        else moveGrid(ui, down);
        return;
    }
    if (ui.section == SEC_OVERVIEW) {
        const int gi = overviewGame(ui);
        if (down & plat::BTN_A) { selectGame(ui, gi); openGamePage(ui); }
        else if ((down & plat::BTN_Y) && gi) { selectGame(ui, gi); openScout(ui); }
        else moveOverview(ui, down);
        return;
    }
    if (down & plat::BTN_LEFT) { ui.railFocus = true; return; }
    if (down & plat::BTN_UP) ui.setSel = std::max(0, ui.setSel - 1);
    if (down & plat::BTN_DOWN) ui.setSel = std::min(settingsCount(ui) - 1, ui.setSel + 1);
    if (down & plat::BTN_A) settingsActivate(ui);
}

void drawSectionFooter(UI& ui) {
    std::vector<Action> a;
    const bool grid = isGrid(ui), empty = ui.order.empty();
    if (ui.railFocus) a.push_back({"A", TR("hint.choose")});
    else if (grid && empty) a.push_back({"A", TR("hint.rescan")});
    else if (ui.section != SEC_SETTINGS || ui.setSel < settingsCount(ui) - 1) a.push_back({"A", TR("hint.open")});   // the last row only informs
    if (!ui.railFocus && !empty) {
        if (ui.section == SEC_LIBRARY) a.push_back({"X", TR("hint.sort")});
        if (grid || (ui.section == SEC_OVERVIEW && overviewGame(ui))) a.push_back({"Y", TR("hint.scout")});
    }
    if (plat::gameRunning()) a.push_back({"-", TR("hint.running")});
    a.push_back({"L/R", TR("hint.sections")});
    a.push_back({"B", ui.section == SEC_LIBRARY ? TR("hint.exit") : TR("nav.library")});
    actionFooter(ui, a);
}

// ---------------------------------------------------------------- a game's page
static void useTool(UI& ui, int tool) {
    switch (tool) {
        case TOOL_SCOUT: openScout(ui); break;
        case TOOL_CAPTURES: openCaptures(ui); break;
        case TOOL_SEND: openShareGame(ui); break;
        case TOOL_REPORT: openReport(ui); break;
        case TOOL_NAMES: actConfirm(ui, CONFIRM_NAMES); break;
        case TOOL_LOGS: actConfirm(ui, CONFIRM_LOGS); break;
        case TOOL_HIDDEN: openMenu(ui, MENU_HIDDEN); break;
        case TOOL_DEBUG: ui.debug = true; ui.debugScroll = 0; break;
        default:
            if (ui.lib.games[ui.sel].unlocked) actConfirm(ui, CONFIRM_GAME);
            else ui.toast = TR("toast.nothing_relock");
    }
}

void gameInput(UI& ui, uint32_t down) {
    if (down & plat::BTN_MINUS) { openRunningGame(ui); return; }
    if (down & plat::BTN_B) { ui.screen = SCR_LIBRARY; return; }
    if (down & plat::BTN_X) { openMenu(ui, MENU_FILTER); return; }
    if ((down & plat::BTN_Y) && ui.sel) { openScout(ui); return; }
    if ((down & (plat::BTN_L | plat::BTN_R)) && ui.sel) {   // in the order of the list the page was opened from
        const int p = ui.gridPos + ((down & plat::BTN_R) ? 1 : -1);
        if (p < 0 || p >= (int)ui.order.size()) return;
        ui.gridPos = p;
        ui.sel = ui.order[p];
        openGamePage(ui);
        return;
    }
    const std::vector<int> tools = gameTools(ui);
    const int step = ((down & plat::BTN_DOWN) ? 1 : 0) - ((down & plat::BTN_UP) ? 1 : 0);
    if (down & plat::BTN_RIGHT) ui.toolFocus = true;
    if (down & plat::BTN_LEFT) ui.toolFocus = false;
    if (ui.toolFocus) {
        ui.toolSel = std::max(0, std::min((int)tools.size() - 1, ui.toolSel + step));
        if (down & plat::BTN_A) useTool(ui, tools[ui.toolSel]);
        return;
    }
    ui.achSel += step + (((down & plat::BTN_ZR) ? 1 : 0) - ((down & plat::BTN_ZL) ? 1 : 0)) * ACH_ROWS;
    if (!(down & plat::BTN_A)) return;
    if (!ui.achView.empty()) { ui.achInfo = true; ui.infoSel = 0; }
    else if (ui.lib.games[ui.sel].achs.empty() && ui.sel) openScout(ui);
}

void achInfoInput(UI& ui, uint32_t down) {
    const int a = ui.achView[ui.achSel];
    const std::vector<int> buttons = infoButtons(ui);
    if (down & plat::BTN_LEFT) ui.infoSel = std::max(0, ui.infoSel - 1);
    if (down & plat::BTN_RIGHT) ui.infoSel = std::min((int)buttons.size() - 1, ui.infoSel + 1);
    if (!(down & (plat::BTN_A | plat::BTN_B))) return;
    ui.achInfo = false;
    if ((down & plat::BTN_B) || buttons[ui.infoSel] == INFO_CLOSE) return;
    if (buttons[ui.infoSel] == INFO_MARK) {
        // it moves to the unlocked ones: the cursor goes on to the achievement that was below, to mark several in a row
        const int next = ui.achSel + 1 < (int)ui.achView.size() ? ui.achView[ui.achSel + 1] : a;
        const bool ok = markUnlocked(ui.lib, ui.sel, a);
        ui.toast = TR(ok ? "toast.ach_marked" : "toast.ach_mark_fail");
        buildAchView(ui);
        for (int i = 0; ok && i < (int)ui.achView.size(); i++) if (ui.achView[i] == next) ui.achSel = i;
        viewChanged(ui);
        clampScroll(ui);
        return;
    }
    if (buttons[ui.infoSel] == INFO_LINK) { const Achievement& s = ui.lib.games[ui.sel].achs[a]; openLink(ui, s.id, s.name); return; }
    if (buttons[ui.infoSel] == INFO_UNLINK) { actUnlink(ui, a); return; }
    if (buttons[ui.infoSel] == INFO_HIDE) { actHide(ui, std::string(ui.lib.games[ui.sel].achs[a].id), true); return; }
    ui.relockAch = a;
    actConfirm(ui, CONFIRM_ACH);
}

void drawGameFooter(UI& ui) {
    std::vector<Action> a;
    if (ui.toolFocus) a.push_back({"A", TR("hint.open")});
    else if (!ui.achView.empty()) a.push_back({"A", TR("hint.details")});
    else if (ui.sel && ui.lib.games[ui.sel].achs.empty()) a.push_back({"A", TR("empty.scout")});
    a.push_back({"X", TR("hint.filter")});
    if (ui.sel) {
        a.push_back({"Y", TR("hint.scout")});
        a.push_back({"L/R", TR("hint.other_game")});
    }
    if (plat::gameRunning()) a.push_back({"-", TR("hint.running")});
    a.push_back({"B", TR("hint.back")});
    actionFooter(ui, a);
}
