// TrophyNX app UI: a game's page (new look): its achievements on the left, its progress and its tools on the right, and
// the details of one achievement. The buttons are in ui_nav.cpp.
#include "ui.h"
#include "overlay_data.h"

static const char* const DOT = " \xC2\xB7 ";
static const int SIDE_X = 912, SIDE_W = 320, LIST_H = ACH_H * ACH_ROWS + 8;

std::vector<int> gameTools(const UI& ui) {
    if (ui.sel == 0) return {TOOL_DEBUG, TOOL_RELOCK};
    std::vector<int> v;
    if (ui.canSend) v.push_back(TOOL_SEND);
    if (ui.canReport && canReport(ui.lib.games[ui.sel])) v.push_back(TOOL_REPORT);
    v.push_back(TOOL_SCOUT);
    if (ui.namesNew) v.push_back(TOOL_NAMES);
    if (!ui.lib.games[ui.sel].hiddenAchs.empty()) v.push_back(TOOL_HIDDEN);
    v.insert(v.end(), {TOOL_CAPTURES, TOOL_DEBUG});
    if (ui.canLogs) v.push_back(TOOL_LOGS);
    v.push_back(TOOL_RELOCK);
    return v;
}

std::vector<int> infoButtons(const UI& ui) {
    const Achievement& a = ui.lib.games[ui.sel].achs[ui.achView[ui.achSel]];
    std::vector<int> v = {INFO_CLOSE};
    if (a.scout && !a.unlocked) v.push_back(INFO_MARK);   // earned before the hook: nothing else can tell
    if (!a.linked.empty()) v.push_back(INFO_UNLINK);
    else if (a.scout) v.push_back(INFO_LINK);
    if (a.scout) v.push_back(INFO_HIDE);
    if (a.unlocked) v.push_back(INFO_RELOCK);
    return v;
}

static const char* const TIER_KEYS[4] = {"tier.bronze", "tier.silver", "tier.gold", "tier.platinum"};

static bool secret(const Achievement& a) { return a.hidden && !a.unlocked; }
static bool hasProgress(const Achievement& a) { return !a.unlocked && !a.hidden && a.rule.showProgress && a.rule.target > 0; }
static std::string progressText(const Achievement& a) {
    const Rule& r = a.rule;
    return fmtNum(floor(std::min(a.value, r.target) / r.divisor * 10) / 10) + " / " + fmtNum(r.target / r.divisor);
}

void loadSteamDetails(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.steamTid = g.id;
    ui.steamDesc.clear();
    if (!g.id) return;
    std::vector<scoutlink::Choice> shown;
    for (const Achievement& a : g.achs) {
        auto en = g.englishNames.find(a.id);   // Scout's list is in English
        shown.push_back({a.steam.empty() ? a.id : a.steam, en == g.englishNames.end() ? a.name : en->second, a.desc});
    }
    ui.steamDesc = scoutlink::steamDetails(g.id, shown);
    ui.steamPsn = scoutlink::names(g.id).store == scoutlink::Store::PlayStation;
}

static const std::string& steamText(const UI& ui, int ach) {
    static const std::string none;
    return ui.steamTid == ui.lib.games[ui.sel].id && ach < (int)ui.steamDesc.size() ? ui.steamDesc[ach] : none;
}

/// The locked achievement closest to its goal, -1 when none has started.
static int nextGoal(const Game& g) {
    int best = -1;
    double most = 0;
    for (size_t i = 0; i < g.achs.size(); i++) {
        const Achievement& a = g.achs[i];
        if (!hasProgress(a)) continue;
        const double f = a.value / a.rule.target;
        if (f > most && f < 1) { most = f; best = (int)i; }
    }
    return best;
}

static void drawMedal(Canvas& c, float x, float y, const Achievement& a, uint32_t bg) {
    const uint32_t col = theme::MEDALS[tierOf(a)];
    c.fillCircle(x, y, 20, a.unlocked ? mixColor(bg, col, 0.22f) : theme::TRACK);
    if (a.unlocked) drawTrophy(c, x, y + 2, 20, col);
    else drawLock(c, x, y + 2, 19, theme::MUTED);
}

