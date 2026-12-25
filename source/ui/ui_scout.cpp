// TrophyNX app UI: Scout, the panel of a game, in three steps always shown: identify the game on Steam or PlayStation (for the names),
// analyze its code, match what was found to the names and install the hook. The work itself is in scout/, called
// through scoutlink.h; what fails there is said in plain words here, and in Scout's own words in Tools > Last analysis.
#include "ui.h"
#include "overlay_data.h"
#include <chrono>

static const std::string DOT = " \xC2\xB7 ";

std::string hookLabel(HookState s, uint32_t& col) {
    switch (s) {
        case HookState::Installed: col = theme::CYAN; return TR("scout.state.installed");
        case HookState::Stale: col = theme::GOLD; return TR("scout.state.stale");
        case HookState::Ready: col = theme::TEXT2; return TR("scout.state.ready");
        case HookState::Analyzed: col = theme::TEXT2; return TR("scout.state.analyzed");
        default: col = theme::MUTED; return TR("scout.state.none");
    }
}

std::string scoutSummary(const Game& g, uint32_t& col) {
    std::string s = hookLabel(g.hook, col);
    int n = g.scoutAdded + g.scoutBeside;
    if (n) s += DOT + i18n::plural("scout.achievements", n);
    return s;
}

int scoutPill(UI& ui, const Achievement& a, int x, int y, uint32_t bg, bool measureOnly) {
    if (!a.scout && !a.hookBeside()) return 0;
    const std::string s = a.scout ? "SCOUT" : "+ SCOUT";
    int w = ui.font.measure(12, s) + 14;
    if (measureOnly) return w;
    uint32_t col = a.scout ? theme::CYAN : theme::MUTED;
    ui.cv.fillRound(x, y, w, 20, 10, mixColor(bg, col, 0.25f));
    ui.font.draw(ui.cv, x + 7, y + 2, 12, s, a.scout ? theme::CYAN : theme::TEXT2);
    return w;
}

/// A text about where the names are searched. site: the website asked, when the network is what matters.
static std::string storeText(const UI& ui, const char* key, bool site = false) {
    const bool psn = ui.scoutStore == scoutlink::Store::PlayStation;
    return i18n::fmt(key, {{"store", psn ? site ? "TrueTrophies" : "PlayStation" : "Steam"}});
}

static void say(UI& ui, const std::string& s, bool bad = false) { ui.scoutMsg = s; ui.scoutMsgBad = bad; }

/// A failure: plain words on the screen, Scout's own kept for its details page (its log has them too).
static void sayFailed(UI& ui, const char* key, const std::string& raw) {
    say(ui, TR(key), true);
    ui.scoutRaw = raw;
}

void openScout(UI& ui) {
    if (ui.scoutTid != ui.lib.games[ui.sel].id) {   // another game: its analysis isn't needed any more
        scoutlink::release();
        ui.scoutRep = scoutlink::Report();
        ui.scoutRaw.clear();
        ui.scoutPending = false;
        ui.scoutTid = ui.lib.games[ui.sel].id;
    }
    ui.prefs = loadPrefs(plat::dataDir());
    ui.scoutMsg.clear();
    ui.scoutMsgBad = false;
    ui.scoutTyped.clear();
    ui.scoutScript = scoutlink::hasScript(ui.scoutTid);
    ui.scoutNames = scoutlink::names(ui.scoutTid);
    ui.scoutRecorder = scoutlink::recorderInstalled(ui.scoutTid);
    ui.scoutRecording = scoutlink::recording(ui.scoutTid);
    ui.scout = 1;
}

void closeScout(UI& ui, bool seeAchievements) {
    ui.scout = 0;
    if (ui.scoutChanged) { ui.scoutChanged = false; applyNewLists(ui); }
    if (seeAchievements) {
        openGamePage(ui);   // the classic look: the focus on its list
        return;
    }
    if (ui.screen == SCR_GAME && !ui.classic) loadSteamDetails(ui);
}

bool scoutCanRemove(const Game& g) { return g.hook == HookState::Installed || g.hook == HookState::Stale || g.scoutAdded || g.scoutBeside; }

