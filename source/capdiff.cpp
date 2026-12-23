// "What changed" between two save captures (capdiff.h): every save file through the app's tree readers, flattened
// into rule paths and compared; files without a reader compared word by word.
#include "capdiff.h"
#include "captures.h"
#include "platform.h"
#include "save_formats.h"
#include "cJSON.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

static const size_t TREE_MAX_FILE = 32u << 20;     // bigger files are compared as binary only
static const size_t BINARY_MAX_FILE = 64u << 20;   // bigger files are not compared at all
static const size_t BINARY_MAX_CHANGES = 4000;     // per file, before ranking
static const int DEPTH_MAX = 64;

static std::string numText(double v) {
    char b[40];
    if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 1e15) snprintf(b, sizeof(b), "%lld", (long long)v);
    else snprintf(b, sizeof(b), "%.6g", v);
    return b;
}

std::string DiffLeaf::text() const {
    switch (type) {
    case Null: return "null";
    case Bool: return num ? "true" : "false";
    case Num: return numText(num);
    case Str: return "\"" + (str.size() > 80 ? str.substr(0, 77) + "..." : str) + "\"";
    case Member: return "(in list)";
    }
    return "";
}

// ---------------------------------------------------------------- tree readers
// Same order as the compatibility scan's deepTreeFormat (scan.cpp): the most specific signatures first.
static cJSON* parseTree(const std::vector<uint8_t>& data, std::string& format, std::string& err) {
    const uint8_t* p = data.data();
    size_t n = data.size();
    cJSON* t = nullptr;
    if (isDrifter(p, n) && (t = drifterToJson(p, n, err))) { format = "drifter"; return t; }
    if (isFez(p, n) && (t = fezToJson(p, n, err))) { format = "fez"; return t; }
    if (isMhrise(p, n) && (t = mhriseToJson(p, n, err))) { format = "mhrise"; return t; }
    if (isDeltarune(p, n) && (t = deltaruneToJson(p, n, err))) { format = "deltarune"; return t; }
    if (isSgb(p, n) && (t = sgbToJson(p, n, err))) { format = "sgb"; return t; }
    if (isGvas(p, n) && (t = gvasToJson(p, n, err))) { format = "gvas"; return t; }
    if (isNrbf(p, n) && (t = nrbfToJson(p, n, err))) { format = "nrbf"; return t; }
    if (isRpgMaker(p, n) && (t = rpgMakerToJson(p, n, err))) { format = "rpgmaker"; return t; }
    size_t s = 0, e = n;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) s = 3;
    while (s < e && (p[s] == ' ' || p[s] == '\t' || p[s] == '\r' || p[s] == '\n')) s++;
    while (e > s && (p[e - 1] == 0 || p[e - 1] == ' ' || p[e - 1] == '\t' || p[e - 1] == '\r' || p[e - 1] == '\n')) e--;
    if (s < e && (p[s] == '{' || p[s] == '[')) {
        if ((t = cJSON_ParseWithLength((const char*)p + s, e - s))) { format = "json"; return t; }
    }
    if (isXmlDoc(p, n) && (t = xmlToJson(p, n, err))) { format = "xml"; return t; }
    if (isGameMaker(p, n) && (t = gameMakerToJson(p, n, err))) { format = "gamemaker"; return t; }
    std::string luaErr;   // plain Lua table text, or raw DEFLATE of one (Balatro .jkr): its error only matters if it was one
    if ((t = luaToJson(p, n, luaErr))) { format = "lua"; return t; }
    return nullptr;
}

// ---------------------------------------------------------------- flattening
namespace {
struct Flattener {
    std::map<std::string, DiffLeaf>& out;
    size_t maxLeaves;
    bool full = false;

