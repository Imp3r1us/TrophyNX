// g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_lists.cpp source/lists.cpp source/i18n.cpp source/sha256.cpp source/fileutil.cpp source/rules.cpp
//     source/memrules.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_lists && /tmp/test_lists
// Achievement list updater (source/lists.cpp) against a fake "builds" branch: download, verify, skip, prune.
#include "lists.h"
#include "i18n.h"
#include "cJSON.h"
#include "platform.h"
#include "sha256.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <sys/stat.h>

static int fails = 0;
static void check(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }

struct FakeBranch {
    int64_t rev = 100;
    std::map<std::string, std::string> lists;            // name -> text
    std::map<std::string, std::string> minApp;           // name -> "X.Y.Z"
    std::map<std::string, std::string> badBundleText;    // name -> text served in the bundle instead
    int fetches = 0, bundleFetches = 0, status = 200;
    std::string names;                                   // "scout_names"
    std::string index() const {
        cJSON* r = cJSON_CreateObject();
        cJSON_AddNumberToObject(r, "rev", (double)rev);
        cJSON_AddStringToObject(r, "commit", "abc");
        if (!names.empty()) cJSON_AddItemToObject(r, "scout_names", cJSON_Parse(names.c_str()));
        cJSON* f = cJSON_AddObjectToObject(r, "files");
        for (auto& kv : lists) {
            cJSON* e = cJSON_AddObjectToObject(f, kv.first.c_str());
            cJSON_AddStringToObject(e, "sha256", sha256Hex(kv.second.data(), kv.second.size()).c_str());
            auto m = minApp.find(kv.first);
            cJSON_AddStringToObject(e, "min_app", m == minApp.end() ? "" : m->second.c_str());
        }
        char* s = cJSON_PrintUnformatted(r); std::string o = s; free(s); cJSON_Delete(r); return o;
    }
    std::string bundle() const {
        cJSON* r = cJSON_CreateObject();
        cJSON_AddNumberToObject(r, "rev", (double)rev);
        cJSON* f = cJSON_AddObjectToObject(r, "files");
        for (auto& kv : lists) {
            auto b = badBundleText.find(kv.first);
            cJSON_AddStringToObject(f, kv.first.c_str(), b == badBundleText.end() ? kv.second.c_str() : b->second.c_str());
        }
        char* s = cJSON_PrintUnformatted(r); std::string o = s; free(s); cJSON_Delete(r); return o;
    }
    ListsFetch fetcher() {
        return [this](const std::string& p, std::vector<uint8_t>& out, std::string& err) {
            fetches++;
            if (status != 200) { err = "offline"; return status; }
            std::string s = p == "lists.json" ? index() : p == "lists_bundle.json" ? (bundleFetches++, bundle()) : std::string();
            if (s.empty()) return 404;
            out.assign(s.begin(), s.end());
            return 200;
        };
    }
};

static std::string readText(const std::string& p) { std::vector<uint8_t> b; if (!readFile(p, b)) return ""; return std::string(b.begin(), b.end()); }

