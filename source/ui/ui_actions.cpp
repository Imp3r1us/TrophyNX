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

scoutlink::ByOrder linkOrder(UI& ui, const std::vector<std::string>& ids) {
    std::map<std::string, std::string> known;
    const Prefs p = loadPrefs(plat::dataDir());
    const Game& g = ui.lib.games[ui.sel];
    for (const auto& l : scoutLinks(p, g.id)) {
        const auto en = g.englishNames.find(l.second.to);
        if (!l.second.guess) known[l.first] = en != g.englishNames.end() ? en->second : l.second.name;
    }
    return scoutlink::byOrder(g.id, ids, known);
}

/// Three links that follow the list's order: the others can have their names at once.
static void offerOrder(UI& ui) {
    const Game& g = ui.lib.games[ui.sel];
    if (ui.orderAsked == g.id) return;
    std::vector<std::string> ids;
    std::set<std::string> taken;
    for (const Achievement& a : g.achs) {
        if (scoutUnnamed(a)) ids.push_back(a.id);
        else {
            const auto en = g.englishNames.find(a.id);
            taken.insert(en != g.englishNames.end() ? en->second : a.name);
        }
    }
    const scoutlink::ByOrder o = linkOrder(ui, ids);
    if (o.agree < 3) return;
    ui.orderNames.clear();
    for (const auto& n : o.next) if (!taken.count(n.second.name)) ui.orderNames.insert(n);
    if (ui.orderNames.empty()) return;
    ui.orderAsked = g.id;
    actConfirm(ui, CONFIRM_ORDER);
}

void actOrder(UI& ui) {
    const uint64_t tid = ui.lib.games[ui.sel].id;
    ui.prefs = loadPrefs(plat::dataDir());
    for (const auto& n : ui.orderNames) ui.prefs.links[tid][n.first] = {"", n.second.name, n.second.desc, true};
    if (applyAchPrefs(ui, "")) ui.toast = i18n::plural("toast.order", (int)ui.orderNames.size());
}

/// One name taken from the list's order is wrong: so is the order.
static void dropGuesses(ScoutLinks& links) {
    for (auto it = links.begin(); it != links.end();) it = it->second.guess ? links.erase(it) : std::next(it);
}

void actLink(UI& ui, const scoutlink::Choice& target) {
    const Game& g = ui.lib.games[ui.sel];
    const uint64_t tid = g.id;
    const auto real = std::find_if(g.achs.begin(), g.achs.end(), [&](const Achievement& a) { return a.id == target.id; });
    const bool listed = real != g.achs.end();
    if (listed && !real->scout) ui.achFilter = FILT_ALL;   // "From Scout" would leave it out
    ui.prefs = loadPrefs(plat::dataDir());
    ScoutLinks& links = ui.prefs.links[tid];
    const auto was = links.find(ui.linkFrom);
    if (was != links.end() && was->second.guess && was->second.name != target.name) dropGuesses(links);
    links[ui.linkFrom] = {listed ? target.id : std::string(), target.name, target.desc};
    setAchievementHidden(ui.prefs, tid, ui.linkFrom, false);
    if (applyAchPrefs(ui, listed ? target.id : ui.linkFrom)) {
        ui.toast = i18n::fmt("toast.ach_linked", {{"name", target.name}});
        offerOrder(ui);
    }
}

void actUnlink(UI& ui, int ach) {
    const Game& g = ui.lib.games[ui.sel];
    const std::vector<std::string> ids = g.achs[ach].linked;
    ui.prefs = loadPrefs(plat::dataDir());
    ScoutLinks& links = ui.prefs.links[g.id];
    bool guess = false;
    for (const std::string& id : ids) { guess = guess || links[id].guess; links.erase(id); }
    if (guess) dropGuesses(links);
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
    if (what == CONFIRM_ORDER) { actOrder(ui); return; }
    if (what == CONFIRM_LOGS) { shareLogs(ui); return; }
    if (what == CONFIRM_NAMES) { shareNames(ui); return; }
    if (what == CONFIRM_HOOK) { scoutUninstall(ui); viewChanged(ui); clampScroll(ui); return; }
    const int n = what == CONFIRM_ACH ? relockAchievements(ui.lib, ui.sel, ui.relockAch) : relockAchievements(ui.lib, what == CONFIRM_GAME ? ui.sel : -1, -1);
    ui.toast = i18n::plural("toast.relocked", n);
    buildAchView(ui);
    viewChanged(ui);
    clampScroll(ui);
}
