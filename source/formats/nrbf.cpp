// TrophyNX save readers: .NET BinaryFormatter (NRBF) streams.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

namespace {

// =========================================================================== NRBF
struct NVal {
    enum K { Null, Bool, Num, Str, Ref, Nulls, End } k = Null;
    double d = 0;
    std::string s;
    int32_t id = 0;   // Ref: object id, Nulls: count
};
struct NObj {
    enum K { String, Array, Class, Bytes } k = Class;
    std::string s;             // String value / class name
    std::vector<std::string> names;
    std::vector<NVal> vals;    // Array elements / class member values
    const uint8_t* bytes = nullptr;   // byte[] as it is in the input (not copied: the input outlives the parse);
    size_t nbytes = 0;                // an Odin save inside becomes its tree
};
struct NMeta {
    std::string name;
    std::vector<std::string> names;
    bool typed = false;
    std::vector<uint8_t> bt, extra;
};

struct Nrbf {
    Reader r;
    std::unordered_map<int32_t, NObj> objs;
    std::unordered_map<int32_t, NMeta> metas;
    long budget = 2000000;
    Nrbf(const uint8_t* d, size_t n) : r(d, n) {}
    // Pruned build (live module, small heap): `trie` set = only the values the rule paths reach are built (also inside
    // Odin data and JSON text held in byte[] values). `memBudget` > 0: "not enough memory" instead of going past it.
    // Without a trie every place is "full": the whole tree, as before.
    const PathTrie* trie = nullptr;
    size_t memBudget = 0, used = 0;
    static PathSet fullSet() { PathSet p; p.full = true; return p; }
    PathSet kid(const PathSet& ps, const std::string& key) const { return trie ? childOf(*trie, ps, key) : fullSet(); }
    PathSet elem(const PathSet& ps, long i) const { return trie ? elemOf(*trie, ps, i) : fullSet(); }
    bool keeps(const PathSet& ps, long i) const { return trie && keepsPlace(*trie, ps, i); }
    bool uniform(const PathSet& ps) const { return !trie || uniformElems(*trie, ps); }
    bool charge(size_t n) {   // bytes the kept data takes: records while parsing, nodes while building
        if (!memBudget) return true;
        used += n;
        if (used > memBudget) { if (!r.bad) r.fail("not enough memory"); return false; }
        return true;
    }
    void store(int32_t id, NObj&& o) {   // the elements / members were charged one by one
        if (memBudget) {
            size_t n = sizeof(NObj) + 96 + o.s.size();
            for (const std::string& nm : o.names) n += sizeof(std::string) + nm.size();
            charge(n);
        }
        objs[id] = std::move(o);
    }