int main(int argc, char** argv) {
    i18n::setBuiltinDir("romfs/lang");   // run from the repository root
    i18n::load("en");
    check(compareVersions("0.22.0", "0.21.9") > 0 && compareVersions("0.9.0", "0.10.0") < 0 && compareVersions("1.0", "1.0.0") == 0 &&
          compareVersions("0.22.0", "0.22.0") == 0, "version compare");
    std::string data = "/tmp/trophynx_lists_test";
#ifdef _WIN32
    if (const char* t = getenv("TEMP")) data = std::string(t) + "/trophynx_lists_test";
#endif
    for (const std::string& f : listDir(data + "/lists")) remove((data + "/lists/" + f).c_str());
    remove((data + "/lists_index.json").c_str());
    makeDirs(data);

    if (argc > 1) {   // tools/release/make_lists.py output (lists.json + lists_bundle.json): every list must verify here
        std::string dir = argv[1];
        ListsFetch real = [&dir](const std::string& p, std::vector<uint8_t>& out, std::string&) { return readFile(dir + "/" + p, out) ? 200 : 404; };
        ListsResult rr = updateLists(real, data, 0, "99.0.0", 1);
        check(rr.ok && rr.total > 0 && rr.updated == rr.total && rr.skipped == 0, ("make_lists.py output: " + rr.message).c_str());
        for (const std::string& f : listDir(data + "/lists")) remove((data + "/lists/" + f).c_str());
        remove((data + "/lists_index.json").c_str());
    }
    FakeBranch gh;
    for (const char* n : {"010086A022444000.json", "0100A5C00D162000.json", "010082400BCC6000.json"}) {
        std::string t = readText(std::string("romfs/games/") + n);
        if (t.empty()) { printf("FAIL run from the repository root (romfs/games/%s)\n", n); return 1; }
        gh.lists[n] = t;
    }
    check(listsCheckDue(data, 1000), "first check is due");
    gh.status = 0;
    ListsResult r = updateLists(gh.fetcher(), data, 50, "0.22.0", 1000);
    check(!r.ok && r.message.find("no connection") != std::string::npos && activeListsDir(data, 50).empty(), "offline: nothing changes");
    gh.status = 200;
    r = updateLists(gh.fetcher(), data, 50, "0.22.0", 1000);
    check(r.ok && r.updated == 3 && r.changed && readText(data + "/lists/010086A022444000.json") == gh.lists["010086A022444000.json"], "newer lists downloaded");
    check(activeListsDir(data, 50) == data + "/lists" && !listsCheckDue(data, 1000 + 3600) && listsCheckDue(data, 1000 + 25 * 3600), "lists active, next check in a day");

    gh.fetches = gh.bundleFetches = 0;
    r = updateLists(gh.fetcher(), data, 50, "0.22.0", 2000);
    check(r.ok && r.updated == 0 && !r.changed && gh.bundleFetches == 0 && gh.fetches == 1, "unchanged: one request, no bundle");

    gh.names = "{}";
    check(!updateLists(gh.fetcher(), data, 50, "0.22.0", 2100).changed, "no shared names yet: nothing changed");
    gh.names = R"({"0100ABCD00012000":{"achievement_1":{"name":"Chef","desc":""}}})";
    check(updateLists(gh.fetcher(), data, 50, "0.22.0", 2200).changed && readText(data + "/lists_index.json").find("Chef") != std::string::npos &&
          !updateLists(gh.fetcher(), data, 50, "0.22.0", 2300).changed, "new shared names are kept with the index, and the library is read again once");
    check(!updateLists(gh.fetcher(), data, 200, "0.22.0", 2400).updated && readText(data + "/lists_index.json").find("Chef") != std::string::npos, "...also when the app's own lists are newer");
    updateLists(gh.fetcher(), data, 50, "0.22.0", 2500);

    gh.rev = 101;
    gh.lists["0100A5C00D162000.json"] += "\n";
    gh.minApp["010082400BCC6000.json"] = "9.0.0";
    r = updateLists(gh.fetcher(), data, 50, "0.22.0", 3000);
    check(r.updated == 1 && r.removed == 1 && r.skipped == 1 && r.message.find("need a newer TrophyNX") != std::string::npos &&
          readText(data + "/lists/010082400BCC6000.json").empty(), "changed list updated; list needing a newer app removed and skipped");

    gh.rev = 102;
    gh.lists["010086A022444000.json"] += " ";
    gh.badBundleText["010086A022444000.json"] = "{ \"broken\": ";
    std::string before = readText(data + "/lists/010086A022444000.json");
    r = updateLists(gh.fetcher(), data, 50, "0.22.0", 4000);
    check(r.updated == 0 && r.skipped >= 1 && r.message.find("could not be read") != std::string::npos, "damaged download refused");
    gh.badBundleText.clear();

    gh.rev = 103;
    gh.lists.erase("0100A5C00D162000.json");
    r = updateLists(gh.fetcher(), data, 50, "0.22.0", 5000);
    check(r.removed >= 1 && readText(data + "/lists/0100A5C00D162000.json").empty(), "list removed upstream is removed here");

    // the app was updated: its built-in lists are as new as the downloads -> the downloads are dropped
    check(activeListsDir(data, 103).empty() && listDir(data + "/lists").empty(), "app with newer built-in lists drops old downloads");
    r = updateLists(gh.fetcher(), data, 200, "0.23.0", 6000);
    check(r.ok && r.updated == 0 && r.message.find("built into") != std::string::npos, "nothing downloaded when the app is newer");
    (void)before;
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails;
}
