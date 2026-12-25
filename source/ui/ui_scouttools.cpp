// TrophyNX app UI: Scout's tools (Y in a game's Scout panel): the live check of the running game, the memory search, and
// recording a game's functions to choose which one unlocks an achievement. The work is in scout/, through scoutlink.h.
#include "ui.h"
#include "overlay_data.h"
#include <chrono>

static const int PX = 80, PY = 36, PW = 1120, PH = 624, TX = PX + 32, TW = PW - 64, LINE_H = 30;

static void say(UI& ui, const std::string& s, bool bad = false) { ui.scoutMsg = s; ui.scoutMsgBad = bad; }
static std::string tr(const std::string& key) { return TR(key.c_str()); }
static void go(UI& ui, int page) { ui.scout = page; ui.scoutSel = ui.scoutTop = 0; }

static const Game* gameOf(const UI& ui, uint64_t tid) {
    for (const Game& g : ui.lib.games) if (g.id == tid) return &g;
    return nullptr;
}
static std::string gameName(const UI& ui, uint64_t tid) {
    const Game* g = gameOf(ui, tid);
    char b[17];
    snprintf(b, sizeof(b), "%016llX", (unsigned long long)tid);
    return g ? g->name : b;
}
static std::vector<scoutlink::Choice> shownChoices(const UI& ui, uint64_t tid) {
    std::vector<scoutlink::Choice> out;
    if (const Game* g = gameOf(ui, tid))
        for (const Achievement& a : g->achs) out.push_back({a.id, a.name, a.desc});
    return out;
}

// ------------------------------------------------------------------------------------------------ what each page shows

enum { TOOL_CHECK, TOOL_MEM, TOOL_RECORD, TOOL_EVENTS, TOOL_AGAIN, TOOL_LAST, TOOL_REMOVE, TOOL_COUNT };
static const char* const TOOL_KEYS[TOOL_COUNT] = {"check", "mem", "record", "events", "again", "last", "remove"};

static const char* stateKey(livecheck::State s) {
    using S = livecheck::State;
    switch (s) {
        case S::NoService: return "no_service";
        case S::NoGame: return "no_game";
        case S::NoDetails: return "no_details";
        case S::NoHook: return "no_hook";
        case S::OtherBuild: return "other_build";
        case S::NotInstalled: return "not_installed";
        case S::NotApplied: return "not_applied";
        case S::Waiting: return "waiting";
        case S::Works: return "works";
        case S::NoMatch: return "no_match";
        case S::Recording: return "recording";
    }
    return "no_game";
}

static uint32_t stateColor(livecheck::State s) {
    using S = livecheck::State;
    if (s == S::Works || s == S::Recording || s == S::Waiting) return theme::SUCCESS;
    return s == S::NoGame || s == S::NoHook ? theme::TEXT2 : theme::GOLD;
}

/// What the running game's hook recorded can be shown as a list (else Scout's own words).
static bool seenList(const UI& ui) { return !ui.scoutCheck.seen.empty() && !ui.scoutDetails; }

/// The achievement of the app's list that a recorded one is: by its id, or the ids linked to it.
static const Achievement* seenAch(const UI& ui, const livecheck::Seen& s) {
    const Game* g = gameOf(ui, ui.scoutCheck.tid);
    if (!g) return nullptr;
    for (const Achievement& a : g->achs)
        if (a.id == s.id || std::find(a.aliases.begin(), a.aliases.end(), s.id) != a.aliases.end()) return &a;
    for (const Achievement& a : g->achs) if (!s.name.empty() && a.name == s.name) return &a;
    return nullptr;
}
/// Found by Scout under a number or a code, and nobody said yet which achievement it is.
static bool unnamed(const Achievement* a, const livecheck::Seen& s) { return a && s.name.empty() && scoutUnnamed(*a); }

struct Line { std::string text; int px; uint32_t col; };
struct Page {
    std::string title;
    std::vector<Line> top;
    std::vector<scout::Row> rows;
    bool select = true;   ///< false: only text to scroll
    std::vector<std::pair<std::string, std::string>> hints;   ///< button, label
};

static void wrapInto(UI& ui, std::vector<std::string>& out, const std::string& text, int px, int width) {
    for (const std::string& l : ov::wrap(text, width, [&](const std::string& s) { return ui.font.measure(px, s); }, 8)) out.push_back(l);
}

