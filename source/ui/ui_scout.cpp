// TrophyNX app UI: Scout. The panel of a game (A on the Scout tab or on a game's page): analyze it, install or remove
// its unlock hook, get its names from Steam. The work itself is in scout/, called through scoutlink.h.
#include "ui.h"
#include "overlay_data.h"
#include <chrono>

static const std::string DOT = "  \xC2\xB7  ";

std::string hookLabel(HookState s, uint32_t& col) {
    switch (s) {
        case HookState::Installed: col = C_SCOUT; return TR("scout.state.installed");
        case HookState::Stale: col = C_GOLD; return TR("scout.state.stale");
        case HookState::Ready: col = C_SUB; return TR("scout.state.ready");
        case HookState::Analyzed: col = C_SUB; return TR("scout.state.analyzed");
        default: col = C_DIM; return TR("scout.state.none");
    }
}

std::string scoutSummary(const Game& g, uint32_t& col) {
    std::string s = hookLabel(g.hook, col);
    int n = g.scoutAdded + g.scoutBeside;
    if (n) s += DOT + i18n::plural("scout.achievements", n);
    return s;
}

int scoutPill(UI& ui, const Achievement& a, int x, int y, uint32_t bg, bool measureOnly) {
    if (!a.scout && !a.hasHookMem) return 0;
    const std::string s = a.scout ? "SCOUT" : "+ SCOUT";
    int w = ui.font.measure(12, s) + 14;
    if (measureOnly) return w;
    uint32_t col = a.scout ? C_SCOUT : C_DIM;
    ui.cv.fillRound(x, y, w, 20, 10, mixColor(bg, col, 0.25f));
    ui.font.draw(ui.cv, x + 7, y + 2, 12, s, a.scout ? C_SCOUT : C_SUB);
    return w;
}

void openScout(UI& ui) {
    if (ui.scoutTid != ui.lib.games[ui.sel].id) {   // another game: its analysis isn't needed any more
        scoutlink::release();
        ui.scoutRep = scoutlink::Report();
        ui.scoutTid = ui.lib.games[ui.sel].id;
    }
    ui.prefs = loadPrefs(plat::dataDir());
    ui.scoutMsg.clear();
    ui.scoutMsgBad = false;
    ui.scoutRecorder = scoutlink::recorderInstalled(ui.scoutTid);
    ui.scoutRecording = scoutlink::recording(ui.scoutTid);
    ui.scout = 1;
}

static void say(UI& ui, const std::string& s, bool bad = false) { ui.scoutMsg = s; ui.scoutMsgBad = bad; }

// The analysis' own loading screen: 7 steps, the current one's title and detail (Scout's words, in English).
static void drawWork(UI& ui, const std::string& title, const std::string& step, const std::string& detail, double frac,
                     const char* note = "scout.wait") {
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    Canvas& c = ui.cv;
    c.clear(C_BG);
    auto center = [&](int y, int px, const std::string& s, uint32_t col) {
        std::string t = ui.font.ellipsize(px, s, 1100);
        ui.font.draw(c, 640 - ui.font.measure(px, t) / 2, y, px, t, col);
    };
    c.fillCircle(640, 220, 56, 0xFF232733);
    drawTrophy(c, 640, 226, 68, C_SCOUT);
    center(300, 30, title, C_TEXT);
    center(352, 18, step, C_SUB);
    progressBar(c, 340, 396, 600, 8, std::max(0.0, std::min(1.0, frac)), C_SCOUT);
    center(420, 15, detail, C_DIM);
    center(480, 16, TR(note), C_SUB);
    plat::endDraw();
}

static void drawStep(UI& ui, const std::string& game, int step, int steps, const std::string& title, const std::string& detail, double frac) {
    drawWork(ui, i18n::fmt("scout.analyzing", {{"game", game}}),
             i18n::fmt("scout.step", {{"step", std::to_string(step)}, {"steps", std::to_string(steps)}}) + DOT + title, detail,
             (step - 1 + std::max(0.0, std::min(1.0, frac))) / steps);
}

void drawScoutProgress(UI& ui, const std::string& what, const std::string& detail, double frac) {
    drawWork(ui, what, detail, "", frac, "scout.wait_stop");
}

