// TrophyNX app UI: the update panel (ZL).
#include "ui.h"

std::string fmtSize(uint64_t b) {
    char t[32];
    if (b >= 1024 * 1024) snprintf(t, sizeof(t), "%.1f MB", b / 1048576.0);
    else snprintf(t, sizeof(t), "%llu KB", (unsigned long long)((b + 1023) / 1024));
    return t;
}

static std::string fileLabel(const std::string& path) {
    if (path == "switch/TrophyNX.nro") return TR("update.file_app");
    if (path.find("/exefs.nsp") != std::string::npos) return TR("update.file_module");
    size_t s = path.find_last_of('/');
    return s == std::string::npos ? path : path.substr(s + 1);
}

void drawUpdate(UI& ui) {
    Canvas& c = ui.cv;
    const UpdateInfo& u = ui.updInfo;
    // room for "What's new" (CHANGELOG.md bullets) when an update is available
    size_t notes = (ui.upd != 2 && u.state == UpdateInfo::Available) ? u.notes.size() : 0;
    if (notes > 7) notes = 7;
    int w = 960, h = 380 + (notes ? 34 + 34 * (int)notes : 0), x = (1280 - w) / 2, y = (720 - h) / 2 - 20;
    if (h > 680) h = 680;
    if (y < 10) y = 10;
    std::string title;
    uint32_t accent = theme::GOLD;
    std::vector<std::pair<std::string, uint32_t>> lines;   // text, colour ('\n' splits)
    std::vector<std::pair<const char*, const char*>> btns;
    std::string build = (u.fromRelease ? i18n::fmt("update.release", {{"version", u.source.substr(u.source.find(' ') + 1)}})
                                       : (u.commit.empty() ? std::string("") : i18n::fmt("update.test_build", {{"commit", u.commit.substr(0, 7)}}))) +
                        (u.date.empty() ? "" : "  ·  " + u.date);
    if (ui.upd == 2) {
        title = ui.updOk ? TR("update.installed") : TR("update.failed");
        accent = ui.updOk ? theme::SUCCESS : theme::DANGER;
        lines.push_back({ui.updResult, theme::TEXT});
        if (u.appChanged) {   // the app released its own file to replace it: it has to restart
            lines.push_back({ui.updOk ? TR("update.restart_ok") : TR("update.restart_fail"), theme::TEXT2});
            btns.push_back({"A", TR("update.btn_restart")});
            btns.push_back({"B", TR("hint.exit")});
        } else btns.push_back({"B", TR("hint.close")});
    } else if (u.state == UpdateInfo::Error) {
        title = TR("update.check_failed");
        accent = theme::DANGER;
        lines.push_back({u.error, theme::TEXT});
        btns.push_back({"B", TR("hint.close")});
    } else if (u.state == UpdateInfo::UpToDate) {
        title = TR("update.uptodate");
        accent = theme::SUCCESS;
        lines.push_back({build, theme::TEXT2});
        if (!u.message.empty()) lines.push_back({u.message, theme::TEXT2});
        btns.push_back({"B", TR("hint.close")});
    } else {
        title = TR("update.available");
        lines.push_back({build, theme::GOLD});
        if (!u.message.empty()) lines.push_back({u.message, theme::TEXT});
        std::string vers;
        if (!u.appVersion.empty()) vers = i18n::fmt("update.ver_app", {{"version", u.appVersion}});
        if (!u.moduleVersion.empty()) vers += (vers.empty() ? "" : "  ·  ") + i18n::fmt("update.ver_module", {{"version", u.moduleVersion}});
        if (!vers.empty()) lines.push_back({vers, theme::TEXT2});
        if (notes) {
            lines.push_back({TR("update.whats_new"), theme::GOLD});
            for (size_t i = 0; i < notes; i++) lines.push_back({"\xC2\xB7 " + u.notes[i], theme::TEXT});
        }
        std::string ch;
        for (const UpdateFile& f : u.files)
            if (f.changed) ch += (ch.empty() ? "" : ", ") + fileLabel(f.path) + " (" + fmtSize(f.size) + ")";
        lines.push_back({i18n::fmt("update.changes", {{"list", ch}}), theme::TEXT2});
        if (u.moduleChanged) lines.push_back({TR("update.module_restart"), theme::TEXT2});
        lines.push_back({TR("update.lists_note"), theme::TEXT2});
        btns.push_back({"A", TR("update.btn_update")});
        btns.push_back({"B", TR("update.btn_lists")});
    }
    if (ui.upd == 1 && !ui.listsMsg.empty()) lines.push_back({ui.listsMsg, theme::TEXT2});
    dialogFrame(ui, x, y, w, h, accent);
    ui.font.draw(c, x + 32, y + 30, 26, title, theme::TEXT, w - 64);
    int ly = y + 84;
    for (auto& l : lines) {
        size_t a = 0;
        while (a <= l.first.size() && ly < y + h - 70) {
            size_t b = l.first.find('\n', a);
            std::string part = l.first.substr(a, b == std::string::npos ? std::string::npos : b - a);
            ui.font.draw(c, x + 32, ly, 18, part, l.second, w - 64);
            ly += 30;
            if (b == std::string::npos) break;
            a = b + 1;
        }
        ly += 4;
    }
    int bx = x + 32;
    for (auto& b : btns) buttonHint(ui, bx, y + h - 50, b.first, b.second);
}