static Page pageOf(UI& ui) {
    Page p;
    auto top = [&](const std::string& s, int px, uint32_t col) {
        std::vector<std::string> lines;
        wrapInto(ui, lines, s, px, TW);
        for (const std::string& l : lines) p.top.push_back({l, px, col});
    };
    if (ui.scout == 3) {
        const Game& g = ui.lib.games[ui.sel];
        p.title = i18n::fmt("scout.tools", {{"game", g.name}});
        top(tr(std::string("scout.tool.") + TOOL_KEYS[ui.scoutSel] + ".help"), 16, theme::TEXT2);
        while (p.top.size() < 2) p.top.push_back({"", 16, theme::TEXT2});   // the list stays in place
        for (int i = 0; i < TOOL_COUNT; i++) {
            std::string v;
            if (i == TOOL_RECORD) v = TR(ui.scoutRecording ? "scout.on" : "scout.off");
            if (i == TOOL_EVENTS) v = std::to_string(ui.scoutEvents.size());
            p.rows.push_back({tr(std::string("scout.tool.") + TOOL_KEYS[i]), v});
        }
        p.hints = {{"A", TR("hint.open")}, {"B", TR("hint.back")}};
    } else if (ui.scout == 4) {
        const livecheck::Report& r = ui.scoutCheck;
        p.title = r.tid ? i18n::fmt("scout.check.title", {{"game", gameName(ui, r.tid)}}) : TR("scout.tool.check");
        if (ui.scoutCheckScript) top(TR("scout.check.script"), 19, theme::TEXT2);
        else top(i18n::fmt((std::string("scout.check.") + stateKey(r.state)).c_str(), {{"n", std::to_string(r.recorded)}, {"total", std::to_string(r.total)}}), 19, stateColor(r.state));
        if (r.state == livecheck::State::Recording) top(tr(std::string("scout.check.") + "step" + std::to_string(r.step)), 16, theme::TEXT2);
        if (r.new_metadata) top(TR("scout.check.new_metadata"), 16, theme::GOLD);
        if (seenList(ui)) {
            if (std::any_of(r.seen.begin(), r.seen.end(), [&](const livecheck::Seen& s) { return unnamed(seenAch(ui, s), s); }))
                top(TR("scout.seen.help"), 16, theme::TEXT2);
            for (const livecheck::Seen& s : r.seen) {
                const Achievement* a = seenAch(ui, s);
                std::string v = s.fresh ? TR("scout.seen.new") : "";
                if (unnamed(a, s)) v += (v.empty() ? "" : "  \xC2\xB7  ") + std::string(TR("scout.seen.which"));
                p.rows.push_back({a ? a->name : s.name.empty() ? s.id : s.name, v});
            }
            const livecheck::Seen& now = r.seen[std::min<size_t>(std::max(0, ui.scoutSel), r.seen.size() - 1)];
            const Achievement* a = seenAch(ui, now);
            if (a && a->scout) p.hints.push_back({"A", TR("hint.link")});
        } else if (!r.ran.empty()) {
            for (const livecheck::Ran& x : r.ran) p.rows.push_back({x.function, "\xC3\x97 " + std::to_string(x.times)});
            p.hints.push_back({"A", TR("hint.choose_ach")});
        } else {
            p.select = false;   // Scout's own words, in English like its log
            std::vector<std::string> lines;
            for (const std::string& l : r.lines) wrapInto(ui, lines, l, 16, TW - 16);
            for (const std::string& l : lines) p.rows.push_back({l, ""});
        }
        p.hints.push_back({"X", TR("hint.check_again")});
        if (!r.seen.empty()) p.hints.push_back({"R", TR(ui.scoutDetails ? "hint.back_list" : "hint.details")});
        if (ui.namesNew && gameOf(ui, r.tid)) p.hints.push_back({"L", TR("hint.share_names")});
        if (ui.scoutDirect && gameOf(ui, r.tid)) p.hints.push_back({"Y", TR("hint.scout")});
        p.hints.push_back({"B", TR("hint.back")});
    } else if (ui.scout == 5) {
        const scout::View& v = ui.scoutView;
        p.title = tr("scout.mem." + v.page);
        for (size_t i = 0; i < v.top.size(); i++) top(v.top[i], 16, i ? theme::TEXT2 : theme::TEXT);
        p.rows = v.rows;
        p.select = v.sel >= 0;
        if (!p.select) {
            std::vector<std::string> lines;
            for (const scout::Row& r : v.rows) wrapInto(ui, lines, r.text, 17, TW - 16);
            p.rows.clear();
            for (const std::string& l : lines) p.rows.push_back({l, ""});
        }
        for (const scout::Hint& h : v.hints) p.hints.push_back({h.button, tr("hint.mem." + h.id)});
    } else if (ui.scout == 6) {
        p.title = TR("scout.pick_title");
        top(ui.scoutCheck.ran[ui.scoutPick].function, 16, theme::TEXT2);
        for (const scoutlink::Choice& c : ui.scoutChoices) p.rows.push_back({c.name, c.desc});
        p.hints = {{"A", TR("hint.mem.pick")}, {"B", TR("hint.back")}};
    } else if (ui.scout == 9) {
        p.title = TR("link.title");
        top(i18n::fmt("link.help", {{"name", ui.linkName}}), 16, theme::TEXT2);
        for (size_t i = 0; i < ui.scoutChoices.size(); i++) {
            const scoutlink::Choice& c = ui.scoutChoices[i];
            p.rows.push_back({c.name, (int)i == ui.linkLikely ? std::string(TR("link.likely")) + "  \xC2\xB7  " + c.desc : c.desc});
        }
        p.hints = {{"A", TR("hint.link")}, {"B", TR("hint.cancel")}};
    } else if (ui.scout == 8) {   // Scout's own words, in English like its log
        const scoutlink::Report& r = ui.scoutRep;
        p.title = TR("scout.tool.last");
        p.select = false;
        std::vector<std::string> lines;
        if (!ui.scoutRaw.empty()) wrapInto(ui, lines, ui.scoutRaw, 17, TW - 16);
        if (!r.target.empty()) wrapInto(ui, lines, r.target, 17, TW - 16);
        for (const scoutlink::Check& k : r.checks) wrapInto(ui, lines, std::string(k.ok ? "[ok] " : "[!!] ") + k.name + ": " + k.detail, 17, TW - 16);
        for (const std::string& l : r.scripts) wrapInto(ui, lines, l, 17, TW - 16);
        if (lines.empty()) wrapInto(ui, lines, TR("scout.last_none"), 17, TW - 16);
        for (const std::string& l : lines) p.rows.push_back({l, ""});
        p.hints = {{"B", TR("hint.back")}};
    } else {
        p.title = TR("scout.tool.events");
        top(TR("scout.events_help"), 16, theme::TEXT2);
        for (const scoutlink::Event& e : ui.scoutEvents) {
            std::string name = e.id;
            for (const Achievement& a : ui.lib.games[ui.sel].achs) if (a.id == e.id) name = a.name;
            p.rows.push_back({name, e.function});
        }
        p.hints = {{"A", TR("hint.make_hook")}, {"X", TR("hint.remove_hook")}, {"B", TR("hint.back")}};
    }
    return p;
}