// steam: how to unlock it, from the Steam list, for an achievement whose own list says nothing (Scout's often do).
static void drawRow(UI& ui, const Achievement& a, const std::string& steam, int y, bool sel, bool first) {
    Canvas& c = ui.cv;
    const uint32_t bg = sel ? theme::RAISED : theme::SURFACE;
    if (sel) {
        c.fillRound(ACH_X + 6, y + 2, ACH_W - 12, ACH_H - 4, theme::R_TILE, bg);
        c.strokeRound(ACH_X + 6, y + 2, ACH_W - 12, ACH_H - 4, theme::R_TILE, theme::FOCUS, ui.toolFocus ? theme::BORDER_STRONG : theme::GOLD);
    } else if (!first) c.fillRect(ACH_X + 22, y, ACH_W - 44, 1, theme::BORDER);
    if (secret(a)) {
        c.fillCircle(ACH_X + 44, y + ACH_H / 2.f, 20, theme::TRACK);
        textCenter(ui, ACH_X + 44, y + ACH_H / 2 + 7, theme::T_BODY, "?", theme::MUTED, BOLD);
    } else drawMedal(c, ACH_X + 44, y + ACH_H / 2.f, a, bg);

    const int right = ACH_X + ACH_W - 26, tx = ACH_X + 80;
    int used = textRight(ui, right, y + 25, theme::T_SMALL, i18n::fmt("game.plus_points", {{"n", std::to_string(a.points)}}), a.unlocked ? theme::GOLD : theme::TEXT2, SEMIBOLD);
    if (hasProgress(a)) {
        used = std::max(used, textRight(ui, right, y + 45, theme::T_SMALL, progressText(a), theme::TEXT2));
        bar(c, right - 120, y + 50, 120, theme::BAR_CARD_H, a.value / a.rule.target, theme::MEDALS[tierOf(a)]);
        used = std::max(used, 120);
    } else used = std::max(used, textRight(ui, right, y + 48, theme::T_SMALL, a.unlocked ? fmtDateShort(a.unlockTime) : std::string(TR("ach.locked")), theme::TEXT2));

    const int room = right - used - 20 - tx, pill = scoutPill(ui, a, 0, 0, bg, true), fresh = a.isNew ? ui.font.measure(theme::T_TINY, TR("ach.new"), BOLD) + 16 : 0;
    int x = tx + text(ui, tx, y + 25, theme::T_BODY, secret(a) ? TR("ach.hidden_name") : a.name, a.unlocked ? theme::TEXT : theme::TEXT2, SEMIBOLD,
                      room - (pill ? pill + 10 : 0) - (fresh ? fresh + 10 : 0)) + 10;
    if (pill) { scoutPill(ui, a, x, y + 8, bg); x += pill + 10; }
    if (fresh) {
        c.fillRound(x, y + 7, fresh, 23, 11, theme::GOLD);
        text(ui, x + 8, y + 24, theme::T_TINY, TR("ach.new"), theme::GOLD_TEXT, BOLD);
    }
    text(ui, tx, y + 48, theme::T_SMALL, secret(a) ? std::string(TR("ach.hidden")) : a.desc.empty() ? steam : a.desc, theme::TEXT2, REGULAR, room);
}

static void drawList(UI& ui, const Game& g) {
    Canvas& c = ui.cv;
    c.fillRound(ACH_X, ACH_Y, ACH_W, LIST_H, theme::R_CARD, theme::SURFACE);
    c.strokeRound(ACH_X, ACH_Y, ACH_W, LIST_H, theme::R_CARD, 1, theme::BORDER);
    const int n = (int)ui.achView.size(), cx = ACH_X + ACH_W / 2;
    if (!n) {
        const bool none = g.achs.empty(), scout = none && ui.sel != 0;
        const char* title = none ? "empty.none" : ui.achFilter == FILT_UNLOCKED ? "empty.unlocked" : ui.achFilter == FILT_LOCKED ? "empty.all" : "empty.filter";
        textCenter(ui, cx, ACH_Y + 180, theme::T_BODY, TR(title), theme::TEXT, SEMIBOLD);
        if (!scout) return;
        textCenter(ui, cx, ACH_Y + 214, theme::T_SMALL, TR("empty.scout_help"), theme::TEXT2);
        const std::string label = TR("empty.scout");
        const int w = ui.font.measure(theme::T_BODY, label, SEMIBOLD) + 86, x = cx - w / 2, y = ACH_Y + 246;
        c.fillRound(x, y, w, 48, 24, theme::CYAN);
        text(ui, x + 30, y + 31, theme::T_BODY, "A", theme::CYAN_TEXT, BOLD);
        text(ui, x + 56, y + 31, theme::T_BODY, label, theme::CYAN_TEXT, SEMIBOLD);
        addHit(ui, x, y, w, 48, touch::HIT_BUTTON, plat::BTN_A);
        return;
    }
    addHit(ui, ACH_X, ACH_Y, ACH_W, LIST_H, touch::HIT_SCROLL, touch::SCROLL_ACH, ACH_H);
    for (int r = 0; r < ACH_ROWS && ui.achScroll + r < n; r++) {
        const int vi = ui.achScroll + r, y = ACH_Y + 4 + r * ACH_H;
        drawRow(ui, g.achs[ui.achView[vi]], steamText(ui, ui.achView[vi]), y, vi == ui.achSel, r == 0 || vi == ui.achSel + 1);
        addHit(ui, ACH_X, y, ACH_W, ACH_H, touch::HIT_ACH, vi);
    }
    if (n > ACH_ROWS) {
        const int track = LIST_H - 32, th = std::max(28, track * ACH_ROWS / n);
        c.fillRound(ACH_X + ACH_W + 7, ACH_Y + 16, 4, track, 2, theme::TRACK);
        c.fillRound(ACH_X + ACH_W + 7, ACH_Y + 16 + (track - th) * ui.achScroll / (n - ACH_ROWS), 4, th, 2, theme::MUTED);
    }
}

