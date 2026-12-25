#include "achievements.h"
#include "gamefile.h"
#include "hookstate.h"
#include "scripthook.h"
#include "tnx_paths.h"
#include "prefs.h"
#include "i18n.h"
#include "universal_i18n.h"
#include "game_i18n.h"
#include "lists.h"
#include "ports.h"
#include "rules.h"
#include "history.h"
#include "byml.h"
#include "json_doc.h"
#include "overlay_data.h"
#include "save_formats.h"
#include "cJSON.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include "startcache.h"
#include "version.h"

// The app reads saves through the platform layer, whole files at a time.
class PlatSaveSource : public SaveSource {
public:
    bool open(uint64_t titleId) override { return plat::openSave(titleId); }
    void close() override { plat::closeSave(); }
    std::string lastError() override { return plat::lastError(); }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override { return plat::readSaveFile(rel, out); }
    void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) override { plat::listSaveFiles(out); }
};

static std::string fmtd(double v) {
    char b[32];
    if (v == (long long)v) snprintf(b, sizeof(b), "%lld", (long long)v);
    else snprintf(b, sizeof(b), "%.2f", v);
    return b;
}

static cJSON* loadJson(const std::string& path) {
    std::vector<uint8_t> buf;
    if (!readFile(path, buf)) return nullptr;
    buf.push_back(0);
    return cJSON_Parse((const char*)buf.data());
}

// ---------------------------------------------------------------- unlock store
static std::string storePath() { return plat::dataDir() + "/unlocks/" + plat::userKey() + ".json"; }

static void loadStore(std::map<std::string, uint64_t>& store) {
    store.clear();
    cJSON* root = loadJson(storePath());
    if (!root) return;
    cJSON* it;
    cJSON_ArrayForEach(it, root) if (cJSON_IsNumber(it) && it->string) store[it->string] = (uint64_t)it->valuedouble;
    cJSON_Delete(root);
}

static bool saveStore(const std::map<std::string, uint64_t>& store) {
    makeDirs(plat::dataDir() + "/unlocks");
    std::string out = "{\n";
    size_t i = 0;
    for (auto& kv : store) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%llu", (unsigned long long)kv.second);
        out += "  \"" + kv.first + "\": " + buf + (++i < store.size() ? ",\n" : "\n");
    }
    out += "}\n";
    return writeFile(storePath(), out);
}

static void applyUnlocksGame(Game& g, bool global, std::map<std::string, uint64_t>& store, bool& changed) {
    g.unlocked = g.points = g.maxPoints = 0;
    char prefix[32];
    if (global) snprintf(prefix, sizeof(prefix), "global/");
    else snprintf(prefix, sizeof(prefix), "%016llX/", (unsigned long long)g.id);
    for (Achievement& a : g.achs) {
        std::string key = std::string(prefix) + a.id;
        auto it = store.find(key);
        for (size_t i = 0; it == store.end() && i < a.aliases.size(); i++) {   // unlocked before it was merged (rules.h layerHookDef)
            auto old = store.find(prefix + a.aliases[i]);
            if (old == store.end()) continue;
            it = store.insert({key, old->second}).first;
            changed = true;
        }
        if (it != store.end()) {
            a.unlocked = true;
            a.unlockTime = it->second;
        } else if (a.rule.type != RuleType::Memory && a.value + 1e-9 >= a.rule.target &&   // memory: only the live module unlocks
                   (!isCompositeRule(a.rule.type) || saveUnlocks(a.rule)) &&   // so does an "all" with a memory part
                   a.id != TEST_READ_ID) {   // the test one: only the live module unlocks it
            a.unlocked = a.isNew = true;   // unlocks are permanent, even if the save changes later
            a.unlockTime = plat::now();
            store[key] = a.unlockTime;
            changed = true;
            g.debug.push_back("NEW UNLOCK: " + a.id + " (" + a.name + ")");
        }
        g.maxPoints += a.points;
        if (a.unlocked) { g.unlocked++; g.points += a.points; }
    }
}