// ------------------------------------------------------------------------------------------------ drawing

// The memory search's number, one box per character: a tap picks a digit, another one raises it.
static void drawDigits(UI& ui, int y) {
    Canvas& c = ui.cv;
    const std::string& d = ui.scoutView.digits;
    const int w = 46, x0 = 640 - (int)d.size() * w / 2;
    for (int i = 0; i < (int)d.size(); i++) {
        const int x = x0 + i * w;
        const bool sel = i == ui.scoutView.caret;
        const std::string s(1, d[i]);
        if (isdigit((unsigned char)d[i])) {
            c.fillRound(x + 2, y, w - 4, 60, 8, sel ? theme::CYAN : theme::RAISED);
            addHit(ui, x, y - 10, w, 80, touch::HIT_SCOUT, i);
        }
        ui.font.draw(c, x + w / 2 - ui.font.measure(32, s) / 2, y + 12, 32, s, sel ? theme::BG : theme::TEXT);
    }
    const std::string help = TR("scout.mem.digits");
    ui.font.draw(c, 640 - ui.font.measure(16, help) / 2, y + 84, 16, help, theme::MUTED);
}

void drawScoutTool(UI& ui) {
    Canvas& c = ui.cv;
    const Page p = pageOf(ui);
    dialogFrame(ui, PX, PY, PW, PH, theme::CYAN);
    ui.font.draw(c, TX, PY + 20, 24, p.title, theme::TEXT, TW);
    int y = PY + 60;
    for (const Line& l : p.top) { ui.font.draw(c, TX, y, l.px, l.text, l.col, TW); y += l.px + 8; }
    c.fillRect(TX, y + 4, TW, 1, theme::BORDER);
    y += 14;

    const int bottom = PY + PH - 100;
    if (ui.scout == 5 && !ui.scoutView.digits.empty()) drawDigits(ui, y + 60);
    else {
        const int n = (int)p.rows.size();
        ui.scoutRows = std::max(1, (bottom - y) / LINE_H);
        ui.scoutCount = n;
        ui.scoutSelect = p.select;
        if (p.select) {
            if (ui.scoutSel < ui.scoutTop) ui.scoutTop = ui.scoutSel;
            if (ui.scoutSel >= ui.scoutTop + ui.scoutRows) ui.scoutTop = ui.scoutSel - ui.scoutRows + 1;
        }
        ui.scoutTop = std::max(0, std::min(ui.scoutTop, n - ui.scoutRows));
        addHit(ui, PX, y, PW, ui.scoutRows * LINE_H, touch::HIT_SCROLL, touch::SCROLL_SCOUT, LINE_H);
        for (int i = 0; i < ui.scoutRows && ui.scoutTop + i < n; i++, y += LINE_H) {
            const int k = ui.scoutTop + i;
            const scout::Row& r = p.rows[k];
            const bool sel = p.select && k == ui.scoutSel;
            if (p.select) addHit(ui, TX - 16, y, TW + 32, LINE_H, touch::HIT_SCOUT, k);
            if (sel) c.fillRound(TX - 12, y, TW + 24, LINE_H - 2, 8, theme::RAISED);
            // the name gets the room the value leaves, at least half of the line
            const int vw = r.value.empty() ? 0 : std::min(ui.font.measure(16, r.value), TW / 2);
            ui.font.draw(c, TX, y + 4, 17, r.text, sel || !p.select ? theme::TEXT : theme::TEXT2, TW - (vw ? vw + 20 : 0));
            if (vw) ui.font.draw(c, TX + TW - vw, y + 5, 16, r.value, sel ? theme::CYAN : theme::MUTED, vw + 2);
        }
        if (n > ui.scoutRows) {   // where we are in the list
            const int track = ui.scoutRows * LINE_H, top = y - std::min(n, ui.scoutRows) * LINE_H;
            const int h = std::max(24, track * ui.scoutRows / n);
            c.fillRound(PX + PW - 12, top + (track - h) * ui.scoutTop / std::max(1, n - ui.scoutRows), 4, h, 2, theme::BORDER);
        }
    }
    const std::string msg = ui.scout == 5 ? ui.scoutView.msg : ui.scoutMsg;
    if (!msg.empty()) {
        std::vector<std::string> lines;
        wrapInto(ui, lines, msg, 16, TW);
        const uint32_t col = ui.scout == 5 ? theme::CYAN : ui.scoutMsgBad ? theme::DANGER : theme::SUCCESS;
        for (size_t i = 0; i < lines.size() && i < 2; i++) ui.font.draw(c, TX, PY + PH - 94 + (int)i * 22, 16, lines[i], col, TW);
    }
    int hx = TX;
    for (const auto& h : p.hints) buttonHint(ui, hx, PY + PH - 42, h.first.c_str(), h.second.c_str());
}