// ---------------------------------------------------------------- what the main button does now
enum Act { ACT_START, ACT_ANALYZE,   // START: no names yet, taken from Steam first
            ACT_INSTALL, ACT_SEE };

static bool analyzed(const UI& ui) { return ui.scoutRep.done && ui.scoutTid == ui.lib.games[ui.sel].id; }

static bool byScript(const UI& ui) { return ui.scoutScript && !ui.scoutRecording; }

static Act mainAct(const UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    if (ui.scoutPending) return ACT_INSTALL;
    if (ui.scoutRecording) return ACT_ANALYZE;   // makes the normal hook again
    if (g.hook == HookState::Installed && !g.achs.empty() && !(ui.scoutNames.wanted && !analyzed(ui))) return ACT_SEE;   // else: names it has now
    return ui.scoutNames.count || byScript(ui) ? ACT_ANALYZE : ACT_START;
}
static const char* mainLabel(const UI& ui) {
    switch (mainAct(ui)) {
        case ACT_INSTALL: return TR("hint.install_hook");
        case ACT_SEE: return TR("library.see");
        case ACT_ANALYZE: return analyzed(ui) || ui.lib.games[ui.sel].hook != HookState::None ? TR("hint.analyze_again") : TR("scout.start");
        default: return TR("scout.start");
    }
}
/// The other way on: names from another game, or no names at all.
static const char* otherLabel(const UI& ui) {
    return mainAct(ui) == ACT_START ? TR("scout.no_steam") : ui.scoutNames.count ? TR("scout.other_game") : TR("hint.steam_names");
}

// ---------------------------------------------------------------- drawing
static const int W = 860, H = 584, X = (1280 - W) / 2, Y = (720 - H) / 2, TX = X + 42, TW = W - 84;

static int wrapped(UI& ui, int x, int base, int px, const std::string& s, uint32_t col, int w, int step, size_t lines) {
    for (const std::string& l : ov::wrap(s, w, [&](const std::string& t) { return ui.font.measure(px, t); }, lines)) {
        text(ui, x, base, px, l, col, REGULAR, w);
        base += step;
    }
    return base;
}

/// The frame, the title and the three steps. now: the step being worked on (0 none). Returns the y under them.
static int drawSteps(UI& ui, const char* title, int now) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    dialogFrame(ui, X, Y, W, H, theme::CYAN);
    text(ui, TX, Y + 46, theme::T_SMALL, "SCOUT" + DOT + g.name, theme::CYAN, SEMIBOLD, TW);
    text(ui, TX, Y + 90, theme::T_TITLE, title, theme::TEXT, SEMIBOLD, TW);
    const bool done[3] = {ui.scoutNames.count > 0 || byScript(ui), analyzed(ui) || g.hook != HookState::None, g.hook == HookState::Installed && !ui.scoutPending};
    if (!now) now = !done[0] && !done[1] ? 1 : !done[1] ? 2 : !done[2] && ui.scoutPending ? 3 : 0;
    const std::string what[3] = {byScript(ui) ? std::string(TR("scout.script_known")) : done[0] ? ui.scoutNames.game : std::string(TR("scout.step1")), TR("scout.step2"), TR("scout.step3")};
    static const char* const NAMES[3] = {"scout.step1_name", "scout.step2_name", "scout.step3_name"};
    const int w = (TW - 32) / 3, h = 104, y = Y + 112;
    for (int i = 0; i < 3; i++) {
        const int x = TX + i * (w + 16);
        const bool on = i + 1 == now, ok = done[i] && !on;
        c.fillRound(x, y, w, h, theme::R_CARD, theme::RAISED);
        c.strokeRound(x, y, w, h, theme::R_CARD, on ? 2 : 1, on ? theme::CYAN : theme::BORDER);
        c.fillCircle(x + 32, y + 30, 16, ok ? theme::GOLD : on ? theme::CYAN : theme::TRACK);
        if (ok) drawCheck(c, x + 32, y + 30, 22, theme::GOLD_TEXT);
        else textCenter(ui, x + 32, y + 37, theme::T_BODY, std::to_string(i + 1), on ? theme::CYAN_TEXT : theme::TEXT2, BOLD);
        text(ui, x + 58, y + 37, theme::T_BODY, TR(NAMES[i]), ok || on ? theme::TEXT : theme::TEXT2, SEMIBOLD, w - 70);
        wrapped(ui, x + 16, y + 68, theme::T_SMALL, what[i], theme::TEXT2, w - 28, 23, 2);
    }
    return y + h;
}