// Tail of the background module's log (sys-trophynx), so it can be read on the console.
static void appendLiveLog(std::vector<std::string>& out) {
    std::vector<uint8_t> buf;
    out.push_back("");
    if (!readFile(plat::dataDir() + "/live_log.txt", buf)) {
        out.push_back("Live module: no log yet (sys-trophynx not installed, or not started since boot).");
        return;
    }
    std::string txt(buf.begin(), buf.end());
    std::vector<std::string> lines;
    size_t st = 0, e;
    while ((e = txt.find('\n', st)) != std::string::npos) { lines.push_back(txt.substr(st, e - st)); st = e + 1; }
    size_t from = lines.size() > 25 ? lines.size() - 25 : 0;
    out.push_back("Live module log (last " + std::to_string(lines.size() - from) + " lines):");
    for (size_t i = from; i < lines.size(); i++) out.push_back("  " + lines[i]);
}

// Full scan report, overwritten each scan: sdmc:/switch/TrophyNX/log.txt
static void writeLog(const Library& lib) {
    std::string out;
    time_t t = (time_t)plat::now();
    char tb[64];
    strftime(tb, sizeof(tb), "%Y-%m-%d %H:%M:%S UTC", gmtime(&t));
    out += std::string("TrophyNX scan log - ") + tb + "\n\n";
    for (size_t gi = 0; gi < lib.games.size(); gi++) {
        const Game& g = lib.games[gi];
        if (gi > 0 && !g.hasDefinition && g.stats.launches == 0) continue;   // keep the log short
        out += "== " + g.name + "  [" + std::to_string(g.unlocked) + "/" + std::to_string(g.achs.size()) + "]\n";
        for (const std::string& l : g.debug) out += l + "\n";
        out += "\n";
    }
    makeDirs(plat::dataDir());
    writeFile(plat::dataDir() + "/log.txt", out);
}

// Per-game lists for the Tesla overlay (overlay/), which can't evaluate rules itself: <data>/overlay/<TID>.json.
// Only games with their own achievements or play time; a file is rewritten only when its content changed.
static void writeOverlaySnapshots(const Library& lib) {
    bool madeDir = false;
    // One listing and the hashes of what was written last instead of opening two files per game
    std::set<std::string> there;
    for (const std::string& f : listDir(plat::dataDir() + "/overlay")) there.insert(f);
    auto has = [&](const std::string& path) { return there.count(path.substr(path.rfind('/') + 1)) > 0; };
    const std::string hashPath = plat::dataDir() + "/cache/overlay.txt";
    NameCache hashes;
    hashes.load(hashPath, APP_VERSION);
    bool rehash = false;
    for (size_t gi = 1; gi < lib.games.size(); gi++) {
        const Game& g = lib.games[gi];
        if (!g.hasDefinition && g.stats.launches == 0) continue;
        ov::GameData d;
        d.titleId = g.id;
        d.name = g.name;
        for (const Achievement& a : g.achs) {
            ov::Ach o;
            o.id = a.id;
            o.name = a.name;
            o.desc = a.desc;
            o.points = a.points;
            o.tier = ov::tierFor(a.tier, a.points);
            o.hidden = a.hidden;
            o.showProgress = a.rule.showProgress && a.rule.target > 0;
            // memory "at least N": the module sends the live value, so the overlay can show "1,234 / 10,000"
            if (a.rule.type == RuleType::Memory && a.rule.mem.all.size() == 1 && a.rule.mem.all[0].cmp == mem::Cmp::Ge &&
                a.rule.mem.all[0].change == mem::Change::None && a.rule.mem.all[0].target > 1 && !a.hidden) {
                o.showProgress = true;
                o.target = a.rule.mem.all[0].target;
            }
            o.target = a.rule.target;
            o.divisor = a.rule.divisor;
            o.value = a.value;
            d.achs.push_back(o);
        }
        std::string json = ov::snapshotJson(d), path = ov::snapshotPath(plat::dataDir(), g.id);
        const std::string hash = std::to_string(fnv1a(json.data(), json.size()));
        NameCache::Entry& last = hashes.games[g.id];
        if (has(path) && last.stamp == hash) continue;
        if (!madeDir) { makeDirs(plat::dataDir() + "/overlay"); madeDir = true; }
        if (writeFile(path, json)) { last = NameCache::Entry{hash, "-"}; rehash = true; }
    }
    if (rehash) { makeDirs(plat::dataDir() + "/cache"); hashes.save(hashPath, APP_VERSION); }
    // Progress the live module wrote is older than this scan: drop it (it writes memory values again while a game runs)
    for (size_t gi = 1; gi < lib.games.size(); gi++) {
        std::string live = ov::livePath(plat::dataDir(), lib.games[gi].id);
        if (has(live)) remove(live.c_str());
    }
}

