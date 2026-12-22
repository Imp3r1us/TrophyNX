// "fez" reader (FEZ, SaveSlot<n>) on the synthetic saves of tools/savelab/test/fixtures/fez, and the built-in list
// read through the "SaveSlot*" wildcard: one achievement per id in the save, the best slot counts.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_fez.cpp source/rules.cpp source/memrules.cpp \
//       source/fileutil.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/t
//   /tmp/t tools/savelab/test/fixtures/fez romfs/games/01008D900B984000.json
#include "rules.h"
#include "save_formats.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

static int fails = 0;
static void check(bool c, const char* what) {
    printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) fails++;
}

static std::vector<uint8_t> slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct MemSource : SaveSource {
    std::map<std::string, std::vector<uint8_t>> files;
    bool open(uint64_t) override { return true; }
    void close() override {}
    std::string lastError() override { return "none"; }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        auto it = files.find(rel);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    }
    void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) override {
        out.clear();
        for (auto& kv : files) out.push_back({kv.first, kv.second.size()});
    }
};

static double one(const FezDoc& d, const char* p) {
    std::vector<BymlValue> v;
    d.query(p, v);
    return v.size() == 1 ? v[0].num : -12345;
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_fez <fixtures dir> <01008D900B984000.json>\n"); return 2; }
    std::string dir = argv[1];
    std::vector<uint8_t> s0 = slurp(dir + "/SaveSlot0"), s1 = slurp(dir + "/SaveSlot1"), s2 = slurp(dir + "/SaveSlot2");
    check(isFez(s0.data(), s0.size()) && isFez(s1.data(), s1.size()), "started slots are recognised");
    std::vector<uint8_t> zeros(400);
    zeros[8] = 6;
    check(!isFez(s2.data(), s2.size()) && !isFez(zeros.data(), zeros.size()), "a slot without a level isn't, unless the list says so");
    FezDoc d0, d1, d2;
    check(d0.parse(std::vector<uint8_t>(s0)) && d1.parse(std::vector<uint8_t>(s1)) && d2.parse(std::vector<uint8_t>(s2)), "the three slots parse");
    check(one(d0, "cubes") == 1 && one(d1, "cubes") == 32 && one(d1, "anti_cubes") == 32 && one(d1, "artifacts") == 4, "cubes and artifacts");
    printf("     %s\n", d1.info.summary.c_str());
    // real saves have 8 more bytes before the version (seen in the save of issue #86)
    auto longer = [](std::vector<uint8_t> b) {
        const uint8_t t[8] = {0x80, 0x4f, 0x89, 0x97, 0xe1, 0, 0, 0};
        b.insert(b.begin() + 8, t, t + 8);
        return b;
    };
    std::vector<uint8_t> r0 = longer(s0), r1 = longer(s1), r2 = longer(s2);
    FezDoc e1;
    check(isFez(r0.data(), r0.size()) && isFez(r1.data(), r1.size()) && !isFez(r2.data(), r2.size()), "the longer header is recognised");
    check(e1.parse(std::vector<uint8_t>(r1)) && one(e1, "cubes") == 32 && one(e1, "artifacts") == 4, "the longer header parses the same");
    bool refused = true;
    for (size_t n = 0; n < 150; n++) {   // exact-size buffers: the sanitizer sees any read past the end
        FezDoc cut;
        refused = refused && !cut.parse(std::vector<uint8_t>(s0.begin(), s0.begin() + n));
        FezDoc cut2;
        refused = refused && !cut2.parse(std::vector<uint8_t>(r0.begin(), r0.begin() + n));
    }
    check(refused, "a save cut anywhere is refused");
    unsigned seed = 1;
    for (int k = 0; k < 20000; k++) {   // damaged saves: never a crash
        std::vector<uint8_t> b(s0);
        for (int j = 0; j < 4; j++) { seed = seed * 1103515245u + 12345u; b[8 + (seed >> 8) % (b.size() - 8)] = (uint8_t)(seed >> 20); }
        b[8] = 6;
        FezDoc x;
        x.parse(std::move(b));
    }
    check(true, "20000 damaged saves survived");

    std::vector<uint8_t> js = slurp(argv[2]);
    js.push_back(0);
    GameDef def;
    std::string err;
    check(parseGameDef((const char*)js.data(), def, err) && err.empty() && def.reader == "fez" && def.achs.size() == 12, "the built-in list parses");
    struct Case { const char* name; std::map<std::string, std::vector<uint8_t>> files; int met; };
    Case cases[] = {
        {"new game: nothing", {{"SaveSlot2", s2}}, 0},
        {"started: 2 achievements", {{"SaveSlot0", s0}, {"SaveSlot2", s2}}, 2},
        {"every achievement, the best slot counts", {{"SaveSlot0", s0}, {"SaveSlot1", s1}, {"SaveSlot2", s2}, {"options", zeros}}, 12},
        {"longer header: started", {{"SaveSlot0", r0}, {"SaveSlot2", r2}}, 2},
        {"longer header: every achievement", {{"SaveSlot0", r0}, {"SaveSlot1", r1}}, 12},
    };
    for (Case& c : cases) {
        MemSource src;
        src.files = c.files;
        Game g;
        applyGameDef(g, def);
        evaluateSave(g, src);
        int met = 0;
        for (const Achievement& a : g.achs) if (a.value + 1e-9 >= a.rule.target) met++;
        char what[120];
        snprintf(what, sizeof(what), "%s (%d met)", c.name, met);
        check(met == c.met, what);
    }
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    puts("fez: all tests passed");
    return 0;
}