/// The result of the last action, in a coloured box. Returns the y under it.
static int drawMessage(UI& ui, int y) {
    if (ui.scoutMsg.empty()) return y;
    const uint32_t col = ui.scoutMsgBad ? theme::DANGER : theme::CYAN;
    const std::vector<std::string> l = ov::wrap(ui.scoutMsg, TW - 44, [&](const std::string& t) { return ui.font.measure(theme::T_SMALL, t); }, 3);
    const int h = 24 + (int)l.size() * 25;
    ui.cv.fillRound(TX, y, TW, h, theme::R_TILE, mixColor(theme::MODAL, col, 0.14f));
    ui.cv.strokeRound(TX, y, TW, h, theme::R_TILE, 1, mixColor(theme::MODAL, col, 0.5f));
    for (size_t i = 0; i < l.size(); i++) text(ui, TX + 22, y + 30 + (int)i * 25, theme::T_SMALL, l[i], theme::TEXT);
    return y + h;
}

/// A frame drawn while the work runs (the main loop is waiting for it): step 1 or 2, how far, and how to stop.
static void drawBusy(UI& ui, int step, const std::string& what, const std::string& detail, double frac, const char* note) {
    static auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    static std::string shown;
    const auto now = std::chrono::steady_clock::now();
    if (what == shown && now - last < std::chrono::milliseconds(150)) return;   // each frame waits for the screen
    last = now;
    shown = what;
    int stride;
    ui.cv.px = plat::beginDraw(stride);
    ui.cv.stride = stride;
    ui.cv.resetClip();
    Canvas& c = ui.cv;
    c.clear(theme::BG);
    const int y = drawSteps(ui, step == 1 ? storeText(ui, "scout.title_steam").c_str() : TR("scout.title_analyze"), step) + 44;
    text(ui, TX, y, theme::T_BODY, what, theme::TEXT, SEMIBOLD, TW);
    if (frac >= 0) {
        bar(c, TX, y + 18, TW, 8, frac, theme::CYAN);
        text(ui, TX, y + 58, theme::T_SMALL, detail, theme::TEXT2, REGULAR, TW);
    } else for (int i = 0; i < 3; i++) c.fillRound(TX, y + 20 + i * 52, TW - i * 90, 40, theme::R_TILE, theme::RAISED);   // where the results will be
    wrapped(ui, TX, Y + H - 58, theme::T_SMALL, TR(note), theme::TEXT2, TW, 24, 2);
    ui.hits.clear();
    plat::endDraw();
}

void drawScoutProgress(UI& ui, const std::string& what, const std::string& detail, double frac) {
    drawBusy(ui, 2, what, detail, std::max(0.0, std::min(1.0, frac)), "scout.wait_stop");
}