static void drawSide(UI& ui, const Game& g) {
    Canvas& c = ui.cv;
    const int x = SIDE_X + 22, iw = SIDE_W - 44;
    c.fillRound(SIDE_X, ACH_Y, SIDE_W, LIST_H, theme::R_CARD, theme::SURFACE);
    c.strokeRound(SIDE_X, ACH_Y, SIDE_W, LIST_H, theme::R_CARD, 1, theme::BORDER);
    TierCount t;
    addTiers(t, g);
    int mx = x, y = ACH_Y + 32;
    for (int k = 3; k >= 0; k--) {
        if (!t.all[k]) continue;
        c.fillCircle(mx + 7, y - 6, 7, theme::MEDALS[k]);
        mx += 20 + text(ui, mx + 20, y, theme::T_SMALL, std::to_string(t.got[k]) + "/" + std::to_string(t.all[k]), theme::TEXT, SEMIBOLD) + 14;
    }
    y += 28;
    text(ui, x, y, theme::T_SMALL, i18n::fmt("game.points", {{"points", fmtInt(g.points)}, {"max", fmtInt(g.maxPoints)}}), theme::GOLD, SEMIBOLD, iw);

    const std::vector<int> tools = gameTools(ui);
    const int toolsY = ACH_Y + LIST_H - 8 - (int)tools.size() * 46;
    auto lines = [&](const std::string& s, uint32_t col, int px, int step, int w, int lx, size_t most) {
        for (const std::string& l : ov::wrap(s, w, [&](const std::string& p) { return ui.font.measure(px, p); }, most)) { text(ui, lx, y, px, l, col, REGULAR, w); y += step; }
    };
    // how the save was read, or the hook that needs a new analysis
    uint32_t col = theme::TEXT2;
    std::string status = ui.sel == 0 ? overviewStatus(ui.lib, col) : g.hook == HookState::Stale ? std::string(TR("scout.stale_help")) : gameStatus(g, col);
    if (g.hook == HookState::Stale) col = theme::GOLD;
    if (col == C_SUB) col = theme::TEXT2;
    y += 28;
    const int goal = nextGoal(g);
    lines(status, col, theme::T_SMALL, 23, iw, x, goal >= 0 ? 3 : 5);
    if (goal >= 0 && y + 84 <= toolsY) {
        const Achievement& a = g.achs[goal];
        const int by = y - 10, bh = 84;
        c.fillRound(x - 8, by, iw + 16, bh, theme::R_TILE, theme::RAISED);
        text(ui, x + 6, by + 25, theme::T_TINY, TR("game.next_goal"), theme::GOLD, SEMIBOLD, iw - 12);
        const int pw = textRight(ui, x + iw - 6, by + 51, theme::T_SMALL, progressText(a), theme::TEXT2);
        text(ui, x + 6, by + 51, theme::T_SMALL, a.name, theme::TEXT, SEMIBOLD, iw - 24 - pw);
        bar(c, x + 6, by + 66, iw - 12, theme::BAR_H, a.value / a.rule.target, theme::GOLD);
    }
    static const char* const KEYS[] = {"hint.scout", "hint.captures", "settings.debug", "hint.relock_game", "hidden.title", "hint.send_save", "report.tool", "names.tool", "logs.tool"};
    for (size_t i = 0; i < tools.size(); i++) {
        const int ty = toolsY + (int)i * 46, k = tools[i];
        const bool sel = ui.toolFocus && (int)i == ui.toolSel;
        c.fillRect(x, ty, iw, 1, theme::BORDER);
        if (sel) {
            c.fillRound(SIDE_X + 8, ty + 2, SIDE_W - 16, 43, theme::R_TILE, theme::RAISED);
            c.strokeRound(SIDE_X + 8, ty + 2, SIDE_W - 16, 43, theme::R_TILE, theme::FOCUS, theme::GOLD);
        }
        uint32_t tc = k == TOOL_SCOUT || k == TOOL_NAMES ? theme::CYAN : k == TOOL_SEND ? theme::GOLD : k == TOOL_RELOCK ? theme::DANGER : theme::TEXT;
        int vw = 0;
        if (k == TOOL_SCOUT) {
            static const char* const SHORT[] = {"scout.short.none", "scout.short.analyzed", "scout.short.ready", "scout.short.installed", "scout.short.stale"};
            vw = textRight(ui, x + iw, ty + 30, theme::T_SMALL, TR(SHORT[(int)g.hook]), theme::TEXT2) + 12;
        }
        if (k == TOOL_REPORT) vw = textRight(ui, x + iw, ty + 30, theme::T_SMALL, reportAnswer(ui), theme::TEXT2) + 12;
        if (k == TOOL_NAMES) vw = textRight(ui, x + iw, ty + 30, theme::T_SMALL, std::to_string(ui.names.size()), theme::TEXT2) + 12;
        if (k == TOOL_LOGS && !ui.logsSent.empty()) vw = textRight(ui, x + iw, ty + 30, theme::T_SMALL, ui.logsSent, theme::TEXT2) + 12;
        if (k == TOOL_HIDDEN) vw = textRight(ui, x + iw, ty + 30, theme::T_SMALL, std::to_string(g.hiddenAchs.size()), theme::TEXT2) + 12;
        text(ui, x, ty + 30, theme::T_SMALL, TR(KEYS[k]), tc, SEMIBOLD, iw - vw);
        addHit(ui, SIDE_X, ty, SIDE_W, 46, touch::HIT_TOOL, (int)i);
    }
}

