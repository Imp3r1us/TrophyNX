// TrophyNX save readers: Sirenix Odin Serializer binary data.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

namespace {

// =========================================================================== Odin Serializer (binary)
// Sirenix Odin's binary format (BALL x PIT keeps its progress in it, inside a .NET save's byte[]). Same tree as the
// Save Lab (formats.js, parseOdin): a node with named entries -> object; a node holding an array (or a primitive
// array, typed from the node's type name) -> that array; a node with only unnamed entries -> array of them.
// References (internal / external), Guid and decimal values -> null.
struct Odin {
    enum { kValue, kEndNode, kEndArray, kEndStream, kArray };
    Reader r;
    std::unordered_map<int32_t, std::string> types;
    std::string pendingType;   // type of the node whose entries are being read (for primitive arrays)
    long budget = 2000000;
    Odin(const uint8_t* d, size_t n) : r(d, n) {}
    // Pruned build (live module): `trie` set = only the values the rule paths reach are built, the rest is read and
    // dropped without allocating. Without a trie every place is "full": the whole tree, as before.
    const PathTrie* trie = nullptr;
    size_t memBudget = 0, used = 0;
    static PathSet fullSet() { PathSet p; p.full = true; return p; }
    PathSet kid(const PathSet& ps, const std::string& key) const { return trie ? childOf(*trie, ps, key) : fullSet(); }
    PathSet elem(const PathSet& ps, long i) const { return trie ? elemOf(*trie, ps, i) : fullSet(); }
    bool keeps(const PathSet& ps, long i) const { return trie && keepsPlace(*trie, ps, i); }
    bool charge(size_t n) {   // bytes of kept nodes: "not enough memory" past the budget
        if (!memBudget) return true;
        used += n + sizeof(cJSON) + 48;
        if (used > memBudget) { if (!r.bad) r.fail("not enough memory"); return false; }
        return true;
    }