// ---------------------------------------------------------------- the work
void scoutAnalyze(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.icons.clear();   // drawn again afterwards: the analysis needs the memory
    ui.iconCache.clear();
    plat::keepAwake(true);
    scoutlink::analyze(g.id, g.name, [&](int step, int steps, const std::string& title, const std::string& detail, double frac) {
        const std::string what = i18n::fmt("scout.step", {{"step", std::to_string(step)}, {"steps", std::to_string(steps)}}) + DOT + title;
        drawBusy(ui, 2, what, detail, (step - 1 + std::max(0.0, std::min(1.0, frac))) / steps, "scout.wait");
    }, ui.scoutRep);
    plat::keepAwake(false);
    ui.scoutTid = g.id;
    ui.scoutPending = false;
    ui.scoutRaw = ui.scoutRep.error;
    ui.scoutNames = scoutlink::names(g.id);   // the analysis can find a PlayStation list by itself
    Game& m = ui.lib.games[ui.sel];
    if (!ui.scoutRep.done) { sayFailed(ui, "scout.failed", ui.scoutRep.error); return; }
    // A switch found in the scripts is worth more than a recorder nobody asked for (still in Tools).
    const bool record = ui.scoutRep.recordOnly && (ui.scoutRecording || !ui.scoutRep.scriptOff);
    ui.scoutPending = ui.scoutRep.hook || record;
    if (m.hook < HookState::Ready) m.hook = ui.scoutPending ? HookState::Ready : HookState::Analyzed;
    if (ui.scoutRep.script && ui.scoutRep.hook) say(ui, i18n::plural("scout.script_ready", ui.scoutRep.achievements));
    else if (ui.scoutRep.script) say(ui, i18n::fmt(ui.scoutRep.otherMod ? "scout.script_mod" : "scout.script_other", {{"file", ui.scoutRep.target}}), true);
    else if (ui.scoutRep.hook) say(ui, i18n::fmt("scout.can_unlock", {{"n", std::to_string(ui.scoutRep.achievements)}, {"named", std::to_string(ui.scoutRep.named)}}));
    else if (record) say(ui, TR(ui.scoutRecording ? "scout.record_ready" : "scout.record_only"));
    else if (ui.scoutRep.scriptOff) say(ui, TR("scout.found_switch"));
    else if (ui.scoutRep.scriptCode) say(ui, TR("scout.found_code"));
    else say(ui, TR("scout.not_found"), true);
}

void scoutInstall(UI& ui) {
    Game& g = ui.lib.games[ui.sel];
    int added = 0, merged = 0;
    std::string why;
    if (!scoutlink::install(g.id, added, merged, why)) { sayFailed(ui, "scout.install_failed", why); return; }
    forgetStalePatch(plat::dataDir(), g.id);
    g.hook = HookState::Installed;
    ui.scoutChanged = true;
    ui.scoutPending = false;
    ui.scoutRecorder = scoutlink::recorderInstalled(g.id);
    if (ui.scoutRep.recordOnly) say(ui, TR("scout.installed_record"));
    else if (ui.prefs.hideScout && added) say(ui, i18n::fmt("scout.installed_hidden", {{"n", std::to_string(added)}}), true);
    else if (ui.scoutRep.script) say(ui, TR("scout.script_installed"));
    else say(ui, i18n::fmt("scout.installed", {{"added", std::to_string(added)}, {"merged", std::to_string(merged)}}));
}

void scoutUninstall(UI& ui) {
    Game& g = ui.lib.games[ui.sel];
    std::string why;
    if (!scoutlink::uninstall(g.id, why)) { sayFailed(ui, "scout.uninstall_failed", why); return; }
    forgetStalePatch(plat::dataDir(), g.id);
    g.hook = HookState::Ready;
    ui.scoutChanged = true;
    ui.scoutRecorder = ui.scoutPending = false;
    say(ui, TR("scout.uninstalled"));
}

static scoutlink::TickFn steamTick(UI& ui) {
    return [&ui] {
        drawBusy(ui, 1, storeText(ui, "loading.steam", true), "", -1, "scout.wait_steam");
        return !plat::stopHeld();
    };
}

/// False (and what to say) when a request for names didn't work. Stopped by the player: nothing to say.
static bool steamOk(UI& ui, scoutlink::Net r, const std::string& why) {
    if (r == scoutlink::Net::Ok) return true;
    if (r == scoutlink::Net::Cancelled) say(ui, "");
    else {
        const bool none = r == scoutlink::Net::NoList;
        say(ui, storeText(ui, none ? "scout.names_empty" : "scout.steam_offline", !none), true);
        ui.scoutRaw = why;
    }
    return false;
}

static scoutlink::Net search(UI& ui, const std::string& typed, std::vector<scoutlink::SteamApp>& found, int& likely, std::string& why) {
    const Game& g = ui.lib.games[ui.sel];
    const std::string& name = typed.empty() ? g.name : typed;
    if (ui.scoutStore == scoutlink::Store::PlayStation) return scoutlink::psnSearch(g.id, name, !typed.empty(), found, likely, steamTick(ui), why);
    return scoutlink::steamSearch(g.id, name, !typed.empty(), found, likely, steamTick(ui), why);
}