static void evaluateAll(Library& lib, plat::ProgressFn progress, void* ctx, bool everything) {
    std::map<std::string, uint64_t> store;
    loadStore(store);
    for (Game& g : lib.games) for (Achievement& a : g.achs) { a.isNew = false; a.unlocked = false; a.unlockTime = 0; }

    int n = (int)lib.games.size();
    double totalHours = 0;
    int played = 0;
    // Play days and album captures: read once for every game.
    PlayHistory hist;
    AlbumCounts album;
    plat::trace("library: play log");
    plat::playHistory(hist);
    plat::trace("library: album");
    plat::albumCounts(album);
    // Saves that did not change since they were last read keep their result (startcache.h)
    plat::trace("library: which saves changed");
    std::map<uint64_t, std::string> marks;
    std::set<uint64_t> wanted;   // the games whose save is read
    for (const Game& g : lib.games) if (g.id && !g.off && !g.reader.empty() && g.sdSaveDir.empty()) wanted.insert(g.id);
    plat::saveMarks(wanted, marks);
    const std::string cachePath = plat::dataDir() + "/cache/saves_" + plat::userKey() + ".txt";
    SaveCache cache;
    if (everything) cache.changed = true;   // written again even if no save could be read
    else cache.load(cachePath, APP_VERSION);
    int kept = 0, readNow = 0;
    std::set<int32_t> allDays;
    uint32_t allCaptures = 0;
    if (hist.valid) for (auto& kv : hist.days) allDays.insert(kv.second.begin(), kv.second.end());
    for (auto& kv : album.screenshots) allCaptures += kv.second;
    for (auto& kv : album.videos) allCaptures += kv.second;
    for (int i = 1; i < n; i++) {
        if (progress) progress(i, n, ctx);
        Game& g = lib.games[i];
        g.debug.clear();
        char idb[24];
        snprintf(idb, sizeof(idb), "%016llX", (unsigned long long)g.id);
        g.stats = plat::playStats(g.id);
        g.debug.push_back(std::string("Title ID ") + idb);
        for (const std::string& s : supportLog(g)) g.debug.push_back(s);
        g.debug.push_back(g.stats.valid ? "Play log: " + fmtd(floor(g.stats.playtimeNs / 3.6e10) / 100.0) + " h, " + std::to_string(g.stats.launches) + " launches"
                                        : "Play log: unavailable (pdm query failed)");
        double hours = g.stats.playtimeNs / 3.6e12;
        if (g.stats.launches > 0) played++;
        totalHours += hours;
        DayStats ds;
        auto hd = hist.days.find(g.id);
        if (hd != hist.days.end()) ds = dayStats(hd->second);
        uint32_t shots = album.screenshots.count(g.id) ? album.screenshots[g.id] : 0;
        uint32_t clips = album.videos.count(g.id) ? album.videos[g.id] : 0;
        if (hist.valid) g.debug.push_back("Play days: " + std::to_string(ds.days) + ", longest streak " + std::to_string(ds.longestStreak) +
                                          ", longest break " + std::to_string(ds.longestGap) + " days");
        if (album.valid) g.debug.push_back("Album: " + std::to_string(shots) + " screenshots, " + std::to_string(clips) + " videos");
        for (Achievement& a : g.achs) {
            switch (a.rule.type) {
                case RuleType::PlaytimeHours: a.value = hours; break;
                case RuleType::Launches: a.value = g.stats.launches; break;
                case RuleType::DaysPlayed: a.value = ds.days; break;
                case RuleType::StreakDays: a.value = ds.longestStreak; break;
                case RuleType::ComebackDays: a.value = ds.longestGap; break;
                case RuleType::WeekendDays: a.value = ds.weekendDays; break;
                case RuleType::WeekdaysCovered: a.value = ds.weekdaysCovered; break;
                case RuleType::SpanDays: a.value = ds.spanDays; break;
                case RuleType::Screenshots: a.value = shots; break;
                case RuleType::Videos: a.value = clips; break;
                default: break;
            }
        }
        if (g.off) { g.debug.push_back("TrophyNX is off for this game (Settings: right stick). Save not read."); continue; }
        const std::string key = saveCacheKey(g, marks[g.id]);
        if (cache.restore(g, key)) { kept++; continue; }
        if (!g.reader.empty()) { plat::trace(std::string("save ") + idb + ": reading"); readNow++; }
        PlatSaveSource src;
        const size_t logFrom = g.debug.size();
        evaluateSave(g, src);
        cache.keep(g, key, logFrom);
    }
    plat::trace("library: " + std::to_string(readNow) + " saves read, " + std::to_string(kept) + " not changed");
    if (cache.changed) { makeDirs(plat::dataDir() + "/cache"); cache.save(cachePath, APP_VERSION); }

    bool changed = false;
    int unlockedInGames = 0;
    for (int i = 1; i < n; i++) {
        applyUnlocksGame(lib.games[i], false, store, changed);
        unlockedInGames += lib.games[i].unlocked;
    }
    // Global achievements depend on the per-game results.
    Game& ov = lib.games[0];
    ov.debug.clear();
    ov.debug.push_back("User: " + plat::userName() + "  (" + plat::userKey() + ")");
    ov.debug.push_back("Play history: " + (hist.valid ? hist.source : std::string("unavailable")));
    for (const std::string& l : hist.notes) ov.debug.push_back("  " + l);
    ov.debug.push_back(std::string("Album: ") + (album.valid ? "read" : "unavailable"));
    for (const std::string& l : album.notes) ov.debug.push_back("  " + l);
    DayStats allStats = dayStats(allDays);
    ov.debug.push_back("Days with play: " + std::to_string(allStats.days) + ", longest streak " + std::to_string(allStats.longestStreak) +
                       ", captures " + std::to_string(allCaptures));
    ov.debug.push_back("Installed games: " + std::to_string(n - 1) + ", played: " + std::to_string(played) + ", total " + fmtd(floor(totalHours * 10) / 10) + " h");
    int withSave = 0;
    for (const Game& g : lib.games) if (!g.reader.empty()) withSave++;
    ov.debug.push_back("Definitions loaded: " + std::to_string(lib.defsLoaded.size()) + " files (" + std::to_string(withSave) +
                       " installed games with save support)");
    if (!lib.portLog.empty()) {
        ov.debug.push_back("Ports started by a forwarder:");
        for (const std::string& l : lib.portLog) ov.debug.push_back("  " + l);
    }
    if (!lib.loadErrors.empty()) {
        ov.debug.push_back("Definition errors:");
        size_t st = 0, e;
        while ((e = lib.loadErrors.find('\n', st)) != std::string::npos) { ov.debug.push_back("  " + lib.loadErrors.substr(st, e - st)); st = e + 1; }
    }
    ov.debug.push_back("Unlock file: " + plat::dataDir() + "/unlocks/" + plat::userKey() + ".json");
    for (Achievement& a : ov.achs) {
        if (a.rule.type == RuleType::GamesPlayed) a.value = played;
        else if (a.rule.type == RuleType::TotalHours) a.value = totalHours;
        else if (a.rule.type == RuleType::UnlockedTotal) a.value = unlockedInGames;
        else if (a.rule.type == RuleType::DaysTotal) a.value = allStats.days;
        else if (a.rule.type == RuleType::StreakTotal) a.value = allStats.longestStreak;
        else if (a.rule.type == RuleType::CapturesTotal) a.value = allCaptures;
        else if (a.rule.type == RuleType::GamesOneDay) a.value = mostGamesInOneDay(hist.days);
    }
    applyUnlocksGame(ov, true, store, changed);
    if (changed) saveStore(store);
    ov.debug.push_back(changed ? "Unlock file updated." : "No new unlocks this scan.");
    ov.debug.push_back("");
    ov.debug.push_back("Live module (sys-trophynx): " + lib.liveStatus);
    appendLiveLog(ov.debug);
    for (Game& g : lib.games) {
        int live = 0;
        for (const Achievement& a : g.achs) if (liveMemRule(a)) live++;
        if (g.id != 0x01007EF00011E000ULL && !live) continue;
        g.debug.push_back("");
        if (live) g.debug.push_back(std::to_string(live) + " live (memory) achievements: unlocked by sys-trophynx while you play;");
        if (live) g.debug.push_back("  its log below names the game's build ID (\"build ...\") and the values it reads.");
        g.debug.push_back("Live module (sys-trophynx): " + lib.liveStatus);
        appendLiveLog(g.debug);
    }

    // Order: games with their own achievements first, then most recently played.
    if (n > 2) {
        std::stable_sort(lib.games.begin() + 1, lib.games.end(), [](const Game& a, const Game& b) {
            if (a.hasDefinition != b.hasDefinition) return a.hasDefinition;
            return a.stats.lastPlayed > b.stats.lastPlayed;
        });
    }
    lib.totalUnlocked = lib.totalCount = lib.totalPoints = 0;
    lib.newlyUnlocked.clear();
    for (size_t gi = 0; gi < lib.games.size(); gi++) {
        Game& g = lib.games[gi];
        lib.totalCount += (int)g.achs.size();
        lib.totalUnlocked += g.unlocked;
        lib.totalPoints += g.points;
        for (size_t ai = 0; ai < g.achs.size(); ai++)
            if (g.achs[ai].isNew) lib.newlyUnlocked.push_back({(int)gi, (int)ai});
    }
    writeLog(lib);
    writeOverlaySnapshots(lib);
}

