// XML, Lua and The Drifter readers, pruned build (live module): for every path of a fixture's own tree (member, "[*]",
// "[Field=value]", "[N]", "[=value]" forms), what the rule path reads from the pruned tree is what it reads from the
// whole tree. A tiny memory budget fails cleanly.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_tree_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_tree_prune
//   /tmp/test_tree_prune tools/savelab/test/fixtures/xml tools/savelab/test/fixtures/balatro tools/savelab/test/fixtures/drifter
#include "tree_prune_gen.h"
#include <cstring>
#include <dirent.h>
#include <functional>

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

typedef cJSON* (*ToJson)(const uint8_t*, size_t, std::string&, SaveFormatInfo*, const std::vector<std::string>*, size_t);

template <class Doc>
static void testDoc(const std::string& file, const std::vector<uint8_t>& raw, ToJson toJson) {
    std::string err;
    cJSON* tree = toJson(raw.data(), raw.size(), err, nullptr, nullptr, 0);
    if (!tree) { printf("  %s: not read (%s), skipped\n", file.c_str(), err.c_str()); return; }
    std::set<std::string> ps;
    genPaths(tree, "", 0, 250, ps);
    cJSON_Delete(tree);
    Doc full;
    std::vector<uint8_t> c0(raw);
    CHECK(full.parse(std::move(c0)), "%s: whole tree", file.c_str());
    int selectors = 0;
    for (const std::string& p : ps) if (p.find("=") != std::string::npos || p.find("[0]") != std::string::npos || p.find("[1]") != std::string::npos) selectors++;
    printf("  %s: %zu bytes, %zu paths (%d with selectors / indexes)\n", file.c_str(), raw.size(), ps.size(), selectors);
    for (const std::string& p : ps) {   // one path at a time
        Doc pruned;
        pruned.keepPaths = {p};
        std::vector<uint8_t> c(raw);
        bool ok = pruned.parse(std::move(c));
        CHECK(ok, "%s: pruned read of '%s' failed: %s", file.c_str(), p.c_str(), pruned.error.c_str());
        if (!ok) continue;
        std::string why;
        CHECK(sameValues(full, pruned, p, why), "%s: path '%s': %s", file.c_str(), p.c_str(), why.c_str());
    }
    Doc all;   // all of them at once
    all.keepPaths.assign(ps.begin(), ps.end());
    std::vector<uint8_t> c1(raw);
    bool ok = all.parse(std::move(c1));
    CHECK(ok, "%s: all paths at once: %s", file.c_str(), all.error.c_str());
    if (ok)
        for (const std::string& p : ps) {
            std::string why;
            CHECK(sameValues(full, all, p, why), "%s: all paths at once, '%s': %s", file.c_str(), p.c_str(), why.c_str());
        }
    if (!ps.empty()) {   // a budget far too small: a clean error, never a crash
        std::vector<std::string> keep = {*ps.begin()};
        std::string e2;
        cJSON* t = toJson(raw.data(), raw.size(), e2, nullptr, &keep, 16);
        CHECK(t != nullptr || e2.find("not enough memory") != std::string::npos, "%s: tiny budget: '%s'", file.c_str(), e2.c_str());
        if (t) cJSON_Delete(t);
    }
}

static void testFile(const std::string& file) {
    if (DIR* d = opendir(file.c_str())) { closedir(d); return; }   // a sub folder of the fixtures
    std::vector<uint8_t> raw = readFileBytes(file);
    if (raw.empty()) return;
    if (isDrifter(raw.data(), raw.size())) testDoc<DrifterDoc>(file, raw, drifterToJson);
    else if (isXmlDoc(raw.data(), raw.size())) testDoc<XmlDoc>(file, raw, xmlToJson);
    else if (isLuaTable(raw.data(), raw.size())) testDoc<LuaDoc>(file, raw, luaToJson);
    else {
        std::string e;
        cJSON* t = luaToJson(raw.data(), raw.size(), e);   // raw DEFLATE (Balatro)
        if (t) { cJSON_Delete(t); testDoc<LuaDoc>(file, raw, luaToJson); }
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_tree_prune <fixture dirs or files>\n"); return 2; }
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (DIR* d = opendir(a.c_str())) {
            while (dirent* e = readdir(d)) {
                std::string n = e->d_name;
                if (n == "." || n == ".." || n.find(".py") != std::string::npos) continue;
                testFile(a + "/" + n);
            }
            closedir(d);
        } else testFile(a);
    }
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
