// TrophyNX app UI: the library of the new look (Library, Recent and Scout sections): the selected game as a banner,
// the grid of cards under it, and the small menus. Only the rows on screen are drawn.
#include "ui.h"

static const char* SORT_KEYS[SORT_COUNT] = {"sort.featured", "sort.recent", "sort.progress", "sort.playtime", "sort.name", "sort.scout"};
static const std::string DOT = " \xC2\xB7 ";

static const int HERO_Y = 118, HERO_H = 232, HERO_PIC = 300;
static const int GRID_Y = 368, PITCH_Y = CARD_H + 16;
static const int CLIP_Y = HERO_Y + HERO_H + 6;   // the focus outline and the lift stay inside

static std::string achCount(const Game& g) {
    return i18n::fmt("profile.achievements", {{"unlocked", fmtInt(g.unlocked)}, {"total", fmtInt((long long)g.achs.size())}});
}

// ---------------------------------------------------------------- banner
// Splits a title that is too long into two lines at a space.
static void splitTitle(UI& ui, const std::string& s, int px, int w, std::string& a, std::string& b) {
    a = s;
    b.clear();
    if (ui.font.measure(px, s, BOLD) <= w) return;
    size_t cut = std::string::npos;
    for (size_t i = s.find(' '); i != std::string::npos; i = s.find(' ', i + 1)) {
        if (ui.font.measure(px, s.substr(0, i), BOLD) > w) break;
        cut = i;
    }
    if (cut == std::string::npos) return;   // one long word: cut with "..."
    a = s.substr(0, cut);
    b = s.substr(cut + 1);
}

static void paintHero(UI& ui, int gi, const IconEntry* e) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[gi];
    const bool scout = ui.section == SEC_SCOUT;
    const uint32_t accent = scout ? theme::CYAN : theme::GOLD, tint = e ? e->tint : titleTint(g.id);
    c.gradientDiag(0, 0, CONTENT_W, HERO_H, mixColor(theme::SURFACE, tint, 0.38f), theme::SURFACE);
    drawTile(ui, c, gi, 0, 0, HERO_PIC, HERO_H, e && e->hasIcon ? &e->big : nullptr, tint, 124);

    const int x = 340, w = CONTENT_W - 36 - x;
    std::string l1, l2;
    splitTitle(ui, g.name, theme::T_HERO, w, l1, l2);
    const int up = l2.empty() ? 0 : 1;
    int kx = x;   // letter-spaced
    const std::string kicker = TR("library.selected");
    for (size_t i = 0; i < kicker.size();) {
        size_t from = i;
        decodeUtf8(kicker, i);
        kx += text(ui, kx, up ? 32 : 48, theme::T_TINY, kicker.substr(from, i - from), accent, BOLD) + 3;
    }
    text(ui, x, up ? 70 : 98, theme::T_HERO, l1, theme::TEXT, BOLD, w);
    if (up) text(ui, x, 110, theme::T_HERO, l2, theme::TEXT, BOLD, w);

    std::string meta = achCount(g);
    if (!g.stats.valid || g.stats.launches == 0) meta += DOT + TR("game.not_played");
    else {
        meta += DOT + i18n::fmt("game.played_time", {{"time", fmtHours(g.stats.playtimeNs)}});
        if (g.stats.lastPlayed) meta += DOT + i18n::fmt("game.last_played", {{"date", fmtDateShort(g.stats.lastPlayed)}});
    }
    uint32_t col = theme::TEXT2;
    if (scout) meta = scoutSummary(g, col);
    text(ui, x, up ? 138 : 130, theme::T_SMALL, meta, theme::TEXT2, REGULAR, w);
    const bool done = isComplete(g);
    bar(c, x, up ? 152 : 148, w, theme::BAR_H, g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size(), done ? theme::PLATINUM : theme::GOLD);

    const std::string label = scout ? TR("library.open_scout") : TR("library.see");
    const int lw = ui.font.measure(theme::T_BODY, label, SEMIBOLD), by = 174;
    c.fillRound(x, by, 30 + 26 + lw + 30, 44, 22, accent);
    text(ui, x + 30, by + 29, theme::T_BODY, "A", scout ? theme::CYAN_TEXT : theme::GOLD_TEXT, BOLD);
    text(ui, x + 56, by + 29, theme::T_BODY, label, scout ? theme::CYAN_TEXT : theme::GOLD_TEXT, SEMIBOLD);
    int right = x + w;
    auto pill = [&](const std::string& s, uint32_t sc) {
        if (s.empty()) return;
        const int sw = ui.font.measure(theme::T_TINY, s, SEMIBOLD) + 28;
        if (right - sw < x + 86 + lw + 12) return;   // no room beside the button
        c.fillRound(right - sw, by + 7, sw, 30, 15, mixColor(theme::SURFACE, sc, 0.2f));
        text(ui, right - sw + 14, by + 28, theme::T_TINY, s, sc, SEMIBOLD);
        right -= sw + 10;
    };
    uint32_t fc = 0, sc = 0;
    const std::string from = unlockLabel(g, true, fc), sup = supportLabel(supportLevel(g), true, sc);
    pill(from, fc);   // read in the save, or needs a hook
    pill(sup, sc);    // how well the game's list is known to work
    c.strokeRound(0, 0, CONTENT_W, HERO_H, theme::R_CARD, 1, theme::BORDER_STRONG);
    c.cutCorners(0, 0, CONTENT_W, HERO_H, theme::R_CARD, theme::BG);
}

