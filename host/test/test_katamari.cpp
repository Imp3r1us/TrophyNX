// We Love Katamari REROLL+ (issue #35): the shipped lists on made-up saves, and the "ranges" rule option they use.
//   test_katamari romfs/games/0100E71018D1A000.json romfs/games/0100C22018D20000.json [a real katamari2_01.bin]
#include "rules.h"
#include <cstdio>
#include <cstring>
#include <map>

struct MemSource : SaveSource {
    std::map<std::string, std::vector<uint8_t>> files;
    bool stream = false;
    size_t avail = (size_t)-1;
    int reads = 0;
    size_t memoryAvailable() override { return avail; }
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
        reads++;
        auto it = files.find(rel);
        if (it == files.end() || off + len > it->second.size()) return false;
        memcpy(buf, it->second.data() + off, len);
        return true;
    }
};

static int fails = 0;
static void check(bool c, const char* what) {
    printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) fails++;
}

static const char* FILE_NAME = "katamari2_01.bin";
static const size_t SLOT = 0x2D3E, THINGS = 0x156, COUSINS = 0x1CB0, STAGES = 0x1D2B, ENDING = 0x2D3D;

static std::string readFile(const char* p) {
    std::string s;
    if (FILE* f = fopen(p, "rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n);
        fclose(f);
    }
    return s;
}

static std::vector<uint8_t> newSave() {
    std::vector<uint8_t> d(1835105, 0);
    const uint8_t magic[4] = {0x20, 0x22, 0x12, 0x21};
    memcpy(d.data(), magic, 4);
    for (int s = 0; s < 3; s++) d[4 + s * SLOT + COUSINS] = 1;   // the Prince: there from the start
    return d;
}
static uint8_t& at(std::vector<uint8_t>& d, int slot, size_t off) { return d[4 + slot * SLOT + off]; }

// The ids met on a save, "ach_" left out: "01 08 32".
static std::string met(const GameDef& def, const std::vector<uint8_t>& save, bool stream, Game* out = nullptr) {
    MemSource src;
    src.files[FILE_NAME] = save;
    src.stream = stream;
    Game g;
    g.id = def.id;
    applyGameDef(g, def);
    evaluateSave(g, src);
    std::string s;
    for (const Achievement& a : g.achs)
        if (a.id.compare(0, 4, "ach_") == 0 && a.value + 1e-9 >= a.rule.target) s += (s.empty() ? "" : " ") + a.id.substr(4);
    if (stream) check(src.reads < 40, "live module: each slot read in one piece");
    if (out) *out = std::move(g);
    return s;
}

static void same(const std::string& got, const std::string& want, const char* what) {
    check(got == want, what);
    if (got != want) printf("      got  [%s]\n      want [%s]\n", got.c_str(), want.c_str());
}

static void testRanges() {
    auto parse = [](const std::string& ranges, std::string& err) {
        GameDef d;
        err.clear();
        const std::string j = "{\"title_id\":\"0100000000ABC000\",\"name\":\"r\",\"reader\":\"binary_le\",\"save_files\":[\"s\"],\"achievements\":["
            "{\"id\":\"n\",\"name\":\"n\",\"rule\":{\"type\":\"count\",\"size\":2,\"offset\":\"0x00\",\"ranges\":" + ranges + "}},"
            "{\"id\":\"s\",\"name\":\"s\",\"rule\":{\"type\":\"sum\",\"size\":2,\"max\":50,\"ranges\":" + ranges + "}}]}";
        parseGameDef(j.c_str(), d, err);
        return d;
    };
    std::string err;
    GameDef d = parse("[[\"0x04\", 2], [8, 3, 4]]", err);
    check(d.achs.size() == 2 && err.empty(), "ranges: [start, count] and [start, count, stride]");
    MemSource src;
    std::vector<uint8_t> f(20, 0);
    f[0] = 1; f[2] = 40; f[4] = 2; f[6] = 3; f[8] = 4; f[10] = 40; f[12] = 5; f[16] = 6;   // 2 and 10 are between the values
    auto eval = [&](const std::vector<uint8_t>& data) {
        src.files["s"] = data;
        Game g; g.id = d.id; applyGameDef(g, d); evaluateSave(g, src);
        return std::make_pair(g.achs[0].value, g.achs[1].value);
    };
    auto v = eval(f);
    check(v.first == 6 && v.second == 20, "ranges: stride defaults to the size, added to offset");
    f[16] = 51;
    v = eval(f);
    check(v.first == 6 && v.second == 0, "ranges: one value above max, nothing counts");
    f[16] = 6; f.resize(16);
    v = eval(f);
    check(v.first == 0 && v.second == 0, "ranges: past the end of the file, nothing counts");
    for (const char* bad : {"[]", "5", "[[1]]", "[[1, 0]]", "[[1, 2, 0]]", "[[1, 2, 3, 4]]", "[[0, 65537]]", "[[0, 40000], [0, 40000]]", "[3, 4]"}) {
        d = parse(bad, err);
        check(d.achs.empty() && err.find("ranges") != std::string::npos, (std::string("ranges refused: ") + bad).c_str());
    }
}

static void testList(const char* path) {
    printf("== %s\n", path);
    GameDef def;
    std::string err;
    check(parseGameDef(readFile(path).c_str(), def, err) && err.empty(), "the list parses without a dropped rule");
    size_t own = 0;
    for (const Achievement& a : def.achs) own += a.id.compare(0, 4, "ach_") == 0;
    check(own == 35, "35 achievements");
    for (int stream = 0; stream < 2; stream++) {
        same(met(def, newSave(), stream), "", "new save: nothing");
        // one stage at a time, in each slot: only the requests with a single stage unlock
        const std::map<int, const char*> single = {{0x2A, "01"}, {0x24, "07"}, {0x22, "11"}, {0x1A, "13"}, {0x0E, "15"},
            {0x12, "16"}, {0x1D, "17"}, {0x21, "18"}, {0x13, "23"}, {0x23, "24"}, {0x0F, "26"}, {0x14, "27"}};
        bool ok = true;
        for (int s = 0; s < 50; s++) {
            auto d = newSave();
            at(d, s % 3, STAGES + 74 * s) = 1;
            auto it = single.find(s);
            if (met(def, d, stream) != (it == single.end() ? "" : it->second)) { ok = false; printf("      stage %d: %s\n", s, met(def, d, stream).c_str()); }
        }
        check(ok, "single stages: the right request each time");
        const std::map<const char*, std::vector<int>> several = {{"02", {1, 2}}, {"03", {3, 4}}, {"04", {5, 6}}, {"05", {7, 8}},
            {"06", {9, 10}}, {"08", {16, 17}}, {"09", {31, 32}}, {"10", {27, 28}}, {"12", {43, 44}}, {"14", {21, 22, 23}},
            {"19", {40, 41}}, {"20", {24, 25}}, {"21", {11, 12, 13}}, {"22", {37, 38, 39}}, {"28", {45, 46, 47, 48, 49}}};
        ok = true;
        for (const auto& kv : several) {
            auto d = newSave();
            for (size_t k = 0; k < kv.second.size(); k++) {
                if (!met(def, d, stream).empty()) ok = false;   // one stage missing: not yet
                at(d, 1, STAGES + 74 * kv.second[k]) = 1;
            }
            if (met(def, d, stream) != kv.first) ok = false;
        }
        check(ok, "requests with several stages: only once all are cleared");

        auto d = newSave();
        at(d, 0, ENDING) = 2;
        at(d, 0, THINGS + 0x69F) = 1;
        same(met(def, d, stream), "25 30", "ending seen, King rolled up");
        d = newSave();
        at(d, 2, THINGS + 0x6A0) = 1;
        same(met(def, d, stream), "31", "Queen rolled up");
        d = newSave();
        for (int i = 0; i < 39; i++) at(d, 0, COUSINS + i) = 1;
        same(met(def, d, stream), "", "39 cousins: not yet");
        at(d, 0, COUSINS + 39) = 1;
        same(met(def, d, stream), "29", "40 cousins");

        d = newSave();
        for (int i = 0; i < 3501; i++) at(d, 0, THINGS + i) = 1;
        Game g;
        same(met(def, d, stream, &g), "30 31 32 33 34", "every object");
        for (const Achievement& a : g.achs) if (a.id == "ach_34") check(a.value == 2962, "only the 2962 objects the game counts");
        d = newSave();
        for (int i = 1, n = 0; n < 100; i++) if (i != 25 && i != 41 && i != 81 && (i < 87 || i > 89)) { at(d, 0, THINGS + i) = 1; n++; }
        same(met(def, d, stream), "32", "100 types of things");

        d = newSave();
        for (int i = 0; i < 3501; i++) at(d, 1, THINGS + i) = 1;
        for (int i = 0; i < 40; i++) at(d, 1, COUSINS + i) = 1;
        for (int i = 1; i < 50; i++) if (i != 30) at(d, 1, STAGES + 74 * i) = 1;
        same(met(def, d, stream), "01 02 03 04 05 06 07 08 09 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 26 27 28 29 30 31 32 33 34",
             "all but the ending: neither 25 nor 35");
        at(d, 1, ENDING) = 1;
        check(met(def, d, stream).find("25 26 27 28 29 30 31 32 33 34 35") != std::string::npos, "everything: 35 too");
        d[3] = 0x22;
        same(met(def, d, stream, &g), "", "another save version: nothing");
        check(g.saveStatus == SaveStatus::Unreadable, "another save version: shown as unreadable");
    }
}

int main(int argc, char** argv) {
    testRanges();
    std::vector<uint8_t> real;
    int lists = 0;
    for (int i = 1; i < argc; i++) {
        const std::string p = argv[i];
        if (p.size() > 5 && p.compare(p.size() - 5, 5, ".json") == 0) { testList(argv[i]); lists++; }
        else { const std::string s = readFile(argv[i]); real.assign(s.begin(), s.end()); }
    }
    check(lists > 0, "a list was given");
    if (!real.empty()) {
        GameDef def;
        std::string err;
        parseGameDef(readFile(argv[1]).c_str(), def, err);
        Game g;
        printf("real save: [%s]\n", met(def, real, false, &g).c_str());
        check(met(def, real, true) == met(def, real, false), "real save: the same live");
        for (const std::string& l : g.debug) printf("   %s\n", l.c_str());
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