void drawGamePage(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    static const char* const FROM[] = {"overview", "nav.library", "sort.recent", "hint.scout", "nav.library"};
    text(ui, 48, 44, theme::T_SMALL, "B", theme::TEXT2, BOLD);
    const int fw = text(ui, 72, 44, theme::T_SMALL, TR(FROM[ui.section]), theme::TEXT2, SEMIBOLD);
    addHit(ui, 36, 12, fw + 60, 48, touch::HIT_BUTTON, plat::BTN_B);
    if (ui.achFilter != FILT_ALL) {   // what the list leaves out must be visible
        const std::string f = TR(filterKey(ui.achFilter));
        const int w = ui.font.measure(theme::T_SMALL, f, SEMIBOLD) + 32, x = 72 + fw + 24;
        c.fillRound(x, 22, w, 32, 16, theme::RAISED);
        text(ui, x + 16, 44, theme::T_SMALL, f, theme::GOLD, SEMIBOLD);
        addHit(ui, x, 12, w, 48, touch::HIT_BUTTON, plat::BTN_X);
    }

    const int total = (int)g.achs.size();
    const bool done = isComplete(g);
    const uint32_t col = done ? theme::PLATINUM : theme::GOLD;
    int rw = 0;
    if (total) {
        rw = textRight(ui, 1232, 96, theme::T_STAT, fmtPercent(percent(g.unlocked, total)), col, BOLD);
        rw = std::max(rw, textRight(ui, 1232, 130, theme::T_SMALL, i18n::fmt("profile.achievements", {{"unlocked", fmtInt(g.unlocked)}, {"total", fmtInt(total)}}), theme::TEXT2));
    }
    const int room = 1184 - rw - 32;
    text(ui, 48, 98, theme::T_GAME, ui.sel ? g.name : TR("overview.library_set"), theme::TEXT, BOLD, room);
    std::string meta;
    if (ui.sel == 0) meta = TR("overview.library_help");
    else {
        if (!g.stats.valid || !g.stats.launches) meta = TR("game.not_played");
        else {
            meta = i18n::fmt("game.played_time", {{"time", fmtHours(g.stats.playtimeNs)}});
            meta += DOT + i18n::plural("game.launches", g.stats.launches);
            if (g.stats.lastPlayed) meta += DOT + i18n::fmt("game.last_played", {{"date", fmtDateShort(g.stats.lastPlayed)}});
        }
        uint32_t sc;   // support status, and what the repository knows about it
        const SupportLevel lv = supportLevel(g);
        const std::string from = unlockLabel(g, false, sc);
        if (!from.empty()) meta += DOT + from;
        if (from.empty() || (lv != SupportLevel::PlaytimeOnly && lv != SupportLevel::None)) meta += DOT + std::string(supportLabel(lv, false, sc));
        const std::string det = supportDetails(g, lv);
        if (!det.empty()) meta += DOT + det;
    }
    text(ui, 48, 130, theme::T_SMALL, meta, theme::TEXT2, REGULAR, room);
    bar(c, 48, 148, 1184, theme::BAR_H, total ? (double)g.unlocked / total : 0, col);
    drawList(ui, g);
    drawSide(ui, g);
}

