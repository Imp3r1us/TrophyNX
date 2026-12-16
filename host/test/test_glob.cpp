// Wildcards in "save_files" (*, ?, [a-z], [!x]): matching, expansion against a save's file list, and a binary_le
// list read through them in the app's whole-file mode and the live module's streaming mode (same results).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_glob.cpp source/rules.cpp source/memrules.cpp \
//       source/fileutil.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/t
#include "rules.h"
#include <cstdio>
#include <cstring>
#include <map>

static int fails = 0;
static void check(bool c, const char* what) {
    printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) fails++;
}

struct MemSource : SaveSource {
    std::map<std::string, std::vector<uint8_t>> files;
    bool stream = false;
    int lists = 0;
    bool open(uint64_t) override { return true; }
    void close() override {}
    std::string lastError() override { return "none"; }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        auto it = files.find(rel);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    }
    bool streaming() const override { return stream; }
    bool fileSize(const std::string& rel, uint64_t& size) override {
        auto it = files.find(rel);
        if (it == files.end()) return false;
        size = it->second.size();
        return true;
    }
    bool readAt(const std::string& rel, uint64_t off, void* buf, size_t len) override {
        auto it = files.find(rel);
        if (it == files.end() || off + len > it->second.size()) return false;
        memcpy(buf, it->second.data() + off, len);
        return true;
    }
    void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) override {
        lists++;
        out.clear();
        for (auto& kv : files) out.push_back({kv.first, kv.second.size()});
    }
};

static const char* DEF = R"({
 "title_id": "0100000000ABC000", "name": "Glob test", "reader": "binary_le",
 "save_files": ["*.d2s"],
 "achievements": [
  { "id": "level_10", "name": "a", "rule": { "type": "flag", "offset": 2, "size": 1, "target": 10 } },
  { "id": "level_50", "name": "b", "rule": { "type": "flag", "offset": 2, "size": 1, "target": 50 } }
 ]
})";

static double value(const Game& g, const char* id) {
    for (const Achievement& a : g.achs) if (a.id == id) return a.value;
    return -1;
}