// ------------------------------------------------------------------------------------------------ actions

static void openTools(UI& ui) {
    ui.scoutRecording = scoutlink::recording(ui.lib.games[ui.sel].id);
    ui.scoutEvents = scoutlink::events(ui.lib.games[ui.sel].id);
}

void openScoutTools(UI& ui) {
    scoutlink::start();
    openTools(ui);
    ui.scoutRecordAsk = false;
    ui.scoutMsg.clear();
    go(ui, 3);
}

static void runCheck(UI& ui) {
    ui.loadingKey = "loading.running_game";
    drawLoading(ui, 0, 0);
    ui.scoutCheck = scoutlink::check();
    ui.scoutCheckScript = ui.scoutCheck.state == livecheck::State::NoHook && scoutlink::hasScript(ui.scoutCheck.tid);
    for (int i = 0; i < (int)ui.lib.games.size(); i++) {   // the tools go on with the game that runs
        if (i == ui.sel || ui.lib.games[i].id != ui.scoutCheck.tid) continue;
        ui.sel = i;
        for (int k = 0; k < (int)ui.order.size(); k++) if (ui.order[k] == i) ui.gridPos = k;
        ui.achSel = ui.achScroll = 0;
        buildAchView(ui);
        ui.scoutRecorder = scoutlink::recorderInstalled(ui.scoutCheck.tid);
        openTools(ui);
    }
    ui.loadingKey = "loading.reading";
    ui.scoutMsg.clear();
    ui.scoutDetails = false;
    loadNamesToShare(ui);
    go(ui, 4);
}

