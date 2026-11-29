// "sd_save_dir": a definition whose save is a plain folder of the SD card (ports, recompilations).
#include "rules.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

// The wrapped source only gives limits; it must never be asked to open or read anything.
struct Limits : SaveSource {
    bool stream = false;
    bool open(uint64_t) override { g_fail++; printf("FAIL: wrapped source opened\n"); return false; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string&, std::vector<uint8_t>&) override { g_fail++; printf("FAIL: wrapped source read\n"); return false; }
    bool streaming() const override { return stream; }
    size_t memoryAvailable() override { return 1 << 20; }
};

static const char* DEF = R"({"title_id": "05AAAAAAAAAA0000", "name": "Port", "reader": "json", "sd_save_dir": "%s",
  "save_files": ["progress.json"], "achievements": [
  {"id": "rich", "name": "Rich", "desc": "", "points": 10, "rule": {"type": "flag", "path": "gold", "target": 1000}},
  {"id": "poor", "name": "Poor", "desc": "", "points": 10, "rule": {"type": "flag", "path": "gold", "target": 99999}}]})";

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp/sdsave_test";
    mkdir(dir.c_str(), 0777);
    char def[2048];
    snprintf(def, sizeof(def), DEF, dir.c_str());
    GameDef gd;
    std::string err;
    CHECK(parseGameDef(def, gd, err), "definition: %s", err.c_str());
    CHECK(gd.sdSaveDir == dir, "sd_save_dir parsed: '%s'", gd.sdSaveDir.c_str());
    for (int stream = 0; stream < 2; stream++) {
        Game g;
        g.id = gd.id;
        applyGameDef(g, gd);
        Limits lim;
        lim.stream = stream;
        // folder empty: no save
        remove((dir + "/progress.json").c_str());
        evaluateSave(g, lim);
        CHECK(g.saveStatus == SaveStatus::NoSave, "empty folder status %d", (int)g.saveStatus);
        FILE* f = fopen((dir + "/progress.json").c_str(), "wb");
        fputs("{\"gold\": 1500}", f);
        fclose(f);
        Game g2;
        g2.id = gd.id;
        applyGameDef(g2, gd);
        evaluateSave(g2, lim);
        CHECK(g2.saveStatus == SaveStatus::Ok, "status %d (stream %d)", (int)g2.saveStatus, stream);
        for (const Achievement& a : g2.achs)
            CHECK((a.value + 1e-9 >= a.rule.target) == (a.id == "rich"), "%s value %g (stream %d)", a.id.c_str(), a.value, stream);
    }
    printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
