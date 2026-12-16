// Runs the pruned readers on every save file it is given (whatever the game): the format is detected, then for paths made
// from the file's own tree the values read from a pruned tree must equal those of the whole tree. Also prints the peak
// heap of the whole tree and of the pruned one. For a folder of saves from many games.
//   g++ -std=gnu++17 -fno-exceptions -O1 -Iinclude host/tools/scan_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/scan_prune
//   find saves -type f | /tmp/scan_prune            (file names on stdin)
#include "../test/tree_prune_gen.h"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <new>

static size_t g_cur = 0, g_peak = 0;
static void* tracked(size_t n) { size_t* p = (size_t*)malloc(n + 16); if (!p) abort(); *p = n; g_cur += n; if (g_cur > g_peak) g_peak = g_cur; return (char*)p + 16; }
static void untrack(void* q) { if (!q) return; size_t* p = (size_t*)((char*)q - 16); g_cur -= *p; free(p); }
void* operator new(size_t n) { return tracked(n); }
void* operator new[](size_t n) { return tracked(n); }
void operator delete(void* p) noexcept { untrack(p); }
void operator delete[](void* p) noexcept { untrack(p); }
void operator delete(void* p, size_t) noexcept { untrack(p); }
void operator delete[](void* p, size_t) noexcept { untrack(p); }

struct Stats { int files = 0, checks = 0, fails = 0, skipped = 0; double fullKb = 0, prunedKb = 0; };
static std::map<std::string, Stats> g_stats;

typedef cJSON* (*ToJson)(const uint8_t*, size_t, std::string&, SaveFormatInfo*, const std::vector<std::string>*, size_t);

static cJSON* jsonToJson(const uint8_t* d, size_t n, std::string& e, SaveFormatInfo*, const std::vector<std::string>*, size_t) {
    size_t s = (n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) ? 3 : 0;
    while (n > s && (d[n - 1] == 0 || d[n - 1] == ' ' || d[n - 1] == '\r' || d[n - 1] == '\n' || d[n - 1] == '\t')) n--;
    cJSON* t = cJSON_ParseWithLength((const char*)d + s, n - s);
    if (!t) e = "JSON syntax error";
    return t;
}

// parseStream where the reader has one (GVAS, DELTARUNE); the other readers never get here
template <class D> static auto streamOne(D& d, const ReadAtFn& rd, size_t n, const std::string& p, int)
    -> decltype(d.parseStream(rd, (uint64_t)n, std::vector<std::string>{p}, (size_t)0)) { return d.parseStream(rd, (uint64_t)n, std::vector<std::string>{p}, (size_t)0); }
template <class D> static bool streamOne(D&, const ReadAtFn&, size_t, const std::string&, long) { return false; }

