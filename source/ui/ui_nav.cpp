// TrophyNX app UI: the buttons of the new look. This is the one place that says what they do.
//
//                A            B                 X            Y       L / R             ZL / ZR
//   Library      open         quit (asks)       sort         Scout   section           3 rows up / down
//   Recent       open         to the Library    -            Scout   section           3 rows up / down
//   Scout        open Scout   to the Library    -            Scout   section           3 rows up / down
//   Overview     open         to the Library    -            -       section           -
//   Settings     open/change  to the Library    -            -       section           -
//   the rail     go in        as the section    -            -       section           -
//   Sort menu    apply        close             -            -       -                 -
//   Confirmation the focused  cancel            -            -       -                 -
//                button
//
//   Directions move the focus: left from the first column goes to the rail, right comes back. + is never read: the
//   platform layer doesn't even report it. A button that does something is written on the screen (drawSectionFooter,
//   and next to the sort for ZL / ZR).
//   Still on their own buttons until they are redesigned: a game's page (main.cpp), the dialogs, and the classic look.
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
    ui.sortMenu = false;
    ui.librarySort = mode;
    setSection(ui, SEC_LIBRARY);
}

void openGamePage(UI& ui) {
    ui.screen = SCR_GAME;
    ui.achFilter = FILT_ALL;
    ui.achSel = ui.achScroll = 0;
    buildAchView(ui);
}

void sortMenuInput(UI& ui, uint32_t down) {
    if (down & plat::BTN_UP) ui.sortCur = (ui.sortCur + SORT_COUNT - 1) % SORT_COUNT;
    if (down & plat::BTN_DOWN) ui.sortCur = (ui.sortCur + 1) % SORT_COUNT;
    if (down & plat::BTN_B) ui.sortMenu = false;
    else if (down & plat::BTN_A) applySort(ui, ui.sortCur);
}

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

static void quitOrLibrary(UI& ui) {
    if (ui.section == SEC_LIBRARY) actConfirm(ui, CONFIRM_QUIT);
    else { setSection(ui, SEC_LIBRARY); ui.railFocus = false; }
}

void sectionInput(UI& ui, uint32_t down) {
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
        if ((down & plat::BTN_X) && ui.section == SEC_LIBRARY) { ui.sortMenu = true; ui.sortCur = ui.librarySort; }
        else if ((down & plat::BTN_Y) || ((down & plat::BTN_A) && ui.section == SEC_SCOUT)) openScout(ui);
        else if (down & plat::BTN_A) openGamePage(ui);
        else moveGrid(ui, down);
        return;
    }
    if (down & plat::BTN_LEFT) { ui.railFocus = true; return; }
    if (ui.section == SEC_OVERVIEW) {
        if (down & plat::BTN_A) openOverviewList(ui);
        return;
    }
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
    if (!ui.railFocus && grid && !empty) {
        if (ui.section == SEC_LIBRARY) a.push_back({"X", TR("hint.sort")});
        a.push_back({"Y", TR("hint.scout")});
    }
    a.push_back({"L/R", TR("hint.sections")});
    a.push_back({"B", ui.section == SEC_LIBRARY ? TR("hint.exit") : TR("nav.library")});
    actionFooter(ui, a);
}