    static void putChar(std::string& s, uint32_t c) { putUtf8(s, c >= 0xD800 && c < 0xE000 ? 0xFFFD : c); }
    std::string str() {
        uint8_t wide = r.u8();
        int32_t n = r.i32();
        std::string s;
        if (r.bad) return s;
        if (n < 0 || (size_t)n > MAX_STR) { r.fail("invalid Odin string"); return s; }
        if (!wide) {
            if (!r.need((size_t)n)) return s;
            for (int32_t i = 0; i < n; i++) putUtf8(s, r.b[r.o + i]);   // 8-bit chars = Latin-1
            r.o += n;
            return cutNul(s);
        }
        if (!r.need((size_t)n * 2)) return s;
        const uint8_t* p = r.b + r.o;
        for (int32_t i = 0; i < n; i++) {   // UTF-16LE, lone surrogates -> U+FFFD (like TextDecoder)
            uint32_t c = p[i * 2] | (p[i * 2 + 1] << 8);
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) {
                uint32_t d = p[i * 2 + 2] | (p[i * 2 + 3] << 8);
                if (d >= 0xDC00 && d < 0xE000) { putUtf8(s, 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00)); i++; continue; }
            }
            putChar(s, c);
        }
        r.o += (size_t)n * 2;
        return cutNul(s);
    }
    std::string typeEntry() {
        uint8_t t = r.u8();
        if (r.bad) return "";
        if (t == 0x2F) { int32_t id = r.i32(); std::string n = str(); types[id] = n; return n; }
        if (t == 0x30) { auto it = types.find(r.i32()); return it == types.end() ? "" : it->second; }
        if (t == 0x2E) return "";
        r.fail("invalid Odin type entry");
        return "";
    }
    // "System.Int32[], mscorlib" -> "System.Int32"
    static std::string elemType(const std::string& t) {
        std::string e = t.substr(0, t.find(','));
        return e.substr(0, e.find('['));
    }
    cJSON* primArray(const std::string& type, int32_t n, int32_t size, bool skip = false) {
        if (n < 0 || size < 1 || size > 16 || (size_t)n * (size_t)size > r.n - r.o) { r.fail("invalid Odin primitive array"); return nullptr; }
        if ((budget -= n) < 0) { r.fail("document too large"); return nullptr; }
        if (skip) { r.o += (size_t)n * (size_t)size; return nullptr; }
        if (memBudget) {
            used += (size_t)n * (sizeof(cJSON) + 48);
            if (used > memBudget) { r.fail("not enough memory"); return nullptr; }
        }
        std::string e = elemType(type);
        cJSON* a = cJSON_CreateArray();
        for (int32_t i = 0; i < n; i++) {
            size_t at = r.o;
            const uint8_t* p = r.b + at;
            cJSON* v;
            if (e == "System.Boolean") v = cJSON_CreateBool(p[0] != 0);
            else if (e == "System.Single" && size == 4) v = num(r.f32());
            else if (e == "System.Double" && size == 8) v = num(r.f64());
            else if (e == "System.SByte") v = num((int8_t)p[0]);
            else if (size == 1) v = num(p[0]);
            else if (e == "System.UInt16" && size == 2) v = num(p[0] | (p[1] << 8));
            else if (e == "System.UInt32" && size == 4) { uint32_t x; memcpy(&x, p, 4); v = num(x); }
            else if (e == "System.UInt64" && size == 8) { uint64_t x; memcpy(&x, p, 8); v = num((double)x); }
            else if (size == 2) v = num((int16_t)(p[0] | (p[1] << 8)));
            else if (size == 4) { int32_t x; memcpy(&x, p, 4); v = num(x); }
            else if (size == 8) { int64_t x; memcpy(&x, p, 8); v = num((double)x); }
            else v = cJSON_CreateNull();
            r.o = at + size;
            cJSON_AddItemToArray(a, v);
        }
        return a;
    }
    // One entry of a container at place `parent`: kValue (name empty = unnamed) / kArray with *out set, or an end
    // marker. `fixed` (the root only): the entry's own place. `nodeCtx`: the entry is read by node(): an unnamed array
    // there IS the node's value (same place), not one of its children. *out stays null for a value the paths don't reach.
    int entry(std::string& name, cJSON** out, int depth, const PathSet& parent, const PathSet* fixed = nullptr, bool nodeCtx = false,
              long elemIdx = 0) {
        *out = nullptr;
        name.clear();
        if (--budget < 0) { r.fail("document too large"); return kEndStream; }
        uint8_t t = r.u8();
        if (r.bad) return kEndStream;
        bool named = (t <= 0x2D && (t & 1) && t != 0x05 && t != 0x07) || t == 0x32;
        if (named) name = str();
        if (r.bad) return kEndStream;
        const bool nodeArray = nodeCtx && !named && (t == 0x06 || t == 0x08);
        const PathSet cs = fixed ? *fixed : nodeArray ? parent : named ? kid(parent, name) : elem(parent, elemIdx);
        const bool skip = cs.dead();
        if (skip) {   // read it and drop it: no allocation
            switch (t) {
                case 0x09: case 0x0A: case 0x0B: case 0x0C: r.i32(); return kValue;
                case 0x0D: case 0x0E: case 0x23: case 0x24: case 0x29: case 0x2A: r.skip(16); return kValue;
                case 0x32: case 0x33: case 0x27: case 0x28: str(); return kValue;
                case 0x0F: case 0x10: case 0x11: case 0x12: case 0x2B: case 0x2C: r.skip(1); return kValue;
                case 0x13: case 0x14: case 0x15: case 0x16: case 0x25: case 0x26: r.skip(2); return kValue;
                case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1F: case 0x20: r.skip(4); return kValue;
                case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x21: case 0x22: r.skip(8); return kValue;
                case 0x2D: case 0x2E: return kValue;
                default: break;   // containers and markers below
            }
        }
        switch (t) {
            case 0x01: case 0x02: { std::string ty = typeEntry(); r.i32(); if (!r.bad) *out = node(ty, depth + 1, cs); return kValue; }
            case 0x03: case 0x04: { std::string ty = typeEntry(); if (!r.bad) *out = node(ty, depth + 1, cs); return kValue; }
            case 0x05: return kEndNode;
            case 0x06: {
                r.skip(8);   // int64 length: the entries are read up to EndOfArray
                cJSON* a = skip ? nullptr : cJSON_CreateArray();
                long ai = 0;
                while (!r.bad) {
                    std::string n;
                    cJSON* v;
                    int k = entry(n, &v, depth + 1, cs, nullptr, false, ai++);
                    if (k == kEndArray) break;
                    if (k != kValue) { if (v) cJSON_Delete(v); r.fail("invalid Odin array"); break; }
                    if (!a) { if (v) cJSON_Delete(v); continue; }
                    if (!v && trie) { if (keeps(cs, ai - 1) && charge(0)) cJSON_AddItemToArray(a, cJSON_CreateNull()); continue; }   // not reached by the paths
                    if (!charge(0)) { if (v) cJSON_Delete(v); break; }
                    cJSON_AddItemToArray(a, v ? v : cJSON_CreateNull());
                }
                if (r.bad) { if (a) cJSON_Delete(a); return kEndStream; }
                *out = a;
                return kArray;
            }
            case 0x07: return kEndArray;
            case 0x08: { int32_t n = r.i32(), size = r.i32(); if (!r.bad) *out = primArray(pendingType, n, size, skip); return r.bad ? kEndStream : kArray; }
            case 0x09: case 0x0A: case 0x0B: case 0x0C: r.i32(); *out = cJSON_CreateNull(); return kValue;
            case 0x0D: case 0x0E: case 0x23: case 0x24: case 0x29: case 0x2A: r.skip(16); *out = cJSON_CreateNull(); return kValue;
            case 0x32: case 0x33: str(); *out = cJSON_CreateNull(); return kValue;
            case 0x0F: case 0x10: *out = num(r.i8()); return kValue;
            case 0x11: case 0x12: *out = num(r.u8()); return kValue;
            case 0x13: case 0x14: *out = num(r.i16()); return kValue;
            case 0x15: case 0x16: *out = num(r.u16()); return kValue;
            case 0x17: case 0x18: *out = num(r.i32()); return kValue;
            case 0x19: case 0x1A: *out = num(r.u32()); return kValue;
            case 0x1B: case 0x1C: *out = num(r.i64()); return kValue;
            case 0x1D: case 0x1E: *out = num(r.u64()); return kValue;
            case 0x1F: case 0x20: *out = num(r.f32()); return kValue;
            case 0x21: case 0x22: *out = num(r.f64()); return kValue;
            case 0x25: case 0x26: { std::string s; putChar(s, r.u16()); *out = cJSON_CreateString(cutNul(s).c_str()); return kValue; }
            case 0x27: case 0x28: { std::string s = str(); *out = cJSON_CreateString(s.c_str()); return kValue; }
            case 0x2B: case 0x2C: *out = cJSON_CreateBool(r.u8() != 0); return kValue;
            case 0x2D: case 0x2E: *out = cJSON_CreateNull(); return kValue;
            case 0x31: return kEndStream;
        }
        r.fail("unknown Odin entry");
        return kEndStream;
    }
    cJSON* node(const std::string& type, int depth, const PathSet& ps) {
        if (depth > 64) { r.fail("too deep"); return nullptr; }
        const bool skip = ps.dead();
        cJSON* obj = skip ? nullptr : cJSON_CreateObject();
        cJSON* items = skip ? nullptr : cJSON_CreateArray();
        cJSON* arr = nullptr;
        long ui = 0;   // index among the unnamed entries
        while (!r.bad) {
            std::string n;
            cJSON* v;
            pendingType = type;
            int k = entry(n, &v, depth, ps, nullptr, true, ui);
            if (k == kEndNode) break;
            if (k != kValue && k != kArray) { if (v) cJSON_Delete(v); r.fail("invalid Odin node"); break; }
            if (r.bad) { if (v) cJSON_Delete(v); break; }
            if (skip) { if (v) cJSON_Delete(v); continue; }
            if (k == kArray) { if (arr) cJSON_Delete(arr); arr = v; continue; }
            if (n.empty()) ui++;
            if (!v && trie) {   // a value the paths don't reach (an unnamed one keeps its place for [index] paths)
                if (n.empty() && keeps(ps, ui - 1) && charge(0)) cJSON_AddItemToArray(items, cJSON_CreateNull());
                continue;
            }
            if (!v) v = cJSON_CreateNull();
            if (!charge(n.size())) { cJSON_Delete(v); break; }
            if (n.empty()) cJSON_AddItemToArray(items, v);
            else if (cJSON_GetObjectItemCaseSensitive(obj, n.c_str())) cJSON_ReplaceItemInObjectCaseSensitive(obj, n.c_str(), v);
            else cJSON_AddItemToObject(obj, n.c_str(), v);
        }
        if (r.bad) { if (obj) cJSON_Delete(obj); if (items) cJSON_Delete(items); if (arr) cJSON_Delete(arr); return nullptr; }
        if (skip) return nullptr;
        if (arr) { cJSON_Delete(obj); cJSON_Delete(items); return arr; }
        if (!obj->child && items->child) { cJSON_Delete(obj); return items; }
        cJSON_Delete(items);
        return obj;
    }
};

}  // namespace

