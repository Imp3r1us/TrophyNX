// The Scout tab's calls into Scout's engine, on the console (scoutlink.h).
#ifdef __SWITCH__
#include "scoutlink.h"
#include "gamefile.h"
#include "platform.h"
#include "scoutlink_script.h"
#include "tnx_paths.h"
#include "../scout/source/applog.h"
#include "../scout/source/exefs.h"
#include "../scout/source/net.h"
#include "../scout/source/scout_engine.h"
#include "../scout/source/steam.h"
#include <memory>
#include <switch.h>

namespace {

std::unique_ptr<scout::Outcome> g_last;
const char* const ROOT = "sdmc:";   // Scout adds "/switch/..." itself

bool isApplet() {
    AppletType t = appletGetAppletType();
    return t != AppletType_Application && t != AppletType_SystemApplication;
}

void begin() {
    static bool started = false;
    if (started) return;
    started = true;
    selector::ensureBaseDirectories();
    applog::setPath(selector::kLogPath);
    applog::write("---- Scout in TrophyNX %s", APP_VERSION_STR);
}

// The app's own sockets and curl serve Scout too (plat::netInit keeps them until the app closes).
bool network(std::string& why) {
    if (!plat::netInit(why)) return false;
    net::useHostNetwork(true);
    return true;
}

}  // namespace

void scoutlink::start() { begin(); }
void scoutlink::release() { g_last.reset(); scriptRelease(); }

static bool readScript(uint64_t tid, const std::string& file, std::vector<uint8_t>& out, uint32_t& version, std::string& why) {
    if (!installedGameVersion(tid, version)) { why = "the game's version can't be read"; return false; }
    return exefs::readInstalledFile(tid, file, 4u << 20, out, why);
}

void scoutlink::analyze(uint64_t tid, const std::string& name, const ProgressFn& progress, Report& out) {
    begin();
    out = Report();
    release();
    if (scriptAnalyze(tid, name, readScript, out)) return;
    std::string ignored;
    network(ignored);   // offline: only the PlayStation names are missing
    GameTarget target;
    if (!selector::installedTarget(tid, target)) { out.error = "can't read the installed game's data"; return; }
    if (target.title_name.empty() || target.title_name == target.id) target.title_name = name;
    const std::vector<std::string> keywords = scanner::loadKeywords(selector::kKeywordsPath, true);
    g_last.reset(new scout::Outcome());
    if (!scout::analyzeGame(target, keywords, isApplet(), progress, *g_last)) {
        out.error = g_last->error_stage + ": " + g_last->error;
        release();
        return;
    }
    // Only the hook is needed from here on: the strings and symbols can be tens of MB.
    scriptFinds(g_last->analysis.scripts, out);
    g_last->analysis = Analysis();
    g_last->scan = ScanResult();
    const hook::Result& h = g_last->hook;
    out.done = true;
    out.recordOnly = h.ok && (h.record || h.achievements.empty());
    out.hook = h.ok && !out.recordOnly;
    out.target = h.ok ? h.enum_name : h.why.empty() ? g_last->hook_why : h.why;
    out.achievements = (int)h.achievements.size();
    for (const hook::Achievement& a : h.achievements) out.named += !a.display.empty();
    for (const hook::Achievement& a : h.achievements) {
        if (out.first.size() >= 6) break;
        if (!a.display.empty()) out.first.push_back(a.display);
    }
    for (const hook::Check& c : h.checks) out.checks.push_back({c.name, c.ok, c.detail});
}

bool scoutlink::install(uint64_t tid, int& added, int& merged, std::string& why) {
    if (scriptReady(tid)) return scriptInstall(added, merged, why);
    if (!g_last || !g_last->hook.ok || g_last->tid != selector::titleIdHex(tid)) { why = "analyze the game first"; return false; }
    hook::MergeStats st;
    if (!hook::install(g_last->hook, ROOT, g_last->tid, g_last->game, why, &st)) {
        applog::write("hook: install failed: %s", why.c_str());
        return false;
    }
    // Patches for other versions of the game do nothing: only this one stays.
    const std::string dir = std::string(TNX_SD TNX_EXEFS_PATCHES "/TrophyScout_") + g_last->tid;
    for (const std::string& f : listDir(dir))
        if (f.size() > 4 && f.compare(f.size() - 4, 4, ".ips") == 0 && f != g_last->hook.build_id_full + ".ips") remove((dir + "/" + f).c_str());
    added = (int)st.added;
    merged = (int)(st.beside + st.filled);
    applog::write("hook: installed for %s (%d added, %d merged)", g_last->tid.c_str(), added, merged);
    return true;
}

bool scoutlink::uninstall(uint64_t tid, std::string& why) {
    begin();
    const std::string id = selector::titleIdHex(tid);
    if (!scriptinstall::uninstall(plat::sdRoot(), tid, why)) { applog::write("script: uninstall failed: %s", why.c_str()); return false; }
    std::vector<std::string> builds;
    for (const char* prefix : {"/TrophyScout_", "/GameUnlockNX_"})
        for (const std::string& f : listDir(std::string(TNX_SD TNX_EXEFS_PATCHES) + prefix + id))
            if (f.size() > 4 && f.compare(f.size() - 4, 4, ".ips") == 0) builds.push_back(f.substr(0, f.size() - 4));
    if (builds.empty()) builds.push_back("");   // the patch was deleted by hand: its achievements are still in the list
    for (const std::string& b : builds) {
        hook::Result r;
        r.build_id_full = b;
        if (!hook::uninstall(r, ROOT, id, why)) {
            applog::write("hook: uninstall failed: %s", why.c_str());
            return false;
        }
    }
    return true;
}

// Runs one request with the player able to stop it.
static scoutlink::Net request(const scoutlink::TickFn& tick, std::string& why, const std::function<bool()>& work) {
    if (!network(why)) { applog::write("steam: %s", why.c_str()); return scoutlink::Net::Offline; }
    net::setTick(tick);
    const bool ok = work(), stopped = net::cancelled();
    net::setTick(nullptr);
    if (ok) return scoutlink::Net::Ok;
    applog::write("steam: %s", stopped ? "stopped by the player" : why.c_str());
    return stopped ? scoutlink::Net::Cancelled : scoutlink::Net::Offline;
}

scoutlink::Net scoutlink::steamSearch(const std::string& game, bool typed, std::vector<SteamApp>& out, int& exact, const TickFn& tick, std::string& why) {
    begin();
    out.clear();
    exact = -1;
    const std::string term = typed ? game : steam::searchTerm(game);
    std::vector<steam::App> apps;
    const Net r = request(tick, why, [&] { return steam::searchApps(term, apps, why); });
    if (r != Net::Ok) return r;
    applog::write("steam: search \"%s\"%s: %u result(s)", term.c_str(), typed ? " (typed)" : "", static_cast<unsigned>(apps.size()));
    std::string several;
    exact = steam::pick(term, apps, several);
    for (const steam::App& a : apps) out.push_back({a.id, a.name});
    if (exact >= 0) out[(size_t)exact].sure = steam::sameTitle(term, out[(size_t)exact].name);
    return r;
}

scoutlink::Net scoutlink::steamFetch(const SteamApp& app, uint64_t tid, const TickFn& tick, std::string& why) {
    steam::App a;
    a.id = app.id;
    a.name = app.name;
    std::string path, summary;
    const Net r = request(tick, why, [&] { return steam::fetchApp(a, selector::titleIdHex(tid), path, summary, why); });
    return r == Net::Offline && why.compare(0, 24, "no achievements on Steam") == 0 ? Net::NoList : r;
}
#endif