// Drawn once per game, then copied; a new selection fades in over the picture of the last one.
static void drawHero(UI& ui, int gi) {
    const IconEntry* e = cardIcon(ui, gi);
    const std::string key = std::to_string(gi) + "/" + std::to_string(ui.section == SEC_SCOUT) + "/" + std::to_string(ui.viewGen) + (e ? "i" : "");
    if (key != ui.heroKey) {
        const bool otherGame = ui.heroKey.compare(0, ui.heroKey.find('/') + 1, key, 0, key.find('/') + 1) != 0;
        if (otherGame) {
            ui.heroCur ^= 1;
            ui.heroStart = ui.heroKey.empty() ? 0 : plat::ticksMs();
        }
        ui.heroKey = key;
        const Canvas screen = ui.cv;
        ui.cv.target(ui.heroBuf[ui.heroCur], CONTENT_W, HERO_H);
        paintHero(ui, gi, e);
        ui.cv = screen;
    }
    ui.cv.copy(ui.heroBuf[ui.heroCur], CONTENT_X, HERO_Y, &ui.heroBuf[ui.heroCur ^ 1], animPos(ui.heroStart));
    addHit(ui, CONTENT_X, HERO_Y, CONTENT_W, HERO_H, touch::HIT_BUTTON, plat::BTN_A);
}

// ---------------------------------------------------------------- cards
static const CardText& cardText(UI& ui, int gi) {
    CardText& t = ui.cards[gi];
    if (t.ready) return t;
    const Game& g = ui.lib.games[gi];
    t.ready = true;
    t.title = ui.font.ellipsize(theme::T_SMALL, g.name, TILE_W, SEMIBOLD);
    t.subCol = theme::TEXT2;
    if (ui.section == SEC_SCOUT) {
        static const char* SHORT[] = {"scout.short.none", "scout.short.analyzed", "scout.short.ready", "scout.short.installed", "scout.short.stale"};
        hookLabel(g.hook, t.subCol);
        t.sub = TR(SHORT[(int)g.hook]);
    }
    else t.sub = i18n::fmt("library.count", {{"unlocked", fmtInt(g.unlocked)}, {"total", fmtInt((long long)g.achs.size())}});
    if (t.subCol == C_DIM) t.subCol = theme::TEXT2;
    t.sub = ui.font.ellipsize(theme::T_SMALL, t.sub, TILE_W);
    t.frac = g.achs.empty() ? 0 : (double)g.unlocked / g.achs.size();
    t.done = isComplete(g);
    t.unscouted = g.hook == HookState::None;
    return t;
}