    std::string lps() {
        uint32_t len = 0;
        int shift = 0;
        uint8_t b;
        do {
            if (shift > 28) { r.fail("invalid string length"); return ""; }
            b = r.u8();
            if (r.bad) return "";
            len |= (uint32_t)(b & 0x7F) << shift;
            shift += 7;
        } while (b & 0x80);
        if (len > MAX_STR) { r.fail("string too long"); return ""; }
        if (!r.need(len)) return "";
        std::string s((const char*)r.b + r.o, len);
        r.o += len;
        return cutNul(s);
    }
    NVal numv(double d) { NVal v; if (std::isfinite(d)) { v.k = NVal::Num; v.d = d; } return v; }
    NVal strv(const std::string& s) { NVal v; v.k = NVal::Str; v.s = s; return v; }
    NVal prim(uint8_t t) {
        switch (t) {
            case 1: { NVal v; v.k = NVal::Bool; v.d = r.u8() != 0; return v; }
            case 2: return numv(r.u8());
            case 3: {
                if (!r.need(1)) return NVal();
                uint8_t c = r.b[r.o];
                size_t k = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
                if (!r.need(k)) return NVal();
                std::string s((const char*)r.b + r.o, k);
                r.o += k;
                return strv(cutNul(s));
            }
            case 5: {
                std::string s = lps();
                char* e = nullptr;
                double d = strtod(s.c_str(), &e);
                return e != s.c_str() && std::isfinite(d) ? numv(d) : strv(s);
            }
            case 6: return numv(r.f64());
            case 7: return numv(r.i16());
            case 8: return numv(r.i32());
            case 9: case 12: return numv(r.i64());
            case 10: return numv(r.i8());
            case 11: return numv(r.f32());
            case 13: { uint32_t lo = r.u32(), hi = r.u32() & 0x3FFFFFFF; return numv(hi * 4294967296.0 + lo); }
            case 14: return numv(r.u16());
            case 15: return numv(r.u32());
            case 16: return numv(r.u64());
            case 17: return NVal();
            case 18: return strv(lps());
        }
        r.fail("unknown primitive type");
        return NVal();
    }
    NVal ref(int32_t id) { NVal v; v.k = NVal::Ref; v.id = id; return v; }
    uint8_t extraFor(uint8_t bt) {
        if (bt == 0 || bt == 7) return r.u8();
        if (bt == 3) lps();
        else if (bt == 4) { lps(); r.i32(); }
        return 0;
    }
    void members(const NMeta& m, std::vector<NVal>& vals) {
        for (size_t i = 0; i < m.names.size() && !r.bad; i++) {
            if (!charge(sizeof(NVal))) return;
            if (m.typed && m.bt[i] == 0) vals.push_back(prim(m.extra[i]));
            else {
                NVal v = record();
                if (v.k == NVal::Nulls) { r.fail("multiple nulls in a class"); return; }
                if (v.s.size() > 15) charge(v.s.size());
                vals.push_back(v);
            }
        }
    }
    void elements(size_t n, int prim_t, std::vector<NVal>& out) {
        while (out.size() < n && !r.bad) {
            if (--budget < 0) { r.fail("document too large"); return; }
            if (!charge(sizeof(NVal))) return;
            if (prim_t >= 0) { NVal pv = prim((uint8_t)prim_t); if (pv.s.size() > 15) charge(pv.s.size()); out.push_back(std::move(pv)); continue; }
            NVal v = record();
            if (v.k == NVal::Nulls) {
                if (v.id < 0 || out.size() + (size_t)v.id > n) { r.fail("invalid array"); return; }
                if (!charge((size_t)v.id * sizeof(NVal))) return;
                for (int32_t k = 0; k < v.id; k++) out.push_back(NVal());
            } else { if (v.s.size() > 15) charge(v.s.size()); out.push_back(v); }
        }
    }
    NVal record() {
        for (;;) {
            if (--budget < 0) { r.fail("document too large"); return NVal(); }
            uint8_t t = r.u8();
            if (r.bad) return NVal();
            switch (t) {
                case 1: {
                    int32_t id = r.i32(), mid = r.i32();
                    if (r.bad) return NVal();
                    auto it = metas.find(mid);
                    if (it == metas.end()) { r.fail("unknown class reference"); return NVal(); }
                    NMeta m = it->second;
                    NObj o; o.k = NObj::Class; o.s = m.name; o.names = m.names;
                    members(m, o.vals);
                    store(id, std::move(o));
                    return ref(id);
                }
                case 2: case 3: case 4: case 5: {
                    int32_t id = r.i32();
                    NMeta m;
                    m.name = lps();
                    int32_t n = r.i32();
                    if (r.bad) return NVal();
                    if (n < 0 || n > 100000) { r.fail("invalid class"); return NVal(); }
                    for (int32_t i = 0; i < n && !r.bad; i++) m.names.push_back(lps());
                    if (t >= 4) {
                        m.typed = true;
                        for (int32_t i = 0; i < n; i++) m.bt.push_back(r.u8());
                        for (int32_t i = 0; i < n; i++) m.extra.push_back(extraFor(m.bt[i]));
                    }
                    if (t == 3 || t == 5) r.i32();
                    if (r.bad) return NVal();
                    if (!charge(sizeof(NMeta) + 96 + m.names.size() * 48 + m.bt.size() * 2)) return NVal();
                    metas[id] = m;
                    NObj o; o.k = NObj::Class; o.s = m.name; o.names = m.names;
                    members(m, o.vals);
                    store(id, std::move(o));
                    return ref(id);
                }
                case 6: { int32_t id = r.i32(); NObj o; o.k = NObj::String; o.s = lps(); store(id, std::move(o)); return ref(id); }
                case 7: {
                    int32_t id = r.i32();
                    uint8_t at = r.u8();
                    int32_t rank = r.i32();
                    if (r.bad) return NVal();
                    if (rank < 1 || rank > 32) { r.fail("invalid array"); return NVal(); }
                    double n = 1;
                    for (int32_t i = 0; i < rank; i++) { int32_t l = r.i32(); if (l < 0) { r.fail("invalid array"); return NVal(); } n *= l; }
                    if (at >= 3 && at <= 5) r.skip(4 * (size_t)rank);
                    uint8_t bt = r.u8();
                    uint8_t ex = extraFor(bt);
                    if (r.bad) return NVal();
                    if (n > (double)r.n) { r.fail("array too large"); return NVal(); }
                    NObj o; o.k = NObj::Array;
                    elements((size_t)n, bt == 0 ? ex : -1, o.vals);
                    store(id, std::move(o));
                    return ref(id);
                }
                case 8: return prim(r.u8());
                case 9: return ref(r.i32());
                case 10: return NVal();
                case 11: { NVal v; v.k = NVal::End; return v; }
                case 12: r.i32(); lps(); continue;
                case 13: { NVal v; v.k = NVal::Nulls; v.id = r.u8(); return v; }
                case 14: { NVal v; v.k = NVal::Nulls; v.id = r.i32(); return v; }
                case 15: case 16: case 17: {
                    int32_t id = r.i32(), n = r.i32();
                    int p = t == 15 ? r.u8() : -1;
                    if (r.bad) return NVal();
                    if (n < 0 || (size_t)n > r.n) { r.fail("invalid array"); return NVal(); }
                    if (p == 2) {   // byte[]: kept as bytes (same budget as one value per byte)
                        if ((budget -= n) < 0) { r.fail("document too large"); return NVal(); }
                        if (!r.need((size_t)n)) return NVal();
                        NObj o; o.k = NObj::Bytes;
                        o.bytes = r.b + r.o; o.nbytes = (size_t)n;
                        r.o += n;
                        store(id, std::move(o));
                        return ref(id);
                    }
                    NObj o; o.k = NObj::Array;
                    elements((size_t)n, p, o.vals);
                    store(id, std::move(o));
                    return ref(id);
                }
            }
            char m[64];
            snprintf(m, sizeof m, "unknown NRBF record %u at 0x%zX", t, r.o - 1);
            r.fail(m);
            return NVal();
        }
    }

