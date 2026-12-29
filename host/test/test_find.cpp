// The "find" rule option (binary_le) and the "nrbf_with:" unwrap step, on made-up saves. Same cases as the Save Lab
// (tools/savelab/test/test_engine.js).   test_find <a .NET file> <another one>
#include "rules.h"
#include "save_formats.h"
#include "cJSON.h"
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


static std::string readAllOf(const char* p) {
    std::string s;
    if (FILE* f = fopen(p, "rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n);
        fclose(f);
    }
    return s;
}

static std::vector<uint8_t> bytes(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

static GameDef def(const std::string& rule, std::string& err) {
    GameDef d;
    err.clear();
    parseGameDef(("{\"title_id\":\"0100000000ABC000\",\"name\":\"f\",\"reader\":\"binary_le\",\"save_files\":[\"s\"],\"achievements\":["
                  "{\"id\":\"a\",\"name\":\"a\",\"rule\":" + rule + "}]}").c_str(), d, err);
    return d;
}

// The value of the rule, read three ways: from memory, live module, live module short of memory (search in pieces).
static double value(const std::string& rule, const std::vector<uint8_t>& save, const char* what) {
    std::string err;
    GameDef d = def(rule, err);
    if (d.achs.size() != 1) { check(false, (std::string(what) + ": rule refused: " + err).c_str()); return -1; }
    double r[3];
    for (int i = 0; i < 3; i++) {
        MemSource src;
        src.files["s"] = save;
        src.stream = i > 0;
        if (i == 2) src.avail = 64 * 1024;
        Game g;
        g.id = d.id;
        applyGameDef(g, d);
        evaluateSave(g, src);
        r[i] = g.achs[0].value;
    }
    check(r[0] == r[1] && r[0] == r[2], (std::string(what) + ": same in the app and the live module").c_str());
    return r[0];
}

static void testFind() {
    std::string s("..Goal_10", 9);
    s += std::string("\x07\0\0\0", 4) + "xGoal_1" + std::string("\x08\0", 2) + "Goal_1" + std::string("\x02\x01\0\0", 4) + "Last";
    const auto f = bytes(s);
    check(value(R"({"type":"flag","find":"Goal_1","offset":0,"size":1})", f, "whole word") == 2, "find: whole word only");
    check(value(R"({"type":"flag","find":"Goal_1","offset":0,"size":4})", f, "size") == 258, "find: value right after the text");
    check(value(R"({"type":"flag","find":"Goal_10","offset":0,"size":4})", f, "other") == 7, "find: the longer name");
    check(value(R"({"type":"flag","find":"Goal_2","offset":0,"size":4})", f, "absent") == 0, "find: text not there");
    check(value(R"({"type":"flag","find":"Last"})", f, "presence") == 1, "find: without offset, there = 1 (end of the file)");
    check(value(R"({"type":"flag","find":"Nope"})", f, "no presence") == 0, "find: without offset, not there = 0");
    check(value(R"({"type":"flag","find":"Last","offset":0,"size":4})", f, "past end") == 0, "find: value past the end of the file");
    bool same = true;   // around the place where two pieces meet
    for (size_t at = 16 * 1024 - 12; at <= 16 * 1024 + 4; at++) {
        std::vector<uint8_t> big(40000, 0);
        memcpy(&big[at], "Goal_1", 6);
        big[at + 6] = 9;
        std::string err;
        GameDef d = def(R"({"type":"flag","find":"Goal_1","offset":0,"size":1})", err);
        for (int bad = 0; bad < 3; bad++) {
            if (bad == 1) big[at - 1] = 'x';
            if (bad == 2) { big[at - 1] = 0; big[at + 6] = '0'; }
            MemSource src;
            src.files["s"] = big;
            src.stream = true;
            src.avail = 64 * 1024;
            Game g;
            g.id = d.id;
            applyGameDef(g, d);
            evaluateSave(g, src);
            if (g.achs[0].value != (bad ? 0 : 9)) same = false;
        }
    }
    check(same, "find: a text cut by the pieces it is read in");
    // "utf16": .NET strings (Graveyard Keeper 2); the longer name first
    auto w = [](const std::string& t) { std::string o; for (char c : t) { o += c; o += '\0'; } return o; };
    const auto u = bytes(std::string("\x05\0\0\0", 4) + w("ach_10") + "\x17\x01" + std::string("\x04\0\0\0", 4) + w("ach_1") + "\x17\x01\x09" + w("Last"));
    check(value(R"({"type":"flag","find":"ach_1","utf16":true,"offset":2,"size":1})", u, "utf16") == 9, "find: UTF-16, whole word only");
    check(value(R"({"type":"flag","find":"Last","utf16":true})", u, "utf16 end") == 1, "find: UTF-16 at the end of the file");
    check(value(R"({"type":"flag","find":"ach_1"})", u, "not utf16") == 0, "find: UTF-16 only when asked");
    // "item": Mina the Hollower's sparse lists
    const auto l = bytes("uA: [ , , , 1, , 25, true, x, -3,  ],\n\tuB: 5, uC: [ 1, [ 2 ], 3 ], uD: [ 1, 2");
    auto item = [&](const char* find, int i, const char* type = "flag") {
        return value("{\"type\":\"" + std::string(type) + "\",\"find\":\"" + find + "\",\"item\":" + std::to_string(i) + "}", l, "item");
    };
    check(item("uA", 0) == 0 && item("uA", 3) == 1 && item("uA", 4) == 0 && item("uA", 5) == 25 && item("uA", 6) == 1, "item: values and blanks");
    check(item("uA", 5, "count") == 1, "item: count");
    check(item("uA", 7) == 0 && item("uA", 8) == 0 && item("uA", 9) == 0 && item("uA", 40) == 0, "item: text, negative, last blank, past the end");
    check(item("uB", 0) == 0 && item("uC", 0) == 1 && item("uC", 2) == 0 && item("uD", 0) == 1 && item("uD", 1) == 0 && item("uE", 0) == 0, "item: not a list, list in a list, cut list, no text");
    // "json_path": Brotato's best difficulty per map; -1 is "not yet", 0 is a win
    const auto j = bytes("id\":\"b\",\"z\":[{\"m\":{\"v\":3},\"id\":0},{\"m\":{\"v\":-1,\"s\":\"a]\\\"}\"},\"id\":1}] , \"id\":\"c\",\"z\":[{\"m\":{\"v\":0},\"id\":1.0},{\"m\":{\"v\":true},\"id\":2},{\"m\":{\"v\":\"x\"},\"id\":3}], \"id\":\"d\",\"z\": 5, \"id\":\"e\",\"z\":[{\"id\":1}, \"id\":\"f\",\"z\":[{\"id\":1,\"m\":{\"v\":7}");
    auto json = [&](const char* id, const char* path, const char* more, const char* type = "count") {
        return value("{\"type\":\"" + std::string(type) + "\",\"find\":\"id\\\":\\\"" + id + "\\\",\\\"z\",\"json_path\":\"" + path + "\"" + more + "}", j, "json_path");
    };
    check(json("b", "[id=0]/m/v", ",\"each_min\":0") == 1 && json("b", "[id=1]/m/v", ",\"each_min\":0") == 0 && json("b", "[id=2]/m/v", ",\"each_min\":0") == 0, "json_path: won, not yet, no such map");
    check(json("c", "[id=1]/m/v", ",\"each_min\":0") == 1 && json("b", "[id=0]/m/v", "", "flag") == 3 && json("b", "[id=1]/m/v", "", "flag") == 0, "json_path: 0 is a win, plain value, negative");
    check(json("c", "[id=2]/m/v", "", "flag") == 1 && json("c", "[id=3]/m/v", "") == 0 && json("b", "[*]/m/v", ",\"each_below\":3") == 1, "json_path: true, text, each_below");
    check(json("d", "[id=1]/m/v", "") == 0 && json("e", "[id=1]/m/v", "") == 0 && json("f", "[id=1]/m/v", "") == 0 && json("g", "[id=1]/m/v", "") == 0, "json_path: a number, broken, cut, no text");
    // many texts at once: each found at its own place, wherever the pieces meet
    {
        std::string file(3 * 16 * 1024, '\0'), achs;
        for (int i = 0; i < 300; i++) {
            const std::string n = "chal_" + std::to_string(i);
            if (i % 3) { memcpy(&file[i * 160 + i % 7], n.data(), n.size()); file[i * 160 + i % 7 + n.size()] = (char)(1 + i % 5); }
            achs += std::string(i ? "," : "") + "{\"id\":\"a" + std::to_string(i) + "\",\"name\":\"a\",\"rule\":{\"type\":\"flag\",\"find\":\"" + n + "\",\"offset\":0,\"size\":1}}";
        }
        GameDef d;
        std::string e;
        parseGameDef(("{\"title_id\":\"0100000000ABC000\",\"name\":\"f\",\"reader\":\"binary_le\",\"save_files\":[\"s\"],\"achievements\":[" + achs + "]}").c_str(), d, e);
        MemSource src;
        src.files["s"] = bytes(file);
        src.stream = true;
        src.avail = 64 * 1024;
        Game g;
        g.id = d.id;
        applyGameDef(g, d);
        evaluateSave(g, src);
        bool all = g.achs.size() == 300;
        for (int i = 0; all && i < 300; i++) if (g.achs[i].value != (i % 3 ? 1 + i % 5 : 0)) all = false;
        check(all, "find: 300 texts in one pass");
        check(src.reads < 310, "find: one pass over the file, not one per text");
    }
    std::string err;
    for (const char* bad : {R"({"type":"flag","find":"Goal","item":-1})", R"({"type":"flag","find":"Goal","item":1.5})", R"({"type":"flag","find":"Goal","item":1,"offset":0})",
                            R"({"type":"flag","find":"Goal","item":1,"utf16":true})", R"({"type":"flag","offset":1,"item":1})", R"({"type":"flag","offset":1,"utf16":true})",
                            R"({"type":"flag","find":"Goal","json_path":""})", R"({"type":"flag","find":"Goal","json_path":"a","item":1})", R"({"type":"flag","find":"Goal","json_path":"a","offset":0})", R"({"type":"flag","offset":1,"json_path":"a"})",
                            "{\"type\":\"flag\",\"find\":\"Go\xc3\xa9\",\"utf16\":true}"}) {
        GameDef d = def(bad, err);
        check(d.achs.empty() && err.find("find") != std::string::npos, (std::string("item / utf16 refused: ") + bad).c_str());
    }
    for (const char* bad : {R"({"type":"flag","find":"G"})", R"({"type":"flag","find":5})", R"({"type":"flag","find":"Goal","ranges":[[0,2]]})"}) {
        GameDef d = def(bad, err);
        check(d.achs.empty() && err.find("find") != std::string::npos, (std::string("find refused: ") + bad).c_str());
    }
}

static std::string tree(const std::vector<uint8_t>& d) {
    std::string err, s;
    if (cJSON* t = nrbfToJson(d.data(), d.size(), err)) { char* p = cJSON_PrintUnformatted(t); s = p; cJSON_free(p); cJSON_Delete(t); }
    return s;
}

static void testStreams(const char* a, const char* b) {
    const auto A = bytes(readAllOf(a)), B = bytes(readAllOf(b));
    std::vector<uint8_t> both = A;
    both.insert(both.end(), B.begin(), B.end());
    check(!tree(A).empty() && !tree(B).empty() && tree(both) == tree(A), "two .NET streams: only the first is read");
    std::string err;
    auto u = both;
    check(unwrapLayers({"nrbf_with:SaveData"}, u, err) && tree(u) == tree(B), "nrbf_with: the stream that holds the text");
    u = both;
    check(!unwrapLayers({"nrbf_with:NotThere"}, u, err) && !err.empty(), "nrbf_with: text not there");
    u = both;
    check(!unwrapLayers({"nrbf_with:"}, u, err), "nrbf_with: no text");
    u = bytes("SaveData, but no .NET stream before it");
    check(!unwrapLayers({"nrbf_with:SaveData"}, u, err), "nrbf_with: not a .NET file");
}

int main(int argc, char** argv) {
    testFind();
    if (argc > 2) testStreams(argv[1], argv[2]);
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails ? 1 : 0;
}
