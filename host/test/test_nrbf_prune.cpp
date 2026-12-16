// NRBF reader, pruned build (live module): for every path of a fixture's own tree, the values a rule path reads
// from the pruned tree are the ones it reads from the whole tree. That includes the selector forms the game lists use:
// "list[Field=value]/Other", "list[N]/Field", "list[=value]". A tiny memory budget fails cleanly.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_nrbf_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_nrbf_prune
//   /tmp/test_nrbf_prune tools/savelab/test/fixtures/nrbf [more .dat/.bin files...]
#include "save_formats.h"
#include "cJSON.h"
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static bool plainScalar(const cJSON* c, std::string& text) {
    char b[64];
    if (cJSON_IsNumber(c)) { snprintf(b, sizeof(b), "%g", c->valuedouble); text = b; return true; }
    if (cJSON_IsBool(c)) { text = cJSON_IsTrue(c) ? "true" : "false"; return true; }
    if (cJSON_IsString(c) && c->valuestring && c->valuestring[0]) {
        text = c->valuestring;
        if (text.size() > 24 || text.find_first_of("[]=/.*") != std::string::npos) return false;
        return true;
    }
    return false;
}

// Rule paths made from the tree: member / "[*]" paths, then the selector and index forms for each list.
static void gen(const cJSON* n, const std::string& prefix, int depth, size_t cap, std::set<std::string>& out) {
    if (!n || depth > 5 || out.size() >= cap) return;
    auto join = [&](const std::string& k) { return prefix.empty() ? k : prefix + "/" + k; };
    if (cJSON_IsObject(n)) {
        for (const cJSON* c = n->child; c; c = c->next) {
            if (!c->string) continue;
            out.insert(join(c->string));
            gen(c, join(c->string), depth + 1, cap, out);
        }
    } else if (cJSON_IsArray(n) && n->child) {
        const cJSON* first = n->child;
        out.insert(prefix + "[*]");
        out.insert(prefix + "[0]");
        if (n->child->next) out.insert(prefix + "[1]");
        std::string v;
        if (cJSON_IsObject(first)) {
            int fields = 0;
            for (const cJSON* f = first->child; f && fields < 3; f = f->next) {
                if (!f->string || !plainScalar(f, v)) continue;
                fields++;
                out.insert(prefix + "[" + f->string + "=" + v + "]");   // the matched elements themselves
                int others = 0;
                for (const cJSON* g = first->child; g && others < 2; g = g->next) {
                    if (!g->string || g == f) continue;
                    others++;
                    out.insert(prefix + "[" + f->string + "=" + v + "]/" + g->string);
                    out.insert(prefix + "[0]/" + g->string);
                    out.insert(prefix + "[*]/" + g->string);
                }
            }
        } else if (plainScalar(first, v)) {
            out.insert(prefix + "[=" + v + "]");
        }
        gen(first, prefix + "[*]", depth + 1, cap, out);
        if (n->child->next) gen(n->child->next, prefix + "[1]", depth + 1, cap, out);
    }
}

static bool sameValues(NrbfDoc& a, NrbfDoc& b, const std::string& path, std::string& why) {
    std::vector<BymlValue> va, vb;
    bool oa = a.query(path, va), ob = b.query(path, vb);
    if (oa != ob) { why = "one of them could not read the path"; return false; }
    if (va.size() != vb.size()) { why = "whole tree " + std::to_string(va.size()) + " values, pruned " + std::to_string(vb.size()); return false; }
    for (size_t i = 0; i < va.size(); i++) {
        if (va[i].kind != vb[i].kind || va[i].num != vb[i].num || va[i].str != vb[i].str) {
            why = "value " + std::to_string(i) + " differs";
            return false;
        }
    }
    return true;
}

static void testFile(const std::string& file) {
    std::vector<uint8_t> raw = readFile(file);
    std::string err;
    if (raw.empty() || !isNrbf(raw.data(), raw.size())) return;
    cJSON* tree = nrbfToJson(raw.data(), raw.size(), err);
    if (!tree) { printf("  %s: not read (%s), skipped\n", file.c_str(), err.c_str()); return; }
    std::set<std::string> ps;
    gen(tree, "", 0, 250, ps);
    cJSON_Delete(tree);
    NrbfDoc full;
    std::vector<uint8_t> c0(raw);
    CHECK(full.parse(std::move(c0)), "%s: whole tree", file.c_str());
    int selectors = 0;
    for (const std::string& p : ps) if (p.find("=") != std::string::npos || p.find("[0]") != std::string::npos || p.find("[1]") != std::string::npos) selectors++;
    printf("  %s: %zu paths (%d with selectors / indexes)\n", file.c_str(), ps.size(), selectors);
    for (const std::string& p : ps) {   // one path at a time
        NrbfDoc pruned;
        pruned.keepPaths = {p};
        std::vector<uint8_t> c(raw);
        bool ok = pruned.parse(std::move(c));
        CHECK(ok, "%s: pruned read of '%s' failed: %s", file.c_str(), p.c_str(), pruned.error.c_str());
        if (!ok) continue;
        std::string why;
        CHECK(sameValues(full, pruned, p, why), "%s: path '%s': %s", file.c_str(), p.c_str(), why.c_str());
    }
    NrbfDoc all;   // all of them at once
    all.keepPaths.assign(ps.begin(), ps.end());
    std::vector<uint8_t> c1(raw);
    bool ok = all.parse(std::move(c1));
    CHECK(ok, "%s: all paths at once: %s", file.c_str(), all.error.c_str());
    if (ok)
        for (const std::string& p : ps) {
            std::string why;
            CHECK(sameValues(full, all, p, why), "%s: all paths at once, '%s': %s", file.c_str(), p.c_str(), why.c_str());
        }
    if (!ps.empty()) {   // a budget far too small: a clean error, never a crash
        std::vector<std::string> keep = {*ps.begin()};
        std::string e2;
        cJSON* t = nrbfToJson(raw.data(), raw.size(), e2, nullptr, &keep, 64);
        CHECK(t == nullptr ? e2.find("not enough memory") != std::string::npos : true, "%s: tiny budget: '%s'", file.c_str(), e2.c_str());
        if (t) cJSON_Delete(t);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: test_nrbf_prune <fixture dir or files>\n"); return 2; }
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (DIR* d = opendir(a.c_str())) {
            while (dirent* e = readdir(d)) {
                std::string n = e->d_name;
                if (n.size() > 4 && (n.compare(n.size() - 4, 4, ".dat") == 0 || n.compare(n.size() - 4, 4, ".bin") == 0)) testFile(a + "/" + n);
            }
            closedir(d);
        } else testFile(a);
    }
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
