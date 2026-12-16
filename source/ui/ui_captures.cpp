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

void drawCaptures(UI& ui) {
    Canvas& c = ui.cv;
    const Game& g = ui.lib.games[ui.sel];
    c.fillRect(0, 0, 1280, 720, 0xB0000000);
    int w = 900, h = 440, x = (1280 - w) / 2, y = (720 - h) / 2 - 20;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    int bx = x + 32;
    if (ui.cap == 2) {
        bool ok = ui.shareErr.empty();
        c.fillRound(x, y, w, 6, 3, ok ? C_GREEN : C_RED);
        ui.font.draw(c, x + 32, y + 30, 26, ok ? TR("cap.sharing") : TR("cap.unavailable"), C_TEXT, w - 64);
        if (!ok) {
            ui.font.draw(c, x + 32, y + 90, 19, ui.shareErr, C_RED, w - 64);
        } else {
            ui.font.draw(c, x + 32, y + 88, 19, TR("cap.open_on"), C_SUB, w - 64);
            std::string url = "http://" + ui.shareIp + ":" + std::to_string(SHARE_PORT);
            ui.font.draw(c, x + 32, y + 126, 40, url, C_GOLD, w - 64);
            ui.font.draw(c, x + 32, y + 196, 18, TR("cap.savelab"), C_TEXT, w - 64);
            ui.font.draw(c, x + 32, y + 226, 18, TR("cap.type_exact"), C_SUB, w - 64);
            std::string st = i18n::fmt("cap.files_sent", {{"n", std::to_string(ui.server.requests)}, {"size", fmtSize(ui.server.bytesSent)}});
            ui.font.draw(c, x + 32, y + 290, 18, st, C_GREEN, w - 64);
            if (!ui.server.lastPath.empty()) ui.font.draw(c, x + 32, y + 318, 15, i18n::fmt("cap.last_file", {{"path", ui.server.lastPath}}), C_DIM, w - 64);
        }
        buttonHint(ui, bx, y + h - 50, "B", ok ? TR("cap.stop_sharing") : TR("hint.back"));
        return;
    }
    bool on = captureEnabled(ui.capSet, g.id);
    c.fillRound(x, y, w, 6, 3, on ? C_GREEN : 0xFF8FE3F5);
    ui.font.draw(c, x + 32, y + 30, 26, i18n::fmt("cap.title", {{"game", g.name}}), C_TEXT, w - 64);
    ui.font.draw(c, x + 32, y + 84, 21, on ? TR("cap.rec_on") : TR("cap.rec_off"), on ? C_GREEN : C_SUB);
    uint64_t bytes = 0;
    for (const CaptureInfo& ci : ui.capList) bytes += ci.bytes;
    std::string n = ui.capList.empty() ? std::string(TR("cap.none"))
                                        : i18n::plural("cap.summary", (long long)ui.capList.size(),
                                                       {{"size", fmtSize(bytes)}, {"date", fmtDate(ui.capList.back().time)}, {"keep", std::to_string(ui.capSet.keep)}});
    ui.font.draw(c, x + 32, y + 120, 18, n, C_TEXT, w - 64);
    const char* lines[] = {TR("cap.help.1"), TR("cap.help.2"), TR("cap.help.3"), TR("cap.help.4")};
    for (int i = 0; i < 4; i++) ui.font.draw(c, x + 32, y + 168 + i * 28, 17, lines[i], C_SUB, w - 64);
    if (ui.capDelete) ui.font.draw(c, x + 32, y + 300, 18, TR("cap.delete_confirm"), C_RED, w - 64);
    buttonHint(ui, bx, y + h - 50, "A", on ? TR("cap.btn_stop") : TR("cap.btn_start"));
    buttonHint(ui, bx, y + h - 50, "Y", TR("cap.btn_share"));
    if (!ui.capList.empty()) buttonHint(ui, bx, y + h - 50, "-", TR("cap.btn_delete"));
    buttonHint(ui, bx, y + h - 50, "B", TR("hint.close"));
}
