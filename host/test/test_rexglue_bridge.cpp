// ReXGlue bridge: the state file a port writes ("trophynx-rexglue/1") evaluated by TrophyNX's json reader and rules.
//   test_rexglue_bridge <docs/examples/rexglue-port.json> <work dir> [<dir with definition.json + progress.json
//                        written by the adapter's own test>]
#include "rules.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

struct Limits : SaveSource {
    bool stream = false;
    bool open(uint64_t) override { g_fail++; printf("FAIL: wrapped source opened\n"); return false; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string&, std::vector<uint8_t>&) override { g_fail++; return false; }
    bool streaming() const override { return stream; }
    size_t memoryAvailable() override { return 1 << 20; }
};

static std::string slurp(const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
static void put(const std::string& p, const std::string& t) { std::ofstream(p, std::ios::binary) << t; }
static std::string state(const char* rev, const std::string& unlocked) {
    return std::string("{\n \"format\": \"trophynx-rexglue/1\",\n \"title_id\": \"415607E6\",\n \"rev\": \"") + rev +
           "\",\n \"unlocked\": {" + unlocked + "}\n}\n";
}

// Evaluates the definition against its folder; `met` gets the ids of the achievements whose rule is met.
static SaveStatus eval(const GameDef& gd, bool stream, std::set<std::string>& met, std::vector<Achievement>* all = nullptr) {
    Game g;
    g.id = gd.id;
    applyGameDef(g, gd);
    Limits lim;
    lim.stream = stream;
    evaluateSave(g, lim);
    met.clear();
    for (const Achievement& a : g.achs) if (a.value + 1e-9 >= a.rule.target) met.insert(a.id);
    if (all) *all = g.achs;
    return g.saveStatus;
}

static bool load(std::string t, const char* placeholder, const std::string& dir, GameDef& gd) {
    std::string err;
    size_t p = t.find(placeholder);
    if (p != std::string::npos) t.replace(p, strlen(placeholder), dir);
    return parseGameDef(t.c_str(), gd, err);
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_rexglue_bridge <sample.json> <workdir> [adapter dir]\n"); return 2; }
    std::string dir = argv[2];
    mkdir(dir.c_str(), 0777);
    std::string file = dir + "/progress.json";
    remove(file.c_str());

    GameDef gd;
    CHECK(load(slurp(argv[1]), "sdmc:/switch/REPLACE_ME/trophynx", dir, gd), "sample definition parses");
    CHECK(gd.sdSaveDir == dir && gd.reader == "json", "sd_save_dir + json reader: '%s'", gd.sdSaveDir.c_str());
    CHECK(gd.id == 0x0500000000000000ull, "placeholder forwarder id %llx", (unsigned long long)gd.id);

    std::set<std::string> met;
    std::vector<Achievement> all;
    for (int stream = 0; stream < 2; stream++) {
        remove(file.c_str());
        CHECK(eval(gd, stream, met) == SaveStatus::NoSave, "no state file yet: NoSave (stream %d)", stream);

        // first unlock: only the matching achievement, with the points and name of the definition
        put(file, state("0000000001", "\n  \"0000000A\": 1\n "));
        CHECK(eval(gd, stream, met, &all) == SaveStatus::Ok, "state file readable (stream %d)", stream);
        CHECK(met == std::set<std::string>({"x360_0000000A"}), "only 0000000A unlocked (%zu met)", met.size());
        for (const Achievement& a : all)
            if (a.id == "x360_0000000A") CHECK(a.points == 50 && a.name == "Finisher", "name/points kept: %s %d", a.name.c_str(), a.points);

        // duplicate unlock event: the same content evaluates the same
        put(file, state("0000000001", "\n  \"0000000A\": 1\n "));
        CHECK(eval(gd, stream, met) == SaveStatus::Ok && met.size() == 1, "same state twice is harmless");

        // order in the file is irrelevant: ids map by value
        put(file, state("0000000002", "\"0000000A\": 1, \"00000001\": 1"));
        eval(gd, stream, met);
        CHECK(met == std::set<std::string>({"x360_0000000A", "x360_00000001"}), "ids map by value (%zu met)", met.size());

        // rewrites of identical length are read correctly
        std::string a = state("0000000003", "\"00000001\": 1, \"00000002\": 1");
        std::string b = state("0000000004", "\"00000001\": 1, \"0000000A\": 1");
        CHECK(a.size() == b.size(), "fixture has constant size");
        put(file, a);
        eval(gd, stream, met);
        CHECK(met == std::set<std::string>({"x360_00000001", "x360_00000002"}), "constant-size state A");
        put(file, b);
        eval(gd, stream, met);
        CHECK(met == std::set<std::string>({"x360_00000001", "x360_0000000A"}), "constant-size state B");

        // unknown id from the port is ignored; a literal true counts as 1 (hand-edited file)
        put(file, state("0000000005", "\"DEADBEEF\": 1, \"00000002\": true"));
        eval(gd, stream, met);
        CHECK(met == std::set<std::string>({"x360_00000002"}), "unknown id ignored, true == 1");

        // a file that was cut off must not crash and must not unlock anything
        put(file, "{\n \"format\": \"trophynx-rexglue/1\",\n \"unlocked\": {\n  \"0000000A\"");
        SaveStatus st = eval(gd, stream, met);
        CHECK(st != SaveStatus::Ok || met.empty(), "truncated file unlocks nothing (status %d)", (int)st);
    }

    if (argc > 3) {   // what the adapter's own test produced: its generated definition + its state file
        std::string ad = argv[3];
        GameDef gen;
        CHECK(load(slurp(ad + "/definition.json"), "sdmc:/switch/MyPort/trophynx", ad, gen), "adapter definition parses");
        CHECK(eval(gen, false, met, &all) == SaveStatus::Ok, "adapter state readable");
        CHECK(met == std::set<std::string>({"x360_0000000A"}) && all.size() == 2, "adapter: 0A unlocked, 0B not (%zu met of %zu)", met.size(), all.size());
        for (const Achievement& a : all)
            if (a.id == "x360_0000000B") CHECK(a.points == 20 && a.name == "Second \"quoted\"", "adapter metadata kept: %s/%d", a.name.c_str(), a.points);
    }

    if (g_fail) { printf("%d FAILED\n", g_fail); return 1; }
    printf("rexglue bridge: all checks passed\n");
    return 0;
}