void drawCard(UI& ui, int gi, int x, int y, bool sel) {
    Canvas& c = ui.cv;
    if (ui.cards.size() != ui.lib.games.size()) viewChanged(ui);
    const CardText& t = cardText(ui, gi);
    if (sel) y -= 2;
    c.fillRound(x, y, CARD_W, CARD_H, theme::R_CARD, sel ? theme::RAISED : theme::SURFACE);
    if (sel) c.strokeRound(x, y, CARD_W, CARD_H, theme::R_CARD, theme::FOCUS, ui.railFocus ? theme::BORDER_STRONG : theme::GOLD);
    const int ix = x + 12, iy = y + 12;
    if (const IconEntry* e = cardIcon(ui, gi)) c.blitRounded(e->tile, ix, iy, theme::R_TILE);
    else {
        drawTile(ui, c, gi, ix, iy, TILE_W, TILE_H, nullptr, titleTint(ui.lib.games[gi].id), 46);
        c.cutCorners(ix, iy, TILE_W, TILE_H, theme::R_TILE, sel ? theme::RAISED : theme::SURFACE);
    }
    if (t.done) {
        const float bx = ix + TILE_W - 16, by = iy + 16;
        c.fillCircle(bx, by, 12, theme::PLATINUM);
        drawCheck(c, bx, by, 18, theme::BG);
    } else if (t.unscouted) {
        const float bx = ix + TILE_W - 12, by = iy + 12;
        c.fillCircle(bx, by, 7, theme::BG);
        c.fillCircle(bx, by, 5, theme::CYAN);
    }
    text(ui, ix, y + 124, theme::T_SMALL, t.title, theme::TEXT, SEMIBOLD);
    text(ui, ix, y + 150, theme::T_SMALL, t.sub, t.subCol);
    bar(c, ix, y + 165, TILE_W, theme::BAR_CARD_H, t.frac, t.done ? theme::PLATINUM : theme::GOLD);
}

static void drawGrid(UI& ui) {
    Canvas& c = ui.cv;
    const int n = (int)ui.order.size(), rows = (n + COLS - 1) / COLS;
    const float pos = ui.scrollFrom + (ui.gridScroll - ui.scrollFrom) * animPos(ui.scrollStart);
    addHit(ui, RAIL_W, CLIP_Y, 1280 - RAIL_W, FOOTER_Y - CLIP_Y, touch::HIT_SCROLL, touch::SCROLL_GRID, PITCH_Y);
    c.setClip(RAIL_W, CLIP_Y, 1280 - RAIL_W, FOOTER_Y - CLIP_Y);
    for (int r = std::max(0, (int)floorf(pos)); r < rows; r++) {
        const int y = GRID_Y + (int)lroundf((r - pos) * PITCH_Y);
        if (y >= FOOTER_Y) break;
        for (int col = 0; col < COLS && r * COLS + col < n; col++) {
            const int x = CONTENT_X + col * CARD_PITCH;
            drawCard(ui, ui.order[r * COLS + col], x, y, r * COLS + col == ui.gridPos);
            const int top = std::max(y, CLIP_Y);
            addHit(ui, x, top, CARD_W, std::min(y + CARD_H, FOOTER_Y) - top, touch::HIT_GRID, r * COLS + col);
        }
    }
    if (ui.gridScroll + 1 < rows) c.fadeDown(CONTENT_X, FOOTER_Y - 56, CONTENT_W, 56, theme::BG);
    c.resetClip();
    if (rows > 1) {   // where the row is in the library
        const int track = FOOTER_Y - GRID_Y - 8, th = std::max(28, track / rows);
        c.fillRound(1256, GRID_Y, 4, track, 2, theme::TRACK);
        c.fillRound(1256, GRID_Y + (track - th) * ui.gridScroll / (rows - 1), 4, th, 2, theme::MUTED);
    }
}

