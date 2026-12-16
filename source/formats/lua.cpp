// TrophyNX save readers: LOVE / Lua table saves (Balatro .jkr).
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

namespace {
struct LuaParser {
    const char* base;
    const char* p;
    const char* end;
    std::string err;
    int depth = 0;
    void ws() { for (;;) { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; if (p + 1 < end && p[0] == '-' && p[1] == '-') { while (p < end && *p != '\n') p++; } else break; } }
    bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at byte " + std::to_string((long)(p - base)); return false; }
    bool word(const char* w) { size_t n = strlen(w); if ((size_t)(end - p) >= n && !strncmp(p, w, n) && (p + n == end || !(isalnum((unsigned char)p[n]) || p[n] == '_'))) { p += n; return true; } return false; }
    bool str(std::string& out) {
        char q = *p++;
        while (p < end && *p != q) {
            if (*p == '\\' && p + 1 < end) {
                p++;
                switch (*p) {
                    case 'n': out += '\n'; p++; break;
                    case 't': out += '\t'; p++; break;
                    case 'r': out += '\r'; p++; break;
                    case 'a': out += '\a'; p++; break;
                    case 'b': out += '\b'; p++; break;
                    case 'f': out += '\f'; p++; break;
                    case 'v': out += '\v'; p++; break;
                    case '\n': out += '\n'; p++; break;
                    default:
                        if (isdigit((unsigned char)*p)) { int v = 0, k = 0; while (k < 3 && p < end && isdigit((unsigned char)*p)) { v = v * 10 + (*p - '0'); p++; k++; } out += (char)v; }
                        else { out += *p; p++; }
                }
            } else out += *p++;
        }
        if (p >= end) return fail("unterminated string");
        p++;
        return true;
    }
    bool number(double& v) {
        char* e = nullptr;
        std::string tmp(p, std::min<size_t>(64, (size_t)(end - p)));
        v = strtod(tmp.c_str(), &e);
        if (e == tmp.c_str()) return false;
        p += e - tmp.c_str();
        return true;
    }
    // Pruned build (live module): `trie` set = only the values the rule paths reach are built, the others are read and
    // dropped. Without a trie every place is "full": the whole tree, as before.
    const PathTrie* trie = nullptr;
    size_t memBudget = 0, used = 0;
    static PathSet fullSet() { PathSet q; q.full = true; return q; }
    PathSet kid(const PathSet& ps, const std::string& key) const { return trie ? childOf(*trie, ps, key) : fullSet(); }
    PathSet elem(const PathSet& ps, long i) const { return trie ? elemOf(*trie, ps, i) : fullSet(); }
    bool keeps(const PathSet& ps, long i) const { return trie && keepsPlace(*trie, ps, i); }
    bool charge(size_t n) {
        if (!memBudget) return true;
        used += n + sizeof(cJSON) + 48;
        if (used > memBudget) { fail("not enough memory"); return false; }
        return true;
    }
    // *out: the built value (nullptr when `ps` is dead: the text is read and dropped). false: syntax error / no memory.
    bool value(const PathSet& ps, cJSON** out) {
        *out = nullptr;
        ws();
        if (p >= end) { fail("unexpected end"); return false; }
        const bool keep = !ps.dead();
        if (*p == '{') return table(ps, out);
        if (*p == '"' || *p == '\'') {
            std::string s;
            if (!str(s)) return false;
            if (keep) { if (!charge(s.size())) return false; *out = cJSON_CreateString(s.c_str()); }
            return true;
        }
        if (word("true")) { if (keep) { if (!charge(0)) return false; *out = cJSON_CreateTrue(); } return true; }
        if (word("false")) { if (keep) { if (!charge(0)) return false; *out = cJSON_CreateFalse(); } return true; }
        if (word("nil")) { if (keep) { if (!charge(0)) return false; *out = cJSON_CreateNull(); } return true; }
        bool neg = false;
        const char* save = p;
        if (*p == '-') { neg = true; p++; }
        double num = 0;
        bool have = false;
        if (word("inf") || word("math.huge")) { num = neg ? -1e308 : 1e308; have = true; }
        else if (word("nan")) { num = 0; have = true; }
        else if (*p == '-' || *p == '+' || *p == '.' || isdigit((unsigned char)*p)) { p = save; have = number(num); }
        if (!have) { p = save; fail("unexpected character"); return false; }
        if (keep) { if (!charge(0)) return false; *out = cJSON_CreateNumber(num); }
        return true;
    }
    bool table(const PathSet& ps, cJSON** out) {
        *out = nullptr;
        if (++depth > 64) { fail("tables nested too deeply"); return false; }
        p++;   // {
        std::vector<std::pair<std::string, cJSON*>> items;   // a value nobody needs is a nullptr here
        bool allIndex = true, inOrder = true;
        long nextIndex = 1;
        size_t nIdx = 0;   // integer keys so far: they must be 1, 2, 3... in order for a list
        auto cleanup = [&]() { for (auto& it : items) if (it.second) cJSON_Delete(it.second); };
        for (;;) {
            ws();
            if (p >= end) { fail("unterminated table"); cleanup(); return false; }
            if (*p == '}') { p++; break; }
            std::string key;
            bool keyed = false, isIndex = false;
            long idx = 0;
            if (*p == '[') {
                const char* kstart = p;
                p++; ws();
                if (*p == '"' || *p == '\'') { if (!str(key)) { cleanup(); return false; } }
                else { double v; if (!number(v)) { p = kstart; fail("bad key"); cleanup(); return false; } char b[40]; if (v == (long long)v) { snprintf(b, sizeof(b), "%lld", (long long)v); idx = (long)v; isIndex = true; } else snprintf(b, sizeof(b), "%.17g", v); key = b; }
                ws();
                if (p >= end || *p != ']') { fail("expected ]"); cleanup(); return false; }
                p++; ws();
                if (p >= end || *p != '=') { fail("expected ="); cleanup(); return false; }
                p++;
                keyed = true;
            } else if (isalpha((unsigned char)*p) || *p == '_') {
                const char* s = p;
                while (p < end && (isalnum((unsigned char)*p) || *p == '_')) p++;
                const char* after = p;
                const char* q = p;
                while (q < end && (*q == ' ' || *q == '\t')) q++;
                if (q < end && *q == '=' && !(q + 1 < end && q[1] == '=')) { key.assign(s, after - s); p = q + 1; keyed = true; }
                else p = s;   // a value such as true / nil / inf
            }
            if (!keyed) { isIndex = true; idx = nextIndex; key = std::to_string(idx); }
            // where this value sits: a member of an object, and (an integer key) element idx - 1 of a list
            PathSet place = ps.dead() ? ps : kid(ps, key);
            if (isIndex && !ps.dead()) place = unionOf(place, elem(ps, idx - 1));
            cJSON* v = nullptr;
            if (!value(place, &v)) { cleanup(); return false; }
            if (isIndex) { if (idx == nextIndex) nextIndex++; if (idx != (long)nIdx + 1) inOrder = false; nIdx++; } else allIndex = false;
            if (v || (isIndex && keeps(ps, idx - 1))) items.push_back({v ? key : std::string(), v});   // a dropped value costs nothing, unless a later [index] path counts positions
            ws();
            if (p < end && (*p == ',' || *p == ';')) p++;
        }
        depth--;
        if (ps.dead()) return true;   // read and dropped
        // keys 1..n in order -> list
        bool list = allIndex && inOrder;
        if (!charge(0)) { cleanup(); return false; }
        cJSON* t = list ? cJSON_CreateArray() : cJSON_CreateObject();
        for (auto& it : items) {
            if (!it.second) { if (list) cJSON_AddItemToArray(t, cJSON_CreateNull()); continue; }   // keeps its place for [index] paths
            if (list) cJSON_AddItemToArray(t, it.second);
            else cJSON_AddItemToObject(t, it.first.c_str(), it.second);
        }
        *out = t;
        return true;
    }
};
}  // namespace