    // ---- tree building
    long buildBudget = 2000000;
    std::set<int32_t> stack;
    bool tooBig = false;
    // `ps`: where the value sits among the rule paths (trie). A value no path reaches is not built (nullptr).
    // `limit` >= 0: an array keeps only its first `limit` elements (List<T>._size).
    cJSON* conv(const NVal& v, int depth, const PathSet& ps, double limit = -1) {
        if (ps.dead()) return nullptr;
        if (--buildBudget < 0) { tooBig = true; return cJSON_CreateNull(); }
        if (!charge(sizeof(cJSON) + 48 + (v.s.size() > 15 ? v.s.size() : 0))) { tooBig = true; return cJSON_CreateNull(); }
        switch (v.k) {
            case NVal::Bool: return cJSON_CreateBool(v.d != 0);
            case NVal::Num: return cJSON_CreateNumber(v.d);
            case NVal::Str: return cJSON_CreateString(v.s.c_str());
            case NVal::Ref: {
                auto it = objs.find(v.id);
                if (stack.count(v.id) || depth > 64 || it == objs.end()) return cJSON_CreateNull();
                stack.insert(v.id);
                cJSON* x = node(it->second, depth, ps, limit);
                stack.erase(v.id);
                return x;
            }
            default: return cJSON_CreateNull();
        }
    }
    static bool startsWith(const std::string& s, const char* p) { return s.compare(0, strlen(p), p) == 0; }
    const NVal* member(const NObj& o, const char* name) {
        for (size_t i = 0; i < o.names.size(); i++) if (o.names[i] == name) return &o.vals[i];
        return nullptr;
    }
    cJSON* list(const NVal* v, int depth, const PathSet& ps, double limit = -1) {
        cJSON* x = v ? conv(*v, depth + 1, ps, limit) : nullptr;
        if (!x || !cJSON_IsArray(x)) { if (x) cJSON_Delete(x); return cJSON_CreateArray(); }
        return x;
    }
    // JSON text (bytes of a byte[]) as a tree built only where the paths reach. nullptr: not JSON (or out of memory:
    // r.bad is set then).
    cJSON* jsonBytes(const uint8_t* d, size_t n, const PathSet& ps) {
        if (!trie || n < 2 || (d[0] != '{' && d[0] != '[')) return nullptr;
        ReadAtFn rd = [d, n](uint64_t off, void* buf, size_t len) {
            if (off + len > n) return false;
            memcpy(buf, d + off, len);
            return true;
        };
        std::string e;
        size_t left = memBudget ? (memBudget > used ? memBudget - used : 1) : 0;
        cJSON* j = jsonPrunedTree(rd, n, *trie, ps, left, e);
        if (!j && e == "not enough memory") r.fail(e);
        if (j) charge(0);
        return j;
    }
    cJSON* bytesNode(const NObj& o, const PathSet& ps) {
        if (isOdin(o.bytes, o.nbytes)) {
            std::string e;
            size_t left = memBudget ? (memBudget > used ? memBudget - used : 1) : 0;
            cJSON* t = trie ? odinTreePruned(o.bytes, o.nbytes, e, *trie, ps, left) : odinTree(o.bytes, o.nbytes, e);
            if (t) return t;
            if (e == "not enough memory") { r.fail(e); tooBig = true; return cJSON_CreateNull(); }
        }
        if (trie) {   // JSON text in the bytes: read it pruned, never as one number per byte
            if (cJSON* j = jsonBytes(o.bytes, o.nbytes, ps)) return j;
            if (r.bad) { tooBig = true; return cJSON_CreateNull(); }
        }
        cJSON* a = cJSON_CreateArray();
        PathSet cs = elem(ps, 0);
        if (uniform(ps) && cs.dead()) return a;
        buildBudget -= (long)o.nbytes;
        if (buildBudget < 0) { cJSON_Delete(a); tooBig = true; return cJSON_CreateNull(); }
        if (!charge(o.nbytes * (sizeof(cJSON) + 48))) { cJSON_Delete(a); tooBig = true; return cJSON_CreateNull(); }
        for (size_t i = 0; i < o.nbytes; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(o.bytes[i]));
        return a;
    }
    cJSON* arrayNode(const NObj& o, int depth, const PathSet& ps, double limit) {
        if (trie && o.vals.size() >= 2 && o.vals[0].k == NVal::Num && (o.vals[0].d == 91 || o.vals[0].d == 123)) {
            std::string bytes;   // numbers that are the bytes of JSON text (what decodeJsonByteArrays finds afterwards)
            bytes.reserve(o.vals.size());
            bool ok = true;
            for (const NVal& e : o.vals) {
                if (e.k != NVal::Num || e.d < 0 || e.d > 255 || e.d != (int)e.d) { ok = false; break; }
                bytes.push_back((char)(int)e.d);
            }
            if (ok) {
                if (cJSON* j = jsonBytes((const uint8_t*)bytes.data(), bytes.size(), ps)) return j;
                if (r.bad) { tooBig = true; return cJSON_CreateNull(); }
            }
        }
        cJSON* a = cJSON_CreateArray();
        const bool same = uniform(ps);
        PathSet cs = elem(ps, 0);
        if (same && cs.dead()) return a;
        size_t n = limit >= 0 ? std::min(o.vals.size(), (size_t)limit) : o.vals.size();
        for (size_t i = 0; i < n; i++) {
            PathSet es = same ? cs : elem(ps, (long)i);
            cJSON* c = es.dead() ? nullptr : conv(o.vals[i], depth + 1, es);
            if (c) cJSON_AddItemToArray(a, c);
            else if (keeps(ps, (long)i)) cJSON_AddItemToArray(a, cJSON_CreateNull());   // keeps its place for [index] paths
            if (tooBig) break;
        }
        return a;
    }
    cJSON* node(const NObj& o, int depth, const PathSet& ps, double limit = -1) {
        if (ps.dead()) return nullptr;
        if (o.k == NObj::String) return cJSON_CreateString(o.s.c_str());
        if (o.k == NObj::Bytes) return bytesNode(o, ps);
        if (o.k == NObj::Array) return arrayNode(o, depth, ps, limit);
        if (o.names.size() == 1 && o.names[0] == "value__") return conv(o.vals[0], depth + 1, ps);
        const std::string& cls = o.s;
        if (startsWith(cls, "System.Collections.Generic.List`1") && member(o, "_items")) {
            const NVal* sz = member(o, "_size");
            double size = sz && sz->k == NVal::Num ? sz->d : 0;
            return list(member(o, "_items"), depth, ps, size < 0 ? 0 : size);
        }
        if (startsWith(cls, "System.Collections.Generic.HashSet`1")) return list(member(o, "Elements"), depth, ps);
        if (startsWith(cls, "System.Collections.Generic.Dictionary`2") || startsWith(cls, "System.Collections.Generic.SortedDictionary`2"))
            return list(member(o, "KeyValuePairs"), depth, ps);
        if (startsWith(cls, "System.Collections.Generic.KeyValuePair`2")) {
            const NVal* k = member(o, "key");
            const NVal* v = member(o, "value");
            cJSON* kv = cJSON_CreateObject();
            PathSet ks = kid(ps, "Key"), vs = kid(ps, "Value");
            cJSON* kc = k ? conv(*k, depth + 1, ks) : (ks.dead() ? nullptr : cJSON_CreateNull());
            if (kc) cJSON_AddItemToObject(kv, "Key", kc);
            cJSON* vc = v ? conv(*v, depth + 1, vs) : (vs.dead() ? nullptr : cJSON_CreateNull());
            if (vc) cJSON_AddItemToObject(kv, "Value", vc);
            return kv;
        }
        cJSON* out = cJSON_CreateObject();
        for (size_t i = 0; i < o.names.size(); i++) {
            std::string n = o.names[i];
            const char* suf = ">k__BackingField";
            size_t sl = strlen(suf);
            if (n.size() > sl + 1 && n[0] == '<' && n.compare(n.size() - sl, sl, suf) == 0) n = n.substr(1, n.size() - sl - 1);
            PathSet cs = kid(ps, n);
            if (cs.dead()) continue;
            cJSON* v = conv(o.vals[i], depth + 1, cs);
            if (!v) continue;
            if (cJSON_GetObjectItemCaseSensitive(out, n.c_str())) cJSON_ReplaceItemInObjectCaseSensitive(out, n.c_str(), v);
            else cJSON_AddItemToObject(out, n.c_str(), v);
            if (tooBig) break;
        }
        return out;
    }
};

}  // namespace