template <class Doc>
static void scanDoc(const std::string& file, const std::vector<uint8_t>& raw, const char* kind, ToJson toJson, bool streamed) {
    Stats& st = g_stats[kind];
    std::string err;
    size_t base = g_cur;
    g_peak = g_cur;
    cJSON* tree = toJson(raw.data(), raw.size(), err, nullptr, nullptr, 0);
    size_t fullPeak = g_peak - base;
    if (!tree || (!cJSON_IsObject(tree) && !cJSON_IsArray(tree))) { if (tree) cJSON_Delete(tree); st.skipped++; return; }
    std::set<std::string> ps;
    genPaths(tree, "", 0, raw.size() > (2u << 20) ? 24 : 80, ps);
    cJSON_Delete(tree);
    if (ps.empty()) { st.skipped++; return; }
    Doc full;
    std::vector<uint8_t> c0(raw);
    if (!full.parse(std::move(c0))) { st.skipped++; return; }
    st.files++;
    int fails = 0, checks = 0;
    auto one = [&](Doc& pruned, const std::string& p, const char* how) {
        std::string why;
        checks++;
        if (!sameValues(full, pruned, p, why)) {
            fails++;
            printf("  FAIL %s %s '%s': %s\n", file.c_str(), how, p.c_str(), why.c_str());
        }
    };
    ReadAtFn rd = [&raw](uint64_t off, void* buf, size_t len) {
        if (off + len > raw.size()) return false;
        memcpy(buf, raw.data() + off, len);
        return true;
    };
    for (const std::string& p : ps) {
        Doc pruned;
        pruned.keepPaths = {p};
        std::vector<uint8_t> c(raw);
        if (!pruned.parse(std::move(c))) { fails++; checks++; printf("  FAIL %s pruned read '%s': %s\n", file.c_str(), p.c_str(), pruned.error.c_str()); continue; }
        one(pruned, p, "pruned");
    }
    if (streamed) {   // the readers that read in pieces: GVAS, DELTARUNE (JSON is below)
        for (const std::string& p : ps) {
            Doc s;
            if (!streamOne(s, rd, raw.size(), p, 0)) { fails++; checks++; printf("  FAIL %s streamed read '%s': %s\n", file.c_str(), p.c_str(), s.error.c_str()); continue; }
            one(s, p, "streamed");
        }
    }
    // peak of the pruned build with a handful of paths (what a game's list reaches)
    // a game's list reads a few scalar values: the first 12 paths that reach only scalars
    std::vector<std::string> some;
    for (const std::string& p : ps) {
        std::vector<BymlValue> v;
        full.query(p, v);
        bool scalar = !v.empty() && v.size() <= 8;
        for (const BymlValue& x : v) if (x.kind == BymlValue::Container) scalar = false;
        if (scalar) some.push_back(p);
        if (some.size() >= 12) break;
    }
    base = g_cur;
    g_peak = g_cur;
    if (!some.empty()) { std::string e3; cJSON* t = toJson(raw.data(), raw.size(), e3, nullptr, &some, 0); if (t) cJSON_Delete(t); }
    size_t prunedPeak = g_peak - base;
    st.checks += checks;
    st.fails += fails;
    st.fullKb += fullPeak / 1024.0;
    st.prunedKb += prunedPeak / 1024.0;
    printf("%-7s %9zu bytes  %3zu paths  %s  whole tree %7zu KB  pruned(<=12 scalar paths) %7zu KB  %s\n", kind, raw.size(), ps.size(), fails ? "FAILED" : "ok    ",
           fullPeak >> 10, prunedPeak >> 10, file.c_str());
}

