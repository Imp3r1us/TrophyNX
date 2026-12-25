// TrophyNX app UI: "Does this work?" (report.h): the question, then which achievements are wrong.
#include "ui.h"
#include "gamefile.h"
#include "overlay_data.h"

enum { ASK = 1, MARK = 2 };   // UI::report

/// The answer already given for this version of the game and of the list, or nullptr.
static const ReportState* answered(const UI& ui, const Game& g) {
    const auto it = ui.repStates.find(g.id);
    return it != ui.repStates.end() && it->second.list == g.listHash && it->second.version == ui.repVersion ? &it->second : nullptr;
}

void loadReportTool(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.canReport = ui.sel && !shareUrl().empty() && canReport(g);
    if (!ui.canReport) return;
    ui.repStates = loadReportStates(plat::dataDir());
    if (!installedGameVersion(g.id, ui.repVersion)) ui.repVersion = 0;
}

std::string reportAnswer(const UI& ui) {
    const ReportState* s = answered(ui, ui.lib.games[ui.sel]);
    return s ? TR(s->works ? "report.said_yes" : "report.said_no") : "";
}

void openReport(UI& ui) {
    ui.report = ASK;
    ui.repSel = 0;
}

static void openMarks(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.report = MARK;
    ui.repList = reportAchievements(g);
    std::stable_sort(ui.repList.begin(), ui.repList.end(), [&](int a, int b) { return g.achs[a].unlocked && !g.achs[b].unlocked; });
    ui.repMarks.assign(ui.repList.size(), 0);
    ui.repCur = ui.repTop = 0;
    ui.repSave = false;
    ScanGame s;
    ui.repCanSave = saveToShare(g, s) && !shareTooBig(s);
}

static void send(UI& ui, bool works) {
    const Game& g = ui.lib.games[ui.sel];
    ui.report = 0;
    ui.loadingKey = "loading.report";
    ui.lastProgress = -1;
    drawLoading(ui, 0, 0);
    Report r;
    r.id = g.id;
    r.version = ui.repVersion;
    r.display = plat::gameDisplayVersion(g.id);
    r.list = g.listHash;
    r.works = works;
    ReportState& st = ui.repStates[g.id];
    if (st.key.empty()) {
        char t[24];
        snprintf(t, sizeof(t), "%016llx", (unsigned long long)plat::random64());
        st.key = t;
    }
    r.key = st.key;
    for (int i : reportAchievements(g)) if (g.achs[i].unlocked) r.unlocked.push_back(g.achs[i].id);
    std::string err;
    bool sent = true;
    if (!works) {
        for (size_t i = 0; i < ui.repList.size(); i++) {
            const Achievement& a = g.achs[ui.repList[i]];
            if (ui.repMarks[i]) (a.unlocked ? r.wrong : r.missing).push_back(a.id);
        }
        ScanGame s;
        if (ui.repSave && saveToShare(g, s)) {
            const ShareResult sr = shareGames({s}, loadProgress, &ui);
            if (sr.ids.empty()) { err = sr.error; sent = false; }
            else r.saveId = sr.ids[0];
        }
    }
    if (sent) sent = !sendReport(r, err).empty();
    ui.loadingKey = "loading.reading";
    if (!sent) { ui.toast = i18n::fmt("toast.report_failed", {{"error", err}}); return; }
    st.version = r.version;
    st.list = r.list;
    st.works = works;
    saveReportStates(plat::dataDir(), ui.repStates);   // not written: the question only stays without its answer
    ui.toast = TR("toast.report_sent");
}

void loadNamesToShare(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    ui.names.clear();
    ui.namesNew = false;
    const Prefs p = loadPrefs(plat::dataDir());
    const ScoutLinks& links = scoutLinks(p, g.id);
    if (!ui.sel || links.empty() || shareUrl().empty()) return;
    ui.names = namesToShare(g, links);
    const NameStates sent = loadNameStates(plat::dataDir());
    const auto it = sent.find(g.id);
    ui.namesNew = !ui.names.empty() && (it == sent.end() || it->second.sent != namesText(ui.names));
}

