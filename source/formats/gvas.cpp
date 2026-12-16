// TrophyNX save readers: Unreal Engine "GVAS" SaveGame files.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

namespace {

// =========================================================================== GVAS
struct GvasCtx {
    uint32_t ue4 = 0, ue5 = 0;
    bool lwc = false;
    bool tags54 = false;   // UE 5.4+ property tags (complete type names)
    int skipped = 0;
    long budget = 2000000;
    // Pruned build (live module): `trie` set = only the values the rule paths reach are built and a property
    // nobody needs is skipped with a seek. Without a trie every place is "full": the whole tree, as before.
    // A property that repeats under one name (array dimension > 1) is read with the place of its first occurrence.
    const PathTrie* trie = nullptr;
    size_t memBudget = 0, used = 0;
    bool oom = false;   // out of memory: not an "undecodable value", the whole read fails
    static PathSet fullSet() { PathSet p; p.full = true; return p; }
    PathSet kid(const PathSet& ps, const std::string& key) const { return trie ? childOf(*trie, ps, key) : fullSet(); }
    PathSet elem(const PathSet& ps, long i) const { return trie ? elemOf(*trie, ps, i) : fullSet(); }
    bool keeps(const PathSet& ps, long i) const { return trie && keepsPlace(*trie, ps, i); }
    bool uniform(const PathSet& ps) const { return !trie || uniformElems(*trie, ps); }
    bool charge(Reader& r, size_t n) {   // bytes a kept node takes: "not enough memory" past the budget
        if (!memBudget) return true;
        used += n + sizeof(cJSON) + 48;
        if (used > memBudget) { oom = true; r.fail("not enough memory"); return false; }
        return true;
    }
};

// Strings end at the first NUL (same as the Save Lab).
}  // namespace
namespace savefmt {
std::string cutNul(std::string s) { size_t z = s.find('\0'); if (z != std::string::npos) s.resize(z); return s; }
}  // namespace savefmt
namespace {

std::string fstr(Reader& r) {
    int32_t len = r.i32();
    std::string s;
    if (r.bad || len == 0) return s;
    if (len > 0) {
        if ((size_t)len > MAX_STR) { r.fail("string too long"); return s; }
        if (!r.need((size_t)len)) return s;
        for (int32_t i = 0; i < len - 1; i++) putUtf8(s, r.b[r.o + i]);   // ANSI = Latin-1
        r.o += len;
        return cutNul(s);
    }
    if (len == INT32_MIN || (size_t)(-(int64_t)len) > MAX_STR) { r.fail("string too long"); return s; }
    size_t m = (size_t)(-(int64_t)len);
    if (!r.need(m * 2)) return s;
    const uint8_t* p = r.b + r.o;
    for (size_t i = 0; i + 1 < m; i++) {   // UTF-16LE, lone surrogates -> U+FFFD (like TextDecoder)
        uint32_t c = p[i * 2] | (p[i * 2 + 1] << 8);
        if (c >= 0xD800 && c < 0xDC00 && i + 2 < m) {
            uint32_t d = p[i * 2 + 2] | (p[i * 2 + 3] << 8);
            if (d >= 0xDC00 && d < 0xE000) { putUtf8(s, 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00)); i++; continue; }
        }
        if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        putUtf8(s, c);
    }
    r.o += m * 2;
    return cutNul(s);
}

std::string guid(Reader& r) { std::string s; for (int i = 0; i < 4; i++) s += hex8(r.u32()); return s; }

bool validName(const std::string& s) {
    size_t units = 0;
    for (uint32_t cp : codepoints(s)) {
        if (!((cp >= 0x20 && cp <= 0x7E) || cp >= 0xA0)) return false;
        units += cp > 0xFFFF ? 2 : 1;
    }
    return units >= 1 && units <= 256;
}
bool validType(const std::string& t) {
    const size_t suf = 8;   // "Property"
    if (t.size() <= suf || t.size() > 64 + suf || t.compare(t.size() - suf, suf, "Property") != 0) return false;
    for (size_t i = 0; i < t.size() - suf; i++) { char c = t[i]; if (!(isalnum((unsigned char)c) || c == '_')) return false; }
    return true;
}