bool isLuaTable(const uint8_t* d, size_t n) {
    size_t s = 0;
    if (n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) s = 3;
    while (s < n && (d[s] == ' ' || d[s] == '\t' || d[s] == '\r' || d[s] == '\n')) s++;
    return n - s > 8 && !memcmp(d + s, "return", 6) && (d[s + 6] == ' ' || d[s + 6] == '{' || d[s + 6] == '\n' || d[s + 6] == '\r' || d[s + 6] == '\t');
}

cJSON* luaToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info,
                 const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    std::vector<uint8_t> raw;
    if (!isLuaTable(data, size)) {   // Balatro: raw DEFLATE
        if (!inflateRaw(data, size, raw, 64u << 20) || !isLuaTable(raw.data(), raw.size())) { error = "not a Lua table (plain or raw-DEFLATE compressed)"; return nullptr; }
        data = raw.data();
        size = raw.size();
    }
    LuaParser lp;
    PathTrie trie;
    PathSet root = LuaParser::fullSet();
    if (keepPaths && !keepPaths->empty()) {
        if (!trie.build(*keepPaths, true)) { error = "unusable rule path"; return nullptr; }   // refined: selectors keep only what they read
        lp.trie = &trie;
        lp.memBudget = memoryBudget;
        root = trieRoot(trie);
    }
    lp.base = lp.p = (const char*)data;
    lp.end = lp.p + size;
    lp.ws();
    lp.p += 6;   // return
    lp.ws();
    if (lp.p >= lp.end || *lp.p != '{') { error = "expected { after return"; return nullptr; }
    cJSON* t = nullptr;
    if (!lp.table(root, &t) || !t) { error = "Lua table syntax: " + lp.err; return nullptr; }
    if (info) info->summary = "Lua table, " + std::to_string(cJSON_GetArraySize(t)) + " top-level entries";
    return t;
}

bool LuaDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = luaToJson(data.data(), data.size(), error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    if (!t) return false;
    adopt(t, false);
    return true;
}