// ---------------------------------------------------------------- screen
void drawLibrary(UI& ui) {
    Canvas& c = ui.cv;
    const Library& lib = ui.lib;
    if (ui.cards.size() != lib.games.size()) viewChanged(ui);
    uint64_t ns = 0;
    int hooked = 0;
    for (size_t i = 1; i < lib.games.size(); i++) {
        ns += lib.games[i].stats.playtimeNs;
        hooked += lib.games[i].hook == HookState::Installed || lib.games[i].hook == HookState::Stale;
    }
    const bool scout = ui.section == SEC_SCOUT;
    std::string sub = i18n::plural("library.games", (int)lib.games.size() - 1) + DOT;
    sub += scout ? i18n::plural("scout.hooked", hooked) : i18n::fmt("game.played_time", {{"time", fmtHours(ns)}});
    screenTitle(ui, ui.section == SEC_RECENT ? TR("sort.recent") : scout ? TR("hint.scout") : TR("nav.library"), sub);

    if (ui.order.empty()) {   // nothing found: say what to do
        c.fillRound(CONTENT_X, HERO_Y, CONTENT_W, HERO_H, theme::R_CARD, theme::SURFACE);
        c.strokeRound(CONTENT_X, HERO_Y, CONTENT_W, HERO_H, theme::R_CARD, 1, theme::BORDER_STRONG);
        const int cx = CONTENT_X + CONTENT_W / 2;
        textCenter(ui, cx, HERO_Y + 76, theme::T_SECTION, TR("library.empty"), theme::TEXT, SEMIBOLD);
        textCenter(ui, cx, HERO_Y + 110, theme::T_SMALL, TR("library.empty_help"), theme::TEXT2);
        const std::string label = TR("hint.rescan");
        const int w = ui.font.measure(theme::T_BODY, label, SEMIBOLD) + 86;
        c.fillRound(cx - w / 2, HERO_Y + 146, w, 44, 22, theme::GOLD);
        text(ui, cx - w / 2 + 30, HERO_Y + 175, theme::T_BODY, "A", theme::GOLD_TEXT, BOLD);
        text(ui, cx - w / 2 + 56, HERO_Y + 175, theme::T_BODY, label, theme::GOLD_TEXT, SEMIBOLD);
        addHit(ui, cx - w / 2, HERO_Y + 146, w, 44, touch::HIT_BUTTON, plat::BTN_A);
        return;
    }
    int right = CONTENT_X + CONTENT_W;
    if (ui.section == SEC_LIBRARY) {   // the order in use
        const std::string s = TR(SORT_KEYS[ui.sortMode]);
        const int w = ui.font.measure(theme::T_SMALL, s, SEMIBOLD) + 58, x = right - w, y = 44;
        c.fillRound(x, y, w, 40, 20, theme::SURFACE);
        c.strokeRound(x, y, w, 40, 20, 1, theme::BORDER_STRONG);
        text(ui, x + 18, y + 26, theme::T_SMALL, s, theme::TEXT, SEMIBOLD);
        const float ax = x + w - 24, ay = y + 21;
        c.line(ax - 5, ay - 3, ax, ay + 2, 2, theme::TEXT2);
        c.line(ax, ay + 2, ax + 5, ay - 3, 2, theme::TEXT2);
        addHit(ui, x - 8, y - 8, w + 16, 56, touch::HIT_BUTTON, plat::BTN_X);
        right = x - 20;
    }
    if ((int)ui.order.size() > COLS * 2) {   // too long to walk through: the page keys (the footer has its 5 actions)
        const std::string s = TR("library.page");
        const int gw = ui.font.measure(16, "ZL/ZR", BOLD) + 18, x = right - gw - 8 - ui.font.measure(theme::T_SMALL, s);
        buttonGlyph(ui, x, 64, "ZL/ZR");
        text(ui, x + gw + 8, 70, theme::T_SMALL, s, theme::TEXT2);
        addHit(ui, x - 6, 40, gw / 2 + 6, 48, touch::HIT_BUTTON, plat::BTN_ZL);
        addHit(ui, x + gw / 2, 40, right - x - gw / 2, 48, touch::HIT_BUTTON, plat::BTN_ZR);
    }
    drawHero(ui, ui.order[ui.gridPos]);
    drawGrid(ui);
}