struct Tag {
    std::string name, type, structName, enumName, inner, key, value;
    std::string innerStruct, keyStruct, valueStruct;   // UE 5.4+: struct names of containers
    int32_t size = 0, index = 0;
    uint8_t boolVal = 0;
};

cJSON* readProps(Reader& r, GvasCtx& c, int depth, const PathSet& ps);
cJSON* readStruct(Reader& r, const std::string& name, GvasCtx& c, int depth, double size, const PathSet& ps);

// UE 5.4+ type name tree: name, parameter count, parameters (see formats.js readTypeName)
struct TypeName { std::string name; std::vector<TypeName> params; };
bool readTypeName(Reader& r, TypeName& tn, int depth = 0) {
    if (depth > 16) { r.fail("property type nested too deeply"); return false; }
    tn.name = fstr(r);
    int32_t n = r.i32();
    if (r.bad) return false;
    if (n < 0 || n > 64) { r.fail("invalid property type"); return false; }
    tn.params.resize(n);
    for (int32_t i = 0; i < n; i++) if (!readTypeName(r, tn.params[i], depth + 1)) return false;
    return true;
}
static const TypeName* tparam(const TypeName* tn, size_t i) { return tn && i < tn->params.size() ? &tn->params[i] : nullptr; }
static std::string tpname(const TypeName* tn, size_t i) { const TypeName* p = tparam(tn, i); return p ? p->name : std::string(); }

bool readTag54(Reader& r, Tag& t) {
    TypeName tn;
    if (!readTypeName(r, tn)) return false;
    t.type = tn.name;
    if (!validType(t.type)) { r.fail("invalid property type"); return false; }
    t.size = r.i32();
    uint8_t flags = r.u8();
    if (flags & 1) t.index = r.i32();
    if (flags & 2) r.skip(16);
    if (flags & 4) { uint8_t ext = r.u8(); if (ext & 2) { r.u8(); r.u32(); } }   // overridable information
    if (t.type == "StructProperty") t.structName = tpname(&tn, 0);
    else if (t.type == "BoolProperty") t.boolVal = (flags & 0x10) ? 1 : 0;
    else if (t.type == "ByteProperty") { t.enumName = tpname(&tn, 0); if (t.enumName.empty()) t.enumName = "None"; }
    else if (t.type == "EnumProperty") t.enumName = tpname(&tn, 0);
    else if (t.type == "ArrayProperty" || t.type == "SetProperty") { t.inner = tpname(&tn, 0); t.innerStruct = tpname(tparam(&tn, 0), 0); }
    else if (t.type == "MapProperty") {
        t.key = tpname(&tn, 0); t.value = tpname(&tn, 1);
        t.keyStruct = tpname(tparam(&tn, 0), 0); t.valueStruct = tpname(tparam(&tn, 1), 0);
    }
    return !r.bad;
}

// false at "None" or on error (r.bad)
bool readTag(Reader& r, Tag& t, const GvasCtx& c) {
    t.name = fstr(r);
    if (r.bad || t.name == "None") return false;
    if (!validName(t.name)) { char m[64]; snprintf(m, sizeof m, "invalid property name at 0x%zX", r.o); r.fail(m); return false; }
    if (c.tags54) return readTag54(r, t);
    t.type = fstr(r);
    if (r.bad) return false;
    if (!validType(t.type)) { r.fail("invalid property type"); return false; }
    t.size = r.i32();
    t.index = r.i32();
    if (t.type == "StructProperty") { t.structName = fstr(r); r.skip(16); }
    else if (t.type == "BoolProperty") t.boolVal = r.u8();
    else if (t.type == "ByteProperty" || t.type == "EnumProperty") t.enumName = fstr(r);
    else if (t.type == "ArrayProperty" || t.type == "SetProperty") t.inner = fstr(r);
    else if (t.type == "MapProperty") { t.key = fstr(r); t.value = fstr(r); }
    if (r.u8()) r.skip(16);   // property GUID
    return !r.bad;
}

void addProp(cJSON* obj, std::set<std::string>& multi, const std::string& name, cJSON* v, int32_t index) {
    cJSON* existing = cJSON_GetObjectItemCaseSensitive(obj, name.c_str());
    if (index > 0 || existing) {
        if (!multi.count(name)) {
            cJSON* arr = cJSON_CreateArray();
            if (existing) {   // keeps the original position (like a JavaScript object)
                cJSON_AddItemToArray(arr, cJSON_Duplicate(existing, true));
                cJSON_ReplaceItemInObjectCaseSensitive(obj, name.c_str(), arr);
            } else cJSON_AddItemToObject(obj, name.c_str(), arr);
            multi.insert(name);
        }
        cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(obj, name.c_str()), v);
    } else cJSON_AddItemToObject(obj, name.c_str(), v);
}