void shareNames(UI& ui) {
    const uint64_t id = ui.lib.games[ui.sel].id;
    ui.loadingKey = "loading.share_names";
    ui.lastProgress = -1;
    drawLoading(ui, 0, 0);
    NameStates states = loadNameStates(plat::dataDir());
    NameState& st = states[id];
    if (st.key.empty()) {
        char t[24];
        snprintf(t, sizeof(t), "%016llx", (unsigned long long)plat::random64());
        st.key = t;
    }
    std::string err;
    const bool sent = !sendNames(id, st.key, ui.names, err).empty();
    ui.loadingKey = "loading.reading";
    if (sent) {
        st.sent = namesText(ui.names);
        saveNameStates(plat::dataDir(), states);   // not written: they are only offered again
        ui.namesNew = false;
        ui.toolSel = std::min(ui.toolSel, (int)gameTools(ui).size() - 1);
    }
    ui.toast = sent ? std::string(TR("toast.names_sent")) : i18n::fmt("toast.names_failed", {{"error", err}});
}

void shareLogs(UI& ui) {
    ui.loadingKey = "loading.logs";
    ui.lastProgress = -1;
    drawLoading(ui, 0, 0);
    std::string err;
    const std::string id = sendLogs(ui.lib.games[ui.sel], err);
    ui.loadingKey = "loading.reading";
    if (!id.empty()) ui.logsSent = id.substr(0, 8);
    ui.toast = id.empty() ? i18n::fmt("toast.logs_failed", {{"error", err}}) : i18n::fmt("toast.logs_sent", {{"id", ui.logsSent}});
}

void reportInput(UI& ui, uint32_t down) {
    if (ui.report == ASK) {
        if (down & plat::BTN_LEFT) ui.repSel = std::max(0, ui.repSel - 1);
        if (down & plat::BTN_RIGHT) ui.repSel = std::min(2, ui.repSel + 1);
        if (down & plat::BTN_B) { ui.report = 0; return; }
        if (!(down & plat::BTN_A)) return;
        if (ui.repSel == 0) ui.report = 0;
        else if (ui.repSel == 1) send(ui, true);
        else openMarks(ui);
        return;
    }
    const int n = (int)ui.repList.size();
    if (down & plat::BTN_B) { openReport(ui); return; }
    if (n && (down & plat::BTN_UP)) ui.repCur = (ui.repCur + n - 1) % n;
    if (n && (down & plat::BTN_DOWN)) ui.repCur = (ui.repCur + 1) % n;
    if (down & plat::BTN_L) ui.repCur = std::max(0, ui.repCur - REPORT_ROWS);
    if (down & plat::BTN_R) ui.repCur = std::min(std::max(0, n - 1), ui.repCur + REPORT_ROWS);
    ui.repTop = std::max(ui.repCur - REPORT_ROWS + 1, std::min(ui.repTop, ui.repCur));
    if (n && (down & plat::BTN_A)) ui.repMarks[ui.repCur] = !ui.repMarks[ui.repCur];
    if ((down & plat::BTN_Y) && ui.repCanSave) ui.repSave = !ui.repSave;
    if (!(down & plat::BTN_X)) return;
    if (std::find(ui.repMarks.begin(), ui.repMarks.end(), 1) == ui.repMarks.end()) ui.toast = TR("toast.report_none");
    else send(ui, false);
}

static std::vector<std::string> wrapped(UI& ui, const std::string& s, int px, int w, size_t most) {
    return ov::wrap(s, w, [&](const std::string& p) { return ui.font.measure(px, p); }, most);
}

