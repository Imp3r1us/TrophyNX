// "What changed" between save captures (capdiff.cpp), on a PC.
//   host/test/run_tests.sh capdiff      (build line there; run from the repository root: reads Save Lab fixtures)
#include "capdiff.h"
#include "captures.h"
#include "platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::vector<uint8_t> bytes(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

static const DiffChange* find(const DiffResult& r, const std::string& path) {
    for (const DiffChange& c : r.changes) if (c.path == path) return &c;
    return nullptr;
}
static int rankOf(const DiffResult& r, const std::string& path) {
    for (size_t i = 0; i < r.changes.size(); i++) if (r.changes[i].path == path) return (int)i;
    return -1;
}

int main() {
    // ---- flattening: object keys, sets of names, keyed lists, index lists
    {
        std::map<std::string, DiffLeaf> m;
        std::string fmt, err;
        bool ok = flattenSave(bytes(std::string("\xEF\xBB\xBF{\"a\":{\"b\":3,\"ok\":true},\"ach\":[\"BOSS\",\"CRAB\"],"
                                    "\"stats\":[{\"Key\":\"kills\",\"Value\":5},{\"Key\":\"deaths\",\"Value\":2}],"
                                    "\"pos\":[1.5,2.5],\"name\":\"Ann\",\"none\":null}\n") + std::string(2, '\0')),
                              m, fmt, err);
        CHECK(ok && fmt == "json");
        CHECK(m.count("a/b") && m["a/b"].type == DiffLeaf::Num && m["a/b"].num == 3);
        CHECK(m.count("a/ok") && m["a/ok"].type == DiffLeaf::Bool && m["a/ok"].num == 1);
        CHECK(m.count("ach[=BOSS]") && m["ach[=BOSS]"].type == DiffLeaf::Member && m.count("ach[=CRAB]"));
        CHECK(m.count("stats[Key=kills]/Value") && m["stats[Key=kills]/Value"].num == 5);
        CHECK(m.count("pos[0]") && m.count("pos[1]"));   // numbers stay by index
        CHECK(m.count("name") && m["name"].text() == "\"Ann\"");
        CHECK(m.count("none") && m["none"].type == DiffLeaf::Null);
        std::map<std::string, DiffLeaf> m2;
        CHECK(!flattenSave(bytes("not a save at all, just some text"), m2, fmt, err) && fmt.empty());
        std::map<std::string, DiffLeaf> m3;   // leaf cap
        CHECK(flattenSave(bytes("{\"a\":1,\"b\":2,\"c\":3}"), m3, fmt, err, 2) && m3.size() == 2 && !err.empty());
    }

    // ---- two JSON saves: what is added and what went up comes first
    {
        std::map<std::string, std::vector<uint8_t>> A, B;
        A["save.json"] = bytes("{\"ach\":[\"BOSS\"],\"geo\":10,\"time\":100.25,\"door\":false,\"hp\":5,\"seed\":7,\"gone\":1}");
        B["save.json"] = bytes("{\"ach\":[\"BOSS\",\"CRAB\"],\"geo\":13,\"time\":160.75,\"door\":true,\"hp\":3,\"seed\":9}");
        A["data.bin"] = std::vector<uint8_t>(64, 0);
        B["data.bin"] = std::vector<uint8_t>(64, 0);
        B["data.bin"][8] = 1;                         // u8 0 -> 1
        B["data.bin"][20] = 0x34; B["data.bin"][21] = 0x12;   // u16 0 -> 0x1234
        A["opt.bin"] = std::vector<uint8_t>(10, 1);
        B["opt.bin"] = std::vector<uint8_t>(12, 1);
        B["new.json"] = bytes("{\"x\":1}");
        std::set<std::string> noisy = {"save.json|seed"};
        DiffResult r = diffSaveFiles(A, B, 400, &noisy);
        CHECK(r.error.empty());
        CHECK(r.formats["save.json"] == "json" && r.formats["data.bin"] == "binary");
        const DiffChange* crab = find(r, "ach[=CRAB]");
        CHECK(crab && crab->kind == DiffChange::Added && rankOf(r, "ach[=CRAB]") == 0);
        const DiffChange* door = find(r, "door");
        CHECK(door && door->before == "false" && door->after == "true");
        const DiffChange* geo = find(r, "geo");
        CHECK(geo && geo->oldNum == 10 && geo->newNum == 13);
        CHECK(rankOf(r, "door") < rankOf(r, "geo") && rankOf(r, "geo") < rankOf(r, "hp"));
        CHECK(rankOf(r, "hp") < rankOf(r, "time"));   // floats last among real changes
        const DiffChange* seed = find(r, "seed");
        CHECK(seed && seed->noisy && rankOf(r, "seed") > rankOf(r, "time"));
        const DiffChange* gone = find(r, "gone");
        CHECK(gone && gone->kind == DiffChange::Removed);
        CHECK(!find(r, "ach[=BOSS]"));   // unchanged
        const DiffChange* b8 = find(r, "0x8 (u8)");
        CHECK(b8 && b8->binary && b8->oldNum == 0 && b8->newNum == 1);
        const DiffChange* b20 = find(r, "0x14 (u16)");
        CHECK(b20 && b20->newNum == 0x1234);
        bool sizeNote = false, addedNote = false;
        for (const DiffFileNote& n : r.notes) {
            if (n.file == "opt.bin" && n.what == "size 10 -> 12") sizeNote = true;
            if (n.file == "new.json" && n.what == "added") addedNote = true;
        }
        CHECK(sizeNote && addedNote);
        CHECK(find(r, "x") && find(r, "x")->kind == DiffChange::Added);
        CHECK(r.total == (int)r.changes.size());
        DiffResult cut = diffSaveFiles(A, B, 2, nullptr);
        CHECK(cut.changes.size() == 2 && cut.total > 2 && cut.changes[0].path == "ach[=CRAB]");

        // rules for the changes
        CHECK(diffRuleJson(*crab, false) == "{\"type\":\"count\",\"path\":\"ach[=CRAB]\",\"target\":1}");
        CHECK(diffRuleJson(*door, true) == "{\"type\":\"flag\",\"path\":\"door\",\"target\":1,\"file\":\"save.json\"}");
        CHECK(diffRuleJson(*geo, false) == "{\"type\":\"flag\",\"path\":\"geo\",\"target\":13}");
        CHECK(diffRuleJson(*find(r, "hp"), false).empty());     // went down
        CHECK(diffRuleJson(*find(r, "time"), false).empty());   // not a whole number
        CHECK(diffRuleJson(*gone, false).empty());
        CHECK(diffRuleJson(*b20, true) == "{\"type\":\"flag\",\"offset\":\"0x14\",\"size\":2,\"target\":4660,\"file\":\"data.bin\"}");
    }

    // ---- mostly changed binary file: one note, no word list
    {
        std::map<std::string, std::vector<uint8_t>> A, B;
        A["enc"] = std::vector<uint8_t>(1024, 0);
        B["enc"] = std::vector<uint8_t>(1024, 0);
        for (size_t i = 0; i < 1024; i += 2) B["enc"][i] = (uint8_t)(i * 7 + 1);
        DiffResult r = diffSaveFiles(A, B);
        CHECK(r.changes.empty() && r.notes.size() == 1 && r.notes[0].what.find("encrypted") != std::string::npos);
    }

    // ---- real formats (Save Lab fixtures): GVAS, NRBF and Balatro's raw-DEFLATE Lua parse and flatten
    {
        const char* files[][2] = {{"tools/savelab/test/fixtures/gvas/Slot1.sav", "gvas"},
                                  {"tools/savelab/test/fixtures/nrbf/list.dat", "nrbf"}};
        for (auto& f : files) {
            std::vector<uint8_t> d;
            CHECK(readFile(f[0], d));
            std::map<std::string, DiffLeaf> m;
            std::string fmt, err;
            CHECK(flattenSave(d, m, fmt, err) && fmt == f[1] && !m.empty());
            // the same file twice: nothing changed
            std::map<std::string, std::vector<uint8_t>> A = {{"f", d}}, B = {{"f", d}};
            CHECK(diffSaveFiles(A, B).changes.empty());
        }
        for (const std::string& n : listDir("tools/savelab/test/fixtures/balatro/.lovegame/1")) {
            if (n.find("profile") == std::string::npos) continue;
            std::vector<uint8_t> d;
            CHECK(readFile("tools/savelab/test/fixtures/balatro/.lovegame/1/" + n, d));
            std::map<std::string, DiffLeaf> m;
            std::string fmt, err;
            CHECK(flattenSave(d, m, fmt, err) && fmt == "lua" && m.count("career_stats/c_wins"));
        }
    }

    // ---- captures on disk: the earlier pair marks noisy paths
    {
        char tmpl[] = "/tmp/capdiffXXXXXX";
        std::string data = mkdtemp(tmpl);
        const uint64_t TID = 0x0100ABCD00000000ull;
        std::string g = capturesDir(data) + "/0100ABCD00000000";
        const char* saves[] = {"{\"t\":1,\"boss\":false,\"keys\":[\"a\"]}", "{\"t\":2,\"boss\":false,\"keys\":[\"a\"]}",
                               "{\"t\":3,\"boss\":true,\"keys\":[\"a\",\"b\"]}"};
        const char* stamps[] = {"20261201-100000", "20261201-110000", "20261201-120000"};
        for (int i = 0; i < 3; i++) {
            makeDirs(g + "/" + stamps[i] + "/slot");
            writeFile(g + "/" + stamps[i] + "/slot/save.json", saves[i]);
            writeFile(g + "/" + stamps[i] + ".json", "{\"time\":1,\"files\":[]}");
        }
        DiffResult r = diffCaptures(data, TID, stamps[1], stamps[2], stamps[0]);
        CHECK(r.error.empty());
        CHECK(r.changes.size() == 3);
        CHECK(find(r, "keys[=b]") && find(r, "keys[=b]")->file == "slot/save.json");
        CHECK(find(r, "t") && find(r, "t")->noisy && rankOf(r, "t") == 2);
        CHECK(find(r, "boss") && !find(r, "boss")->noisy);
        DiffResult none = diffCaptures(data, TID, "20200101-000000", "20200101-000001");
        CHECK(!none.error.empty());
        std::string cmd = "rm -rf '" + data + "'";
        CHECK(system(cmd.c_str()) == 0);
    }

    printf(fails ? "%d FAILED\n" : "capdiff: all passed\n", fails);
    return fails ? 1 : 0;
}