std::string softPath(Reader& r, GvasCtx& c) {
    std::vector<std::string> parts;
    int n = c.ue5 >= 1007 ? 3 : 2;
    for (int i = 0; i < n; i++) parts.push_back(fstr(r));
    std::string s;
    for (auto& p : parts) if (!p.empty()) { if (!s.empty()) s += ':'; s += p; }
    return s;
}

cJSON* readText(Reader& r, long end, GvasCtx& c, int depth);
cJSON* textArg(Reader& r, GvasCtx& c, int depth) {
    int8_t t = r.i8();
    if (r.bad) return nullptr;
    switch (t) {
        case 0: return num(c.ue5 ? r.i64() : r.i32());
        case 1: return num(c.ue5 ? r.u64() : r.u32());
        case 2: return num(r.f32());
        case 3: return num(r.f64());
        case 4: return readText(r, -1, c, depth + 1);
    }
    r.fail("unsupported text argument");
    return nullptr;
}
// FText -> its displayable source (see formats.js readText)
cJSON* readText(Reader& r, long end, GvasCtx& c, int depth) {
    if (depth > 16) { r.fail("text nested too deeply"); return nullptr; }
    r.u32();
    int8_t h = r.i8();
    if (r.bad) return nullptr;
    auto str = [&](const std::string& s) { return r.bad ? nullptr : cJSON_CreateString(s.c_str()); };
    auto drop = [](cJSON* x) { if (x) cJSON_Delete(x); };
    auto numText = [&]() -> cJSON* {
        cJSON* v = textArg(r, c, depth);
        if (r.u32()) r.skip(25);
        fstr(r);
        if (r.bad) { drop(v); return nullptr; }
        return v;
    };
    switch (h) {
        case -1:
            if (end >= 0 && (long)r.o + 4 > end) return cJSON_CreateString("");
            if (r.i32()) return str(fstr(r));
            return str("");
        case 0: fstr(r); fstr(r); return str(fstr(r));
        case 1: case 2: case 3: {
            cJSON* f = readText(r, -1, c, depth + 1);
            int32_t n = r.i32();
            if (r.bad || n < 0 || n > 1000) { drop(f); r.fail("invalid text"); return nullptr; }
            for (int32_t i = 0; i < n && !r.bad; i++) { if (h != 2) fstr(r); drop(textArg(r, c, depth)); }
            if (r.bad) { drop(f); return nullptr; }
            return f;
        }
        case 4: case 5: return numText();
        case 6: fstr(r); return numText();
        case 7: { double t = r.i64(); r.i8(); fstr(r); return r.bad ? nullptr : num(t); }
        case 8: { double t = r.i64(); r.i8(); fstr(r); fstr(r); return r.bad ? nullptr : num(t); }
        case 9: { double t = r.i64(); r.i8(); r.i8(); fstr(r); fstr(r); return r.bad ? nullptr : num(t); }
        case 10: { cJSON* f = readText(r, -1, c, depth + 1); r.i8(); if (r.bad) { drop(f); return nullptr; } return f; }
        case 11: fstr(r); return str(fstr(r));
    }
    r.fail("unsupported text history");
    return nullptr;
}

cJSON* guessStruct(Reader& r, GvasCtx& c, int depth, const PathSet& ps) {
    size_t at = r.o;
    int skipped = c.skipped;
    long budget = c.budget;
    size_t used = c.used;
    cJSON* v = readProps(r, c, depth + 1, ps);
    if (!r.bad) return v;
    if (v) cJSON_Delete(v);
    if (c.oom) return nullptr;   // out of memory is not "this is not a struct"
    r.bad = false; r.err.clear(); r.o = at; c.skipped = skipped; c.budget = budget; c.used = used;
    std::string g = guid(r);
    return r.bad || ps.dead() ? nullptr : cJSON_CreateString(g.c_str());
}