void drawMenu(UI& ui) {
    Canvas& c = ui.cv;
    const std::vector<int> items = menuItems(ui);
    const bool sort = ui.menu == MENU_SORT;
    const bool hidden = ui.menu == MENU_HIDDEN;   // achievements to show again: any number of them, 8 at a time
    const int total = (int)items.size(), n = std::min(8, total), top = std::max(0, std::min(ui.menuCur - n / 2, total - n));
    const int now = hidden ? -1 : sort ? ui.librarySort : ui.achFilter;
    int x, y;
    const int w = hidden ? 640 : 420, h = 84 + n * 52 + 72;
    modalFrame(ui, w, h, theme::GOLD, x, y);
    text(ui, x + 32, y + 52, theme::T_SECTION, TR(hidden ? "hidden.title" : sort ? "sort.title" : "filter.title"), theme::TEXT, SEMIBOLD);
    if (total > n) textRight(ui, x + w - 32, y + 50, theme::T_SMALL, std::to_string(ui.menuCur + 1) + " / " + std::to_string(total), theme::TEXT2);
    for (int i = top; i < top + n; i++) {
        const int ry = y + 76 + (i - top) * 52;
        if (i == ui.menuCur) {
            c.fillRound(x + 20, ry, w - 40, 48, theme::R_TILE, theme::RAISED);
            c.strokeRound(x + 20, ry, w - 40, 48, theme::R_TILE, theme::FOCUS, theme::GOLD);
        }
        std::string label;
        if (hidden) {
            const Achievement& a = ui.lib.games[ui.sel].hiddenAchs[items[i]];
            label = a.hidden ? std::string(TR("ach.hidden_name")) + " (" + a.id + ")" : a.name;
        } else label = TR(sort ? SORT_KEYS[items[i]] : filterKey(items[i]));
        text(ui, x + 40, ry + 31, theme::T_BODY, label, i == ui.menuCur ? theme::TEXT : theme::TEXT2, SEMIBOLD, w - 80);
        if (items[i] == now) drawCheck(c, x + w - 52, ry + 24, 26, theme::GOLD);
        addHit(ui, x + 20, ry, w - 40, 52, touch::HIT_MENU, i);
    }
    std::vector<Action> actions = {{"A", TR(hidden ? "hint.show_again" : "hint.apply")}};
    if (hidden) actions.push_back({"X", TR("hint.link")});
    actions.push_back({"B", TR("hint.close")});
    modalActions(ui, x + 32, y + h - 38, actions);
}

void drawSkeleton(UI& ui, const std::string& what, double frac) {
    Canvas& c = ui.cv;
    c.clear(theme::BG);
    c.fillRect(0, 0, RAIL_W, 720, theme::BG_RAIL);
    c.fillRect(RAIL_W - 1, 0, 1, 720, theme::BORDER);
    drawTrophy(c, 45, 52, 28, theme::GOLD);
    text(ui, 72, 60, theme::T_LOGO, "TrophyNX", theme::TEXT, BOLD);
    for (int i = 0; i < 4; i++) c.fillRound(28, 292 + i * 56, 208 - (i % 2) * 40, 32, theme::R_TILE, theme::SURFACE);
    text(ui, CONTENT_X, 66, theme::T_SECTION, what, theme::TEXT, SEMIBOLD, CONTENT_W);
    bar(c, CONTENT_X, 86, CONTENT_W, theme::BAR_H, frac, theme::GOLD);
    c.fillRound(CONTENT_X, HERO_Y, CONTENT_W, HERO_H, theme::R_CARD, theme::SURFACE);
    c.fillRound(CONTENT_X + 24, HERO_Y + 24, HERO_H - 48, HERO_H - 48, theme::R_TILE, theme::RAISED);
    for (int i = 0; i < 3; i++) c.fillRound(CONTENT_X + 250, HERO_Y + 50 + i * 48, 420 - i * 110, 24, theme::R_TILE, theme::RAISED);
    for (int i = 0; i < COLS; i++) {
        const int x = CONTENT_X + i * CARD_PITCH;
        c.fillRound(x, GRID_Y, CARD_W, CARD_H, theme::R_CARD, theme::SURFACE);
        c.fillRound(x + 12, GRID_Y + 12, TILE_W, TILE_H, theme::R_TILE, theme::RAISED);
        c.fillRound(x + 12, GRID_Y + 112, TILE_W, 16, 8, theme::RAISED);
        c.fillRound(x + 12, GRID_Y + 140, TILE_W / 2, 14, 7, theme::RAISED);
    }
}
