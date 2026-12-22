// Script hooks (include/scripthook.h, scriptinstall.h): Balatro's recipe on a made-up script, the game's list with and
// without the player's own one, other mods' files, and the copy taken out when the game is updated.
//   test_scripthook <empty folder> <romfs/games>
#include "hookstate.h"
#include "platform.h"
#include "rules.h"
#include "scriptinstall.h"
#include "../../scout/source/hook.h"
#include <cstdio>

static int fails = 0;
static void ok(bool c, const char* what) {
    printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) fails++;
}
static std::string text(const std::string& path) {
    std::vector<uint8_t> b;
    readFile(path, b);
    return std::string(b.begin(), b.end());
}
static const uint64_t TID = 0x0100CD801CE5E000ULL;
static const char* const SCRIPT =
    "    self.F_NO_ACHIEVEMENTS = false          --Disable achievements\r\n"
    "    if love.system.getOS() == 'Nintendo Switch' then\r\n        self.F_NO_ACHIEVEMENTS = true\r\n    end\r\n";

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    using namespace scriptinstall;
    const std::string root = std::string(argv[1]) + "/", games = argv[2], data = root + "switch/TrophyNX";
    const std::string copy = root + "atmosphere/contents/0100CD801CE5E000/romfs/globals.lua", list = data + "/games/0100CD801CE5E000.json";
    makeDirs(root);
    std::string script = SCRIPT, why;
    uint32_t version = 7;
    bool readable = true;
    ReadFn read = [&](uint64_t, const std::string& f, std::vector<uint8_t>& out, uint32_t& v, std::string& w) {
        if (!readable || f != "globals.lua") { w = "refused"; return false; }
        out.assign(script.begin(), script.end());
        v = version;
        return true;
    };
    scripthook::VersionFn ver = [&](uint64_t, uint32_t& v) { v = version; return true; };
    auto defs = [&] {
        std::map<uint64_t, GameDef> d;
        std::string err;
        std::vector<std::string> loaded;
        loadGameDefs(games, d, err, loaded);
        loadGameDefs(data + "/games", d, err, loaded);
        ok(err.empty(), "the lists load without a warning");
        return d[TID];
    };
    auto state = [&] { auto s = readHookStates(root, data); auto i = s.find(TID); return i == s.end() ? HookState::None : i->second; };
    auto uninstallAll = [&] { return uninstall(root, TID, why) && hook::uninstall(hook::Result(), std::string(argv[1]), "0100CD801CE5E000", why); };

    // ---- paths and recipes
    for (const char* p : {"", "/a", "a/", "../a", "a/../b", "a//b", "a\\b", "sdmc:/a", "."}) ok(!scripthook::safePath(p), "a path outside the game's files is refused");
    ok(scripthook::safePath("globals.lua") && scripthook::safePath("engine/a..b.lua"), "normal paths");
    Recipe r;
    ok(findRecipe({games, ""}, TID, r) && r.file == "globals.lua" && r.edits.size() == 1 && r.count == 9 && r.reader == "lua", "Balatro's recipe");
    Recipe none;
    ok(!findRecipe({games}, 0x0100000000010000ULL, none) && !findRecipe({games}, 1, none), "other games have none");
    makeDirs(root + "newer");
    writeFile(root + "newer/0100CD801CE5E000.json", "{\"title_id\":\"0100CD801CE5E000\"}");
    ok(!findRecipe({games, root + "newer"}, TID, none), "a newer list without it counts");

    // ---- the change
    Prepared p;
    int added = 0, merged = 0;
    readable = false;
    ok(prepare(root, r, read, p, why) == Problem::Unreadable && !install(root, p, added, merged, why), "a file that can't be read: nothing to install");
    readable = true;
    script = "nothing here";
    ok(prepare(root, r, read, p, why) == Problem::OtherScript, "another script is refused");
    script = std::string(SCRIPT) + SCRIPT;
    ok(prepare(root, r, read, p, why) == Problem::OtherScript, "a text found twice is refused");
    script = SCRIPT;
    ok(prepare(root, r, read, p, why) == Problem::None, "the known script");
    ok(p.script.size() == script.size() + 1 && p.script.find("ACHIEVEMENTS = true") == std::string::npos && p.script.find("'Nintendo Switch' then\r\n") != std::string::npos,
       "only that line changes (line endings kept)");

    // ---- install, read back, remove
    ok(state() == HookState::None && defs().achs.size() == 22, "before: 22 achievements");
    ok(install(root, p, added, merged, why) && added == 9 && merged == 0 && text(copy) == p.script, "installed");
    GameDef d = defs();
    int scout = 0;
    for (const Achievement& a : d.achs) scout += a.scout;
    ok(d.achs.size() == 31 && scout == 9 && d.reader == "lua" && d.saveFiles.size() == 3, "all 31, 9 of them Scout's, read from the save");
    ok(state() == HookState::Installed, "shown as installed");
    ok(prepare(root, r, read, p, why) == Problem::None && install(root, p, added, merged, why) && defs().achs.size() == 31, "again: nothing doubled");
    ok(uninstallAll() && !pathExists(copy) && !pathExists(root + "atmosphere/contents/0100CD801CE5E000") && !pathExists(list) && state() == HookState::None, "removed without a trace");

    // ---- the player's own files stay
    makeDirs(root + "atmosphere/contents/0100CD801CE5E000/romfs/resources");
    writeFile(root + "atmosphere/contents/0100CD801CE5E000/romfs/resources/x.png", "x");
    const std::string own = "{\"title_id\":\"0100CD801CE5E000\",\"name\":\"Mine\",\"reader\":\"lua\",\"save_files\":[\"*profile.jkr\"],\"achievements\":["
                            "{\"id\":\"royale\",\"name\":\"My Royale\",\"rule\":{\"type\":\"flag\",\"path\":\"x\"}}]}";
    makeDirs(data + "/games");
    writeFile(list, own);
    ok(install(root, p, added, merged, why) && added == 8 && merged == 1, "the player's own list: only what it misses");
    d = defs();
    ok(d.name == "Mine" && d.achs.size() == 9 && d.saveFiles.size() == 3 && d.achs[0].name == "My Royale", "and the file the new ones read");
    ok(uninstallAll(), "removed");
    d = defs();
    ok(d.achs.size() == 1 && d.saveFiles.size() == 1 && pathExists(root + "atmosphere/contents/0100CD801CE5E000/romfs/resources/x.png"), "the list and the other mod are as before");
    writeFile(list, "{\"title_id\":\"0100CD801CE5E000\",\"reader\":\"json\",\"save_files\":[\"a\"],\"achievements\":[{\"id\":\"a\",\"name\":\"A\",\"rule\":{\"type\":\"flag\",\"path\":\"x\"}}]}");
    ok(!install(root, p, added, merged, why) && !pathExists(copy) && state() == HookState::None, "an own list that reads something else: refused, nothing written");
    writeFile(list, "{broken");
    ok(!install(root, p, added, merged, why) && text(list) == "{broken" && !pathExists(copy), "a broken list is left alone");
    remove(list.c_str());

    // ---- another mod's globals.lua
    writeFile(copy, "a mod");
    ok(prepare(root, r, read, p, why) == Problem::OtherMod && text(copy) == "a mod", "another mod's file is refused");
    remove(copy.c_str());
    ok(prepare(root, r, read, p, why) == Problem::None && install(root, p, added, merged, why), "without it: installed");
    writeFile(copy, "a mod installed later");
    version = 8;
    ok(scripthook::removeOutdated(root, ver).empty() && text(copy) == "a mod installed later", "a file replaced since isn't ours to remove");
    ok(uninstallAll() && text(copy) == "a mod installed later", "nor when removing the hook");
    remove(copy.c_str());

    // ---- the game is updated
    version = 7;
    ok(prepare(root, r, read, p, why) == Problem::None && install(root, p, added, merged, why), "installed for version 7");
    ok(scripthook::removeOutdated(root, ver).empty() && pathExists(copy), "same version: it stays");
    ok(scripthook::removeOutdated(root, [](uint64_t, uint32_t&) { return false; }).empty() && pathExists(copy), "unknown version: it stays");
    version = 8;
    std::vector<scripthook::Installed> out = scripthook::removeOutdated(root, ver);
    ok(out.size() == 1 && out[0].name == "Balatro" && !pathExists(copy), "updated: the old script is taken out");
    ok(state() == HookState::Stale && scripthook::removeOutdated(root, ver).empty(), "shown as out of date, told once");
    ok(prepare(root, r, read, p, why) == Problem::None && install(root, p, added, merged, why) && state() == HookState::Installed && defs().achs.size() == 31, "installed again for version 8");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
