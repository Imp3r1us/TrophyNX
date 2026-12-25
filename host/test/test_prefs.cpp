// prefs.json (prefs.cpp), on a PC.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_prefs.cpp source/prefs.cpp source/fileutil.cpp -x c source/cJSON.c -o /tmp/test_prefs && /tmp/test_prefs
#include "prefs.h"
#include "platform.h"
#include <cstdio>
#include <cstdlib>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
    std::string dir = "/tmp/trophynx_prefs_test";
    makeDirs(dir);
    remove((dir + "/prefs.json").c_str());
    Prefs p = loadPrefs(dir);
    CHECK(!p.hideGeneric && p.offGames.empty() && p.language.empty());   // no language chosen = automatic
    p.language = "fr";
    p.hideGeneric = p.hideScout = true;
    setGameOff(p, 0x0100ABCD00012000ULL, true);
    setGameOff(p, 0x0100ABCD00012000ULL, true);   // twice: still one entry
    setGameOff(p, 0x01000000000AA000ULL, true);
    CHECK(p.offGames.size() == 2);
    p.links[0x010062B01525C000ULL]["trophy_7"] = {"boss", "A \"boss\"", ""};
    p.links[0x010062B01525C000ULL]["trophy_8"] = {"", "Name only", "How", true};
    p.links[2];
    setAchievementHidden(p, 0x010062B01525C000ULL, "trophy_50", true);
    setAchievementHidden(p, 0x010062B01525C000ULL, "trophy_51", true);
    setAchievementHidden(p, 0x0100ABCD00012000ULL, "x", true);
    setAchievementHidden(p, 0x0100ABCD00012000ULL, "x", false);
    setAchievementHidden(p, 1, "never hidden", false);
    CHECK(savePrefs(dir, p));
    Prefs q = loadPrefs(dir);
    CHECK(q.hideGeneric && q.hideScout && q.language == "fr");
    CHECK(q.links.size() == 1 && scoutLinks(q, 0x010062B01525C000ULL).size() == 2 && scoutLinks(q, 2).empty());
    CHECK(q.links[0x010062B01525C000ULL]["trophy_7"].name == "A \"boss\"" && q.links[0x010062B01525C000ULL]["trophy_8"].desc == "How" &&
          q.links[0x010062B01525C000ULL]["trophy_8"].guess && !q.links[0x010062B01525C000ULL]["trophy_7"].guess);
    CHECK(q.hiddenAchs.size() == 1 && hiddenAchievements(q, 0x010062B01525C000ULL) == std::set<std::string>({"trophy_50", "trophy_51"}) && hiddenAchievements(q, 1).empty());
    writeFile(dir + "/prefs.json", "{\"language\": \"auto\"}");
    CHECK(loadPrefs(dir).language.empty());   // "auto" and "" both mean automatic
    CHECK(savePrefs(dir, p));
    CHECK(gameOff(q, 0x0100ABCD00012000ULL) && gameOff(q, 0x01000000000AA000ULL) && !gameOff(q, 1));
    setGameOff(q, 0x0100ABCD00012000ULL, false);
    CHECK(!gameOff(q, 0x0100ABCD00012000ULL) && q.offGames.size() == 1);
    CHECK(sharedNames(dir, 0x0100ABCD00012000ULL).empty());
    writeFile(dir + "/lists_index.json", "{\"rev\":1,\"files\":{\"0100ABCD00013000.json\":{}},\"scout_names\":{\"0100ABCD00012000\":{\"achievement_1\":{\"name\":\"Chef\",\"desc\":\"Cook\"},\"x\":{\"name\":5}}}}");
    const ScoutLinks sn = sharedNames(dir, 0x0100ABCD00012000ULL);
    CHECK(sn.size() == 1 && sn.at("achievement_1").name == "Chef" && sn.at("achievement_1").desc == "Cook" && sharedNames(dir, 0x0100ABCD00013000ULL).empty());
    writeFile(dir + "/lists_index.json", "{\"0100ABCD00012000\": broken");
    CHECK(sharedNames(dir, 0x0100ABCD00012000ULL).empty());
    remove((dir + "/lists_index.json").c_str());
    writeFile(dir + "/prefs.json", "not json");
    CHECK(!loadPrefs(dir).hideGeneric);
    printf(fails ? "%d failures\n" : "prefs: ok\n", fails);
    return fails ? 1 : 0;
}