    static bool plainSelector(const std::string& v) {
        if (v.empty() || v.size() > 120) return false;
        for (char c : v) if (c == '/' || c == '[' || c == ']' || c == '\n') return false;
        return true;
    }
    static bool scalar(const cJSON* n) { return cJSON_IsString(n) || cJSON_IsNumber(n) || cJSON_IsBool(n); }
    static std::string scalarText(const cJSON* n) {
        if (cJSON_IsString(n)) return n->valuestring ? n->valuestring : "";
        if (cJSON_IsBool(n)) return cJSON_IsTrue(n) ? "true" : "false";
        return numText(n->valuedouble);
    }
    // A field that names every element of a list of objects: one of the usual key names, then any short text field,
    // whose values are plain and all different.
    static std::string keyField(const cJSON* list) {
        const cJSON* first = list->child;
        if (!first || !cJSON_IsObject(first)) return "";
        for (const cJSON* e = first; e; e = e->next) if (!cJSON_IsObject(e)) return "";
        std::vector<std::string> names = {"Key", "key", "Id", "id", "ID", "Name", "name", "m_Key", "m_Id", "m_Name", "uid", "UniqueId"};
        for (const cJSON* f = first->child; f; f = f->next)
            if (f->string && cJSON_IsString(f) && std::find(names.begin(), names.end(), f->string) == names.end()) names.push_back(f->string);
        for (const std::string& k : names) {
            std::vector<std::string> seen;
            bool ok = true;
            for (const cJSON* e = list->child; e && ok; e = e->next) {
                const cJSON* v = cJSON_GetObjectItemCaseSensitive(e, k.c_str());
                if (!v || !(cJSON_IsString(v) || cJSON_IsNumber(v))) { ok = false; break; }
                std::string t = scalarText(v);
                if (!plainSelector(t)) ok = false;
                else seen.push_back(t);
            }
            if (!ok || seen.size() < 2) continue;
            std::sort(seen.begin(), seen.end());
            if (std::adjacent_find(seen.begin(), seen.end()) == seen.end()) return k;
        }
        return "";
    }

    void put(const std::string& path, const DiffLeaf& l) {
        if (out.size() >= maxLeaves) { full = true; return; }
        out[path] = l;
    }

    void walk(const cJSON* n, const std::string& path, int depth) {
        if (full) return;
        if (depth > DEPTH_MAX) return;
        DiffLeaf l;
        if (cJSON_IsObject(n)) {
            for (const cJSON* c = n->child; c; c = c->next)
                walk(c, path.empty() ? std::string(c->string ? c->string : "") : path + "/" + (c->string ? c->string : ""), depth + 1);
            return;
        }
        if (cJSON_IsArray(n)) {
            bool strings = n->child != nullptr;
            for (const cJSON* c = n->child; c && strings; c = c->next) if (!cJSON_IsString(c) || !plainSelector(c->valuestring)) strings = false;
            if (strings) {   // a set of names: "is X in the list" is what a rule asks
                l.type = DiffLeaf::Member;
                l.num = 1;
                for (const cJSON* c = n->child; c; c = c->next) put(path + "[=" + c->valuestring + "]", l);
                return;
            }
            std::string k = keyField(n);
            int i = 0;
            for (const cJSON* c = n->child; c; c = c->next, i++) {
                std::string sel = k.empty() ? "[" + std::to_string(i) + "]"
                                            : "[" + k + "=" + scalarText(cJSON_GetObjectItemCaseSensitive(c, k.c_str())) + "]";
                walk(c, path + sel, depth + 1);
            }
            return;
        }
        if (cJSON_IsBool(n)) { l.type = DiffLeaf::Bool; l.num = cJSON_IsTrue(n) ? 1 : 0; }
        else if (cJSON_IsNumber(n)) { l.type = DiffLeaf::Num; l.num = n->valuedouble; }
        else if (cJSON_IsString(n)) { l.type = DiffLeaf::Str; l.str = n->valuestring ? n->valuestring : ""; }
        put(path, l);
    }
};
}   // namespace

bool flattenSave(const std::vector<uint8_t>& data, std::map<std::string, DiffLeaf>& out, std::string& format,
                 std::string& error, size_t maxLeaves) {
    format.clear();
    error.clear();
    if (data.empty() || data.size() > TREE_MAX_FILE) return false;
    cJSON* t = parseTree(data, format, error);
    if (!t) return false;
    Flattener f{out, maxLeaves};
    f.walk(t, "", 0);
    cJSON_Delete(t);
    if (f.full) error = "only the first " + std::to_string(maxLeaves) + " values were compared";
    return true;
}