static void drawAsk(UI& ui, const Game& g) {
    const int w = 900;
    int unlocked = 0;
    for (int i : reportAchievements(g)) unlocked += g.achs[i].unlocked;
    const std::vector<std::string> q = wrapped(ui, i18n::plural("report.question", unlocked), theme::T_BODY, w - 64, 3);
    const std::vector<std::string> info = wrapped(ui, TR("report.info"), theme::T_SMALL, w - 64, 7);
    const int h = 216 + (int)q.size() * 30 + (int)info.size() * 24;
    int x, y;
    modalFrame(ui, w, h, theme::GOLD, x, y);
    text(ui, x + 32, y + 56, theme::T_SECTION, i18n::fmt("report.title", {{"name", g.name}}), theme::TEXT, SEMIBOLD, w - 64);
    int ly = y + 100;
    for (const std::string& l : q) { text(ui, x + 32, ly, theme::T_BODY, l, theme::TEXT); ly += 30; }
    ly += 6;
    for (const std::string& l : info) { text(ui, x + 32, ly, theme::T_SMALL, l, theme::TEXT2); ly += 24; }
    choiceButtons(ui, x + 32, y + h - 80, {TR("hint.not_now"), TR("report.yes"), TR("report.no")}, ui.repSel, theme::GOLD, theme::DANGER, 1);
}

static void drawMarks(UI& ui, const Game& g) {
    Canvas& c = ui.cv;
    const int w = 1040, h = 640, x = (1280 - w) / 2, y = 40, n = (int)ui.repList.size();
    dialogFrame(ui, x, y, w, h, theme::DANGER);
    text(ui, x + 32, y + 48, theme::T_SECTION, TR("report.which"), theme::TEXT, SEMIBOLD, w - 64);
    int ly = y + 80;
    for (const std::string& l : wrapped(ui, TR("report.which_help"), theme::T_SMALL, w - 64, 2)) { text(ui, x + 32, ly, theme::T_SMALL, l, theme::TEXT2); ly += 24; }
    ly = y + 124;
    addHit(ui, x, ly, w, REPORT_ROWS * 38, touch::HIT_SCROLL, touch::SCROLL_SHARE, 38);
    for (int r = 0; r < REPORT_ROWS && ui.repTop + r < n; r++) {
        const int i = ui.repTop + r, ry = ly + r * 38;
        const Achievement& a = g.achs[ui.repList[i]];
        const bool cur = i == ui.repCur, mark = ui.repMarks[i];
        addHit(ui, x + 22, ry, w - 44, 38, touch::HIT_SHARE, i);
        if (cur) c.fillRound(x + 22, ry, w - 44, 36, theme::R_TILE, theme::RAISED);
        c.fillRound(x + 34, ry + 9, 18, 18, 4, theme::MUTED);
        c.fillRound(x + 36, ry + 11, 14, 14, 3, theme::MODAL);
        if (mark) c.fillRound(x + 38, ry + 13, 10, 10, 2, theme::DANGER);
        const std::string state = TR(mark ? (a.unlocked ? "report.wrong" : "report.missing") : a.unlocked ? "report.unlocked" : "ach.locked");
        const int rw = textRight(ui, x + w - 36, ry + 25, theme::T_SMALL, state, mark ? theme::DANGER : a.unlocked ? theme::SUCCESS : theme::TEXT2);
        text(ui, x + 66, ry + 25, theme::T_SMALL, a.hidden && !a.unlocked && !mark ? std::string(TR("ach.hidden_name")) : a.name, cur || mark ? theme::TEXT : theme::TEXT2, SEMIBOLD, w - 130 - rw);
    }
    if (n > REPORT_ROWS) {
        const int track = REPORT_ROWS * 38, th = std::max(28, track * REPORT_ROWS / n);
        c.fillRound(x + w - 14, ly + (track - th) * ui.repTop / (n - REPORT_ROWS), 4, th, 2, theme::MUTED);
    }
    int sy = y + 532;
    if (ui.repCanSave)
        for (const std::string& l : wrapped(ui, TR(ui.repSave ? "report.save_on" : "report.save_off"), theme::T_SMALL, w - 64, 2)) {
            text(ui, x + 32, sy, theme::T_SMALL, l, ui.repSave ? theme::GOLD : theme::TEXT2);
            sy += 24;
        }
    std::vector<Action> a = {{"A", TR("hint.tick")}};
    if (ui.repCanSave) a.push_back({"Y", TR("report.save")});
    a.push_back({"X", TR("hint.share")});
    a.push_back({"B", TR("hint.back")});
    modalActions(ui, x + 32, y + h - 42, a);
}

void drawReport(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    if (ui.report == ASK) drawAsk(ui, g);
    else drawMarks(ui, g);
}
