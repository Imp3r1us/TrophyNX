// The script search (scriptscan.h) on made-up scripts. With a folder: prints what it finds in a real game's romfs.
#include "scriptscan.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++g_failed; } } while (0)

using scriptscan::Finds;

static Finds one(const std::string& path, const std::string& text) {
    Finds r;
    scriptscan::scanText(path, text, r);
    return r;
}

static GameFiles gameFiles(const std::map<std::string, std::string>& files) {
    GameFiles gf;
    for (const auto& f : files) { RomfsFile x; x.path = f.first; x.size = f.second.size(); gf.files.push_back(x); }
    gf.read = [files](const RomfsFile& f, u64 off, void* b, size_t n) {
        const std::string& s = files.at(f.path);
        if (off + n > s.size()) return false;
        std::memcpy(b, s.data() + off, n);
        return true;
    };
    return gf;
}

static int realGame(const char* root) {
    GameFiles gf;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        RomfsFile f;
        f.path = "/" + std::filesystem::relative(e.path(), root).generic_string();
        f.size = e.file_size();
        gf.files.push_back(f);
    }
    gf.read = [root](const RomfsFile& f, u64 off, void* b, size_t n) {
        std::ifstream in(root + f.path, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(off));
        in.read(static_cast<char*>(b), static_cast<std::streamsize>(n));
        return static_cast<size_t>(in.gcount()) == n;
    };
    for (const auto& l : scriptscan::describe(scriptscan::scan(gf, [](u64) { return true; }))) std::printf("%s\n", l.c_str());
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1) return realGame(argv[1]);
    // GDScript: a call the scripts skip on Switch, one for another store, one that runs
    const std::string kSkip = "func complete(id: int, also: bool = true) -> void:\n\t#if on_switch: return\n\tif Utils.on_nintendo_nx:\n\t\talso = false\n\n"
                              "\tif need == true and also:\n\t\tif mapping.has(id):\n\t\t\tOS_Port.unlock_achievement(mapping[id])\n";
    {
        Finds r = one("/boot.hvp/service.gd", kSkip);
        CHECK(r.functions.size() == 1 && r.functions[0].off_calls == 1 && r.functions[0].off_where == "/boot.hvp/service.gd:4");
        CHECK(!scriptscan::neverUnlocks(r).empty());
        scriptscan::scanText("/boot.hvp/epic.gd", "func complete(id):\n\tepic.unlock_achievement(names[id])\n", r);
        CHECK(r.functions[0].other_calls == 1 && !scriptscan::neverUnlocks(r).empty());
        scriptscan::scanText("/boot.hvp/boss.gd", "func _on_death():\n\tOS_Port.unlock_achievement(3)\n", r);
        CHECK(r.functions[0].calls == 3 && scriptscan::neverUnlocks(r).empty());
    }
    {
        const auto never = [](const std::string& body) { return !scriptscan::neverUnlocks(one("/a.gd", "func f(id):\n" + body)).empty(); };
        CHECK(never("\tif OS.is_switch():\n\t\treturn\n\tP.unlock_achievement(id)\n"));
        CHECK(never("\tif on_switch: return\n\tP.unlock_achievement(id)\n"));
        CHECK(never("\tif not on_switch:\n\t\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch:\n\t\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif not on_switch:\n\t\treturn\n\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch and muted:\n\t\treturn\n\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch:\n\t\tif muted:\n\t\t\treturn\n\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch:\n\t\talso = false\n\tif also or forced:\n\t\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch:\n\t\talso = false\n\talso = true\n\tif also:\n\t\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tif on_switch:\n\t\tother = false\n\tif also:\n\t\tP.unlock_achievement(id)\n"));
        CHECK(!never("\tP.unlock_achievement(id)\n"));
    }
    {   // LZO: plain bytes, a repeat, the end; then broken ones
        const std::string packed("\x15" "abcd\x0A\x00\x11\x00\x00", 10);
        std::string text;
        CHECK(!scriptscan::unpackLzo(packed, 7, text));   // back before the start
        const std::string good("\x15" "abcd\x6C\x00\x11\x00\x00", 10);
        CHECK(scriptscan::unpackLzo(good, 8, text) && text == "abcdabcd");
        CHECK(!scriptscan::unpackLzo(good, 7, text) && !scriptscan::unpackLzo(good, 9, text));
        for (size_t n = 0; n < good.size(); ++n) CHECK(!scriptscan::unpackLzo(good.substr(0, n), 8, text));
        for (size_t n = 0; n < good.size(); ++n) {
            for (int c = 0; c < 256; ++c) {
                std::string bad = good;
                bad[n] = static_cast<char>(c);
                scriptscan::unpackLzo(bad, 8, text);
                CHECK(text.size() <= 8);
            }
        }
    }
    for (u32 format = 1; format <= 4; ++format) {   // Godot's own pack
        const auto u = [](u32 v) { return std::string(reinterpret_cast<const char*>(&v), 4); };
        const auto u8b = [&](u64 v) { return u(static_cast<u32>(v)) + u(static_cast<u32>(v >> 32)); };
        const auto pack = [&](const std::string& ext, u32 flags, u32 mark) {
            const std::string path = "res://a/service" + ext + std::string(format == 1 ? 1 : 2, '\0');
            const auto list = [&](u64 place) { return u(1) + u(static_cast<u32>(path.size())) + path + u8b(place) + u8b(kSkip.size()) + std::string(16, 'm') + (format > 1 ? u(mark) : std::string()); };
            std::string head = "GDPC" + u(format) + u(4) + u(2) + u(1);
            if (format == 1) { head += std::string(64, '\0'); return head + list(head.size() + list(0).size()) + kSkip; }
            if (format == 2) { head += u(flags) + u8b(20 + 12 + 64 + list(0).size()) + std::string(64, '\0'); return head + list(0) + kSkip; }
            head += u(flags | 2) + u8b(20 + 20 + 64) + u8b(20 + 20 + 64 + kSkip.size()) + std::string(64, '\0');
            return head + kSkip + list(0);
        };
        const auto all = [](u64) { return true; };
        const auto scanOf = [&](const std::string& file) { return scriptscan::scan(gameFiles({{"/game.pck", file}}), all); };
        Finds r = scanOf(pack(".gd", 0, 0));
        CHECK(r.files == 1 && r.functions.size() == 1 && r.functions[0].off_where == "/game.pck/a/service.gd:4" && !scriptscan::neverUnlocks(r).empty());
        r = scanOf(pack(".gdc", 0, 0));
        CHECK(r.files == 0 && r.compiled == 1 && scriptscan::neverUnlocks(r).empty());
        if (format > 1) {
            CHECK(scanOf(pack(".gd", 1, 0)).packed == 1);     // the list is encrypted
            CHECK(scanOf(pack(".gd", 0, 1)).compiled == 1);   // the file is
            CHECK(scanOf(pack(".gd", 0, 2)).files == 0);      // removed by a patch
        }
        const std::string whole = pack(".gd", 0, 0);
        for (size_t n = 0; n < whole.size(); ++n) CHECK(scanOf(whole.substr(0, n)).files == 0);   // cut anywhere
        CHECK(scanOf("AKPK" + std::string(200, 'x')).packed == 0);   // Wwise sounds
    }
    {   // scripts nobody can read: no verdict
        Finds r = one("/service.gd", kSkip);
        CHECK(!scriptscan::neverUnlocks(r).empty());
        r.compiled = 1;
        CHECK(scriptscan::neverUnlocks(r).empty());
        r.compiled = 0;
        r.packed = 1;
        CHECK(scriptscan::neverUnlocks(r).empty());
    }
    {   // the archive: one folder, one script as it is
        const auto u = [](u32 v) { return std::string(reinterpret_cast<const char*>(&v), 4); };
        const std::string names("res\0service.gd\0", 15);
        const u32 at = 20 + 15 + 4 + 2 * 28;
        const std::string hvp = u(0x60000) + u(0) + u(2) + u(0) + u(15) + names + u(0) + u(4) + u(0) + u(0) + u(0) + u(1) + u(1) + u(0) +
                                u(0) + u(0) + u(static_cast<u32>(kSkip.size())) + u(4) + u(at) + u(static_cast<u32>(kSkip.size())) + u(0) + kSkip;
        const auto all = [](u64) { return true; };
        Finds r = scriptscan::scan(gameFiles({{"/boot.hvp", hvp}}), all);
        CHECK(r.files == 1 && r.functions.size() == 1 && r.functions[0].off_where == "/boot.hvp/service.gd:4");
        r = scriptscan::scan(gameFiles({{"/boot.hvp", hvp.substr(0, hvp.size() - 1)}}), all);
        CHECK(r.files == 0 && r.skipped == 1);
        r = scriptscan::scan(gameFiles({{"/boot.hvp", hvp.substr(0, 40)}}), all);
        CHECK(r.files == 0 && r.packed == 1);
    }
    {   // Lua, like the first game found this way
        const Finds r = one("/globals.lua",
            "-- self.F_NO_ACHIEVEMENTS = true in a comment\n--[[ F_NO_TROPHIES = true\n]]\nself.F_NO_ACHIEVEMENTS = false --Disable\n"
            "if os == 'Switch' then\n  self.F_NO_ACHIEVEMENTS = true\nend\nG.S.ACHIEVEMENTS_EARNED[x] = true\nlocal achievement_set = false\n"
            "if G.F_NO_ACHIEVEMENTS == true then return end\nlocal s = [[ use_achievements = false ]]\n");
        CHECK(r.switches.size() == 2 && r.off() == 1);
        if (r.switches.size() == 2) {
            const auto& s = r.switches[1];
            CHECK(!r.switches[0].off && s.off && s.line == 6 && s.times == 2);   // the comment has it too: a recipe needs a longer text
            CHECK(s.find == "self.F_NO_ACHIEVEMENTS = true" && s.put == "self.F_NO_ACHIEVEMENTS = false");
        }
        CHECK(r.functions.empty());
    }
    {
        const Finds r = one("/a.lua", "function unlock_achievement(name)\nend\nunlock_achievement('royale')\nunlock_achievement(\"flushed\")\n"
                                       "unlock_achievement('royale')\nG.STEAM.userStats.getAchievement('x')\nSteam:setAchievement(id)\nG.FUNCS.reset_achievements = function(e) end\n");
        CHECK(r.functions.size() == 2);
        if (r.functions.size() == 2) CHECK(r.functions[0].name == "unlock_achievement" && r.functions[0].defined && r.functions[0].calls == 3 && r.functions[0].where == "/a.lua:1");
        CHECK(r.ids == (std::vector<std::string>{"royale", "flushed"}));
    }
    {   // JavaScript: RPG Maker's plugin list, objects, minified values, methods, comments
        const Finds p = one("/www/js/plugins.js", "var $plugins =\n[\n{\"name\":\"Community_Basic\",\"status\":false,\"parameters\":{}},\n"
                                                   "{\"name\":\"SteamAchievements\",\"status\":false,\"description\":\"it's\",\"parameters\":{\"Enable Achievements\":\"false\"}}\n];\n");
        CHECK(p.switches.size() == 2 && p.off() == 2);
        if (!p.switches.empty()) CHECK(p.switches[0].put == "\"name\":\"SteamAchievements\",\"status\":true" && p.switches[0].line == 4);
        const Finds r = one("/js/m.js", "/* useAchievements = false */ var o={achievementsEnabled:!1,a:2};x=y?useAchievements:false;\n"
                                         "class A{unlockAchievement(id){this.go(id)}}\nif(a){b.unlockAchievement('ACH_1');}\n"
                                         "useAchievements = false || z;\nnoAchievements = 0;\nhasTrophyRoom = false;\n");
        CHECK(r.switches.size() == 2 && r.off() == 1);
        if (r.switches.size() == 2) CHECK(r.switches[0].find == "achievementsEnabled:!1" && r.switches[0].put == "achievementsEnabled:!0" && r.switches[0].off);
        CHECK(r.functions.size() == 1 && r.functions[0].defined && r.functions[0].calls == 1 && r.ids.size() == 1);
    }
    {   // Unreal's AngelScript: names are n"..", anywhere in the call, or kept in a variable
        const Finds r = one("/Script/Game/Minigame.as",
            "class UMinigameComp : UActorComponent {\n  UPROPERTY() FName AchievementName = n\"AllMinigames\";\n"
            "  FName AchievementSocket = n\"Hand\";\n  FName TrophyID = n\"None\";\n  void Done(AHazePlayerCharacter Player) {\n"
            "    Online::UnlockAchievement(Player, n\"HighFive\");\n    // Online::UnlockAchievement(Player, n\"Old\");\n"
            "    Online::UnlockAchievement(Game::GetCody(), bWon ? n\"Won\" : n\"Lost\");\n    Online::UnlockAchievement(Player, AchievementName);\n"
            "    Player.PlaySound(\"unlock_achievement\", n\"Mix\");\n    if (Comp.Achievement == n\"HighFive\") return;\n  }\n}\n");
        CHECK(r.functions.size() == 1 && r.functions[0].name == "UnlockAchievement" && r.functions[0].calls == 3);
        CHECK(r.ids == (std::vector<std::string>{"AllMinigames", "HighFive", "Won", "Lost"}));
    }
    {   // Ren'Py and GDScript
        const Finds r = one("/game/script.rpy", "# achievement.grant(\"no\")\ndefine config.has_autosave = True\ndefine use_achievements = False\nlabel end:\n"
                                                 "    e \"Don't stop, the trophy = yours\"\n    $ achievement.grant(\"good_end\")\n    $ achievement.sync()\n");
        CHECK(r.off() == 1 && r.functions.size() == 1 && r.functions[0].name == "achievement.grant" && r.ids == std::vector<std::string>{"good_end"});
        const Finds g = one("/steam.gd", "export var achievements_enabled: bool = false\nvar skip_achievements := true\nfunc unlock_achievement(id: String) -> void:\n\tpass\n");
        CHECK(g.off() == 2 && g.functions.size() == 1 && g.functions[0].defined && g.functions[0].calls == 0);
    }
    {   // broken ends: nothing read past the text
        for (const char* s : {"no_achievements =", "no_achievements = !", "unlock_achievement(", "unlock_achievement('", "x = '\\", "[==[ achievement", "--[[ achievement", "achievement."}) {
            one("/a.lua", s);
            one("/a.js", s);
            one("/a.py", s);
        }
    }
    {   // the files: compiled, packed, too big, over the budget, other types
        std::map<std::string, std::string> files = {{"/a.lua", "no_achievements = true"}, {"/b.lua", std::string("\x1bLJ achievement", 15)}, {"/c.rpyc", "x"},
            {"/game.love", "PK"}, {"/d.txt", "no_achievements = true"}, {"/e.js", std::string(scriptscan::kMaxFile + 1, ' ')}};
        const Finds r = scriptscan::scan(gameFiles(files), [](u64) { return true; });
        CHECK(r.files == 1 && r.compiled == 2 && r.packed == 1 && r.skipped == 1 && r.off() == 1);
        const auto d = scriptscan::describe(r);
        CHECK(d.size() == 2 && d[1] == "Achievements OFF: /a.lua:1  no_achievements = true");
        CHECK(scriptscan::scan(gameFiles(files), [](u64) { return false; }).files == 0);
        CHECK(scriptscan::describe(scriptscan::scan(gameFiles({{"/x.bin", "1"}}), [](u64) { return true; })).empty());
    }
    std::printf(g_failed ? "scriptscan: %d FAILED\n" : "scriptscan tests passed\n", g_failed);
    return g_failed ? 1 : 0;
}