// One value of a container (array element, set / map key or value). Always read (the next one follows it); nullptr
// when its place is dead (nobody needs it).
cJSON* readElem(Reader& r, const std::string& type, GvasCtx& c, int depth, const PathSet& ps, const std::string* structName = nullptr) {
    cJSON* v = nullptr;
    if (type == "BoolProperty") { bool b = r.u8() != 0; v = cJSON_CreateBool(b); }
    else if (type == "ByteProperty") v = num(r.u8());
    else if (type == "Int8Property") v = num(r.i8());
    else if (type == "Int16Property") v = num(r.i16());
    else if (type == "IntProperty") v = num(r.i32());
    else if (type == "Int64Property") v = num(r.i64());
    else if (type == "UInt16Property") v = num(r.u16());
    else if (type == "UInt32Property") v = num(r.u32());
    else if (type == "UInt64Property") v = num(r.u64());
    else if (type == "FloatProperty") v = num(r.f32());
    else if (type == "DoubleProperty") v = num(r.f64());
    else if (type == "StrProperty" || type == "NameProperty" || type == "EnumProperty" || type == "ObjectProperty" ||
             type == "ClassProperty" || type == "InterfaceProperty" || type == "WeakObjectProperty") {
        std::string s = fstr(r);
        v = cJSON_CreateString(s.c_str());
    } else if (type == "SoftObjectProperty" || type == "SoftClassProperty") { std::string s = softPath(r, c); v = cJSON_CreateString(s.c_str()); }
    else if (type == "TextProperty") { v = readText(r, -1, c, 0); }
    else if (type == "StructProperty") return structName ? readStruct(r, *structName, c, depth, 0, ps) : guessStruct(r, c, depth, ps);
    else { r.fail("unsupported type " + type); return nullptr; }
    if (r.bad) { if (v) cJSON_Delete(v); return nullptr; }
    if (v && ps.dead()) { cJSON_Delete(v); return nullptr; }
    return v;   // charged by whoever attaches it
}

cJSON* readArray(Reader& r, const std::string& inner, int32_t size, GvasCtx& c, int depth, const std::string& innerStruct, const PathSet& ps) {
    int32_t n = r.i32();
    if (r.bad) return nullptr;
    if (n < 0 || n > size) { r.fail("invalid array"); return nullptr; }
    cJSON* out = cJSON_CreateArray();
    const bool same = c.uniform(ps);
    const PathSet es0 = c.elem(ps, 0);
    if (same && es0.dead()) return out;   // no element is needed: the caller moves on to the end of the property
    auto place = [&](int32_t i) { return same ? es0 : c.elem(ps, i); };
    auto put = [&](cJSON* e, int32_t i) {   // an element nobody needs keeps its place only for [index] paths
        if (e) { if (!c.charge(r, 0)) { cJSON_Delete(e); return; } cJSON_AddItemToArray(out, e); }
        else if (c.keeps(ps, i) && !r.bad && c.charge(r, 0)) cJSON_AddItemToArray(out, cJSON_CreateNull());
    };
    if (inner == "StructProperty" && c.tags54) {   // 5.4+: no inner tag, the struct name is in the type
        double each = n ? (double)(size - 4) / n : 0;
        for (int32_t i = 0; i < n && !r.bad; i++) put(readStruct(r, innerStruct, c, depth, each, place(i)), i);
    } else if (inner == "StructProperty") {
        fstr(r); fstr(r);
        double total = r.i64();
        std::string sname = fstr(r);
        r.skip(16);
        if (r.u8()) r.skip(16);
        double each = n ? total / n : 0;
        for (int32_t i = 0; i < n && !r.bad; i++) put(readStruct(r, sname, c, depth, each, place(i)), i);
    } else if (inner == "ByteProperty" && size - 4 != n) {
        for (int32_t i = 0; i < n && !r.bad; i++) {
            std::string s = fstr(r);
            if (r.bad) break;
            PathSet es = place(i);
            put(es.dead() ? nullptr : cJSON_CreateString(s.c_str()), i);
        }
    } else {
        for (int32_t i = 0; i < n && !r.bad; i++) put(readElem(r, inner, c, depth, place(i)), i);
    }
    if (r.bad) { cJSON_Delete(out); return nullptr; }
    return out;
}