// Fails: the search page stays, where another game can be picked or its name typed.
static void fetchNames(UI& ui, const scoutlink::SteamApp& app) {
    std::string why;
    if (!steamOk(ui, scoutlink::steamFetch(app, ui.scoutTid, steamTick(ui), why), why)) return;
    ui.scout = 1;
    ui.scoutNames = scoutlink::names(ui.scoutTid);
    ui.scoutRep = scoutlink::Report();   // made without these names
    ui.scoutPending = false;
    if (ui.scoutAuto) { scoutAnalyze(ui); return; }
    const bool psn = ui.scoutNames.store == scoutlink::Store::PlayStation;
    say(ui, i18n::plural("scout.names_ok", ui.scoutNames.count, {{"store", psn ? "PlayStation" : "Steam"}}));
}

// In ui.scoutStore. typed: the player's own words, "" for the game's name. The likely game has the focus, but the player
// chooses. False: stopped, nothing changed.
static bool searchSteam(UI& ui, const std::string& typed) {
    std::string why;
    std::vector<scoutlink::SteamApp> found;
    int exact = -1;
    say(ui, "");
    const scoutlink::Net r = search(ui, typed, found, exact, why);
    if (r == scoutlink::Net::Cancelled) return false;   // back where the search was started
    ui.scoutTyped = typed;
    ui.scout = 2;
    ui.scoutSel = ui.scoutTop = 0;
    ui.scoutApps = found;
    if (!steamOk(ui, r, why)) return true;
    if (found.empty()) say(ui, storeText(ui, "scout.names_none"), true);
    if (exact > 0) ui.scoutSel = exact;
    ui.scoutTop = std::max(0, ui.scoutSel - SCOUT_ROWS + 1);
    return true;
}

static scoutlink::Store otherStore(const UI& ui) {
    return ui.scoutStore == scoutlink::Store::Steam ? scoutlink::Store::PlayStation : scoutlink::Store::Steam;
}
/// The same search on the other platform.
static void switchStore(UI& ui) {
    const scoutlink::Store before = ui.scoutStore;
    ui.scoutStore = otherStore(ui);
    if (!searchSteam(ui, ui.scoutTyped)) ui.scoutStore = before;
}

// The names, then the analysis, without a question when the game is found under its own title: on Steam, else on
// PlayStation. The list opens only when several games could be it. No names (offline, unknown on both): analyzed without
// them, and the result says why.
void scoutStart(UI& ui) {
    if (ui.scoutNames.count || byScript(ui)) { scoutAnalyze(ui); return; }
    std::string why;
    std::vector<scoutlink::SteamApp> found;
    int likely = -1;
    say(ui, "");
    scoutlink::Net r = scoutlink::Net::Ok;
    for (scoutlink::Store s : {scoutlink::Store::Steam, scoutlink::Store::PlayStation}) {
        ui.scoutStore = s;
        r = search(ui, "", found, likely, why);
        if (r == scoutlink::Net::Cancelled || r == scoutlink::Net::Offline) break;
        if (found.empty()) continue;
        if (likely < 0 || !found[likely].sure) {
            ui.scout = 2;
            ui.scoutTyped.clear();
            ui.scoutAuto = true;
            ui.scoutApps = found;
            ui.scoutSel = std::max(0, likely);
            ui.scoutTop = std::max(0, ui.scoutSel - SCOUT_ROWS + 1);
            return;
        }
        r = scoutlink::steamFetch(found[likely], ui.scoutTid, steamTick(ui), why);
        ui.scoutNames = scoutlink::names(ui.scoutTid);
        if (r != scoutlink::Net::NoList) break;
    }
    if (r == scoutlink::Net::Cancelled) return;
    const bool offline = r == scoutlink::Net::Offline;
    scoutAnalyze(ui);
    if (!ui.scoutNames.count && ui.scoutRep.done) say(ui, ui.scoutMsg + " " + TR(offline ? "scout.no_names_offline" : "scout.no_names"), ui.scoutMsgBad);
}