// ---------------------------------------------------------------- ranking
static bool isInt(double v) { return std::isfinite(v) && v == std::floor(v); }

static int scoreOf(const DiffChange& c, const DiffLeaf* a, const DiffLeaf* b) {
    if (c.kind == DiffChange::Added) {
        if (b->type == DiffLeaf::Member) return 100;
        if (b->type == DiffLeaf::Bool) return b->num ? 85 : 15;
        if (b->type == DiffLeaf::Num) return b->num == 0 ? 15 : (isInt(b->num) && b->num > 0 && b->num < 1000000 ? 70 : 35);
        if (b->type == DiffLeaf::Str) return 25;
        return 10;
    }
    if (c.kind == DiffChange::Removed) return a->type == DiffLeaf::Member ? 35 : 10;
    if (a->type == DiffLeaf::Bool && b->type == DiffLeaf::Bool) return b->num ? 90 : 35;
    if (a->type == DiffLeaf::Num && b->type == DiffLeaf::Num) {
        if (!isInt(a->num) || !isInt(b->num)) return b->num > a->num ? 12 : 8;   // timers, positions, ratios
        double d = b->num - a->num;
        if (d <= 0) return 30;
        if (a->num == 0 && b->num == 1) return 88;   // 0 -> 1: a flag stored as a number
        return d <= 10 ? 80 : d <= 1000 ? 65 : 45;
    }
    if (a->type == DiffLeaf::Str && b->type == DiffLeaf::Str) return 30;
    return 20;
}

static void addTreeChanges(const std::string& file, const std::map<std::string, DiffLeaf>& A, const std::map<std::string, DiffLeaf>& B,
                           std::vector<DiffChange>& out) {
    auto ia = A.begin(), ib = B.begin();
    while (ia != A.end() || ib != B.end()) {
        DiffChange c;
        c.file = file;
        const DiffLeaf *a = nullptr, *b = nullptr;
        if (ib == B.end() || (ia != A.end() && ia->first < ib->first)) { a = &ia->second; c.path = ia->first; c.kind = DiffChange::Removed; ++ia; }
        else if (ia == A.end() || ib->first < ia->first) { b = &ib->second; c.path = ib->first; c.kind = DiffChange::Added; ++ib; }
        else {
            a = &ia->second; b = &ib->second; c.path = ia->first; ++ia; ++ib;
            if (a->type == b->type && a->num == b->num && a->str == b->str) continue;
            c.kind = DiffChange::Changed;
        }
        if (a) { c.before = a->text(); c.oldNum = a->num; }
        if (b) { c.after = b->text(); c.newNum = b->num; }
        c.numeric = (!a || a->type == DiffLeaf::Num || a->type == DiffLeaf::Bool) && (!b || b->type == DiffLeaf::Num || b->type == DiffLeaf::Bool);
        c.score = scoreOf(c, a, b);
        out.push_back(c);
    }
}

