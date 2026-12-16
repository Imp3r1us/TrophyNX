// "drifter" reader (The Drifter, Save<n>.sav) on the synthetic saves of tools/savelab/test/fixtures/drifter, and the
// built-in list read through the "Save*.sav" wildcard (Settings.sav is not a slot and must be ignored).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_drifter.cpp source/rules.cpp source/memrules.cpp \
//       source/fileutil.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/t
//   /tmp/t tools/savelab/test/fixtures/drifter romfs/games/010073202069A000.json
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

static double one(const DrifterDoc& d, const char* p) {
    std::vector<BymlValue> v;
    d.query(p, v);
    return v.size() == 1 ? v[0].num : -12345;
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_drifter <fixtures dir> <010073202069A000.json>\n"); return 2; }
    std::string dir = argv[1];
    // ---- the reader
    std::vector<uint8_t> s1 = slurp(dir + "/Save1.sav"), s2 = slurp(dir + "/Save2.sav"), s3 = slurp(dir + "/Save3.sav"), st = slurp(dir + "/Settings.sav");
    check(!s1.empty() && isDrifter(s1.data(), s1.size()), "Save1.sav is recognised");
    check(!st.empty() && !isDrifter(st.data(), st.size()), "Settings.sav is not a slot");
    DrifterDoc d1, d2, d3;
    check(d1.parse(std::vector<uint8_t>(s1)) && d2.parse(std::vector<uint8_t>(s2)) && d3.parse(std::vector<uint8_t>(s3)), "the three slots parse");
    check(one(d1, "Global/m_chapter") == 1 && one(d2, "Global/m_chapter") == 5 && one(d3, "Global/m_chapter") == 9, "Global/m_chapter: 1, 5, 9");
    check(one(d2, "Global/m_deathCount") == 12 && one(d3, "Global/m_diedInCrypt") == 1 && one(d1, "Global/m_diedInCrypt") == 0, "deaths and the crypt flag");
    std::vector<BymlValue> v;
    d1.query("CharMick/m_chapter", v);
    check(v.empty(), "only the Global object is kept (CharMick is ignored)");
    DrifterDoc bad;
    check(!bad.parse(std::vector<uint8_t>(st)), "a non-slot file is refused");
    printf("     %s\n", d3.info.summary.c_str());
    // ---- the list, through the Save*.sav wildcard
    std::vector<uint8_t> js = slurp(argv[2]);
    js.push_back(0);
    GameDef def;
    std::string err;
    check(parseGameDef((const char*)js.data(), def, err) && err.empty() && def.reader == "drifter" && def.saveFiles.size() == 1, "the built-in list parses");
    struct Case { const char* name; std::vector<const std::vector<uint8_t>*> slots; int met; };
    Case cases[] = {
        {"new game (chapter 1): nothing", {&s1}, 0},
        {"chapter 5: 4 chapters complete", {&s1, &s2}, 4},
        {"chapter 9: all 8 chapter achievements", {&s1, &s2, &s3}, 8},
        {"only the best slot counts, order does not matter", {&s3, &s1}, 8},
    };
    for (const Case& c : cases) {
        MemSource src;
        int n = 0;
        for (const auto* s : c.slots) src.files["Save" + std::to_string(++n) + ".sav"] = *s;
        src.files["Settings.sav"] = st;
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
    puts("drifter: all tests passed");
    return 0;
}