// ---------------------------------------------------------------- input
static void steamInput(UI& ui, uint32_t down) {
    const int n = (int)ui.scoutApps.size();
    if ((down & plat::BTN_X) || (!n && (down & plat::BTN_A))) {   // nothing to pick: A types a name too
        std::string name, why;
        if (plat::keyboard(storeText(ui, "scout.steam_type"), ui.scoutTyped.empty() ? ui.lib.games[ui.sel].name : ui.scoutTyped, name, why)) searchSteam(ui, name);
        else if (!why.empty()) sayFailed(ui, "scout.no_keyboard", why);
        return;
    }
    if (down & plat::BTN_B) { ui.scout = 1; say(ui, ""); return; }
    if (down & plat::BTN_R) { switchStore(ui); return; }
    if (ui.scoutAuto && (down & plat::BTN_Y)) { ui.scout = 1; scoutAnalyze(ui); return; }   // none of them
    if (!n) return;
    if (down & plat::BTN_UP) ui.scoutSel = (ui.scoutSel + n - 1) % n;
    if (down & plat::BTN_DOWN) ui.scoutSel = (ui.scoutSel + 1) % n;
    if (ui.scoutSel < ui.scoutTop) ui.scoutTop = ui.scoutSel;
    if (ui.scoutSel >= ui.scoutTop + SCOUT_ROWS) ui.scoutTop = ui.scoutSel - SCOUT_ROWS + 1;
    if (down & plat::BTN_A) { const scoutlink::SteamApp app = ui.scoutApps[ui.scoutSel]; fetchNames(ui, app); }
}

static void startAnalysis(UI& ui) {   // recording is only asked for in Tools: from here, the hook that unlocks
    if (ui.scoutRecording) scoutRecordOff(ui);
    else scoutAnalyze(ui);
}

void scoutInput(UI& ui, uint32_t down) {
    if (ui.scout >= 3) { scoutToolInput(ui, down); return; }
    if (ui.scout == 2) { steamInput(ui, down); return; }
    const Act act = mainAct(ui);
    if (down & plat::BTN_A) switch (act) {
        case ACT_INSTALL: scoutInstall(ui); break;
        case ACT_SEE: closeScout(ui, true); break;
        case ACT_ANALYZE: startAnalysis(ui); break;
        default: scoutStart(ui); break;
    }
    else if (down & plat::BTN_X) { if (act == ACT_START) startAnalysis(ui); else if (!byScript(ui)) {
        ui.scoutAuto = false;
        ui.scoutStore = ui.scoutNames.store;   // Steam when there are none yet
        searchSteam(ui, "");
    } }
    else if (down & plat::BTN_Y) openScoutTools(ui);
    else if (down & plat::BTN_B) closeScout(ui, false);
}

// ---------------------------------------------------------------- screens
static void drawSteamList(UI& ui) {
    Canvas& c = ui.cv;
    int y = drawSteps(ui, storeText(ui, "scout.steam_title").c_str(), 1) + 14;
    if (!ui.scoutMsg.empty()) y = drawMessage(ui, y) + 8;
    const int n = (int)ui.scoutApps.size(), rowH = 40;
    if (!n) wrapped(ui, TX, y + 26, theme::T_SMALL, storeText(ui, "scout.steam_none") + " " +
                    i18n::fmt("scout.try_store", {{"store", ui.scoutStore == scoutlink::Store::Steam ? "PlayStation" : "Steam"}}), theme::TEXT2, TW, 25, 3);
    ui.scoutRows = SCOUT_ROWS;
    ui.scoutCount = n;
    ui.scoutSelect = true;
    addHit(ui, X, y, W, SCOUT_ROWS * rowH, touch::HIT_SCROLL, touch::SCROLL_SCOUT, rowH);
    for (int i = 0; i < SCOUT_ROWS && ui.scoutTop + i < n; i++, y += rowH) {
        const int k = ui.scoutTop + i;
        const bool sel = k == ui.scoutSel;
        addHit(ui, TX, y, TW, rowH, touch::HIT_SCOUT, k);
        if (sel) {
            c.fillRound(TX, y, TW, rowH - 2, theme::R_TILE, theme::RAISED);
            c.strokeRound(TX, y, TW, rowH - 2, theme::R_TILE, theme::FOCUS, theme::CYAN);
        }
        text(ui, TX + 18, y + 26, theme::T_BODY, ui.scoutApps[k].name, sel ? theme::TEXT : theme::TEXT2, SEMIBOLD, TW - 36);
    }
    std::vector<Action> a;
    if (n) a.push_back({"A", TR("hint.use_names")});
    a.push_back({"X", TR("hint.type")});
    a.push_back({"R", ui.scoutStore == scoutlink::Store::Steam ? "PlayStation" : "Steam"});
    if (ui.scoutAuto) a.push_back({"Y", TR("hint.no_names")});
    a.push_back({"B", TR("hint.back")});
    modalActions(ui, TX, Y + H - 36, a);
}