void buildLibrary(Library& lib, plat::ProgressFn progress, void* ctx, bool reuseListing) {
    std::vector<GameInfo> infos;
    if (reuseListing && lib.games.size() > 1) {   // the games are the same: take them from the library being replaced
        for (size_t i = 1; i < lib.games.size(); i++) {
            GameInfo gi;
            gi.id = lib.games[i].id;
            gi.name = lib.games[i].name;
            gi.iconJpeg = std::move(lib.games[i].iconJpeg);
            infos.push_back(std::move(gi));
        }
    }
    const bool haveListing = !infos.empty();
    lib = Library();
    lib.phase = TR("loading.games");
    if (!haveListing) plat::listGames(infos, progress, ctx);
    std::set<uint64_t> installed;   // the built-in lists of other games are not read
    for (const GameInfo& gi : infos) installed.insert(gi.id);
    std::map<uint64_t, GameDef> defs;
    setSaveKeyDir(plat::dataDir() + "/keys");   // passwords of encrypted saves (keys/theatrhythm.txt...), never shipped
    setSaveKeySearchDirs({plat::dataDir() + "/keys", plat::sdRoot() + TNX_NXDUMPTOOL_DIR});   // global-metadata.dat to find them
    setSaveKeyGameReader(openGameFile);   // ...or read straight from the installed game, no dump needed
    plat::trace("library: built-in definitions");
    loadGameDefs(plat::romfsDir() + "/games", defs, lib.loadErrors, lib.defsLoaded, &installed);
    std::string lists = activeListsDir(plat::dataDir(), builtinListsRev(plat::romfsDir()));
    if (!lists.empty()) {   // newer lists downloaded from GitHub (lists.h), before the player's own
        plat::trace("library: downloaded lists");
        loadGameDefs(lists, defs, lib.loadErrors, lib.defsLoaded, &installed);
    }
    std::map<uint64_t, uint64_t> published;   // the lists as TrophyNX publishes them: what an answer can be about (report.h)
    for (const auto& d : defs) published[d.first] = d.second.listHash;
    plat::trace("library: ports");   // Xbox 360 / PS Vita / PS3 ports: lists made from the files they write (ports.h)
    {
        std::vector<std::pair<uint64_t, std::string>> names;
        for (const GameInfo& gi : infos) names.push_back({gi.id, gi.name});
        refreshPortLists(plat::sdRoot(), plat::dataDir(), names, openGameFile, i18n::current(), lib.portLog);
        loadGameDefs(plat::dataDir() + "/" TNX_PORT_LISTS, defs, lib.loadErrors, lib.defsLoaded, &installed);
    }
    plat::trace("library: SD definitions");
    loadGameDefs(plat::dataDir() + "/games", defs, lib.loadErrors, lib.defsLoaded);   // SD card overrides/additions
    std::map<uint64_t, SupportInfo> supportIndex;   // requested / in-progress games that have no list yet
    loadSupportIndex(plat::romfsDir() + "/support.json", supportIndex, lib.loadErrors);
    loadSupportIndex(plat::dataDir() + "/support.json", supportIndex, lib.loadErrors);
    std::vector<Achievement> perGame, global;
    loadUniversal(plat::romfsDir() + "/universal.json", perGame, global, lib.loadErrors);
    loadUniversal(plat::dataDir() + "/universal.json", perGame, global, lib.loadErrors);
    localizeUniversal(perGame);
    localizeUniversal(global);
    const Prefs prefs = loadPrefs(plat::dataDir());
    if (prefs.hideGeneric) perGame.clear();   // only each game's own achievements
    for (const scripthook::Installed& s : scripthook::removeOutdated(plat::sdRoot(), installedGameVersion))   // an old script can crash the new version
        plat::trace("library: script hook of " + s.name + " taken out, the game was updated");
    const std::map<uint64_t, HookState> hooks = readHookStates(plat::sdRoot(), plat::dataDir());

    plat::trace("library: live module status");
    lib.liveStatus = plat::liveModuleStatus(&lib.liveTone);
    plat::trace("library: live module: " + lib.liveStatus);   // check/start early so it has time to boot before we read its log
    Game overview;
    overview.name = TR("overview");
    overview.achs = global;
    lib.games.push_back(overview);

    for (GameInfo& gi : infos) {
        Game g;
        g.id = gi.id;
        g.name = gi.name;
        g.iconJpeg = std::move(gi.iconJpeg);
        auto it = defs.find(g.id);
        if (it != defs.end() && !it->second.name.empty() &&
            (!isCleanText(g.name) || (g.name.size() == 16 && g.name.find_first_not_of("0123456789ABCDEF") == std::string::npos)))
            g.name = it->second.name;   // console gave no usable name
        if (it != defs.end()) {
            applyGameDef(g, it->second);
            const auto pub = published.find(g.id);
            if (pub != published.end() && pub->second == it->second.listHash) g.listHash = pub->second;
            if (i18n::current() != "en") for (const Achievement& a : g.achs) g.englishNames[a.id] = a.name;
            localizeGame(g);
        }
        auto si = supportIndex.find(g.id);
        if (si != supportIndex.end()) {
            if (it == defs.end()) g.support = si->second;
            else g.support.hook = si->second.hook;   // the rest is in the list itself
        }
        applyScoutLinks(g.achs, scoutLinks(prefs, g.id));
        if (std::any_of(g.achs.begin(), g.achs.end(), scoutUnnamed)) applySharedNames(g.achs, sharedNames(plat::dataDir(), g.id));
        for (const Achievement& a : g.achs) {
            if (a.scout) g.scoutAdded++;
            else if (a.hookBeside()) g.scoutBeside++;
        }
        if (g.scoutAdded) {
            if (prefs.hideScout) dropScoutAchievements(g.achs);
            else dropHiddenAchievements(g.achs, hiddenAchievements(prefs, g.id), &g.hiddenAchs);
            if (g.achs.empty() && g.reader.empty()) g.hasDefinition = false;   // the list was Scout's alone
        }
        auto hs = hooks.find(g.id);
        if (hs != hooks.end()) g.hook = hs->second;
        if (prefs.hideGeneric) dropPlayLogAchievements(g.achs);   // a list's own play-time ones too
        addTestReadAchievement(g, plat::dataDir());
        g.achs.insert(g.achs.end(), perGame.begin(), perGame.end());
        g.off = gameOff(prefs, g.id);
        lib.games.push_back(std::move(g));
    }
    plat::trace("library: reading saves");
    lib.phase = TR("loading.saves");
    evaluateAll(lib, progress, ctx, false);
    plat::trace("library: done");
}