void openRunningGame(UI& ui) {
    scoutlink::start();
    runCheck(ui);
    const uint64_t tid = ui.scoutCheck.tid;
    if (gameOf(ui, tid)) {
        auto shown = [&] { return std::any_of(ui.order.begin(), ui.order.end(), [&](int i) { return ui.lib.games[i].id == tid; }); };
        if (ui.screen == SCR_LIBRARY && !shown()) setSection(ui, SEC_LIBRARY);   // Recent leaves some out
        for (int i = 0; i < (int)ui.lib.games.size(); i++) if (ui.lib.games[i].id == tid) ui.sel = i;
        for (int k = 0; k < (int)ui.order.size(); k++) if (ui.order[k] == ui.sel) ui.gridPos = k;
        openScout(ui);   // its names and state, for the other pages
        openTools(ui);
    }
    loadNamesToShare(ui);
    ui.scoutDirect = true;
    go(ui, 4);
}

/// Back to the page it was opened from, which now shows the running game.
static void closeCheck(UI& ui) {
    ui.scoutMsg.clear();
    if (!ui.scoutDirect) { go(ui, 3); return; }
    ui.scoutDirect = false;
    closeScout(ui, false);
    if (ui.screen == SCR_GAME) openGamePage(ui);
}

static void linkSeen(UI& ui) {
    const livecheck::Seen s = ui.scoutCheck.seen[ui.scoutSel];
    const Achievement* a = seenAch(ui, s);
    if (!a || !a->scout) return;
    const int row = ui.scoutSel;
    const std::string id = a->linked.empty() ? a->id : a->linked[0], name = a->name;
    openLink(ui, id, name);
    if (ui.scout != 9) { say(ui, TR("link.none"), true); ui.toast.clear(); return; }
    ui.scoutPick = row;
    ui.linkFromCheck = true;
}

static void openMemory(UI& ui) {
    scoutlink::MemHost h;
    h.gameName = [&ui](uint64_t tid) { return gameName(ui, tid); };
    h.shown = [&ui](uint64_t tid) { return shownChoices(ui, tid); };
    h.progress = [&ui](const std::string& what, const std::string& detail, double frac) {
        static auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        const auto now = std::chrono::steady_clock::now();
        if (plat::stopHeld()) return false;
        if (frac < 1 && now - last < std::chrono::milliseconds(250)) return true;   // each frame waits for the screen
        last = now;
        plat::keepAwake(true);
        drawScoutProgress(ui, what, detail, frac);
        return true;
    };
    std::string why;
    if (!scoutlink::memOpen(h, why)) { say(ui, why, true); return; }
    ui.scoutView = scoutlink::memView();
    go(ui, 5);
    ui.scoutSel = ui.scoutView.sel;
}

static void setRecording(UI& ui, bool on) {
    std::string why;
    const Game& g = ui.lib.games[ui.sel];
    const uint64_t tid = g.id;
    const bool recorder = ui.scoutRecorder;
    // A hook that unlocks: the recording one would replace it and take its achievements out of the list
    const bool works = (g.hook == HookState::Installed && !recorder) || (ui.scoutTid == tid && ui.scoutRep.done && ui.scoutRep.hook);
    if (on && works && !ui.scoutRecordAsk) {
        ui.scoutRecordAsk = true;
        say(ui, TR("scout.record_ask"), true);
        return;
    }
    ui.scoutRecordAsk = false;
    if (!scoutlink::setRecording(tid, on, why)) { say(ui, why, true); return; }
    ui.scoutRecording = on;
    ui.scout = 1;
    scoutAnalyze(ui);   // makes the recording hook, or the normal one again
    if (!on && recorder && ui.scoutRep.done && ui.scoutRep.hook) scoutInstall(ui);   // it takes the recorder's place
}

void scoutRecordOff(UI& ui) { setRecording(ui, false); }

