// "xml" reader (Ittle Dew saves: attributes become fields, every child tag a list) and the built-in Ittle Dew list, on the synthetic
// saves of tools/savelab/test/fixtures/xml (make_fixture.py).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_xml.cpp source/rules.cpp source/memrules.cpp source/fileutil.cpp \
//       source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/t
//   /tmp/t tools/savelab/test/fixtures/xml romfs/games/01005070088E0000.json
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
static bool one(const XmlDoc& d, const char* p, BymlValue& v) {
    std::vector<BymlValue> r;
    d.query(p, r);
    if (r.size() != 1) return false;
    v = r[0];
    return true;
}
static double num(const XmlDoc& d, const char* p) { BymlValue v; return one(d, p, v) ? v.num : -12345; }
static std::string str(const XmlDoc& d, const char* p) { BymlValue v; return one(d, p, v) && v.kind == BymlValue::String ? v.str : "?"; }
static size_t count(const XmlDoc& d, const char* p) { std::vector<BymlValue> r; d.query(p, r); return r.size(); }

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_xml <fixtures dir> <01005070088E0000.json>\n"); return 2; }
    const std::string dir = argv[1];
    std::vector<uint8_t> glob = slurp(dir + "/global.ittlesave"), s1 = slurp(dir + "/save1.ittlesave"), s2 = slurp(dir + "/save2.ittlesave"), edge = slurp(dir + "/edge.xml"), broken = slurp(dir + "/broken.xml");
    check(!glob.empty() && !s1.empty() && !s2.empty() && !edge.empty() && !broken.empty(), "fixtures present");

    check(isXmlDoc(glob.data(), glob.size()) && isXmlDoc(edge.data(), edge.size()), "isXmlDoc: XML yes");
    const char* js = "{\"a\":1}";
    check(!isXmlDoc((const uint8_t*)js, strlen(js)), "isXmlDoc: JSON no");

    XmlDoc g, e, b;
    check(g.parse(std::vector<uint8_t>(glob)), "global.ittlesave parses");
    check(num(g, "IttleSave/Data[0]/f[k=FastestFireIce]/v") == 2701.5 && num(g, "IttleSave/Data[0]/f[k=FastestAllItems]/v") == 0, "attributes become fields, [k=...] picks an element");
    check(num(g, "IttleSave/version") == 2 && count(g, "IttleSave/Cards[0]/i[*]") == 2 && num(g, "IttleSave/Cards[0]/i[1]/v") == 19, "root attributes; a child tag is always a list");
    check(count(g, "IttleSave/Acmnts[*]") == 1, "an empty element is an (empty) object in a list");
    printf("     %s\n", g.info.summary.c_str());

    check(e.parse(std::vector<uint8_t>(edge)), "edge.xml parses (BOM, comment, DOCTYPE, CDATA, entities, single quotes)");
    check(num(e, "root/id") == 7 && num(e, "root/neg") == -3.5 && str(e, "root/lead") == "007" && str(e, "root/flag") == "True" && str(e, "root/big") == "123456789012345678901234567890", "numbers are numbers, 007 / True / long digits stay text");
    check(num(e, "root/Completed[0]/_text") == 1 && num(e, "root/Done[0]/_text") == 0 && num(e, "root/Count[0]/_text") == 200 && str(e, "root/Word[0]/_text") == "True", "element text is typed the same as an attribute: true/false -> boolean, 200 -> number, True stays text");
    check(str(e, "root/x:item[0]/name") == "a & b <c> AB" && num(e, "root/x:item[0]/n") == 1000, "entities (named, decimal, hex) and 1e3");
    check(str(e, "root/x:item[0]/_text") == "text \"one\" <raw> & ", "text and CDATA end up in _text");
    check(count(e, "root/item[*]") == 2 && str(e, "root/item[1]/name") == "third" && count(e, "root/empty[*]") == 1, "repeated tags give a list; self-closing and empty tags work");
    check(!b.parse(std::vector<uint8_t>(broken)) && !b.error.empty(), "mismatched tags are refused with an error");
    const char* trunc = "<a><b k=\"1\"";
    XmlDoc t;
    check(!t.parse(std::vector<uint8_t>(trunc, trunc + strlen(trunc))), "a truncated document is refused (no crash)");
    std::string deep;
    for (int i = 0; i < 400; i++) deep += "<d>";
    XmlDoc dp;
    check(!dp.parse(std::vector<uint8_t>(deep.begin(), deep.end())), "400 nested elements are refused (depth limit)");

    // ---- the built-in list
    std::vector<uint8_t> list = slurp(argv[2]);
    list.push_back(0);
    GameDef def;
    std::string err;
    check(parseGameDef((const char*)list.data(), def, err) && err.empty() && def.reader == "xml" && def.achs.size() == 5, "the built-in Ittle Dew list parses");
    struct Case { const char* name; std::vector<std::pair<std::string, const std::vector<uint8_t>*>> files; int met; };
    Case cases[] = {
        {"a run in progress: nothing yet", {{"save1.ittlesave", &s1}}, 0},
        {"global.ittlesave: Elementary (Fire + Ice) and Keep Your Cool (Fire + Portal)", {{"global.ittlesave", &glob}, {"save1.ittlesave", &s1}}, 2},
        {"slot 2 has the Master Cave done", {{"save2.ittlesave", &s2}}, 1},
        {"both", {{"global.ittlesave", &glob}, {"save1.ittlesave", &s1}, {"save2.ittlesave", &s2}}, 3},
    };
    for (const Case& c : cases) {
        MemSource s;
        for (const auto& f : c.files) s.files[f.first] = *f.second;
        Game game;
        applyGameDef(game, def);
        evaluateSave(game, s);
        int met = 0;
        for (const Achievement& x : game.achs) if (x.value + 1e-9 >= x.rule.target) met++;
        char what[160];
        snprintf(what, sizeof(what), "%s (%d met)", c.name, met);
        check(met == c.met, what);
    }
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    puts("xml: all tests passed");
    return 0;
}