void scoutAnalyze(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.icons.clear();   // drawn again afterwards: the analysis needs the memory
    ui.heroGi = -1;
    ui.heroIcon = Image();
    plat::keepAwake(true);
    auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    int shown = 0;
    scoutlink::analyze(g.id, g.name, [&](int step, int steps, const std::string& title, const std::string& detail, double frac) {
        auto now = std::chrono::steady_clock::now();
        if (step == shown && now - last < std::chrono::milliseconds(150)) return;   // each frame waits for the screen
        shown = step;
        last = now;
        drawStep(ui, g.name, step, steps, title, detail, frac);
    }, ui.scoutRep);
    plat::keepAwake(false);
    ui.scoutTid = g.id;
    Game& m = ui.lib.games[ui.sel];
    if (!ui.scoutRep.done) { say(ui, i18n::fmt("scout.failed", {{"error", ui.scoutRep.error}}), true); return; }
    if (m.hook < HookState::Ready) m.hook = ui.scoutRep.hook || ui.scoutRep.recordOnly ? HookState::Ready : HookState::Analyzed;
    if (ui.scoutRep.hook) say(ui, TR("scout.found"));
    else say(ui, ui.scoutRep.recordOnly ? TR(ui.scoutRecording ? "scout.record_ready" : "scout.record_only") : TR("scout.not_found"));
}

void scoutInstall(UI& ui) {
    Game& g = ui.lib.games[ui.sel];
    int added = 0, merged = 0;
    std::string why;
    if (!scoutlink::install(g.id, added, merged, why)) { say(ui, i18n::fmt("scout.install_failed", {{"error", why}}), true); return; }
    forgetStalePatch(plat::dataDir(), g.id);
    g.hook = HookState::Installed;
    ui.scoutChanged = true;
    ui.scoutRecorder = scoutlink::recorderInstalled(g.id);
    if (ui.scoutRep.recordOnly) say(ui, TR("scout.installed_record"));
    else if (ui.prefs.hideScout && added) say(ui, i18n::fmt("scout.installed_hidden", {{"n", std::to_string(added)}}), true);
    else say(ui, i18n::fmt("scout.installed", {{"added", std::to_string(added)}, {"merged", std::to_string(merged)}}));
}

static void uninstall(UI& ui) {
    Game& g = ui.lib.games[ui.sel];
    std::string why;
    if (!scoutlink::uninstall(g.id, why)) { say(ui, i18n::fmt("scout.uninstall_failed", {{"error", why}}), true); return; }
    forgetStalePatch(plat::dataDir(), g.id);
    g.hook = HookState::Ready;
    ui.scoutChanged = true;
    ui.scoutRecorder = false;
    say(ui, TR("scout.uninstalled"));
}

// Fails: back to the Steam page, where another game can be picked or its name typed.
static void fetchNames(UI& ui, const scoutlink::SteamApp& app) {
    ui.loadingKey = "loading.steam";
    drawLoading(ui, 0, 0);
    std::string summary, why;
    if (scoutlink::steamFetch(app, ui.lib.games[ui.sel].id, summary, why)) {
        ui.scout = 1;
        say(ui, i18n::fmt("scout.names_ok", {{"list", summary}}));
    } else {
        ui.scout = 2;
        say(ui, i18n::fmt("scout.names_failed", {{"error", why}}), true);
    }
    ui.loadingKey = "loading.reading";
}

// typed: the player's own words, "" for the game's name
static void searchSteam(UI& ui, const std::string& typed = "") {
    ui.loadingKey = "loading.steam";
    drawLoading(ui, 0, 0);
    int exact = -1;
    std::string why;
    if (!typed.empty()) ui.scoutTyped = typed;
    ui.scoutSel = ui.scoutTop = 0;
    ui.scout = 2;   // whatever happens, a name can be typed from there
    bool ok = scoutlink::steamSearch(typed.empty() ? ui.lib.games[ui.sel].name : typed, !typed.empty(), ui.scoutApps, exact, why);
    ui.loadingKey = "loading.reading";
    if (!ok) { say(ui, i18n::fmt("scout.names_failed", {{"error", why}}), true); return; }
    ui.scoutMsg.clear();
    if (ui.scoutApps.empty()) say(ui, TR("scout.names_none"), true);
    if (exact >= 0 && exact < (int)ui.scoutApps.size()) {
        ui.scoutSel = exact;
        ui.scoutTop = std::max(0, exact - SCOUT_ROWS + 1);
        fetchNames(ui, ui.scoutApps[exact]);
    }
}