static void addBinaryChanges(const std::string& file, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b,
                             std::vector<DiffChange>& out, std::vector<DiffFileNote>& notes) {
    if (a.size() != b.size()) {
        notes.push_back({file, "size " + std::to_string(a.size()) + " -> " + std::to_string(b.size())});
        return;
    }
    size_t changedBytes = 0;
    for (size_t i = 0; i < a.size(); i++) if (a[i] != b[i]) changedBytes++;
    if (!changedBytes) return;
    // Most of the file changed: encrypted or compressed, word values would mean nothing.
    if (a.size() >= 256 && changedBytes * 4 > a.size()) {
        notes.push_back({file, std::to_string(changedBytes) + " of " + std::to_string(a.size()) + " bytes changed (encrypted or compressed?)"});
        return;
    }
    size_t found = 0;
    for (size_t w = 0; w < a.size(); w += 4) {
        size_t end = std::min(a.size(), w + 4), lo = end, hi = w;
        for (size_t i = w; i < end; i++) if (a[i] != b[i]) { if (lo == end) lo = i; hi = i; }
        if (lo == end) continue;
        size_t off, sz;
        if (lo == hi) { off = lo; sz = 1; }
        else if (lo / 2 == hi / 2) { off = lo & ~(size_t)1; sz = 2; }
        else { off = w; sz = end - w; }
        if (off + sz > a.size()) sz = a.size() - off;
        uint64_t va = 0, vb = 0;
        for (size_t i = 0; i < sz; i++) { va |= (uint64_t)a[off + i] << (8 * i); vb |= (uint64_t)b[off + i] << (8 * i); }
        DiffChange c;
        c.file = file;
        c.binary = true;
        char p[48];
        snprintf(p, sizeof(p), "0x%zX (u%zu)", off, sz * 8);
        c.path = p;
        c.numeric = true;
        c.oldNum = (double)va;
        c.newNum = (double)vb;
        c.before = numText(c.oldNum);
        c.after = numText(c.newNum);
        double d = c.newNum - c.oldNum;
        c.score = (va == 0 && vb == 1) ? 60 : (d > 0 && d <= 10 && va < 100000) ? 50 : (d > 0 && d <= 1000) ? 30 : 15;
        out.push_back(c);
        if (++found >= BINARY_MAX_CHANGES) {
            notes.push_back({file, "only the first " + std::to_string(BINARY_MAX_CHANGES) + " changed words are listed"});
            break;
        }
    }
}

// One file of both captures (either may be missing).
static void diffOne(const std::string& file, const std::vector<uint8_t>* a, const std::vector<uint8_t>* b, DiffResult& r,
                    std::vector<DiffChange>& all) {
    if (!a || !b) { r.notes.push_back({file, a ? "removed" : "added"}); }
    if ((a && a->size() > BINARY_MAX_FILE) || (b && b->size() > BINARY_MAX_FILE)) { r.notes.push_back({file, "too big to compare"}); return; }
    std::map<std::string, DiffLeaf> A, B;
    std::string fa, fb, ea, eb;
    bool ta = a && flattenSave(*a, A, fa, ea), tb = b && flattenSave(*b, B, fb, eb);
    if ((ta || !a) && (tb || !b) && (fa.empty() || fb.empty() || fa == fb)) {
        r.formats[file] = fa.empty() ? fb : fa;
        if (!ea.empty() || !eb.empty()) r.notes.push_back({file, ea.empty() ? eb : ea});
        addTreeChanges(file, A, B, all);
        return;
    }
    if (!a || !b) { r.formats[file] = "binary"; return; }   // a new binary file: nothing to compare it with
    r.formats[file] = "binary";
    addBinaryChanges(file, *a, *b, all, r.notes);
}

static void rank(DiffResult& r, std::vector<DiffChange>& all, size_t maxChanges, const std::set<std::string>* noisy) {
    if (noisy)
        for (DiffChange& c : all)
            if (noisy->count(c.file + "|" + c.path)) c.noisy = true;
    std::stable_sort(all.begin(), all.end(), [](const DiffChange& x, const DiffChange& y) {   // noisy paths last
        if (x.noisy != y.noisy) return y.noisy;
        if (x.score != y.score) return x.score > y.score;
        if (x.file != y.file) return x.file < y.file;
        return x.path < y.path;
    });
    r.total = (int)all.size();
    if (all.size() > maxChanges) all.resize(maxChanges);
    r.changes = std::move(all);
}

DiffResult diffSaveFiles(const std::map<std::string, std::vector<uint8_t>>& before, const std::map<std::string, std::vector<uint8_t>>& after,
                         size_t maxChanges, const std::set<std::string>* noisy) {
    DiffResult r;
    std::vector<DiffChange> all;
    std::set<std::string> files;
    for (const auto& f : before) files.insert(f.first);
    for (const auto& f : after) files.insert(f.first);
    for (const std::string& f : files) {
        auto ia = before.find(f), ib = after.find(f);
        diffOne(f, ia == before.end() ? nullptr : &ia->second, ib == after.end() ? nullptr : &ib->second, r, all);
    }
    rank(r, all, maxChanges, noisy);
    return r;
}