cJSON* readStruct(Reader& r, const std::string& name, GvasCtx& c, int depth, double size, const PathSet& ps) {
    auto dbl = [&](int k) { return size ? size == k * 8 : c.lwc; };
    auto obj = [&](std::initializer_list<const char*> keys, bool d) {
        cJSON* o = cJSON_CreateObject();
        for (const char* k : keys) cJSON_AddItemToObject(o, k, num(d ? r.f64() : r.f32()));
        return o;
    };
    cJSON* v = nullptr;
    if (name == "Vector") v = obj({"X", "Y", "Z"}, dbl(3));
    else if (name == "Rotator") v = obj({"Pitch", "Yaw", "Roll"}, dbl(3));
    else if (name == "Vector2D") v = obj({"X", "Y"}, dbl(2));
    else if (name == "Quat" || name == "Vector4" || name == "Plane") v = obj({"X", "Y", "Z", "W"}, dbl(4));
    else if (name == "LinearColor") v = obj({"R", "G", "B", "A"}, false);
    else if (name == "Color") { v = cJSON_CreateObject(); for (const char* k : {"B", "G", "R", "A"}) cJSON_AddItemToObject(v, k, num(r.u8())); }
    else if (name == "IntPoint") { v = cJSON_CreateObject(); for (const char* k : {"X", "Y"}) cJSON_AddItemToObject(v, k, num(r.i32())); }
    else if (name == "IntVector") { v = cJSON_CreateObject(); for (const char* k : {"X", "Y", "Z"}) cJSON_AddItemToObject(v, k, num(r.i32())); }
    else if (name == "Guid") { std::string g = guid(r); v = cJSON_CreateString(g.c_str()); }
    else if (name == "DateTime" || name == "Timespan") v = num(r.i64());
    else if (name == "GameplayTagContainer") {
        int32_t n = r.i32();
        if (r.bad) return nullptr;
        if (n < 0 || n > 100000) { r.fail("invalid GameplayTagContainer"); return nullptr; }
        v = cJSON_CreateArray();
        for (int32_t i = 0; i < n && !r.bad; i++) { std::string s = fstr(r); cJSON_AddItemToArray(v, cJSON_CreateString(s.c_str())); }
    } else if (name == "SoftObjectPath" || name == "SoftClassPath") { std::string s = softPath(r, c); v = cJSON_CreateString(s.c_str()); }
    else if (name == "Box") {
        bool d = size ? size == 49 : c.lwc;
        v = cJSON_CreateObject();
        cJSON_AddItemToObject(v, "Min", obj({"X", "Y", "Z"}, d));
        cJSON_AddItemToObject(v, "Max", obj({"X", "Y", "Z"}, d));
        cJSON_AddItemToObject(v, "IsValid", cJSON_CreateBool(r.u8() != 0));
    } else return readProps(r, c, depth + 1, ps);
    if (r.bad) { cJSON_Delete(v); return nullptr; }
    if (ps.dead()) { cJSON_Delete(v); return nullptr; }   // a small known struct nobody needs
    return v;   // charged by whoever attaches it (its few members: a small constant per struct)
}

