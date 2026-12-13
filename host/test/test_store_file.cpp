// Host test for the live module's unlock file reader / writer (sysmodule/include/store_file.h).
// g++ -std=gnu++17 -Iinclude -Isysmodule/include host/test/test_store_file.cpp sysmodule/source/store_file.cpp -x c source/cJSON.c \
//     -o /tmp/test_store_file && /tmp/test_store_file
#include "cJSON.h"
#include "store_file.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <vector>

static void put(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "wb");
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}
static std::string get(const std::string& path) {
    std::string s;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}

// What the old reader (cJSON, the app's way) makes of a file.
static std::map<std::string, uint64_t> viaCjson(const std::string& text) {
    std::map<std::string, uint64_t> m;
    cJSON* root = cJSON_Parse(text.c_str());
    cJSON* it;
    if (root) {
        cJSON_ArrayForEach(it, root) if (cJSON_IsNumber(it) && it->string) m[it->string] = (uint64_t)it->valuedouble;
        cJSON_Delete(root);
    }
    return m;
}
static std::map<std::string, uint64_t> viaScan(const std::string& path, const std::string& prefix = "") {
    std::map<std::string, uint64_t> m;
    storeScan(path, prefix, [&](const std::string& k, uint64_t v) { m[k] = v; });
    return m;
}

int main() {
    char tmpl[] = "/tmp/store_file_XXXXXX";
    const std::string dir = mkdtemp(tmpl), p = dir + "/u.json";

    // same entries as cJSON, for the app's own format and for odd but valid files
    const std::vector<std::string> files = {
        "{\n  \"0100A/a\": 1700000000,\n  \"0100A/b\": 1700000001,\n  \"0100B/x\": 5\n}\n",
        "{}",
        "  { }  ",
        "{\"a\":1,\"b\":2.0,\"c\":3e2}",
        "{\"s\":\"text\",\"n\":7,\"o\":{\"x\":[1,2,{\"y\":\"}\"}]},\"t\":true,\"z\":null,\"last\":9}",
        "{\"esc\\\"aped\": 4, \"k\" :  12 , \"big\": 1765432109}",
    };
    for (const std::string& f : files) {
        put(p, f);
        assert(viaScan(p) == viaCjson(f));
    }
    // a long file read across 4 KB pieces, and the prefix filter
    std::string big = "{\n";
    std::map<std::string, uint64_t> want, wantB;
    for (int i = 0; i < 3000; i++) {
        char k[48];
        snprintf(k, sizeof(k), "%016X/achievement_%04d", i % 7 == 0 ? 0xB : 0xA, i);
        want[k] = 1700000000ULL + i;
        if (i % 7 == 0) wantB[k] = 1700000000ULL + i;
        big += std::string(i ? ",\n" : "") + "  \"" + k + "\": " + std::to_string(1700000000ULL + i);
    }
    big += "\n}\n";
    put(p, big);
    assert(viaScan(p) == want && viaCjson(big) == want);
    assert(viaScan(p, "000000000000000B/") == wantB);
    // broken files: false, nothing invented
    for (const char* bad : {"", "[1,2]", "{\"a\": 1", "{\"a\" 1}", "{\"a\": 1,}", "garbage"}) {
        put(p, bad);
        std::map<std::string, uint64_t> m;
        bool ok = storeScan(p, "", [&](const std::string& k, uint64_t v) { m[k] = v; });
        assert(!ok);
    }
    assert(!storeScan(dir + "/missing.json", "", [](const std::string&, uint64_t) {}));

    // merge: new keys in order, existing ones keep their time, result readable by cJSON
    put(p, "{\n  \"0100A/b\": 10,\n  \"0100A/d\": 20\n}\n");
    assert(storeMerge(p, {{"0100A/a", 1}, {"0100A/b", 99}, {"0100A/c", 3}, {"0100A/e", 5}}) == 3);
    const std::string merged = get(p);
    assert(merged == "{\n  \"0100A/a\": 1,\n  \"0100A/b\": 10,\n  \"0100A/c\": 3,\n  \"0100A/d\": 20,\n  \"0100A/e\": 5\n}\n");
    assert(viaCjson(merged).size() == 5);
    assert(storeMerge(p, {{"0100A/a", 7}}) == 0 && get(p) == merged);   // nothing new: same file
    // the big file: one more entry, everything else intact
    put(p, big);
    assert(storeMerge(p, {{"000000000000000A/zzz", 42}}) == 1);
    want["000000000000000A/zzz"] = 42;
    assert(viaCjson(get(p)) == want);
    // no file yet / an empty map / an unreadable file (kept as .bad)
    const std::string q = dir + "/new.json";
    assert(storeMerge(q, {}) == 0 && viaCjson(get(q)).empty() && get(q) == "{\n}\n");
    assert(storeMerge(q, {{"k", 1}}) == 1 && viaCjson(get(q)).size() == 1);
    put(p, "{\"broken\": ");
    assert(storeMerge(p, {{"k", 1}}) == 1);
    assert(get(p + ".bad") == "{\"broken\": " && viaCjson(get(p)) == (std::map<std::string, uint64_t>{{"k", 1}}));
    printf("ok\n");
    return 0;
}