// ---------------------------------------------------------------- captures on the SD card
static void walkFiles(const std::string& root, const std::string& rel, std::vector<std::string>& out, int depth) {
    if (depth > 16) return;
    for (const std::string& n : listDir(rel.empty() ? root : root + "/" + rel)) {
        if (n == "." || n == "..") continue;
        std::string r = rel.empty() ? n : rel + "/" + n;
        struct stat st;
        if (stat((root + "/" + r).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) walkFiles(root, r, out, depth + 1);
        else out.push_back(r);
    }
}

static std::string captureDir(const std::string& dataDir, uint64_t tid, const std::string& stamp) {
    char h[20];
    snprintf(h, sizeof(h), "%016llX", (unsigned long long)tid);
    return capturesDir(dataDir) + "/" + h + "/" + stamp;
}

// File by file: only two files are in memory at a time, whatever the save's size.
static bool diffDirs(const std::string& da, const std::string& db, DiffResult& r, std::vector<DiffChange>& all) {
    std::vector<std::string> fa, fb;
    walkFiles(da, "", fa, 0);
    walkFiles(db, "", fb, 0);
    if (fa.empty() && fb.empty()) return false;
    std::set<std::string> files(fa.begin(), fa.end());
    std::set<std::string> inA(fa.begin(), fa.end()), inB(fb.begin(), fb.end());
    files.insert(fb.begin(), fb.end());
    for (const std::string& f : files) {
        std::vector<uint8_t> a, b;
        bool ha = inA.count(f) && readFile(da + "/" + f, a), hb = inB.count(f) && readFile(db + "/" + f, b);
        if (!ha && !hb) continue;
        diffOne(f, ha ? &a : nullptr, hb ? &b : nullptr, r, all);
    }
    return true;
}

DiffResult diffCaptures(const std::string& dataDir, uint64_t tid, const std::string& stampBefore, const std::string& stampAfter,
                        const std::string& stampEarlier, size_t maxChanges) {
    DiffResult r;
    std::set<std::string> noisy;
    if (!stampEarlier.empty()) {
        DiffResult e;
        std::vector<DiffChange> prev;
        if (diffDirs(captureDir(dataDir, tid, stampEarlier), captureDir(dataDir, tid, stampBefore), e, prev))
            for (const DiffChange& c : prev) noisy.insert(c.file + "|" + c.path);
    }
    std::vector<DiffChange> all;
    if (!diffDirs(captureDir(dataDir, tid, stampBefore), captureDir(dataDir, tid, stampAfter), r, all)) {
        r.error = "the captures could not be read";
        return r;
    }
    rank(r, all, maxChanges, noisy.empty() ? nullptr : &noisy);
    return r;
}

// ---------------------------------------------------------------- rule suggestion
std::string diffRuleJson(const DiffChange& c, bool withFile) {
    if (c.kind == DiffChange::Removed) return "";
    if (!c.numeric && c.after != "(in list)") return "";
    bool member = c.after == "(in list)";
    if (!member && (c.newNum <= 0 || (c.kind == DiffChange::Changed && c.newNum <= c.oldNum) || !isInt(c.newNum))) return "";
    cJSON* r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "type", member ? "count" : "flag");
    if (c.binary) {
        // "0x1A2C (u16)" -> offset + size, for the binary_le reader
        std::string off = c.path.substr(0, c.path.find(' '));
        int bits = atoi(c.path.c_str() + c.path.find('u') + 1);
        cJSON_AddStringToObject(r, "offset", off.c_str());
        cJSON_AddNumberToObject(r, "size", bits / 8);
    } else {
        cJSON_AddStringToObject(r, "path", c.path.c_str());
    }
    cJSON_AddNumberToObject(r, "target", member ? 1 : c.newNum);
    if (withFile) cJSON_AddStringToObject(r, "file", c.file.c_str());
    char* s = cJSON_PrintUnformatted(r);
    std::string out = s ? s : "";
    cJSON_free(s);
    cJSON_Delete(r);
    return out;
}