template <>
void scanDoc<JsonDoc>(const std::string& file, const std::vector<uint8_t>& raw, const char* kind, ToJson toJson, bool) {
    Stats& st = g_stats[kind];
    std::string err;
    size_t base = g_cur;
    g_peak = g_cur;
    cJSON* tree = toJson(raw.data(), raw.size(), err, nullptr, nullptr, 0);
    size_t fullPeak = g_peak - base;
    if (!tree || (!cJSON_IsObject(tree) && !cJSON_IsArray(tree))) { if (tree) cJSON_Delete(tree); st.skipped++; return; }
    std::set<std::string> ps;
    genPaths(tree, "", 0, raw.size() > (2u << 20) ? 24 : 80, ps);
    cJSON_Delete(tree);
    if (ps.empty()) { st.skipped++; return; }
    JsonDoc full;
    std::vector<uint8_t> c0(raw);
    if (!full.parse(std::move(c0))) { st.skipped++; return; }
    st.files++;
    int fails = 0, checks = 0;
    ReadAtFn rd = [&raw](uint64_t off, void* buf, size_t len) {
        if (off + len > raw.size()) return false;
        memcpy(buf, raw.data() + off, len);
        return true;
    };
    for (const std::string& p : ps) {   // JSON is read in pieces (existing pruning, with the refined selectors NOT used: default mode)
        JsonDoc s;
        checks++;
        if (!s.parseStream(rd, raw.size(), {p}, 0)) { fails++; printf("  FAIL %s streamed read '%s': %s\n", file.c_str(), p.c_str(), s.error.c_str()); continue; }
        std::string why;
        if (!sameValues(full, s, p, why)) { fails++; printf("  FAIL %s streamed '%s': %s\n", file.c_str(), p.c_str(), why.c_str()); }
    }
    std::vector<std::string> some;
    for (const std::string& p : ps) {
        std::vector<BymlValue> v;
        full.query(p, v);
        bool scalar = !v.empty() && v.size() <= 8;
        for (const BymlValue& x : v) if (x.kind == BymlValue::Container) scalar = false;
        if (scalar) some.push_back(p);
        if (some.size() >= 12) break;
    }
    if (getenv("SP_VERBOSE")) for (const std::string& q : some) { printf("      path: %s", q.c_str()); putchar(10); }
    base = g_cur;
    g_peak = g_cur;
    if (!some.empty()) { JsonDoc d; d.parseStream(rd, raw.size(), some, 0); }
    size_t prunedPeak = g_peak - base;
    st.checks += checks;
    st.fails += fails;
    st.fullKb += fullPeak / 1024.0;
    st.prunedKb += prunedPeak / 1024.0;
    printf("%-7s %9zu bytes  %3zu paths  %s  whole tree %7zu KB  pruned(<=12 scalar paths) %7zu KB  %s\n", kind, raw.size(), ps.size(), fails ? "FAILED" : "ok    ",
           fullPeak >> 10, prunedPeak >> 10, file.c_str());
}

static bool looksJson(const std::vector<uint8_t>& r) {
    size_t s = (r.size() >= 3 && r[0] == 0xEF && r[1] == 0xBB && r[2] == 0xBF) ? 3 : 0;
    while (s < r.size() && (r[s] == ' ' || r[s] == '\t' || r[s] == '\r' || r[s] == '\n')) s++;
    return s < r.size() && (r[s] == '{' || r[s] == '[');
}

int main() {
    cJSON_Hooks hooks = {tracked, untrack};
    cJSON_InitHooks(&hooks);
    std::string file;
    while (std::getline(std::cin, file)) {
        std::vector<uint8_t> raw = readFileBytes(file);
        if (raw.size() < 16 || raw.size() > (40u << 20)) continue;
        if (isGvas(raw.data(), raw.size())) scanDoc<GvasDoc>(file, raw, "gvas", gvasToJson, true);
        else if (isDeltarune(raw.data(), raw.size())) scanDoc<DeltaruneDoc>(file, raw, "deltarune", deltaruneToJson, true);
        else if (isDrifter(raw.data(), raw.size())) scanDoc<DrifterDoc>(file, raw, "drifter", drifterToJson, false);
        else if (isNrbf(raw.data(), raw.size())) scanDoc<NrbfDoc>(file, raw, "nrbf", nrbfToJson, false);
        else if (isXmlDoc(raw.data(), raw.size())) scanDoc<XmlDoc>(file, raw, "xml", xmlToJson, false);
        else if (isLuaTable(raw.data(), raw.size())) scanDoc<LuaDoc>(file, raw, "lua", luaToJson, false);
        else if (looksJson(raw)) scanDoc<JsonDoc>(file, raw, "json", jsonToJson, false);
    }
    int fails = 0;
    printf("\n== summary by format ==\n");
    for (auto& kv : g_stats) {
        const Stats& s = kv.second;
        printf("%-9s %4d files (%d skipped: not readable / empty)  %7d comparisons  %d FAILED   avg peak: whole tree %8.0f KB -> pruned %8.0f KB\n", kv.first.c_str(),
               s.files, s.skipped, s.checks, s.fails, s.files ? s.fullKb / s.files : 0, s.files ? s.prunedKb / s.files : 0);
        fails += s.fails;
    }
    return fails ? 1 : 0;
}
