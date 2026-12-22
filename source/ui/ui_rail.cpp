// TrophyNX app UI: the left rail of the new look: the player's points and progress, and the sections.
#include "ui.h"

static const int PAD = 28, INNER = RAIL_W - 2 * PAD, ITEM_H = 48;
static int itemY(int s) { return s == SEC_SETTINGS ? 537 : 292 + s * 56; }
static std::string itemLabel(int s) {
    switch (s) {
        case SEC_OVERVIEW: return TR("overview");
        case SEC_LIBRARY: return TR("nav.library");
        case SEC_RECENT: return TR("sort.recent");
        case SEC_SCOUT: return TR("hint.scout");
        default: return TR("chip.settings");
    }
}

static void paint(UI& ui) {
    Canvas& c = ui.cv;
    const Library& lib = ui.lib;
    c.fillRect(0, 0, RAIL_W, 720, theme::BG_RAIL);
    c.fillRect(RAIL_W - 1, 0, 1, 720, theme::BORDER);
    drawTrophy(c, PAD + 17, 52, 28, theme::GOLD);
    text(ui, PAD + 44, 60, theme::T_LOGO, "TrophyNX", theme::TEXT, BOLD);

    text(ui, PAD, 111, theme::T_SMALL, plat::userName(), theme::TEXT2, REGULAR, INNER);
    const std::string pts = fmtInt(lib.totalPoints), unit = TR("profile.points");
    const int uw = ui.font.measure(theme::T_BODY, unit, SEMIBOLD);
    int px = theme::T_POINTS;   // six digits: smaller, so that the unit stays beside
    while (px > theme::T_HERO && ui.font.measure(px, pts, BOLD) + 10 + uw > INNER) px -= 2;
    const int pw = text(ui, PAD, 175, px, pts, theme::TEXT, BOLD);
    text(ui, PAD + pw + 10, 175 - 9, theme::T_BODY, unit, theme::GOLD, SEMIBOLD);
    const int pct = percent(lib.totalUnlocked, lib.totalCount);
    bar(c, PAD, 190, INNER, theme::BAR_H, lib.totalCount ? (double)lib.totalUnlocked / lib.totalCount : 0, pct == 100 ? theme::PLATINUM : theme::GOLD);
    const std::string u = fmtInt(lib.totalUnlocked), t = fmtInt(lib.totalCount), p = fmtPercent(pct);
    std::string line = i18n::fmt("profile.achievements", {{"unlocked", u}, {"total", t}}) + " \xC2\xB7 " + p;
    if (ui.font.measure(theme::T_SMALL, line) > INNER) line = u + " / " + t + " \xC2\xB7 " + p;
    text(ui, PAD, 224, theme::T_SMALL, line, theme::TEXT2, REGULAR, INNER);

    TierCount m;
    for (const Game& g : lib.games) addTiers(m, g);
    int need = 0;
    for (int k = 0; k < 4; k++) need += 14 + 5 + ui.font.measure(theme::T_SMALL, fmtInt(m.got[k]), BOLD);
    const int gap = std::max(4, std::min(17, (INNER - need) / 3));
    for (int k = 0, x = PAD; k < 4; k++) {
        c.fillCircle(x + 7, 252, 7, theme::MEDALS[k]);
        x += 19 + text(ui, x + 19, 258, theme::T_SMALL, fmtInt(m.got[k]), theme::TEXT, BOLD) + gap;
    }

    c.fillRect(PAD + 4, 522, INNER - 8, 1, theme::BORDER);
    for (int s = 0; s < SEC_COUNT; s++) {
        const int y = itemY(s);
        const bool on = s == ui.section;
        if (on) {
            c.fillRound(PAD, y, INNER, ITEM_H, theme::R_TILE, theme::RAISED);
            c.fillRect(PAD, y + 8, 4, ITEM_H - 16, theme::GOLD);
            if (ui.railFocus) c.strokeRound(PAD - 4, y - 4, INNER + 8, ITEM_H + 8, theme::R_CARD, theme::FOCUS, theme::GOLD);
        }
        const uint32_t col = s == SEC_SCOUT ? theme::PLATINUM : on ? theme::TEXT : theme::TEXT2;
        text(ui, PAD + 16, y + 31, theme::T_BODY, itemLabel(s), col, SEMIBOLD, INNER - 28);
    }
    text(ui, PAD, 696, theme::T_TINY, "v" APP_VERSION, theme::MUTED);
}

void drawRail(UI& ui) {
    const std::string key = std::to_string(ui.viewGen) + "/" + std::to_string(ui.section) + (ui.railFocus ? "f" : "") + i18n::current();
    if (key != ui.railKey) {
        ui.railKey = key;
        const Canvas screen = ui.cv;
        ui.cv.target(ui.railBuf, RAIL_W, 720);
        paint(ui);
        ui.cv = screen;
    }
    ui.cv.copy(ui.railBuf, 0, 0);
    for (int s = 0; s < SEC_COUNT; s++) addHit(ui, 0, itemY(s) - 4, RAIL_W, ITEM_H + 8, touch::HIT_NAV, s);
}
