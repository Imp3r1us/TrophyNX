// TrophyNX app UI: what the buttons and the Settings rows start, shared by both looks.
#include "ui.h"

void actRescan(UI& ui) {
    ui.loadingKey = "loading.rescan";
    ui.lastProgress = -1;
    const uint64_t keepId = ui.lib.games[ui.sel].id;
    rescanLibrary(ui.lib, loadProgress, &ui);
    ui.icons.clear();   // order may have changed
    for (size_t i = 0; i < ui.lib.games.size(); i++) if (ui.lib.games[i].id == keepId) ui.sel = (int)i;
    buildOrder(ui);
    buildAchView(ui);
    ui.popup = !ui.lib.newlyUnlocked.empty();
    if (!ui.popup && !ui.classic) ui.toast = TR("toast.rescanned");
}

void actCompatScan(UI& ui) {
    ui.loadingKey = "loading.compat";
    ui.lastProgress = -1;
    ScanSummary sum;
    if (!runCompatibilityScan(ui.lib, loadProgress, &ui, sum)) {
        ui.toast = i18n::fmt("toast.scan_failed", {{"error", sum.error}});
        return;
    }
    ui.toast = i18n::fmt("toast.compat", {{"checked", std::to_string(sum.withSave)}, {"draftable", std::to_string(sum.draftable)},
                                          {"text", std::to_string(sum.text)}, {"binary", std::to_string(sum.binary)}});
    if (!sum.list.empty() && !shareUrl().empty()) openShareList(ui, sum);
}

void actCheckUpdate(UI& ui) {
    ui.loadingKey = "loading.update_check";
    drawLoading(ui, 0, 0);
    ui.updInfo = checkForUpdate();
    ui.loadingKey = "loading.lists_check";
    drawLoading(ui, 0, 0);
    ListsResult lr = updateAchievementLists();
    ui.listsMsg = lr.message;
    ui.listsRebuild = lr.changed;   // new or removed lists: the library is read again when the panel is closed
    ui.loadingKey = "loading.reading";
    ui.upd = 1;
}

void actToggleLook(UI& ui) {
    setLook(ui, !ui.classic);
    ui.screen = SCR_LIBRARY;
    if (ui.classic) ui.toast = i18n::fmt("toast.look", {{"look", TR("look.classic")}});
    else ui.toast = TR("look.new");
    if (!saveLook(ui)) ui.toast = TR("toast.theme_fail");
}

/// Saves ui.prefs and reads the library again; the cursor goes to the achievement `id`.
static bool applyAchPrefs(UI& ui, const std::string& id) {
    if (!savePrefs(plat::dataDir(), ui.prefs)) { ui.toast = TR("toast.prefs_write_fail"); return false; }
    applyNewLists(ui);   // the counts and the overlay follow
    loadSteamDetails(ui);
    loadNamesToShare(ui);
    ui.toolSel = std::min(ui.toolSel, (int)gameTools(ui).size() - 1);
    for (int i = 0; i < (int)ui.achView.size(); i++) if (ui.lib.games[ui.sel].achs[ui.achView[i]].id == id) { ui.achSel = i; ui.toolFocus = false; }
    viewChanged(ui);
    clampScroll(ui);
    return true;
}

void actLink(UI& ui, const scoutlink::Choice& target) {
    const Game& g = ui.lib.games[ui.sel];
    const uint64_t tid = g.id;
    const auto real = std::find_if(g.achs.begin(), g.achs.end(), [&](const Achievement& a) { return a.id == target.id; });
    const bool listed = real != g.achs.end();
    if (listed && !real->scout) ui.achFilter = FILT_ALL;   // "From Scout" would leave it out
    ui.prefs = loadPrefs(plat::dataDir());
    ui.prefs.links[tid][ui.linkFrom] = {listed ? target.id : std::string(), target.name, target.desc};
    setAchievementHidden(ui.prefs, tid, ui.linkFrom, false);
    if (applyAchPrefs(ui, listed ? target.id : ui.linkFrom)) ui.toast = i18n::fmt("toast.ach_linked", {{"name", target.name}});
}

void actUnlink(UI& ui, int ach) {
    const Game& g = ui.lib.games[ui.sel];
    const std::vector<std::string> ids = g.achs[ach].linked;
    ui.prefs = loadPrefs(plat::dataDir());
    for (const std::string& id : ids) ui.prefs.links[g.id].erase(id);
    if (applyAchPrefs(ui, ids[0])) ui.toast = TR("toast.ach_unlinked");
}

void actHide(UI& ui, const std::string& achId, bool hide) {
    ui.prefs = loadPrefs(plat::dataDir());
    setAchievementHidden(ui.prefs, ui.lib.games[ui.sel].id, achId, hide);
    if (applyAchPrefs(ui, "")) ui.toast = TR(hide ? "toast.ach_hidden" : "toast.ach_shown");
}

void actConfirm(UI& ui, int what) {
    ui.confirm = what;
    ui.confirmSel = what == CONFIRM_QUIT ? 1 : 0;   // nothing is lost by quitting; the others start on Cancel
}

void confirmInput(UI& ui, uint32_t down) {
    if (down & (plat::BTN_LEFT | plat::BTN_UP)) ui.confirmSel = 0;
    if (down & (plat::BTN_RIGHT | plat::BTN_DOWN)) ui.confirmSel = 1;
    if (down & plat::BTN_B) { ui.confirm = 0; return; }
    if (!(down & plat::BTN_A)) return;
    const int what = ui.confirm;
    ui.confirm = 0;
    if (!ui.confirmSel) return;
    if (what == CONFIRM_QUIT) { ui.quit = true; return; }
    if (what == CONFIRM_NAMES) { shareNames(ui); return; }
    if (what == CONFIRM_HOOK) { scoutUninstall(ui); viewChanged(ui); clampScroll(ui); return; }
    const int n = what == CONFIRM_ACH ? relockAchievements(ui.lib, ui.sel, ui.relockAch) : relockAchievements(ui.lib, what == CONFIRM_GAME ? ui.sel : -1, -1);
    ui.toast = i18n::plural("toast.relocked", n);
    buildAchView(ui);
    viewChanged(ui);
    clampScroll(ui);
}
