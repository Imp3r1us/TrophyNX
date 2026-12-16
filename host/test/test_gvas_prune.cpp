// GVAS (Unreal) reader, pruned and streamed build (live module): for every path of a fixture's own tree, the values a
// rule path reads are the ones it reads from the whole tree, whether the pruned tree is built from the whole file or
// from a file read in pieces (a tiny window here, to exercise the refills). A tiny memory budget fails cleanly.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_gvas_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_gvas_prune
//   /tmp/test_gvas_prune tools/savelab/test/fixtures/gvas [more .sav files...]
#include "tree_prune_gen.h"
#include <cstring>
#include <dirent.h>

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

static void testFile(const std::string& file) {
    std::vector<uint8_t> raw = readFileBytes(file);
    std::string err;
    if (raw.empty() || !isGvas(raw.data(), raw.size())) return;
    cJSON* tree = gvasToJson(raw.data(), raw.size(), err);
    if (!tree) { printf("  %s: not read (%s), skipped\n", file.c_str(), err.c_str()); return; }
    std::set<std::string> ps;
    genPaths(tree, "", 0, 250, ps);
    cJSON_Delete(tree);
    GvasDoc full;
    std::vector<uint8_t> c0(raw);
    CHECK(full.parse(std::move(c0)), "%s: whole tree", file.c_str());
    int selectors = 0;
    for (const std::string& p : ps) if (p.find("=") != std::string::npos || p.find("[0]") != std::string::npos || p.find("[1]") != std::string::npos) selectors++;
    printf("  %s: %zu bytes, %zu paths (%d with selectors / indexes)\n", file.c_str(), raw.size(), ps.size(), selectors);

    ReadAtFn rd = [&raw](uint64_t off, void* buf, size_t len) {
        if (off + len > raw.size()) return false;
        memcpy(buf, raw.data() + off, len);
        return true;
    };
    for (size_t window : {(size_t)0, (size_t)64}) {   // 0: the default window; 64 bytes: a refill every few reads
        gvasStreamWindow = window;
        for (const std::string& p : ps) {   // one path at a time, pruned in memory and streamed
            GvasDoc inMem;
            inMem.keepPaths = {p};
            std::vector<uint8_t> c(raw);
            bool ok = inMem.parse(std::move(c));
            CHECK(ok, "%s: pruned read of '%s' failed: %s", file.c_str(), p.c_str(), inMem.error.c_str());
            std::string why;
            if (ok) CHECK(sameValues(full, inMem, p, why), "%s: pruned '%s': %s", file.c_str(), p.c_str(), why.c_str());
            GvasDoc streamed;
            ok = streamed.parseStream(rd, raw.size(), {p}, 0);
            CHECK(ok, "%s: streamed read of '%s' failed: %s", file.c_str(), p.c_str(), streamed.error.c_str());
            if (ok) CHECK(sameValues(full, streamed, p, why), "%s: streamed (window %zu) '%s': %s", file.c_str(), window, p.c_str(), why.c_str());
        }
        GvasDoc all;   // all of them at once, streamed
        std::vector<std::string> keep(ps.begin(), ps.end());
        bool ok = all.parseStream(rd, raw.size(), keep, 0);
        CHECK(ok, "%s: all paths streamed: %s", file.c_str(), all.error.c_str());
        if (ok)
            for (const std::string& p : ps) {
                std::string why;
                CHECK(sameValues(full, all, p, why), "%s: all paths streamed (window %zu), '%s': %s", file.c_str(), window, p.c_str(), why.c_str());
            }
    }
    gvasStreamWindow = 0;
    if (!ps.empty()) {   // a budget far too small: a clean error, never a crash
        GvasDoc d;
        bool ok = d.parseStream(rd, raw.size(), {*ps.begin()}, 70000);
        CHECK(ok || d.error.find("not enough memory") != std::string::npos || d.error.empty(), "%s: tight budget: '%s'", file.c_str(), d.error.c_str());
        std::vector<std::string> keep = {*ps.begin()};
        std::string e2;
        cJSON* t = gvasToJson(raw.data(), raw.size(), e2, nullptr, &keep, 64);
        CHECK(t != nullptr || e2.find("not enough memory") != std::string::npos, "%s: tiny budget (in memory): '%s'", file.c_str(), e2.c_str());
        if (t) cJSON_Delete(t);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_gvas_prune <fixture dir or files>\n"); return 2; }
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (DIR* d = opendir(a.c_str())) {
            while (dirent* e = readdir(d)) {
                std::string n = e->d_name;
                if (n.size() > 4 && (n.compare(n.size() - 4, 4, ".sav") == 0 || n.compare(n.size() - 4, 4, ".bin") == 0)) testFile(a + "/" + n);
            }
            closedir(d);
        } else testFile(a);
    }
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
