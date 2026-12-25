// "Does this work?" (report.cpp): which games can be asked about, what an answer holds, and the list's hash, which
// tools/pc2switch/reports.js computes again (test_reports.js checks the same value).
#include "report.h"
#include "rules.h"
#include "platform.h"
#include "cJSON.h"
#include <cstdio>
#include <sys/stat.h>

static int fails = 0;
static void ok(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static std::string g_dir;
std::string plat::dataDir() { return g_dir; }
std::string plat::sdRoot() { return g_dir + "/"; }
std::string plat::gameDisplayVersion(uint64_t) { return "1.0"; }
std::string shareUrl() { return "https://collector"; }
static std::string g_sent;
std::string postShareFile(const std::string&, const std::string& json, plat::ProgressFn, void*, std::string& err) {
    std::vector<uint8_t> b;
    if (!readFile(json, b)) { err = "no file"; return ""; }
    remove(json.c_str());
    g_sent.assign(b.begin(), b.end());
    return "0123456789abcdef";
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_dir = argv[1];
    mkdir(g_dir.c_str(), 0777);
    const std::string lists = g_dir + "/lists", hooks = g_dir + "/hooks";
    mkdir(lists.c_str(), 0777);
    mkdir(hooks.c_str(), 0777);
    const char* LIST = R"({"title_id":"0100000000ABC000","name":"Géant","reader":"json","save_files":["s"],"achievements":[{"id":"boss","name":"B","rule":{"type":"flag","path":"b"}},{"id":"c","name":"C","rule":{"type":"flag","path":"c"}},{"id":"t","name":"T","rule":{"type":"launches","target":2}}]})";
    writeFile(lists + "/0100000000ABC000.json", LIST);
    writeFile(hooks + "/0100000000ABC000.json", R"({"title_id":"0100000000ABC000","name":"G","reader":"","_trophyscout_hook":{"created_list":true},"achievements":[{"id":"ACH_X","name":"X","_source":"trophyscout-hook","rule":{"type":"memory","all":[{"addr":"main+0x10","size":1,"cmp":"&","value":1}]}}]})");
    std::map<uint64_t, GameDef> defs;
    std::string errors;
    std::vector<std::string> loaded;
    loadGameDefs(lists, defs, errors, loaded);
    GameDef& d = defs[0x0100000000ABC000ULL];
    ok(d.listHash == 0xb46c2023cede4b9cULL && d.hash == d.listHash, "the list's hash is the one reports.js computes");
    loadGameDefs(hooks, defs, errors, loaded);
    ok(d.listHash == 0xb46c2023cede4b9cULL && d.hash != d.listHash, "a Scout hook over the list doesn't change it");

    Game g;
    g.id = 0x0100000000ABC000ULL;
    applyGameDef(g, d);
    g.saveStatus = SaveStatus::Ok;
    g.listHash = d.listHash;
    auto ach = [&](const char* id) -> Achievement& { for (Achievement& a : g.achs) if (a.id == id) return a; return g.achs[0]; };
    ok(reportAchievements(g).size() == 2, "only the list's own achievements that read the save");
    ach("t").unlocked = true;
    ok(!canReport(g), "a play-time achievement alone says nothing about the list");
    ach("boss").unlocked = true;
    ok(canReport(g), "one from the save: the question can be asked");
    g.listHash = 0;
    ok(!canReport(g), "not for the player's own list");
    g.listHash = d.listHash;
    g.saveStatus = SaveStatus::Unreadable;
    ok(!canReport(g), "not when the save isn't read");

    Report r;
    r.id = g.id; r.key = "00000000000000aa"; r.version = 65536; r.display = "1.0.1"; r.list = d.listHash;
    r.unlocked = {"boss"}; r.wrong = {"boss"}; r.missing = {"c"}; r.saveId = "00000000000000bb";
    std::string err;
    ok(sendReport(r, err) == "0123456789abcdef", "sent");
    cJSON* o = cJSON_Parse(g_sent.c_str());
    auto str = [&](const char* k) { cJSON* v = cJSON_GetObjectItem(o, k); return std::string(cJSON_IsString(v) ? v->valuestring : ""); };
    ok(str("format") == "trophynx-report" && str("title_id") == "0100000000ABC000" && str("list") == "b46c2023cede4b9c" && str("key") == r.key && str("save") == r.saveId &&
       cJSON_IsFalse(cJSON_GetObjectItem(o, "works")) && cJSON_GetArraySize(cJSON_GetObjectItem(o, "wrong")) == 1 && cJSON_GetObjectItem(o, "game_version")->valuedouble == 65536, "what the answer holds");
    cJSON_Delete(o);

    ReportStates s;
    s[g.id] = {"00000000000000aa", 65536, 0xfedcba9876543210ULL, true};
    s[2] = {"00000000000000ab", 0, 1, false};
    ok(saveReportStates(g_dir, s), "answers kept");
    const ReportStates back = loadReportStates(g_dir);
    ok(back.size() == 2 && back.at(g.id).list == 0xfedcba9876543210ULL && back.at(g.id).works && back.at(g.id).key == "00000000000000aa" && !back.at(2).works, "...and read again");
    writeFile(g_dir + "/reports.json", "{broken");
    ok(loadReportStates(g_dir).empty(), "a broken file: no answers");

    // "Share my names"
    Game n;
    n.id = g.id;
    n.englishNames["boss"] = "The Boss";
    Achievement a;
    a.id = "boss"; a.name = "Le boss"; a.linked = {"achievement_1"};
    n.achs.push_back(a);
    a.id = "achievement_2"; a.name = "Chef"; a.linked = {"achievement_2", "achievement_2b"};
    n.achs.push_back(a);
    const auto names = namesToShare(n, {{"achievement_1", {"boss", "Le boss", ""}}, {"achievement_2", {"", "Chef", ""}}, {"achievement_9", {"", "Gone", ""}}, {"achievement_2b", {"", "Guessed", "", true}}});
    ok(names.size() == 2 && names.at("achievement_1") == "The Boss" && names.at("achievement_2") == "Chef", "names to share: in English, not those of a hook that is gone");
    ok(sendNames(n.id, "00000000000000aa", names, err) == "0123456789abcdef" &&
       g_sent.find(R"("format":"trophynx-names")") != std::string::npos && g_sent.find(R"("title_id":"0100000000ABC000","key":"00000000000000aa","names":{"achievement_1":"The Boss","achievement_2":"Chef"})") != std::string::npos, "what is sent");
    NameStates ns;
    ns[n.id] = {"00000000000000aa", namesText(names)};
    ok(saveNameStates(g_dir, ns) && loadNameStates(g_dir).at(n.id).sent == namesText(names) && loadNameStates(g_dir).at(n.id).key == "00000000000000aa", "remembered, so that they aren't offered again");
    // "Send logs"
    ok(withoutUserIds("user 0123456789abcdef0123456789ABCDEF.json, build 0123456789ABCDEF0123456789ABCDEF01234567") ==
       "user <id>.json, build 0123456789ABCDEF0123456789ABCDEF01234567", "user ids are left out, build ids stay");
    const std::string sc = g_dir + "/scout";
    makeDirs(sc + "/output"); makeDirs(sc + "/hooks/0100000000ABC000");
    writeFile(sc + "/log.txt", std::string(300 * 1024, 'x') + "\nlast line\n");
    writeFile(sc + "/hooks/0100000000ABC000/hook.txt", "hook");
    writeFile(g_dir + "/log.txt", "User: Somebody");
    n.debug = {"one", "two"};
    const auto logs = collectLogs(n, g_dir, sc);
    ok(logs.size() == 3 && logs[0].name == "scout_log.txt" && logs[0].text == "last line\n" && logs[1].text == "hook" && logs[2].text == "one\ntwo\n", "the game's logs, the end of a long one, not log.txt");
    const std::string lj = logsJson(n, "1.0", logs, "9.9.9");
    ok(lj.find(R"("format":"trophynx-logs")") != std::string::npos && lj.find(R"("title_id":"0100000000ABC000")") != std::string::npos &&
       lj.find(R"({"name":"hook.txt","text":"hook"})") != std::string::npos && lj.find("Somebody") == std::string::npos, "what is sent");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
