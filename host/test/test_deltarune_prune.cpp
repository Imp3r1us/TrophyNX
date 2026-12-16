// DELTARUNE reader, live-module build: when no rule path reaches "files" or "ini", only the derived values (trophy /
// completed / patch) are built, from facts taken out of each file text as it is read through a window. For every path of
// the whole tree, what it reads is what the whole tree gives; the game's own set of paths (trophy[1..29]) too.
//   python3 tools/deltarune/make_test_save.py /tmp/dr
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_deltarune_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_deltarune_prune
//   /tmp/test_deltarune_prune /tmp/dr/deltarune.sav /tmp/dr/deltarune_all.sav [more saves...]
#include "tree_prune_gen.h"
#include <cstring>

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

static void testFile(const std::string& file) {
    std::vector<uint8_t> raw = readFileBytes(file);
    if (raw.empty() || !isDeltarune(raw.data(), raw.size())) return;
    std::string err;
    cJSON* tree = deltaruneToJson(raw.data(), raw.size(), err);
    CHECK(tree != nullptr, "%s: whole tree: %s", file.c_str(), err.c_str());
    if (!tree) return;
    std::set<std::string> ps;
    genPaths(tree, "", 0, 400, ps);
    cJSON_Delete(tree);
    for (int i = 0; i < 30; i++) ps.insert("trophy[" + std::to_string(i) + "]");
    DeltaruneDoc full;
    std::vector<uint8_t> c0(raw);
    CHECK(full.parse(std::move(c0)), "%s: whole tree (doc)", file.c_str());
    printf("  %s: %zu bytes, %zu paths\n", file.c_str(), raw.size(), ps.size());
    ReadAtFn rd = [&raw](uint64_t off, void* buf, size_t len) {
        if (off + len > raw.size()) return false;
        memcpy(buf, raw.data() + off, len);
        return true;
    };
    for (const std::string& p : ps) {
        DeltaruneDoc inMem;
        inMem.keepPaths = {p};
        std::vector<uint8_t> c(raw);
        bool ok = inMem.parse(std::move(c));
        std::string why;
        CHECK(ok, "%s: pruned read of '%s': %s", file.c_str(), p.c_str(), inMem.error.c_str());
        if (ok) CHECK(sameValues(full, inMem, p, why), "%s: pruned '%s': %s", file.c_str(), p.c_str(), why.c_str());
        DeltaruneDoc streamed;
        ok = streamed.parseStream(rd, raw.size(), {p}, 0);
        CHECK(ok, "%s: streamed read of '%s': %s", file.c_str(), p.c_str(), streamed.error.c_str());
        if (ok) CHECK(sameValues(full, streamed, p, why), "%s: streamed '%s': %s", file.c_str(), p.c_str(), why.c_str());
    }
    // the game's own rule paths together, streamed within a small budget: only the derived values, in a few KB
    std::vector<std::string> game;
    for (int i = 1; i < 30; i++) game.push_back("trophy[" + std::to_string(i) + "]");
    DeltaruneDoc g;
    size_t budget = 300 * 1024;
    bool ok = g.parseStream(rd, raw.size(), game, budget);
    CHECK(ok || g.error.find("not enough memory") != std::string::npos, "%s: game paths in %zu KB: %s", file.c_str(), budget >> 10, g.error.c_str());
    if (ok)
        for (const std::string& p : game) {
            std::string why;
            CHECK(sameValues(full, g, p, why), "%s: game paths '%s': %s", file.c_str(), p.c_str(), why.c_str());
        }
    // a budget that cannot hold even one file text: a clean error
    DeltaruneDoc tiny;
    ok = tiny.parseStream(rd, raw.size(), game, 70000);
    CHECK(ok || tiny.error.find("not enough memory") != std::string::npos, "%s: tiny budget: '%s'", file.c_str(), tiny.error.c_str());
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_deltarune_prune <deltarune.sav files>\n"); return 2; }
    for (int i = 1; i < argc; i++) testFile(argv[i]);
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