int main() {
    // ---- matching
    check(globMatch("*.d2s", "Tuine/Tuine.d2s"), "* crosses folders");
    check(globMatch("*.d2s", "testnecro.d2s"), "* matches a top-level file");
    check(!globMatch("*.d2s", "Tuine/Tuine.d2s.bak"), "suffix must match");
    check(globMatch("*/*.d2s", "Tuine/Tuine.d2s") && !globMatch("*/*.d2s", "testnecro.d2s"), "*/*.d2s needs a folder");
    check(globMatch("save?.dat", "save1.dat") && !globMatch("save?.dat", "save.dat") && !globMatch("save?.dat", "save12.dat"), "? is one character");
    check(globMatch("slot[0-9].sav", "slot7.sav") && !globMatch("slot[0-9].sav", "slotx.sav"), "[0-9] range");
    check(globMatch("slot[!0-9].sav", "slotx.sav") && !globMatch("slot[!0-9].sav", "slot3.sav"), "[!0-9] negation");
    check(!globMatch("slot[0-9", "slot1"), "unclosed [ never matches");
    check(!globMatch("a[!x]", "a") && !globMatch("a[x]", "a"), "a class needs a character (no read past the end)");
    check(globMatch("**a", "a") && globMatch("a*", "a") && globMatch("*", ""), "stars collapse and match nothing");
    check(!globMatch("a.sav", "A.sav"), "case matters");
    check(hasGlob("*.x") && hasGlob("a?") && hasGlob("a[b]") && !hasGlob("dir/file.dat"), "hasGlob");

    // ---- expansion
    std::vector<std::string> avail = {"a/a.d2s", "b.d2s", "c.txt", "a/a.d2s.bak"};
    std::vector<std::string> r = expandGlobs({"*.d2s"}, avail);
    check(r.size() == 2 && r[0] == "a/a.d2s" && r[1] == "b.d2s", "expands to the matching files in order");
    r = expandGlobs({"c.txt", "*.d2s", "*/*.d2s", "c.txt"}, avail);
    check(r.size() == 3 && r[0] == "c.txt" && r[1] == "a/a.d2s" && r[2] == "b.d2s", "plain names stay, no duplicates");
    r = expandGlobs({"missing.dat"}, avail);
    check(r.size() == 1 && r[0] == "missing.dat", "a plain name is kept even when absent (\"not present\" is reported later)");
    check(expandGlobs({"*.zzz"}, avail).empty(), "no match = nothing");

    // ---- a list with a wildcard, through the evaluator
    GameDef def;
    std::string err;
    check(parseGameDef(DEF, def, err) && err.empty() && def.saveFiles.size() == 1, "definition parses");
    MemSource src;
    src.files["Hero/Hero.d2s"] = {0, 0, 12};     // level 12
    src.files["zed.d2s"] = {0, 0, 60};           // level 60
    src.files["notes.txt"] = {0, 0, 99};         // not a save
    for (int stream = 0; stream < 2; stream++) {
        src.stream = stream != 0;
        Game g;
        applyGameDef(g, def);
        evaluateSave(g, src);
        char what[96];
        snprintf(what, sizeof(what), "%s: best level over every .d2s (60), notes.txt ignored", stream ? "streaming" : "whole file");
        check(value(g, "level_10") == 60 && value(g, "level_50") == 60, what);
    }
    // a list without wildcards never lists the save
    GameDef plain;
    check(parseGameDef(R"({"title_id":"0100000000ABC001","name":"p","reader":"binary_le","save_files":["zed.d2s"],
        "achievements":[{"id":"l","name":"l","rule":{"type":"flag","offset":2,"size":1,"target":10}}]})", plain, err), "plain definition parses");
    src.lists = 0;
    src.stream = false;
    Game g2;
    applyGameDef(g2, plain);
    evaluateSave(g2, src);
    check(src.lists == 0 && value(g2, "l") == 60, "no wildcard: the save is not listed");

    // ---- "equals" on binary_le: 1 only when the value is exactly that (a class id), best over the files
    GameDef cdef;
    check(parseGameDef(R"({"title_id":"0100000000ABC002","name":"c","reader":"binary_le","save_files":["*.d2s"],"achievements":[
        {"id":"c0","name":"c0","rule":{"type":"flag","offset":2,"size":1,"equals":0}},
        {"id":"c3","name":"c3","rule":{"type":"flag","offset":2,"size":1,"equals":3}},
        {"id":"c6","name":"c6","rule":{"type":"flag","offset":2,"size":1,"equals":6}},
        {"id":"m","name":"m","rule":{"type":"flag","offset":2,"size":1,"mask":"0x0F","equals":2}}]})", cdef, err) && err.empty(), "equals definition parses");
    MemSource cs;
    cs.files["a.d2s"] = {0, 0, 3};
    cs.files["b/b.d2s"] = {0, 0, 0x32};   // 0x32 & 0x0F == 2
    for (int stream = 0; stream < 2; stream++) {
        cs.stream = stream != 0;
        Game cg;
        applyGameDef(cg, cdef);
        evaluateSave(cg, cs);
        check(value(cg, "c3") == 1 && value(cg, "c0") == 0 && value(cg, "c6") == 0 && value(cg, "m") == 1,
              stream ? "equals (streaming): only the exact value counts, mask applies first" : "equals: only the exact value counts, mask applies first");
    }

    // ---- "diff": value = paths[0][i] - paths[1][i] (a reign's end year minus its start year), flag = the largest
    GameDef ddef;
    check(parseGameDef(R"({"title_id":"0100000000ABC003","name":"d","reader":"json","save_files":["s.json"],"achievements":[
        {"id":"long","name":"long","rule":{"type":"flag","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":30}},
        {"id":"vlong","name":"vlong","rule":{"type":"flag","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":51}},
        {"id":"many","name":"many","rule":{"type":"count","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":3}}]})", ddef, err) && err.empty(), "diff definition parses");
    GameDef bad;
    err.clear();
    parseGameDef(R"({"title_id":"0100000000ABC004","name":"d","reader":"json","save_files":["s.json"],"achievements":[
        {"id":"bad","name":"bad","rule":{"type":"flag","path":"reigns[*]/end","diff":true}}]})", bad, err);
    check(err.find("diff") != std::string::npos && bad.achs.empty(), "diff with one path is reported and the rule skipped");
    err.clear();
    MemSource ds;
    const char* js = R"({"reigns":[{"start":603,"end":626},{"start":626,"end":644},{"start":644,"end":679},{"start":679,"end":679}]})";
    ds.files["s.json"] = std::vector<uint8_t>(js, js + strlen(js));
    GameDef ddef2;
    parseGameDef(R"({"title_id":"0100000000ABC003","name":"d","reader":"json","save_files":["s.json"],"achievements":[
        {"id":"long","name":"long","rule":{"type":"flag","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":30}},
        {"id":"vlong","name":"vlong","rule":{"type":"flag","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":51}},
        {"id":"many","name":"many","rule":{"type":"count","paths":["reigns[*]/end","reigns[*]/start"],"diff":true,"target":3}}]})", ddef2, err);
    Game dg;
    applyGameDef(dg, ddef2);
    evaluateSave(dg, ds);
    check(value(dg, "long") == 35 && value(dg, "vlong") == 35 && value(dg, "many") == 3, "diff: longest reign 35 years, 3 non-empty reigns");

    // ---- "each_min" / "each_below": only the items that pass take part (count counts them)
    GameDef edef;
    err.clear();
    check(parseGameDef(R"({"title_id":"0100000000ABC005","name":"e","reader":"json","save_files":["s.json"],"achievements":[
        {"id":"lv50","name":"lv50","rule":{"type":"count","path":"party[*]/level","each_min":50,"target":2}},
        {"id":"lv50x3","name":"lv50x3","rule":{"type":"count","path":"party[*]/level","each_min":50,"target":3}},
        {"id":"low","name":"low","rule":{"type":"count","path":"party[*]/level","each_below":10,"target":1}},
        {"id":"mid","name":"mid","rule":{"type":"count","path":"party[*]/level","each_min":10,"each_below":50,"target":1}},
        {"id":"sum50","name":"sum50","rule":{"type":"sum","path":"party[*]/level","each_min":50,"target":100}},
        {"id":"short","name":"short","rule":{"type":"count","paths":["reigns[isDead=true]/end","reigns[isDead=true]/start"],"diff":true,"each_below":3,"target":1}},
        {"id":"short2","name":"short2","rule":{"type":"count","paths":["reigns[isDead=true]/end","reigns[isDead=true]/start"],"diff":true,"each_below":3,"target":2}}]})", edef, err) && err.empty(), "each_min / each_below definition parses");
    MemSource es;
    const char* ej = R"({"party":[{"level":72},{"level":50},{"level":9},{"level":30}],"reigns":[{"start":1,"end":2,"isDead":true},{"start":2,"end":30,"isDead":true},{"start":30,"end":30,"isDead":false},{"start":30,"end":31,"isDead":true}]})";
    es.files["s.json"] = std::vector<uint8_t>(ej, ej + strlen(ej));
    Game eg;
    applyGameDef(eg, edef);
    evaluateSave(eg, es);
    check(value(eg, "lv50") == 2 && value(eg, "lv50x3") == 2 && value(eg, "low") == 1 && value(eg, "mid") == 1 && value(eg, "sum50") == 122, "each_min / each_below: counts 2, 1, 1 and the sum of the items >= 50");
    check(value(eg, "short") == 2 && value(eg, "short2") == 2, "diff + each_below: dead reigns shorter than 3 years (the one in progress is left out)");

    if (fails) { printf("%d FAILED\n", fails); return 1; }
    puts("glob: all tests passed");
    return 0;
}
