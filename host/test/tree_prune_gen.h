// Shared by the pruned-build tests (test_nrbf_prune, test_gvas_prune): rule paths made from a fixture's own tree, and a
// comparison of what a path reads from a whole tree and from a pruned one.
#pragma once
#include "save_formats.h"
#include "cJSON.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

inline std::vector<uint8_t> readFileBytes(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

inline bool plainScalar(const cJSON* c, std::string& text) {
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
inline void genPaths(const cJSON* n, const std::string& prefix, int depth, size_t cap, std::set<std::string>& out) {
    if (!n || depth > 5 || out.size() >= cap) return;
    auto join = [&](const std::string& k) { return prefix.empty() ? k : prefix + "/" + k; };
    if (cJSON_IsObject(n)) {
        for (const cJSON* c = n->child; c; c = c->next) {
            if (!c->string) continue;
            out.insert(join(c->string));
            genPaths(c, join(c->string), depth + 1, cap, out);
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
        genPaths(first, prefix + "[*]", depth + 1, cap, out);
        if (n->child->next) genPaths(n->child->next, prefix + "[1]", depth + 1, cap, out);
    }
}

// What the path reads from both documents: the same values, in the same order.
template <class Doc>
inline bool sameValues(Doc& a, Doc& b, const std::string& path, std::string& why) {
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