// The hook can be removed: its patch, or achievements left in the list by one deleted by hand.
static bool canRemove(const Game& g) { return g.hook == HookState::Installed || g.hook == HookState::Stale || g.scoutAdded || g.scoutBeside; }
static bool canInstall(const UI& ui) { return (ui.scoutRep.hook || ui.scoutRep.recordOnly) && ui.scoutTid == ui.lib.games[ui.sel].id; }

void scoutInput(UI& ui, uint32_t down) {
    const Game& g = ui.lib.games[ui.sel];
    if (ui.scout >= 3) { scoutToolInput(ui, down); return; }
    if (ui.scout == 2) {
        int n = (int)ui.scoutApps.size();
        if ((down & plat::BTN_X) || (!n && (down & plat::BTN_A))) {   // nothing to pick: A types a name too
            std::string name, why;
            if (plat::keyboard(TR("scout.steam_type"), ui.scoutTyped.empty() ? g.name : ui.scoutTyped, name, why)) searchSteam(ui, name);
            else say(ui, why, true);
            return;
        }
        if (down & plat::BTN_B) { ui.scout = 1; ui.scoutMsg.clear(); return; }
        if (!n) return;
        if (down & plat::BTN_UP) ui.scoutSel = (ui.scoutSel + n - 1) % n;
        if (down & plat::BTN_DOWN) ui.scoutSel = (ui.scoutSel + 1) % n;
        if (ui.scoutSel < ui.scoutTop) ui.scoutTop = ui.scoutSel;
        if (ui.scoutSel >= ui.scoutTop + SCOUT_ROWS) ui.scoutTop = ui.scoutSel - SCOUT_ROWS + 1;
        if (down & plat::BTN_A) { fetchNames(ui, ui.scoutApps[ui.scoutSel]); }
        return;
    }
    // Recording is only asked for in Tools: analyzing from here makes the hook that unlocks
    if ((down & plat::BTN_A) && ui.scoutRecording) scoutRecordOff(ui);
    else if (down & plat::BTN_A) scoutAnalyze(ui);
    else if ((down & plat::BTN_Y) && canInstall(ui)) scoutInstall(ui);
    else if ((down & plat::BTN_MINUS) && canRemove(g)) uninstall(ui);
    else if (down & plat::BTN_X) { ui.scoutTyped.clear(); searchSteam(ui); }
    else if (down & plat::BTN_L) openScoutTools(ui);
    else if (down & plat::BTN_B) {
        ui.scout = 0;
        if (ui.scoutChanged) { ui.scoutChanged = false; applyNewLists(ui); }
    }
}

static void drawSteamList(UI& ui, int x, int y, int w, int h) {
    Canvas& c = ui.cv;
    ui.font.draw(c, x + 32, y + 24, 24, TR("scout.steam_title"), C_TEXT, w - 64);
    ui.font.draw(c, x + 32, y + 62, 16, ui.scoutApps.empty() ? TR("scout.steam_none") : TR("scout.steam_pick"), C_SUB, w - 64);
    int ry = y + 104;
    const int rowH = 40;
    addHit(ui, x, ry, w, SCOUT_ROWS * rowH, touch::HIT_SCROLL, touch::SCROLL_SCOUT, rowH);
    for (int i = 0; i < SCOUT_ROWS && ui.scoutTop + i < (int)ui.scoutApps.size(); i++, ry += rowH) {
        int k = ui.scoutTop + i;
        addHit(ui, x + 16, ry, w - 32, rowH, touch::HIT_SCOUT, k);
        if (k == ui.scoutSel) c.fillRound(x + 16, ry, w - 32, rowH - 2, 8, C_PANEL_HI);
        ui.font.draw(c, x + 32, ry + 7, 18, ui.scoutApps[k].name, k == ui.scoutSel ? C_TEXT : C_SUB, w - 64);
    }
    if (!ui.scoutMsg.empty()) {
        const std::vector<std::string> lines = ov::wrap(ui.scoutMsg, w - 64, [&](const std::string& t) { return ui.font.measure(16, t); }, 2);
        for (size_t i = 0; i < lines.size(); i++) ui.font.draw(c, x + 32, y + h - 98 + (int)i * 21, 16, lines[i], ui.scoutMsgBad ? C_RED : C_GREEN, w - 64);
    }
    ui.scoutRows = SCOUT_ROWS;
    ui.scoutCount = (int)ui.scoutApps.size();
    ui.scoutSelect = true;
    int hx = x + 32;
    if (!ui.scoutApps.empty()) buttonHint(ui, hx, y + h - 46, "A", TR("hint.use_names"));
    buttonHint(ui, hx, y + h - 46, "X", TR("hint.type_name"));
    buttonHint(ui, hx, y + h - 46, "B", TR("hint.back"));
}