bool isNrbf(const uint8_t* d, size_t n) {
    if (n < 17 || d[0] != 0) return false;
    int32_t a, b;
    memcpy(&a, d + 9, 4);
    memcpy(&b, d + 13, 4);
    return a == 1 && b == 0;
}

// Byte arrays that hold JSON text (e.g. Blasphemous keeps its whole save as JSON in byte[] values) are
// replaced by the parsed JSON, so their content can be addressed by path. Same rule as the Save Lab.
static cJSON* jsonFromBytes(const cJSON* arr) {
    int n = cJSON_GetArraySize(arr);
    if (n < 2 || n > (16 << 20)) return nullptr;
    std::string s;
    s.reserve(n);
    const cJSON* c;
    cJSON_ArrayForEach(c, arr) {
        if (!cJSON_IsNumber(c)) return nullptr;
        double v = c->valuedouble;
        if (v < 0 || v > 255 || v != (int)v) return nullptr;
        s.push_back((char)(int)v);
        if (s.size() == 1 && s[0] != '{' && s[0] != '[') return nullptr;
    }
    return cJSON_ParseWithLength(s.data(), s.size());
}
static void decodeJsonByteArrays(cJSON* n, int depth) {
    if (!n || depth > 64) return;
    cJSON* c = n->child;
    while (c) {
        cJSON* next = c->next;
        if (cJSON_IsArray(c) && c->child && cJSON_IsNumber(c->child)) {
            if (cJSON* j = jsonFromBytes(c)) {
                if (cJSON_IsObject(n) && c->string) cJSON_ReplaceItemInObjectCaseSensitive(n, c->string, j);   // keeps the key
                else cJSON_ReplaceItemViaPointer(n, c, j);
                c = next;
                continue;
            }
        }
        if (cJSON_IsArray(c) || cJSON_IsObject(c)) decodeJsonByteArrays(c, depth + 1);
        c = next;
    }
}