static std::string storeKey(const Library& lib, int gi, const Achievement& a) {
    char prefix[32];
    if (gi == 0) snprintf(prefix, sizeof(prefix), "global/");
    else snprintf(prefix, sizeof(prefix), "%016llX/", (unsigned long long)lib.games[gi].id);
    return std::string(prefix) + a.id;
}

int relockAchievements(Library& lib, int gameIndex, int achIndex) {
    std::map<std::string, uint64_t> store;
    loadStore(store);
    int removed = 0;
    for (int gi = 0; gi < (int)lib.games.size(); gi++) {
        if (gameIndex >= 0 && gi != gameIndex) continue;
        Game& g = lib.games[gi];
        for (int ai = 0; ai < (int)g.achs.size(); ai++) {
            if (achIndex >= 0 && ai != achIndex) continue;
            Achievement& a = g.achs[ai];
            bool had = store.erase(storeKey(lib, gi, a)) > 0;
            for (const std::string& id : a.aliases) {   // or the merged one would unlock it again
                Achievement old;
                old.id = id;
                had = store.erase(storeKey(lib, gi, old)) > 0 || had;
            }
            if (had) removed++;
            if (a.unlocked) { g.unlocked--; g.points -= a.points; lib.totalUnlocked--; lib.totalPoints -= a.points; }
            a.unlocked = a.isNew = false;
            a.unlockTime = 0;
        }
        g.debug.push_back("RELOCKED " + std::string(achIndex >= 0 ? g.achs[achIndex].id : "all achievements") + " (rescan with Y to unlock again)");
    }
    if (gameIndex < 0) {   // also drop keys of games that are no longer installed
        removed += (int)store.size();
        store.clear();
    }
    saveStore(store);
    return removed;
}

bool markUnlocked(Library& lib, int gameIndex, int achIndex) {
    Game& g = lib.games[gameIndex];
    Achievement& a = g.achs[achIndex];
    if (a.unlocked) return true;
    std::map<std::string, uint64_t> store;
    loadStore(store);   // again: the live module may have written it
    const uint64_t t = store.insert({storeKey(lib, gameIndex, a), plat::now()}).first->second;
    if (!saveStore(store)) return false;
    a.unlocked = true;
    a.unlockTime = t;
    g.unlocked++;
    g.points += a.points;
    lib.totalUnlocked++;
    lib.totalPoints += a.points;
    g.debug.push_back("MARKED UNLOCKED by the player: " + a.id + " (" + a.name + ")");
    return true;
}

void rescanLibrary(Library& lib, plat::ProgressFn progress, void* ctx) {
    for (Game& g : lib.games) for (Achievement& a : g.achs) a.value = 0;
    evaluateAll(lib, progress, ctx, true);
}