void drawScout(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    const int w = 1064, h = 560, x = 108, y = 64;
    c.fillRect(0, 0, 1280, 720, 0xC8000000);
    modalHits(ui);
    if (ui.scout >= 3) { drawScoutTool(ui); return; }
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, C_SCOUT);
    if (ui.scout == 2) { drawSteamList(ui, x, y, w, h); return; }

    const int tx = x + 32, tw = w - 64;
    ui.font.draw(c, tx, y + 24, 24, i18n::fmt("scout.title", {{"game", g.name}}), C_TEXT, tw);
    ui.font.draw(c, tx, y + 62, 16, TR("scout.subtitle"), C_SUB, tw);
    c.fillRect(tx, y + 96, tw, 1, C_LINE);

    uint32_t col;
    std::string state = hookLabel(g.hook, col);
    int ly = y + 112;
    c.fillCircle(tx + 7, ly + 12, 6, col);
    ui.font.draw(c, tx + 24, ly, 20, state, col, tw - 24);
    ly += 32;
    auto line = [&](const std::string& s, uint32_t lc) { ui.font.draw(c, tx + 24, ly, 16, s, lc, tw - 24); ly += 24; };
    if (g.scoutAdded) line(i18n::plural("scout.added", g.scoutAdded) + (ui.prefs.hideScout ? DOT + TR("scout.hidden_now") : ""), C_SUB);
    if (g.scoutBeside) line(i18n::plural("scout.beside", g.scoutBeside), C_SUB);
    if (ui.scoutRecorder) { line(TR("scout.is_recorder"), C_GOLD); if (ui.scoutRecording) line(TR("scout.recorder_off"), C_GOLD); }
    if (g.hook == HookState::Stale) line(TR("scout.stale_help"), C_GOLD);

    const scoutlink::Report& r = ui.scoutRep;
    if (r.done && ui.scoutTid == g.id) {
        ly += 10;
        ui.font.draw(c, tx, ly, 14, TR("scout.last"), C_DIM);
        ly += 24;
        if (r.hook) line(i18n::fmt("scout.can_unlock", {{"n", std::to_string(r.achievements)}, {"named", std::to_string(r.named)}}), C_TEXT);
        if (!r.target.empty()) line(r.target, C_SUB);
        for (const scoutlink::Check& k : r.checks) {   // Scout's own words, in English like its log
            if (ly > y + h - 130) break;
            c.fillCircle(tx + 32, ly + 11, 4, k.ok ? C_GREEN : C_RED);
            ui.font.draw(c, tx + 46, ly, 15, k.name + ": " + k.detail, C_SUB, tw - 46);
            ly += 22;
        }
    }
    if (!ui.scoutMsg.empty()) {
        c.fillRect(tx, y + h - 106, tw, 1, C_LINE);
        const std::vector<std::string> lines = ov::wrap(ui.scoutMsg, tw, [&](const std::string& t) { return ui.font.measure(16, t); }, 2);
        for (size_t i = 0; i < lines.size(); i++) ui.font.draw(c, tx, y + h - 98 + (int)i * 21, 16, lines[i], ui.scoutMsgBad ? C_RED : C_GREEN, tw);
    }
    int hx = tx, hy = y + h - 46;
    buttonHint(ui, hx, hy, "A", r.done && ui.scoutTid == g.id ? TR("hint.analyze_again") : TR("hint.analyze"));
    if (canInstall(ui)) buttonHint(ui, hx, hy, "Y", TR("hint.install_hook"));
    if (canRemove(g)) buttonHint(ui, hx, hy, "-", TR("hint.remove_hook"));
    buttonHint(ui, hx, hy, "X", TR("hint.steam_names"));
    buttonHint(ui, hx, hy, "L", TR("hint.tools"));
    buttonHint(ui, hx, hy, "B", TR("hint.close"));
}