namespace savefmt {

cJSON* odinTree(const uint8_t* data, size_t size, std::string& error) {
    Odin p(data, size);
    std::string name;
    cJSON* v = nullptr;
    PathSet full;
    full.full = true;
    int k = p.entry(name, &v, 0, full);
    while (!p.r.bad && p.r.o < p.r.n && p.r.b[p.r.o] == 0x31) p.r.o++;   // EndOfStream
    if (p.r.bad || k != Odin::kValue || !v || p.r.o != p.r.n) {
        error = p.r.err.empty() ? "invalid Odin data" : p.r.err;
        if (v) cJSON_Delete(v);
        return nullptr;
    }
    if (!cJSON_IsObject(v) && !cJSON_IsArray(v)) { cJSON* w = cJSON_CreateObject(); cJSON_AddItemToObject(w, "value", v); v = w; }
    return v;
}

// The same tree, built only where the trie's paths reach (`at` = the place of this data in the document). `used`
// (bytes the kept nodes take) starts at `usedBefore`; error "not enough memory" past `memoryBudget` (> 0).
cJSON* odinTreePruned(const uint8_t* data, size_t size, std::string& error, const PathTrie& trie, const PathSet& at,
                      size_t memoryBudget) {
    Odin p(data, size);
    p.trie = &trie;
    p.memBudget = memoryBudget;
    std::string name;
    cJSON* v = nullptr;
    int k = p.entry(name, &v, 0, at, &at);
    while (!p.r.bad && p.r.o < p.r.n && p.r.b[p.r.o] == 0x31) p.r.o++;   // EndOfStream
    if (p.r.bad || k != Odin::kValue || p.r.o != p.r.n) {
        error = p.r.err.empty() ? "invalid Odin data" : p.r.err;
        if (v) cJSON_Delete(v);
        return nullptr;
    }
    if (!v) v = cJSON_CreateObject();   // nothing the paths reach
    if (!cJSON_IsObject(v) && !cJSON_IsArray(v)) { cJSON* w = cJSON_CreateObject(); cJSON_AddItemToObject(w, "value", v); v = w; }
    return v;
}

}  // namespace savefmt

bool isOdin(const uint8_t* d, size_t n) {   // an unnamed root node (reference or struct) with its type entry
    return n >= 8 && (d[0] == 0x02 || d[0] == 0x04) && (d[1] == 0x2F || d[1] == 0x30 || d[1] == 0x2E);
}

cJSON* odinToJson(const uint8_t* data, size_t size, std::string& error) {
    if (!isOdin(data, size)) { error = "not Odin Serializer data"; return nullptr; }
    return odinTree(data, size, error);
}