void drawScout(UI& ui) {
    if (ui.scout >= 3) { drawScoutTool(ui); return; }
    if (ui.scout == 2) { drawSteamList(ui); return; }
    const Game& g = ui.lib.games[ui.sel];
    Canvas& c = ui.cv;
    const bool fresh = g.hook == HookState::None && !analyzed(ui);
    int y = drawSteps(ui, TR(fresh ? "scout.title_new" : ui.scoutPending ? "scout.title_found" : "scout.title_done"), 0) + 16;
    y = drawMessage(ui, y);
    if (!ui.scoutMsg.empty()) y += 6;
    const int bottom = Y + H - 126;
    auto line = [&](const std::string& s, uint32_t col) { if (y + 26 <= bottom) y = wrapped(ui, TX, y + 26, theme::T_SMALL, s, col, TW, 25, 2) - 26; };
    if (fresh) line(TR(byScript(ui) ? "scout.script_subtitle" : "scout.subtitle"), theme::TEXT2);
    if (ui.scoutPending && !ui.scoutRep.first.empty()) {   // the first names, to see that they make sense
        std::string names;
        for (const std::string& s : ui.scoutRep.first) names += (names.empty() ? "" : DOT) + s;
        line(names, theme::TEXT2);
    } else if (!fresh) {
        uint32_t col;
        const std::string state = hookLabel(g.hook, col);
        c.fillCircle(TX + 7, y + 20, 6, col);
        text(ui, TX + 24, y + 26, theme::T_BODY, state, col, SEMIBOLD, TW - 24);
        y += 28;
    }
    if (g.scoutAdded) line(i18n::plural("scout.added", g.scoutAdded) + (ui.prefs.hideScout ? DOT + TR("scout.hidden_now") : ""), theme::TEXT2);
    if (g.scoutBeside) line(i18n::plural("scout.beside", g.scoutBeside), theme::TEXT2);
    if (ui.scoutRecorder) line(TR(ui.scoutRecording ? "scout.recorder_off" : "scout.is_recorder"), theme::GOLD);
    if (g.hook == HookState::Stale) line(TR("scout.stale_help"), theme::GOLD);

    // the main button, then the others
    const std::string label = mainLabel(ui);
    const int by = Y + H - 118, bw = ui.font.measure(theme::T_BODY, label, SEMIBOLD) + 82;
    c.fillRound(TX, by, bw, 48, 24, theme::CYAN);
    text(ui, TX + 26, by + 31, theme::T_BODY, "A", theme::CYAN_TEXT, BOLD);
    text(ui, TX + 54, by + 31, theme::T_BODY, label, theme::CYAN_TEXT, SEMIBOLD);
    addHit(ui, TX, by, bw, 48, touch::HIT_BUTTON, plat::BTN_A);
    std::vector<Action> a = {{"Y", TR("hint.tools")}, {"B", TR("hint.close")}};
    if (!byScript(ui)) a.insert(a.begin(), {"X", otherLabel(ui)});
    modalActions(ui, TX, Y + H - 36, a);
}