// `ps` is alive here: a property nobody needs never gets this far (readProps skips it with a seek).
cJSON* readValue(Reader& r, const Tag& t, GvasCtx& c, int depth, long end, const PathSet& ps) {
    if (t.type == "ByteProperty") {
        if (t.enumName == "None" || t.size == 1) return num(r.u8());
        std::string s = fstr(r);
        return r.bad ? nullptr : cJSON_CreateString(s.c_str());
    }
    if (t.type == "StructProperty") return readStruct(r, t.structName, c, depth, t.size, ps);
    if (t.type == "ArrayProperty") return readArray(r, t.inner, t.size, c, depth, t.innerStruct, ps);
    if (t.type == "SetProperty" || t.type == "MapProperty") {
        bool map = t.type == "MapProperty";
        const std::string& kt = map ? t.key : t.inner;
        const std::string& ks = map ? t.keyStruct : t.innerStruct;
        const std::string* kS = ks.empty() ? nullptr : &ks;
        const std::string* vS = t.valueStruct.empty() ? nullptr : &t.valueStruct;
        const bool same = c.uniform(ps);
        const PathSet es0 = c.elem(ps, 0);
        if (same && es0.dead()) return cJSON_CreateArray();   // no entry is needed: the caller moves on to the end of the property
        auto place = [&](int32_t i) { return same ? es0 : c.elem(ps, i); };
        int32_t rm = r.i32();
        if (r.bad) return nullptr;
        if (rm < 0 || rm > t.size) { r.fail("invalid set/map"); return nullptr; }
        PathSet none;   // removed entries: read and dropped
        for (int32_t i = 0; i < rm && !r.bad; i++) { cJSON* x = readElem(r, kt, c, depth, none, kS); if (x) cJSON_Delete(x); }
        int32_t n = r.i32();
        if (r.bad) return nullptr;
        if (n < 0 || n > t.size) { r.fail("invalid set/map"); return nullptr; }
        cJSON* out = cJSON_CreateArray();
        for (int32_t i = 0; i < n && !r.bad; i++) {
            PathSet es = place(i);
            if (!map) {
                cJSON* k = readElem(r, kt, c, depth, es, kS);
                if (k && !c.charge(r, 0)) { cJSON_Delete(k); break; }
                if (k) cJSON_AddItemToArray(out, k);
                else if (c.keeps(ps, i) && !r.bad && c.charge(r, 0)) cJSON_AddItemToArray(out, cJSON_CreateNull());
                continue;
            }
            PathSet ksPlace = c.kid(es, "Key"), vsPlace = c.kid(es, "Value");
            cJSON* k = readElem(r, kt, c, depth, ksPlace, kS);
            cJSON* v = r.bad ? nullptr : readElem(r, t.value, c, depth, vsPlace, vS);
            if (r.bad) { if (k) cJSON_Delete(k); if (v) cJSON_Delete(v); break; }
            if (es.dead()) { if (k) cJSON_Delete(k); if (v) cJSON_Delete(v); if (c.keeps(ps, i) && c.charge(r, 0)) cJSON_AddItemToArray(out, cJSON_CreateNull()); continue; }
            if (!c.charge(r, 0) || !c.charge(r, 0) || (k && !c.charge(r, 0)) || (v && !c.charge(r, 0))) { if (k) cJSON_Delete(k); if (v) cJSON_Delete(v); break; }
            cJSON* kv = cJSON_CreateObject();
            if (k) cJSON_AddItemToObject(kv, "Key", k);
            if (v) cJSON_AddItemToObject(kv, "Value", v);
            cJSON_AddItemToArray(out, kv);
        }
        if (r.bad) { cJSON_Delete(out); return nullptr; }
        return out;
    }
    if (t.type == "TextProperty") return readText(r, end, c, 0);
    if (t.type == "DelegateProperty" || t.type == "MulticastInlineDelegateProperty" || t.type == "MulticastSparseDelegateProperty" ||
        t.type == "FieldPathProperty")
        return cJSON_CreateNull();   // engine bindings, never game progress
    return readElem(r, t.type, c, depth, ps);
}

cJSON* readProps(Reader& r, GvasCtx& c, int depth, const PathSet& ps) {
    if (depth > 48) { r.fail("structure nested too deeply"); return nullptr; }
    const bool dead = ps.dead();
    cJSON* obj = dead ? nullptr : cJSON_CreateObject();
    std::set<std::string> multi;
    for (;;) {
        Tag t;
        if (!readTag(r, t, c)) break;
        if (t.size < 0 || (size_t)t.size > r.n - r.o) { r.fail("invalid size for " + t.name); break; }
        size_t start = r.o, end = start + t.size;
        const PathSet cs = dead ? ps : c.kid(ps, t.name);
        if (cs.dead()) { r.o = end; continue; }   // nobody needs it: a seek, never read
        cJSON* v = nullptr;
        if (t.type == "BoolProperty") v = cJSON_CreateBool(t.boolVal != 0);
        else {
            v = readValue(r, t, c, depth, (long)end, cs);
            if (c.oom) { if (v) cJSON_Delete(v); break; }   // out of memory fails the read (r.bad stays set)
            if (r.bad || r.o > end) {   // undecodable value: null, continue after it
                if (v) cJSON_Delete(v);
                v = cJSON_CreateNull();
                c.skipped++;
                r.bad = false; r.err.clear();
            }
            if (!v) v = cJSON_CreateNull();
        }
        r.o = end;
        if (--c.budget < 0) { cJSON_Delete(v); r.fail("document too large"); break; }
        if (!c.charge(r, t.name.size())) { cJSON_Delete(v); break; }
        addProp(obj, multi, t.name, v, t.index);
    }
    if (r.bad) { if (obj) cJSON_Delete(obj); return nullptr; }
    return obj;
}

}  // namespace