cJSON* nrbfToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info,
                  const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    if (!isNrbf(data, size)) { error = "not a .NET BinaryFormatter stream"; return nullptr; }
    std::unique_ptr<Nrbf> p(new Nrbf(data, size));
    PathTrie trie;
    PathSet rootSet;
    rootSet.full = true;
    if (keepPaths && !keepPaths->empty()) {
        if (!trie.build(*keepPaths, true)) { error = "unusable rule path"; return nullptr; }   // refined: selectors keep only what they read
        p->trie = &trie;
        p->memBudget = memoryBudget;
        rootSet = trieRoot(trie);
    }
    Reader& r = p->r;
    r.u8();
    int32_t rootId = r.i32();
    r.i32();
    r.i32(); r.i32();
    for (;;) {
        NVal v = p->record();
        if (r.bad) { error = r.err; return nullptr; }
        if (v.k == NVal::End) break;
    }
    NVal root;
    root.k = NVal::Ref;
    root.id = rootId;
    cJSON* tree = p->conv(root, 0, rootSet);
    if (tree && !p->trie) decodeJsonByteArrays(tree, 0);   // pruned: the JSON in byte[] values was read where it sits
    if (p->r.bad && p->r.err == "not enough memory") { if (tree) cJSON_Delete(tree); error = p->r.err; return nullptr; }
    if (p->tooBig) { cJSON_Delete(tree); error = "document too large"; return nullptr; }
    if (!tree) tree = cJSON_CreateObject();
    if (!cJSON_IsObject(tree) && !cJSON_IsArray(tree)) {
        cJSON* w = cJSON_CreateObject();
        cJSON_AddItemToObject(w, "value", tree);
        tree = w;
    }
    if (info) {
        auto it = p->objs.find(rootId);
        std::string cls = it == p->objs.end() ? "" : it->second.k == NObj::String ? "System.String" : it->second.k == NObj::Class ? it->second.s : "";
        info->summary = "root class " + cls.substr(0, cls.find('[')) + ", " + std::to_string(p->objs.size()) + " objects";
    }
    return tree;
}

bool NrbfDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = nrbfToJson(data.data(), data.size(), error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    if (!t) return false;
    adopt(t, false);
    return true;
}
