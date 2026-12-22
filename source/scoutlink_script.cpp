// The Scout tab's script hooks (scriptinstall.h): a game with a recipe is not searched, its script is changed instead.
// Used by both sides of scoutlink.h, which give the way to read the installed game's file.
#include "scoutlink_script.h"
#include "gamefile.h"
#include "lists.h"
#include "platform.h"
#include "../scout/source/applog.h"
#include "../scout/source/json.h"

static scriptinstall::Prepared g_script;

static bool recipe(uint64_t tid, scriptinstall::Recipe& out) {
    const std::string own = plat::romfsDir();
    return scriptinstall::findRecipe({own + "/games", activeListsDir(plat::dataDir(), builtinListsRev(own))}, tid, out);
}

bool scoutlink::hasScript(uint64_t tid) {
    scriptinstall::Recipe r;
    return recipe(tid, r);
}

void scoutlink::scriptFinds(const scriptscan::Finds& r, Report& out) {
    out.scriptOff = (int)r.off();
    out.scriptCode = r.found();
    out.scripts = scriptscan::describe(r);
    for (const std::string& l : out.scripts) applog::write("scripts: %s", l.c_str());
}

void scoutlink::scriptRelease() { g_script = scriptinstall::Prepared(); }

bool scoutlink::scriptAnalyze(uint64_t tid, const std::string& name, const scriptinstall::ReadFn& read, Report& out) {
    scriptinstall::Recipe r;
    if (recording(tid) || !recipe(tid, r)) return false;
    if (!name.empty()) r.name = name;
    std::string why;
    const scriptinstall::Problem p = scriptinstall::prepare(plat::sdRoot(), r, read, g_script, why);
    out.script = true;
    out.target = r.file;
    out.achievements = out.named = r.count;
    out.otherMod = p == scriptinstall::Problem::OtherMod;
    out.done = p != scriptinstall::Problem::Unreadable;
    out.hook = p == scriptinstall::Problem::None;
    if (!out.done) out.error = r.file + ": " + why;
    if (out.hook) why = std::to_string(g_script.script.size()) + " bytes, game version " + std::to_string(g_script.note.version);
    else g_script = scriptinstall::Prepared();
    out.checks.push_back({r.file, out.hook, why});
    json::Value achs;
    std::string ignored;
    if (out.hook && json::parse(r.achievements, achs, ignored))
        for (const json::Value& a : achs.items) if (out.first.size() < 6) out.first.push_back(a.text("name"));
    applog::write("script: %s of %016llX: %s", r.file.c_str(), (unsigned long long)tid, why.c_str());
    return true;
}

bool scoutlink::scriptReady(uint64_t tid) { return tid && g_script.recipe.tid == tid; }

bool scoutlink::scriptInstall(int& added, int& merged, std::string& why) {
    const bool ok = scriptinstall::install(plat::sdRoot(), g_script, added, merged, why);
    applog::write("script: install: %s", ok ? "done" : why.c_str());
    return ok;
}