bool isGvas(const uint8_t* d, size_t n) { return n >= 24 && memcmp(d, "GVAS", 4) == 0; }

size_t gvasStreamWindow = 0;

// The same parse over `r` (a whole buffer, or a window over a file): header, then the property list. `keepPaths`
// (rule paths) = pruned build; `memoryBudget` > 0: error "not enough memory" instead of going past it.
static cJSON* gvasFromReader(Reader& r, std::string& error, SaveFormatInfo* info, const std::vector<std::string>* keepPaths,
                             size_t memoryBudget) {
    r.skip(4);
    uint32_t sgv = r.u32();
    if (sgv < 2 || sgv > 3) { error = "GVAS version " + std::to_string(sgv) + " not supported"; return nullptr; }
    GvasCtx c;
    PathTrie trie;
    PathSet root = GvasCtx::fullSet();
    if (keepPaths && !keepPaths->empty()) {
        if (!trie.build(*keepPaths, true)) { error = "unusable rule path"; return nullptr; }   // refined: selectors keep only what they read
        c.trie = &trie;
        c.memBudget = memoryBudget;
        root = trieRoot(trie);
    }
    c.ue4 = r.u32();
    c.ue5 = sgv >= 3 ? r.u32() : 0;
    c.lwc = c.ue5 >= 1004;
    uint16_t major = r.u16(), minor = r.u16(), patch = r.u16();
    r.u32();
    std::string branch = fstr(r);
    uint32_t cvf = r.u32(), ncv = r.u32();
    if (!r.bad && ncv > 10000) r.fail("invalid GVAS header");
    for (uint32_t i = 0; i < ncv && !r.bad; i++) { if (cvf == 1) r.skip(8); else { r.skip(20); if (cvf == 2) fstr(r); } }
    std::string cls = fstr(r);
    c.tags54 = c.ue5 >= 1012;
    if (c.tags54) r.u8();   // 5.4+: one byte after the class name (0 in every save seen)
    cJSON* tree = r.bad ? nullptr : readProps(r, c, 0, root);
    if (r.bad || !tree) { error = r.err.empty() ? "invalid GVAS file" : r.err; if (tree) cJSON_Delete(tree); return nullptr; }
    if (info) {
        char v[32];
        snprintf(v, sizeof v, "%u.%u.%u", major, minor, patch);
        info->summary = std::string("UE ") + v + ", class " + cls;
        info->skipped = c.skipped;
    }
    return tree;
}

cJSON* gvasToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info,
                  const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    if (!isGvas(data, size)) { error = "not a GVAS file"; return nullptr; }
    Reader r(data, size);
    return gvasFromReader(r, error, info, keepPaths, memoryBudget);
}

// The same tree built from a file read in pieces (a 64 KB window), only where `keepPaths` reach: memory is the window
// plus the kept values, whatever the save's size.
cJSON* gvasToJsonStream(const ReadAtFn& read, uint64_t size, const std::vector<std::string>& keepPaths, size_t memoryBudget,
                        std::string& error, SaveFormatInfo* info) {
    uint8_t magic[4] = {0};
    if (size < 24 || !read(0, magic, 4) || memcmp(magic, "GVAS", 4) != 0) { error = "not a GVAS file"; return nullptr; }
    if (memoryBudget && memoryBudget < 65536 + 4096) { error = "not enough memory"; return nullptr; }
    Reader r(nullptr, (size_t)size);
    r.src = &read;
    if (gvasStreamWindow) r.winMin = gvasStreamWindow;
    return gvasFromReader(r, error, info, &keepPaths, memoryBudget ? memoryBudget - 65536 : 0);
}

bool GvasDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = gvasToJson(data.data(), data.size(), error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    if (!t) return false;
    adopt(t, false);
    return true;
}

bool GvasDoc::parseStream(const ReadAtFn& read, uint64_t size, const std::vector<std::string>& keepPaths, size_t memoryBudget) {
    cJSON* t = gvasToJsonStream(read, size, keepPaths, memoryBudget, error, &info);
    if (!t) return false;
    adopt(t, false);
    return true;
}