static void pickFunction(UI& ui) {
    ui.scoutPick = ui.scoutSel;
    ui.scoutChoices = scoutlink::choices(ui.scoutCheck.tid, shownChoices(ui, ui.scoutCheck.tid));
    if (ui.scoutChoices.empty()) { say(ui, TR("scout.pick_none"), true); return; }
    ui.scoutMsg.clear();
    go(ui, 6);
}

static void useFunction(UI& ui) {
    const livecheck::Ran ran = ui.scoutCheck.ran[ui.scoutPick];
    const scoutlink::Choice c = ui.scoutChoices[ui.scoutSel];
    std::string why;
    const bool ok = scoutlink::addEvent(ui.scoutCheck.tid, c.id, ran, ui.scoutCheck.build, why);
    go(ui, 4);
    ui.scoutSel = ui.scoutPick;
    openTools(ui);
    if (ok) say(ui, i18n::fmt("scout.event_added", {{"name", c.name}, {"function", ran.function}}));
    else say(ui, why, true);
}

static void memoryInput(UI& ui, uint32_t down) {
    if (ui.scoutView.digits.empty() && !ui.scoutSelect) {   // text: Up / Down scroll it
        if (down & plat::BTN_UP) ui.scoutTop--;
        if (down & plat::BTN_DOWN) ui.scoutTop++;
        down &= ~(uint32_t)(plat::BTN_UP | plat::BTN_DOWN);
    }
    if (!down) return;
    scoutlink::memSelect(ui.scoutSel);   // a tap may have moved it
    const std::string page = ui.scoutView.page;
    const bool stay = scoutlink::memKeys(down);
    plat::keepAwake(false);   // a long search kept the console on
    if (!stay) {
        if (scoutlink::memWroteRule()) ui.scoutChanged = true;
        scoutlink::memClose();
        ui.scoutView = scout::View();
        go(ui, 3);
        ui.scoutSel = TOOL_MEM;
        return;
    }
    ui.scoutView = scoutlink::memView();
    if (ui.scoutView.page != page) ui.scoutTop = 0;
    ui.scoutSel = ui.scoutView.digits.empty() ? ui.scoutView.sel : ui.scoutView.caret;
}

// The real achievements it can be: the ones of the game's page, then the names Scout keeps for the game.
void openLink(UI& ui, const std::string& achId, const std::string& name) {
    const Game& g = ui.lib.games[ui.sel];
    std::vector<scoutlink::Choice> shown;
    for (const Achievement& a : g.achs) if (a.id != achId && !playLogOnly(a) && a.id != TEST_READ_ID) shown.push_back({a.id, a.name, a.desc});
    const size_t own = shown.size();
    scoutlink::start();
    std::vector<scoutlink::Choice> all = scoutlink::choices(g.id, shown);
    const ScoutLinks links = scoutLinks(loadPrefs(plat::dataDir()), g.id);
    auto known = [&](const std::string& id) {   // in the list's file, but left out above, hidden, or linked already
        return id == achId || links.count(id) || std::any_of(g.achs.begin(), g.achs.end(), [&](const Achievement& a) { return a.id == id; }) ||
               std::any_of(g.hiddenAchs.begin(), g.hiddenAchs.end(), [&](const Achievement& a) { return a.id == id; });
    };
    ui.scoutChoices.clear();
    for (size_t i = 0; i < all.size(); i++) if (i < own || !known(all[i].id)) ui.scoutChoices.push_back(all[i]);
    if (ui.scoutChoices.empty()) { ui.toast = TR("link.none"); return; }
    ui.linkFrom = achId;
    ui.linkName = name;
    ui.linkFromCheck = false;
    ui.scoutMsg.clear();
    go(ui, 9);
    ui.linkLikely = -1;   // by the list's order, as far as the player's links follow it: the cursor starts there
    const scoutlink::ByOrder o = linkOrder(ui, {achId});
    for (size_t i = 0; i < ui.scoutChoices.size() && !o.next.empty(); i++)
        if (ui.scoutChoices[i].name == o.next.begin()->second.name) ui.scoutSel = ui.linkLikely = (int)i;
}