// ---------------------------------------------------------------- one achievement
void drawAchInfo(UI& ui) {
    if (ui.achView.empty()) return;
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    const Achievement& a = g.achs[ui.achView[ui.achSel]];
    const std::vector<int> buttons = infoButtons(ui);
    const int w = buttons.size() > 3 ? 920 : 760;
    std::string how = steamText(ui, ui.achView[ui.achSel]);   // the list's own words, then Steam's when they say something else
    if (secret(a) || how == a.desc) how.clear();
    const std::vector<std::string> desc = ov::wrap(secret(a) ? std::string(TR("ach.hidden")) : a.desc.empty() ? how : a.desc, w - 64, [&](const std::string& s) { return ui.font.measure(theme::T_BODY, s); }, 6);
    const std::vector<std::string> fromSteam = how.empty() || a.desc.empty() ? std::vector<std::string>()
        : ov::wrap(i18n::fmt("ach.steam_says", {{"text", how}, {"store", ui.steamPsn ? "PlayStation" : "Steam"}}), w - 64, [&](const std::string& s) { return ui.font.measure(theme::T_SMALL, s); }, 4);
    const int h = 270 + (int)desc.size() * 30 + (hasProgress(a) ? 44 : 0) + (a.scout || a.hookBeside() ? 30 : 0) + (fromSteam.empty() ? 0 : 20 + (int)fromSteam.size() * 26);
    int x, y;
    modalFrame(ui, w, h, theme::MEDALS[tierOf(a)], x, y);
    if (secret(a)) c.fillCircle(x + 56, y + 60, 24, theme::TRACK), textCenter(ui, x + 56, y + 68, theme::T_SECTION, "?", theme::MUTED, BOLD);
    else drawMedal(c, x + 56, y + 60, a, theme::MODAL);
    text(ui, x + 96, y + 55, theme::T_SECTION, secret(a) ? TR("ach.hidden_name") : a.name, theme::TEXT, SEMIBOLD, w - 128);
    text(ui, x + 96, y + 82, theme::T_SMALL, std::string(TR(TIER_KEYS[tierOf(a)])) + DOT + i18n::fmt("game.plus_points", {{"n", std::to_string(a.points)}}), theme::GOLD, SEMIBOLD);
    int ly = y + 132;
    for (const std::string& l : desc) { text(ui, x + 32, ly, theme::T_BODY, l, theme::TEXT); ly += 30; }
    if (!fromSteam.empty()) {
        ly += 6;
        for (const std::string& l : fromSteam) { text(ui, x + 32, ly, theme::T_SMALL, l, theme::TEXT2); ly += 26; }
        ly += 6;
    }
    ly += 6;
    text(ui, x + 32, ly, theme::T_SMALL, a.unlocked ? i18n::fmt("ach.unlocked_on", {{"date", fmtDate(a.unlockTime)}}) : std::string(TR("ach.locked")), a.unlocked ? theme::SUCCESS : theme::TEXT2, SEMIBOLD);
    if (hasProgress(a)) {
        ly += 32;
        const int pw = text(ui, x + 32, ly, theme::T_SMALL, progressText(a), theme::TEXT2);
        bar(c, x + 48 + pw, ly - 9, w - 80 - pw, theme::BAR_H, a.value / a.rule.target, theme::MEDALS[tierOf(a)]);
    }
    if (a.scout || a.hookBeside()) {
        std::string s = TR(a.scout ? "ach.from_scout" : "ach.also_scout"), ids;
        for (const std::string& id : a.linked) ids += (ids.empty() ? "" : ", ") + id;
        if (!ids.empty()) s = i18n::fmt("ach.linked", {{"ids", ids}});
        ly += 30;
        text(ui, x + 32, ly, theme::T_SMALL, s, theme::CYAN, REGULAR, w - 64);
    }
    std::vector<std::string> labels;
    static const char* const KEYS[] = {"hint.close", "hint.relock", "hint.hide", "hint.mark", "hint.link", "hint.unlink"};   // by INFO_
    int good = 0;
    for (int b : buttons) {
        labels.push_back(TR(KEYS[b]));
        if (b == INFO_MARK || b == INFO_LINK || b == INFO_UNLINK) good++;   // they come first
    }
    choiceButtons(ui, x + 32, y + h - 80, labels, ui.infoSel, theme::GOLD, theme::DANGER, good);
}
