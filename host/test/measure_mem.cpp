// Peak heap use of a save reader, as the live module would see it (streaming source, limited memory).
//   measure_mem <game.json> <save folder> [available KB (default 1800)] [grow]
// The definition's "sd_save_dir" is pointed at <save folder>; its "save_files" are read from there. The module's heap
// is ~2 MB with ~1.8 MB free when idle: with "available" at that size and no "grow", a reader that needs more fails
// like it does on a console with little free system memory. With "grow" reserveMemory() succeeds (what a roomy
// console does) and the peak shows what the reader really wants. Peak = most bytes live at once during the read
// (global operator new + cJSON, the readers' allocations), minus what was live before.
#include "rules.h"
#include "cJSON.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <sstream>
#include <string>

static size_t g_cur = 0, g_peak = 0;
static void* tracked(size_t n) {
    size_t* p = (size_t*)malloc(n + 16);
    if (!p) return nullptr;
    *p = n;
    g_cur += n;
    if (g_cur > g_peak) g_peak = g_cur;
    return (char*)p + 16;
}
static void untrack(void* q) {
    if (!q) return;
    size_t* p = (size_t*)((char*)q - 16);
    g_cur -= *p;
    free(p);
}
void* operator new(size_t n) { void* p = tracked(n); if (!p) abort(); return p; }
void* operator new[](size_t n) { void* p = tracked(n); if (!p) abort(); return p; }
void operator delete(void* p) noexcept { untrack(p); }
void operator delete[](void* p) noexcept { untrack(p); }
void operator delete(void* p, size_t) noexcept { untrack(p); }
void operator delete[](void* p, size_t) noexcept { untrack(p); }

struct Limits : SaveSource {
    size_t avail;
    bool grow;
    size_t reserved = 0;
    Limits(size_t a, bool g) : avail(a), grow(g) {}
    bool open(uint64_t) override { return false; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string&, std::vector<uint8_t>&) override { return false; }
    bool streaming() const override { return true; }
    size_t memoryAvailable() override { return avail; }
    bool reserveMemory(size_t bytes) override {
        if (!grow) return false;
        if (bytes > avail) avail = bytes;
        reserved = avail;
        return true;
    }
};

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: measure_mem <game.json> <save folder> [available KB] [grow]\n"); return 2; }
    cJSON_Hooks hooks = {tracked, untrack};
    cJSON_InitHooks(&hooks);
    std::string dir = argv[2];
    size_t availKb = argc > 3 && isdigit((unsigned char)argv[3][0]) ? (size_t)atoi(argv[3]) : 1800;
    bool grow = false;
    for (int i = 3; i < argc; i++) if (!strcmp(argv[i], "grow")) grow = true;

    std::ifstream in(argv[1], std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str(), err;
    GameDef gd;
    if (!parseGameDef(text.c_str(), gd, err)) { printf("definition: %s\n", err.c_str()); return 1; }
    gd.sdSaveDir = dir;

    Game g;
    g.id = gd.id;
    applyGameDef(g, gd);
    if (getenv("MM_TEST_DIR")) addTestReadAchievement(g, getenv("MM_TEST_DIR"));
    Limits lim(availKb * 1024, grow);
    size_t base = g_cur;
    g_peak = g_cur;
    evaluateSave(g, lim);
    size_t peak = g_peak > base ? g_peak - base : 0;
    int met = 0;
    for (const Achievement& a : g.achs) if (a.value + 1e-9 >= a.rule.target) met++;
    const char* st = g.saveStatus == SaveStatus::Ok ? "OK" : g.saveStatus == SaveStatus::NoSave ? "NoSave" : g.saveStatus == SaveStatus::Unreadable ? "UNREADABLE" : "other";
    printf("%-28s reader=%-12s status=%-10s peak=%7zu KB  (avail %zu KB%s%s) met %d/%zu\n", gd.name.c_str(), gd.reader.c_str(), st,
           peak >> 10, availKb, grow ? ", may grow" : "", lim.reserved ? (", grown to " + std::to_string(lim.reserved >> 10) + " KB").c_str() : "", met, g.achs.size());
    if (getenv("MM_VALUES")) {   // every achievement's value, to compare two builds
        printf("    values:");
        for (const Achievement& a : g.achs) printf(" %s=%g", a.id.c_str(), a.value);
        printf("\n");
    }
    if (g.saveStatus != SaveStatus::Ok)   // why: the file lines of the log (not recognised / skipped / memory grown)
        for (const std::string& l : g.debug)
            if (l.find("NOT RECOGNISED") != std::string::npos || l.find("SKIPPED") != std::string::npos || l.find("memory") != std::string::npos)
                printf("    %s\n", l.c_str());
    return 0;
}
