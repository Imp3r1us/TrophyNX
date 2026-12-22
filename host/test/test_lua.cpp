// "lua" reader (LOVE / Balatro .jkr: a Lua table, raw-DEFLATE compressed), the generic "unwrap" layers (gzip / zlib / deflate / auto),
// and the built-in Balatro list read through the "*profile.jkr" / "*meta.jkr" wildcards, on the synthetic saves of
// tools/savelab/test/fixtures/balatro (make_fixture.py).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_lua.cpp source/rules.cpp source/memrules.cpp source/fileutil.cpp \
//       source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/t
//   /tmp/t tools/savelab/test/fixtures/balatro romfs/games/0100CD801CE5E000.json
#include "rules.h"
#include "save_formats.h"
#include <cmath>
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

static double num(const LuaDoc& d, const char* p) {
    std::vector<BymlValue> v;
    d.query(p, v);
    return v.size() == 1 ? v[0].num : -12345;
}
static std::string str(const LuaDoc& d, const char* p) {
    std::vector<BymlValue> v;
    d.query(p, v);
    return v.size() == 1 && v[0].kind == BymlValue::String ? v[0].str : "?";
}
static size_t count(const LuaDoc& d, const char* p) {
    std::vector<BymlValue> v;
    d.query(p, v);
    return v.size();
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_lua <fixtures dir> <0100CD801CE5E000.json>\n"); return 2; }
    const std::string dir = argv[1];
    std::vector<uint8_t> prof1 = slurp(dir + "/.lovegame/1/profile.jkr"), prof2 = slurp(dir + "/.lovegame/2/profile.jkr");
    std::vector<uint8_t> meta1 = slurp(dir + "/.lovegame/1/meta.jkr"), meta2 = slurp(dir + "/.lovegame/2/meta.jkr");
    std::vector<uint8_t> plain = slurp(dir + "/plain.lua"), gz = slurp(dir + "/profile.gz"), zl = slurp(dir + "/profile.zlib"), gzgz = slurp(dir + "/profile.gz.gz");
    check(!prof1.empty() && !plain.empty() && !gz.empty() && !zl.empty() && !gzgz.empty(), "fixtures present");

    // ---- the reader: compressed and plain give the same tree
    check(!isLuaTable(prof1.data(), prof1.size()) && isLuaTable(plain.data(), plain.size()), "isLuaTable: plain text yes, compressed no");
    LuaDoc a, b;
    check(a.parse(std::vector<uint8_t>(prof1)) && b.parse(std::vector<uint8_t>(plain)), "compressed and plain parse");
    check(num(a, "career_stats/c_wins") == 3 && num(a, "career_stats/c_cards_played") == 2600 && num(b, "career_stats/c_wins") == 3, "numbers");
    check(str(a, "name") == "P1" && str(a, "note") == "a\"b\\c\n", "strings and escapes");
    check(count(a, "list[*]") == 3 && num(a, "list[1]") == 20, "keys 1..n become a list");
    check(num(a, "gap/1") == 1 && num(a, "gap/3") == 3, "keys 1 and 3 stay an object");
    check(num(a, "high_scores/win_streak/amt") > 1e300, "inf is kept as a very large number");
    check(count(a, "challenge_progress/completed[*]") == 1 && count(a, "challenge_progress/unlocked[*]") == 0, "empty and filled tables");
    printf("     %s\n", a.info.summary.c_str());
    LuaDoc bad;
    std::vector<uint8_t> junk = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    check(!bad.parse(std::vector<uint8_t>(junk)), "random bytes are refused");
    const char* broken = "return {[\"a\"]={[\"b\"]=1,";
    check(!bad.parse(std::vector<uint8_t>(broken, broken + strlen(broken))), "an unterminated table is refused (no crash)");
    const char* weird = "return { -- comment\n x = 1, y = {2, 3, true, nil, \"s\"}; [\"k\"] = 0x10, z=-5.5e1 }";
    LuaDoc w;
    check(w.parse(std::vector<uint8_t>(weird, weird + strlen(weird))) && num(w, "x") == 1 && num(w, "y[0]") == 2 && str(w, "y[4]") == "s" && num(w, "k") == 16 && num(w, "z") == -55, "identifier keys, comments, hex and exponent numbers");

    // ---- the generic layers
    std::vector<uint8_t> buf = gz;
    std::string err;
    check(unwrapLayers({"gzip"}, buf, err) && isLuaTable(buf.data(), buf.size()), "unwrap gzip");
    buf = zl;
    check(unwrapLayers({"zlib"}, buf, err) && isLuaTable(buf.data(), buf.size()), "unwrap zlib");
    buf = prof1;
    check(unwrapLayers({"deflate"}, buf, err) && isLuaTable(buf.data(), buf.size()), "unwrap deflate (raw)");
    buf = gzgz;
    check(unwrapLayers({"auto"}, buf, err) && isLuaTable(buf.data(), buf.size()), "unwrap auto peels two gzip layers");
    buf = plain;
    check(unwrapLayers({"auto"}, buf, err) && buf == plain, "unwrap auto leaves plain text alone");
    buf = plain;
    check(!unwrapLayers({"gzip"}, buf, err) && !err.empty(), "gzip on plain text is refused");
    buf = gz;
    check(!unwrapLayers({"frobnicate"}, buf, err), "an unknown step is refused");
    buf = gz;
    check(unwrapLayers({"gzip", "auto"}, buf, err) && isLuaTable(buf.data(), buf.size()), "a list of steps");

    // ---- a definition with "unwrap"
    GameDef ud;
    check(parseGameDef(R"({"title_id":"0100000000ABC010","name":"u","reader":"lua","unwrap":"gzip","save_files":["p.gz"],"achievements":[
        {"id":"w","name":"w","rule":{"type":"flag","path":"career_stats/c_wins","target":3}}]})", ud, err) && ud.unwrap.size() == 1, "\"unwrap\" in a definition");
    {
        MemSource s;
        s.files["p.gz"] = gz;
        Game g;
        applyGameDef(g, ud);
        evaluateSave(g, s);
        check(g.achs.size() == 1 && g.achs[0].value == 3, "the unwrap layer is applied before the reader");
    }

    // ---- the built-in list through the wildcards
    std::vector<uint8_t> js = slurp(argv[2]);
    js.push_back(0);
    GameDef def;
    err.clear();
    check(parseGameDef((const char*)js.data(), def, err) && err.empty() && def.reader == "lua" && def.saveFiles.size() == 3, "the built-in Balatro list parses");
    struct Case { const char* name; std::vector<std::pair<std::string, const std::vector<uint8_t>*>> files; int met; };
    Case cases[] = {
        {"a new profile (slot 2 only): only the discovered Legendary Joker", {{".lovegame/2/profile.jkr", &prof2}, {".lovegame/2/meta.jkr", &meta2}}, 1},
        {"slot 1 + slot 2: 9 achievements (best over the slots)", {{".lovegame/1/profile.jkr", &prof1}, {".lovegame/2/profile.jkr", &prof2}, {".lovegame/1/meta.jkr", &meta1}}, 9},
        {"the files at the root of the save (no .lovegame folder)", {{"1/profile.jkr", &prof1}, {"1/meta.jkr", &meta1}}, 9},
    };
    for (const Case& c : cases) {
        MemSource s;
        for (const auto& f : c.files) s.files[f.first] = *f.second;
        s.files[".lovegame/save.jkr"] = prof1;   // the run in progress: must not be read
        Game g;
        applyGameDef(g, def);
        evaluateSave(g, s);
        int met = 0;
        for (const Achievement& x : g.achs) if (x.value + 1e-9 >= x.rule.target) met++;
        char what[160];
        snprintf(what, sizeof(what), "%s (%d met)", c.name, met);
        check(met == c.met, what);
    }
    // ---- what the game's own totals and stake wins give (the wins table is a list or an object, in any order)
    {
        const char* tpl = "return {[\"deck_usage\"]={[\"b_red\"]={[\"wins\"]={},},[\"b_blue\"]={[\"wins\"]=%s,},},[\"progress\"]={[\"discovered\"]={[\"tally\"]=%d,[\"of\"]=340,},"
                          "[\"deck_stakes\"]={[\"tally\"]=%d,},[\"joker_stickers\"]={[\"tally\"]=%d,},},}";
        struct Stakes { const char* wins; int tally[3]; const char* met; };
        const Stakes stakes[] = {
            {"{}", {339, 119, 1199}, ""},
            {"{[1]=4,}", {0, 0, 0}, ""},
            {"{[1]=1,[2]=1,}", {0, 0, 0}, "low_stakes "},
            {"{[3]=1,[1]=1,[2]=1,}", {0, 0, 0}, "low_stakes "},
            {"{[4]=1,[1]=2,[2]=1,[3]=1,}", {340, 0, 0}, "low_stakes mid_stakes completionist "},
            {"{[1]=2,[2]=1,[3]=1,[4]=1,[5]=1,[6]=1,[7]=1,}", {0, 120, 0}, "low_stakes mid_stakes completionist_plus "},
            {"{[8]=1,[2]=1,[1]=2,[3]=1,[4]=1,[5]=1,[6]=1,[7]=1,}", {0, 0, 1200}, "low_stakes mid_stakes high_stakes completionist_plus_plus "},
        };
        for (const Stakes& c : stakes) {
            char b[600];
            snprintf(b, sizeof(b), tpl, c.wins, c.tally[0], c.tally[1], c.tally[2]);
            MemSource s;
            s.files["1/profile.jkr"] = std::vector<uint8_t>(b, b + strlen(b));
            Game g;
            applyGameDef(g, def);
            evaluateSave(g, s);
            std::string met;
            for (const Achievement& x : g.achs) if (x.value + 1e-9 >= x.rule.target) met += x.id + " ";
            check(met == c.met, (std::string("wins ") + c.wins + ": " + met).c_str());
        }
    }
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    puts("lua: all tests passed");
    return 0;
}
