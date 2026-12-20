// Host test of "any" / "all" rules (include/achievements.h Rule::branches): parsing, evaluation on saves (the shared
// fixtures that the Save Lab's test_engine.js reads too), the live module's memory side (several rules per achievement,
// the save gate of "all"), and backward compatibility (_hook_rule, plain rules).
//   host/test/run_tests.sh composite      (args: the fixtures folder, tools/savelab/test/fixtures/composite)
#include "cJSON.h"
#include "memrules.h"
#include "rules.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static int fails = 0;
static void ok(bool c, const std::string& m) {
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", m.c_str());
}

static std::vector<uint8_t> slurp(const std::string& p) {
    std::vector<uint8_t> b;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return b;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) b.insert(b.end(), buf, buf + n);
    fclose(f);
    return b;
}
static std::string text(const std::string& p) {
    std::vector<uint8_t> b = slurp(p);
    return std::string(b.begin(), b.end());
}

// The save as files of one folder; streaming = the live module's way of reading.
class DirSource : public SaveSource {
public:
    std::string dir;
    bool stream = false;
    bool open(uint64_t) override { return true; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        out = slurp(dir + "/" + rel);
        return !out.empty();
    }
    bool streaming() const override { return stream; }
    bool fileSize(const std::string& rel, uint64_t& size) override {
        std::vector<uint8_t> b = slurp(dir + "/" + rel);
        size = b.size();
        return !b.empty();
    }
    bool readAt(const std::string& rel, uint64_t off, void* buf, size_t len) override {
        std::vector<uint8_t> b = slurp(dir + "/" + rel);
        if (off > b.size() || len > b.size() - off) return false;
        memcpy(buf, b.data() + off, len);
        return true;
    }
};

static const char* MEM = R"({"type":"memory","value_type":"u8","cmp":"==","target":1,"builds":{"0123456789ABCDEF":"main+100"}})";

static bool parseOne(const std::string& rule, Achievement& out, std::string& err) {
    std::string def = R"({"title_id":"0100000000C0FFE0","reader":"json","save_files":["s.json"],"achievements":[{"id":"x","rule":)" +
                      rule + "}]}";
    GameDef d;
    err.clear();
    if (!parseGameDef(def.c_str(), d, err) || d.achs.size() != 1) return false;
    out = d.achs[0];
    return true;
}