void scoutToolInput(UI& ui, uint32_t down) {
    if (ui.scout == 5) { memoryInput(ui, down); return; }
    const int n = ui.scout == 3 ? (int)TOOL_COUNT : ui.scout == 4 ? (int)(seenList(ui) ? ui.scoutCheck.seen.size() : ui.scoutDetails ? 0 : ui.scoutCheck.ran.size())
                : ui.scout == 8 ? 0 : ui.scout == 6 || ui.scout == 9 ? (int)ui.scoutChoices.size() : (int)ui.scoutEvents.size();
    const int step = (down & plat::BTN_DOWN ? 1 : 0) - (down & plat::BTN_UP ? 1 : 0);
    const int page = (down & plat::BTN_RIGHT ? 1 : 0) - (down & plat::BTN_LEFT ? 1 : 0);
    if (n) {
        if (step) ui.scoutSel = (ui.scoutSel + n + step) % n;
        if (page) ui.scoutSel = std::max(0, std::min(n - 1, ui.scoutSel + page * ui.scoutRows));
    } else ui.scoutTop += step + page * ui.scoutRows;   // clamped when drawn

    switch (ui.scout) {
    case 3:
        if (step) { ui.scoutMsg.clear(); ui.scoutRecordAsk = false; }
        if (down & plat::BTN_A) switch (ui.scoutSel) {
            case TOOL_CHECK: runCheck(ui); break;
            case TOOL_MEM: openMemory(ui); break;
            case TOOL_RECORD: setRecording(ui, !ui.scoutRecording); break;
            case TOOL_EVENTS:
                if (ui.scoutEvents.empty()) say(ui, TR("scout.events_none"), true);
                else { ui.scoutMsg.clear(); go(ui, 7); }
                break;
            case TOOL_AGAIN: ui.scout = 1; if (ui.scoutRecording) scoutAnalyze(ui); else scoutStart(ui); break;
            case TOOL_LAST: ui.scoutMsg.clear(); go(ui, 8); break;
            case TOOL_REMOVE:
                if (scoutCanRemove(ui.lib.games[ui.sel])) { ui.scoutMsg.clear(); actConfirm(ui, CONFIRM_HOOK); }
                else say(ui, TR("scout.remove_none"), true);
                break;
        }
        else if (down & plat::BTN_B) { ui.scoutMsg.clear(); ui.scout = 1; }
        break;
    case 4:
        if ((down & plat::BTN_A) && n) { if (seenList(ui)) linkSeen(ui); else pickFunction(ui); }
        else if (down & plat::BTN_X) runCheck(ui);
        else if ((down & plat::BTN_R) && !ui.scoutCheck.seen.empty()) { ui.scoutDetails = !ui.scoutDetails; ui.scoutSel = ui.scoutTop = 0; }
        else if ((down & plat::BTN_L) && ui.namesNew && gameOf(ui, ui.scoutCheck.tid)) actConfirm(ui, CONFIRM_NAMES);
        else if ((down & plat::BTN_Y) && ui.scoutDirect && gameOf(ui, ui.scoutCheck.tid)) { ui.scoutDirect = false; openScout(ui); }
        else if (down & (plat::BTN_B | plat::BTN_MINUS)) closeCheck(ui);
        break;
    case 8:
        if (down & plat::BTN_B) { go(ui, 3); ui.scoutSel = TOOL_LAST; }
        break;
    case 6:
        if (down & plat::BTN_A) useFunction(ui);
        else if (down & plat::BTN_B) { go(ui, 4); ui.scoutSel = ui.scoutPick; }
        break;
    case 9:
        if (!(down & (plat::BTN_A | plat::BTN_B))) break;
        ui.scout = 0;
        {
            const bool back = ui.linkFromCheck;
            const int row = ui.scoutPick;
            if (down & plat::BTN_A) { const scoutlink::Choice c = ui.scoutChoices[ui.scoutSel]; actLink(ui, c); }
            if (back) { go(ui, 4); ui.scoutSel = row; say(ui, ui.toast); ui.toast.clear(); }
        }
        break;
    case 7:
        if ((down & plat::BTN_A) && n) setRecording(ui, false);
        else if ((down & plat::BTN_X) && n) {
            std::string why;
            if (!scoutlink::removeEvent(ui.lib.games[ui.sel].id, ui.scoutEvents[ui.scoutSel].id, why)) say(ui, why, true);
            openTools(ui);
            ui.scoutSel = std::max(0, std::min(ui.scoutSel, (int)ui.scoutEvents.size() - 1));
            if (ui.scoutEvents.empty()) { go(ui, 3); ui.scoutSel = TOOL_EVENTS; }
        }
        else if (down & plat::BTN_B) { go(ui, 3); ui.scoutSel = TOOL_EVENTS; }
        break;
    }
}
