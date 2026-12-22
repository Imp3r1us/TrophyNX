// TrophyNX app UI: the save captures panel (ZR) and sharing them over Wi-Fi.
#include "ui.h"

static const int SHARE_PORT = 8080;

void openCaptures(UI& ui) {
    ui.capSet = loadCaptureSettings(plat::dataDir());
    ui.capList = listCaptures(plat::dataDir(), ui.lib.games[ui.sel].id);
    ui.capDelete = 0;
    ui.cap = 1;
}

void startSharing(UI& ui) {
    ui.shareErr.clear();
    ui.shareIp.clear();
    std::string err;
    if (!plat::netInit(err)) { ui.shareErr = err; ui.cap = 2; return; }
    ui.shareIp = plat::localIp();
    if (ui.shareIp.empty()) { ui.shareErr = TR("cap.no_network"); ui.cap = 2; return; }
    ui.server.dataDir = plat::dataDir();
    ui.server.pagePath = plat::romfsDir() + "/savelab.html";
    ui.server.names.clear();
    for (size_t i = 1; i < ui.lib.games.size(); i++) ui.server.names[ui.lib.games[i].id] = ui.lib.games[i].name;
    ui.server.requests = 0;
    ui.server.bytesSent = 0;
    ui.server.lastPath.clear();
    if (!ui.server.start(SHARE_PORT, err)) ui.shareErr = i18n::fmt("cap.server_fail", {{"error", err}});
    else plat::keepAwake(true);
    ui.cap = 2;
}

void openCapDiff(UI& ui, int pair) {
    const Game& g = ui.lib.games[ui.sel];
    if (pair < 1 || pair >= (int)ui.capList.size()) return;
    ui.capPair = pair;
    ui.capDiff = diffCaptures(plat::dataDir(), g.id, ui.capList[pair - 1].stamp, ui.capList[pair].stamp,
                              pair >= 2 ? ui.capList[pair - 2].stamp : std::string());
    ui.capDiffSel = ui.capDiffTop = 0;
    ui.cap = 3;
}

static void drawCapDiff(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    const DiffResult& r = ui.capDiff;
    int w = 1200, h = 650, x = 40, y = 24;
    dialogFrame(ui, x, y, w, h, theme::GOLD);
    ui.font.draw(c, x + 32, y + 24, 24, i18n::fmt("capdiff.title", {{"game", g.name}}), theme::TEXT, w - 64);
    const CaptureInfo& a = ui.capList[ui.capPair - 1];
    const CaptureInfo& b = ui.capList[ui.capPair];
    std::string pair = i18n::fmt("capdiff.pair", {{"before", fmtDate(a.time)}, {"after", fmtDate(b.time)},
                                                  {"minutes", std::to_string(b.sessionMinutes)},
                                                  {"i", std::to_string(ui.capPair + 1)}, {"total", std::to_string(ui.capList.size())}});
    ui.font.draw(c, x + 32, y + 62, 16, pair, theme::TEXT2, w - 64);
    int hx = x + 32, hy = y + h - 46;
    if (!r.error.empty()) {
        ui.font.draw(c, x + 32, y + 110, 19, i18n::fmt("capdiff.error", {{"error", r.error}}), theme::DANGER, w - 64);
    } else if (r.changes.empty()) {
        ui.font.draw(c, x + 32, y + 110, 19, TR("capdiff.none"), theme::TEXT, w - 64);
    } else {
        std::string count = i18n::plural("capdiff.count", r.total);
        if (r.total > (int)r.changes.size()) count += "  " + i18n::fmt("capdiff.cut", {{"shown", std::to_string(r.changes.size())}});
        ui.font.draw(c, x + 32, y + 90, 16, count, theme::TEXT, w - 64);
        bool manyFiles = r.formats.size() > 1;
        int rowY = y + 120, rowH = 36, pathW = 640, valX = x + 32 + pathW + 24, valW = w - 64 - pathW - 24;
        addHit(ui, x, rowY - 2, w, CAPDIFF_ROWS * rowH, touch::HIT_SCROLL, touch::SCROLL_CHANGES, rowH);
        for (int i = 0; i < CAPDIFF_ROWS && ui.capDiffTop + i < (int)r.changes.size(); i++) {
            int k = ui.capDiffTop + i;
            const DiffChange& ch = r.changes[k];
            int ry = rowY + i * rowH;
            addHit(ui, x + 16, ry - 2, w - 32, rowH, touch::HIT_CHANGE, k);
            if (k == ui.capDiffSel) c.fillRound(x + 16, ry - 2, w - 32, rowH - 2, 8, theme::RAISED);
            std::string path = (manyFiles ? ch.file + ": " : std::string()) + ch.path;
            ui.font.draw(c, x + 32, ry + 6, 17, ui.font.ellipsize(17, path, pathW), ch.noisy ? theme::MUTED : theme::TEXT);
            std::string val;
            uint32_t col = theme::TEXT;
            if (ch.kind == DiffChange::Added) { val = std::string(TR("capdiff.added")) + "  " + ch.after; col = theme::SUCCESS; }
            else if (ch.kind == DiffChange::Removed) { val = std::string(TR("capdiff.removed")) + "  (" + ch.before + ")"; col = theme::DANGER; }
            else {
                val = ch.before + "  ->  " + ch.after;
                if (ch.numeric) col = ch.newNum > ch.oldNum ? theme::SUCCESS : theme::DANGER;
            }
            if (ch.noisy) { val += "  ·  " + std::string(TR("capdiff.noisy")); col = theme::MUTED; }
            ui.font.draw(c, valX, ry + 6, 17, ui.font.ellipsize(17, val, valW), col);
        }
        const DiffChange& sel = r.changes[ui.capDiffSel];
        std::string rule = diffRuleJson(sel, manyFiles);
        int ly = rowY + CAPDIFF_ROWS * rowH + 8;
        if (rule.empty()) ui.font.draw(c, x + 32, ly, 16, TR("capdiff.no_rule"), theme::MUTED, w - 64);
        else ui.font.draw(c, x + 32, ly, 16, ui.font.ellipsize(16, i18n::fmt("capdiff.rule", {{"rule", rule}}), w - 64), theme::GOLD);
    }
    if (!r.notes.empty()) {
        std::string notes;
        for (const DiffFileNote& n : r.notes) notes += (notes.empty() ? "" : "  ·  ") + n.file + " " + n.what;
        ui.font.draw(c, x + 32, y + h - 80, 14, ui.font.ellipsize(14, i18n::fmt("capdiff.files", {{"notes", notes}}), w - 64), theme::TEXT2);
    }
    if (ui.capPair > 1) buttonHint(ui, hx, hy, "L", TR("capdiff.btn_older"));
    if (ui.capPair + 1 < (int)ui.capList.size()) buttonHint(ui, hx, hy, "R", TR("capdiff.btn_newer"));
    buttonHint(ui, hx, hy, "B", TR("hint.back"));
}