// Checks one fixture list against expected.json (the same file test_engine.js checks the Save Lab against).
static void checkFixture(const std::string& dir, const char* defName, const char* key, bool stream) {
    GameDef d;
    std::string err;
    std::string defText = text(dir + "/" + defName);
    ok(parseGameDef(defText.c_str(), d, err) && err.empty(), std::string(key) + ": list parsed without warnings " + err);
    Game g;
    g.id = d.id;
    applyGameDef(g, d);
    DirSource src;
    src.dir = dir;
    src.stream = stream;
    const size_t n = g.achs.size();
    evaluateSave(g, src);
    const std::string mode = stream ? " (streaming)" : "";
    ok(g.saveStatus == SaveStatus::Ok, std::string(key) + ": save read" + mode);
    ok(g.achs.size() == n, std::string(key) + ": the branch achievements are gone after the read" + mode);
    std::string expText = text(dir + "/expected.json");
    cJSON* exp = cJSON_Parse(expText.c_str());
    cJSON* e = cJSON_GetObjectItemCaseSensitive(exp, key);
    ok(cJSON_IsObject(e), std::string(key) + ": expected results present");
    for (const Achievement& a : g.achs) {
        cJSON* x = cJSON_GetObjectItemCaseSensitive(e, a.id.c_str());
        if (!x) { ok(false, a.id + ": not in expected.json"); continue; }
        const std::string what = std::string(key) + "/" + a.id + mode;
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "skip"))) {
            ok(!readsSave(a.rule) && !saveUnlocks(a.rule), what + ": nothing read from the save");
            continue;
        }
        const double v = cJSON_GetObjectItemCaseSensitive(x, "value")->valuedouble;
        const double t = cJSON_GetObjectItemCaseSensitive(x, "target")->valuedouble;
        const bool met = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "met"));
        const bool saveMet = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "save_met"));
        const bool gotSaveMet = a.value + 1e-9 >= a.rule.target;
        const bool gotMet = saveUnlocks(a.rule) && gotSaveMet;
        char buf[160];
        snprintf(buf, sizeof(buf), ": value %g / %g (want %g / %g), met %d (want %d), save rules met %d (want %d)", a.value,
                 a.rule.target, v, t, gotMet, met, gotSaveMet, saveMet);
        ok(a.value == v && a.rule.target == t && gotMet == met && gotSaveMet == saveMet, what + buf);
    }
    cJSON_Delete(exp);
    // the branches went back into their achievement: a second read gives the same values
    std::vector<double> first;
    for (const Achievement& a : g.achs) first.push_back(a.value);
    for (Achievement& a : g.achs) a.value = 0;
    evaluateSave(g, src);
    bool same = g.achs.size() == n;
    for (size_t i = 0; same && i < n; i++) same = g.achs[i].value == first[i];
    ok(same, std::string(key) + ": a second read gives the same values (rules restored)" + mode);
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : "tools/savelab/test/fixtures/composite";

    // --- parsing
    Achievement a;
    std::string err;
    ok(parseOne(std::string(R"({"type":"any","rules":[{"type":"flag","path":"a"},)") + MEM + "]}", a, err) && err.empty() &&
           a.rule.type == RuleType::Any && a.rule.branches.size() == 2 && a.rule.branches[0].type == RuleType::Flag &&
           a.rule.branches[1].type == RuleType::Memory && a.rule.target == 1 && a.rule.mem.all.empty(),
       "any: a save rule and a memory rule, both kept as branches");
    ok(parseOne(std::string(R"({"type":"all","rules":[{"type":"flag","path":"a"},{"type":"count","paths":["b","c"],"target":2},)") +
                    MEM + "," + MEM + "]}", a, err) &&
           a.rule.type == RuleType::All && a.rule.branches.size() == 2 && a.rule.mem.all.size() == 2 && a.rule.target == 2 &&
           a.rule.showProgress && a.rule.branches[1].target == 2,
       "all: the save rules are branches, the memory rules merge into one check; target = number of save rules");
    ok(readsSave(a.rule) && !saveUnlocks(a.rule), "all with a memory part: read from the save, but the app never unlocks it");
    ok(parseOne(R"({"type":"all","rules":[{"type":"flag","path":"a"}]})", a, err) && saveUnlocks(a.rule) && !a.rule.showProgress,
       "all of save rules only: the app unlocks it");
    ok(parseOne(std::string(R"({"type":"any","rules":[)") + MEM + "]}", a, err) && !readsSave(a.rule) && !saveUnlocks(a.rule),
       "any of memory rules only: nothing read from the save");
    ok(parseOne(std::string(R"({"type":"all","rules":[)") + MEM + "]}", a, err) && a.rule.target == 1 && !saveUnlocks(a.rule),
       "all of memory rules only: target 1, never met from the save");
    struct Bad { const char* rule; const char* why; };
    const Bad bads[] = {
        {R"({"type":"any"})", "\"rules\" missing"},
        {R"({"type":"any","rules":[]})", "empty \"rules\""},
        {R"({"type":"all","rules":{}})", "\"rules\" not a list"},
        {R"({"type":"any","rules":[{"type":"any","rules":[{"type":"flag","path":"a"}]}]})", "nested any"},
        {R"({"type":"all","rules":[{"type":"playtime_hours","target":5}]})", "play-time rule inside"},
        {R"({"type":"any","rules":[{"type":"flag"}]})", "save rule without a source"},
        {R"({"type":"any","rules":[{"type":"memory","value_type":"u8"}]})", "memory rule without builds"},
        {R"({"type":"any","rules":[3]})", "a number instead of a rule"},
    };
    for (const Bad& b : bads) {
        bool parsed = parseOne(b.rule, a, err);
        ok(!parsed && !err.empty(), std::string("rejected with a warning: ") + b.why + " (" + err.substr(0, err.size() ? err.size() - 1 : 0) + ")");
    }
    std::string many = R"({"type":"any","rules":[)";
    for (int i = 0; i < 17; i++) many += std::string(i ? "," : "") + R"({"type":"flag","path":"a"})";
    ok(!parseOne(many + "]}", a, err), "rejected: 17 rules");

    // --- evaluation on the shared fixtures (Save Lab: test_engine.js), whole files and streaming
    for (int s = 0; s < 2; s++) {
        checkFixture(dir, "def_json.json", "json", s == 1);
        checkFixture(dir, "def_binary.json", "binary", s == 1);
    }
    {
        GameDef d;
        std::string defText = text(dir + "/def_json.json");
        parseGameDef(defText.c_str(), d, err);
        Game g;
        applyGameDef(g, d);
        DirSource src;
        src.dir = dir;
        evaluateSave(g, src);
        bool logged = false;
        for (const std::string& l : g.debug) logged = logged || l.find("any_save.rules[1]") != std::string::npos;
        ok(logged, "the log (X) shows each save rule of a combined rule");
        std::vector<Achievement> kept = d.achs;
        dropPlayLogAchievements(kept);
        ok(kept.size() == d.achs.size(), "\"play-time achievements: hidden\" keeps any / all achievements");
    }

    // --- the live module's side: which memory rules it watches
    {
        GameDef d;
        std::string defText = text(dir + "/def_json.json");
        ok(parseGameDef(defText.c_str(), d, err), "fixture list for the live module");
        std::map<std::string, const Achievement*> by;
        for (const Achievement& x : d.achs) by[x.id] = &x;
        std::vector<const mem::MemRule*> live;
        liveMemRules(*by["any_mem"], live);
        ok(live.size() == 2 && live[0] == &by["any_mem"]->rule.branches[1].mem && !liveNeedsSave(*by["any_mem"], live[0]),
           "any: each memory rule is watched, none needs the save");
        liveMemRules(*by["all_mem_part"], live);
        ok(live.size() == 1 && live[0] == &by["all_mem_part"]->rule.mem && live[0]->all.size() == 2 &&
               liveNeedsSave(*by["all_mem_part"], live[0]),
           "all: one merged memory rule, which needs its save rules");
        liveMemRules(*by["any_save"], live);
        ok(live.empty() && !liveMemRule(*by["any_save"]), "any of save rules: nothing to watch");
        liveMemRules(*by["plain_mem"], live);
        ok(live.size() == 1 && live[0] == &by["plain_mem"]->rule.mem && liveMemRule(*by["plain_mem"]) == live[0],
           "a plain memory rule: unchanged");
    }

    // --- the watcher: several rules for one id, the save gate of "all"
    {
        using namespace mem;
        std::map<uint64_t, uint8_t> ram;
        Reader rd = [&](uint64_t addr, void* out, size_t n) {
            for (size_t i = 0; i < n; i++) ((uint8_t*)out)[i] = ram.count(addr + i) ? ram[addr + i] : 0;
            return true;
        };
        Bases b;
        b.main = 0x1000;
        Achievement any, all;
        ok(parseOne(std::string(R"({"type":"any","rules":[{"type":"flag","path":"a"},)") + MEM +
                        R"(,{"type":"memory","value_type":"u8","cmp":"==","target":1,"builds":{"0123456789ABCDEF":"main+101"}}]})",
                    any, err), "watcher: an any with two memory rules");
        ok(parseOne(std::string(R"({"type":"all","rules":[{"type":"flag","path":"a"},)") +
                        R"({"type":"memory","value_type":"u8","cmp":"==","target":1,"builds":{"0123456789ABCDEF":"main+102"}}]})",
                    all, err), "watcher: an all of a save rule and a memory rule");
        any.id = "any";
        all.id = "all";
        std::vector<Watcher::Item> items;
        std::vector<const MemRule*> live;
        for (const Achievement* x : {&any, &all}) {
            liveMemRules(*x, live);
            for (const MemRule* m : live) items.push_back({x->id, m, liveNeedsSave(*x, m)});
        }
        ok(items.size() == 3 && !items[0].needsSave && !items[1].needsSave && items[2].needsSave, "3 items, the all one gated");
        Watcher w;
        w.reset(items, {});
        ok(w.pending() == 2 && w.coverage("0123456789ABCDEF") == 2, "pending and coverage count achievements, not rules");
        bool gate = false;
        Watcher::Gate g = [&](const std::string& id) { return id == "all" && gate; };
        ram[0x1101] = 1;   // the second memory rule of "any"
        ram[0x1102] = 1;   // the memory part of "all"
        std::vector<std::string> got;
        for (int i = 0; i < 3; i++) for (const std::string& s : w.step("0123456789ABCDEF", b, rd, g)) got.push_back(s);
        ok(got.size() == 1 && got[0] == "any" && w.isDone("any"), "any: its second memory rule unlocks it, once");
        ok(!w.isDone("all") && !w.lastHeld("all"), "all: the memory part holds, but its save rule isn't met: locked");
        got.clear();
        gate = true;
        for (int i = 0; i < 2; i++) for (const std::string& s : w.step("0123456789ABCDEF", b, rd, g)) got.push_back(s);
        gate = false;   // the save read changed between two checks: the streak starts over
        for (const std::string& s : w.step("0123456789ABCDEF", b, rd, g)) got.push_back(s);
        gate = true;
        for (int i = 0; i < 2; i++) for (const std::string& s : w.step("0123456789ABCDEF", b, rd, g)) got.push_back(s);
        ok(got.empty(), "all: 2 checks with the gate open, then it closed: the 3-checks streak restarts");
        for (const std::string& s : w.step("0123456789ABCDEF", b, rd, g)) got.push_back(s);
        ok(got.size() == 1 && got[0] == "all" && w.pending() == 0, "all: memory part + save rules met for 3 checks: unlocked");
        Watcher w2;
        w2.reset(items, {});
        got.clear();
        for (int i = 0; i < 5; i++) for (const std::string& s : w2.step("0123456789ABCDEF", b, rd)) got.push_back(s);
        ok(got.size() == 1 && got[0] == "any", "no gate given: a gated rule never unlocks");
    }

    // --- backward compatibility: _hook_rule beside a plain rule, and beside an "all"
    {
        const char* own = R"({"title_id":"0100307018934000","reader":"json","save_files":["s.json"],"achievements":[
            {"id":"a1","name":"One","rule":{"type":"flag","path":"a"},
             "_hook_rule":{"type":"memory","value_type":"u8","cmp":"&","target":"0x4","builds":{"C32A27E10515B7B8":"main+4A2D8D8"}}},
            {"id":"a2","name":"Two","rule":{"type":"all","rules":[{"type":"flag","path":"b"},)" "{\"type\":\"memory\",\"value_type\":\"u8\",\"cmp\":\"==\",\"target\":1,\"builds\":{\"0123456789ABCDEF\":\"main+100\"}}" R"(]}}]})";
        const char* hook = R"({"title_id":"0100307018934000","_trophyscout_hook":{"created_list":true},"achievements":[
            {"id":"a2","name":"Two","rule":{"type":"memory","value_type":"u8","cmp":"&","target":"0x2","builds":{"C32A27E10515B7B8":"main+4A2D8D8"}}}]})";
        GameDef base, h;
        std::string e1, e2;
        ok(parseGameDef(own, base, e1) && e1.empty() && base.achs.size() == 2, "a list with _hook_rule and an all");
        std::vector<const mem::MemRule*> live;
        liveMemRules(base.achs[0], live);
        ok(live.size() == 1 && live[0] == &base.achs[0].hookMem && liveMemRule(base.achs[0]) == live[0] && saveUnlocks(base.achs[0].rule),
           "_hook_rule beside a save rule: unchanged");
        ok(parseGameDef(hook, h, e2) && layerHookDef(base, h) == 1, "TrophyScout hook over the all");
        liveMemRules(base.achs[1], live);
        ok(live.size() == 2 && live[0] == &base.achs[1].rule.mem && liveNeedsSave(base.achs[1], live[0]) &&
               live[1] == &base.achs[1].hookMem && !liveNeedsSave(base.achs[1], live[1]),
           "the hook is one more way to unlock it, not gated by the save");
    }

    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