void drawCaptures(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    if (ui.cap == 3) { drawCapDiff(ui); return; }
    int w = 1120, h = 440, x = (1280 - w) / 2, y = (720 - h) / 2 - 20;
    int bx = x + 32;
    if (ui.cap == 2) {
        bool ok = ui.shareErr.empty();
        dialogFrame(ui, x, y, w, h, ok ? theme::SUCCESS : theme::DANGER);
        ui.font.draw(c, x + 32, y + 30, 26, ok ? TR("cap.sharing") : TR("cap.unavailable"), theme::TEXT, w - 64);
        if (!ok) {
            ui.font.draw(c, x + 32, y + 90, 19, ui.shareErr, theme::DANGER, w - 64);
        } else {
            ui.font.draw(c, x + 32, y + 88, 19, TR("cap.open_on"), theme::TEXT2, w - 64);
            std::string url = "http://" + ui.shareIp + ":" + std::to_string(SHARE_PORT);
            ui.font.draw(c, x + 32, y + 126, 40, url, theme::GOLD, w - 64);
            ui.font.draw(c, x + 32, y + 196, 18, TR("cap.savelab"), theme::TEXT, w - 64);
            ui.font.draw(c, x + 32, y + 226, 18, TR("cap.type_exact"), theme::TEXT2, w - 64);
            std::string st = i18n::fmt("cap.files_sent", {{"n", std::to_string(ui.server.requests)}, {"size", fmtSize(ui.server.bytesSent)}});
            ui.font.draw(c, x + 32, y + 290, 18, st, theme::SUCCESS, w - 64);
            if (!ui.server.lastPath.empty()) ui.font.draw(c, x + 32, y + 318, 15, i18n::fmt("cap.last_file", {{"path", ui.server.lastPath}}), theme::MUTED, w - 64);
        }
        buttonHint(ui, bx, y + h - 50, "B", ok ? TR("cap.stop_sharing") : TR("hint.back"));
        return;
    }
    bool on = captureEnabled(ui.capSet, g.id);
    dialogFrame(ui, x, y, w, h, on ? theme::SUCCESS : theme::GOLD);
    ui.font.draw(c, x + 32, y + 30, 26, i18n::fmt("cap.title", {{"game", g.name}}), theme::TEXT, w - 64);
    ui.font.draw(c, x + 32, y + 84, 21, on ? TR("cap.rec_on") : TR("cap.rec_off"), on ? theme::SUCCESS : theme::TEXT2);
    uint64_t bytes = 0;
    for (const CaptureInfo& ci : ui.capList) bytes += ci.bytes;
    std::string n = ui.capList.empty() ? std::string(TR("cap.none"))
                                        : i18n::plural("cap.summary", (long long)ui.capList.size(),
                                                       {{"size", fmtSize(bytes)}, {"date", fmtDate(ui.capList.back().time)}, {"keep", std::to_string(ui.capSet.keep)}});
    ui.font.draw(c, x + 32, y + 120, 18, n, theme::TEXT, w - 64);
    const char* lines[] = {TR("cap.help.1"), TR("cap.help.2"), TR("cap.help.3"), TR("cap.help.4")};
    for (int i = 0; i < 4; i++) ui.font.draw(c, x + 32, y + 168 + i * 28, 17, lines[i], theme::TEXT2, w - 64);
    if (ui.capDelete) ui.font.draw(c, x + 32, y + 300, 18, TR("cap.delete_confirm"), theme::DANGER, w - 64);
    buttonHint(ui, bx, y + h - 50, "A", on ? TR("cap.btn_stop") : TR("cap.btn_start"));
    if (ui.capList.size() >= 2) buttonHint(ui, bx, y + h - 50, "X", TR("cap.btn_diff"));
    buttonHint(ui, bx, y + h - 50, "Y", TR("cap.btn_share"));
    if (!ui.capList.empty()) buttonHint(ui, bx, y + h - 50, "-", TR("cap.btn_delete"));
    buttonHint(ui, bx, y + h - 50, "B", TR("hint.close"));
}
