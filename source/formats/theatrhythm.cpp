// TrophyNX save readers: MessagePack and THEATRHYTHM FINAL BAR LINE saves.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "inflate.h"

using namespace savefmt;

// ================================================================== MessagePack, raw DEFLATE, SHA-1 / AES (THEATRHYTHM)
namespace {

// ---- MessagePack -> cJSON
const int MP_MAX_DEPTH = 64;

std::string hexUpper(const uint8_t* p, size_t n) {
    static const char* H = "0123456789ABCDEF";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; i++) { s += H[p[i] >> 4]; s += H[p[i] & 15]; }
    return s;
}

// JavaScript lists object keys that are array indices (canonical decimal, 0 .. 2^32-2) first, ascending.
bool jsIndexKey(const char* k, uint32_t& v) {
    if (!k || !*k || (k[0] == '0' && k[1])) return false;
    uint64_t x = 0;
    for (const char* p = k; *p; p++) {
        if (*p < '0' || *p > '9' || p - k >= 10) return false;
        x = x * 10 + (uint64_t)(*p - '0');
    }
    if (x > 4294967294ull) return false;
    v = (uint32_t)x;
    return true;
}
}  // namespace
namespace savefmt {
void jsKeyOrder(cJSON* obj) {
    std::vector<std::pair<uint32_t, cJSON*>> idx;
    std::vector<cJSON*> rest;
    for (cJSON* c = obj->child; c; c = c->next) {
        uint32_t v;
        if (jsIndexKey(c->string, v)) idx.push_back({v, c}); else rest.push_back(c);
    }
    if (idx.empty()) return;
    std::stable_sort(idx.begin(), idx.end(), [](const std::pair<uint32_t, cJSON*>& a, const std::pair<uint32_t, cJSON*>& b) { return a.first < b.first; });
    std::vector<cJSON*> all;
    all.reserve(idx.size() + rest.size());
    for (auto& p : idx) all.push_back(p.second);
    all.insert(all.end(), rest.begin(), rest.end());
    obj->child = all[0];
    for (size_t i = 0; i < all.size(); i++) {
        all[i]->prev = i ? all[i - 1] : all.back();
        all[i]->next = i + 1 < all.size() ? all[i + 1] : nullptr;
    }
}

}  // namespace savefmt
namespace {
// Moves the key of `from` to `to` (both detached or `from` about to be replaced by `to`).
void moveKey(cJSON* from, cJSON* to) {
    to->string = from->string;
    from->string = nullptr;
    if (from->type & cJSON_StringIsConst) { to->type |= cJSON_StringIsConst; from->type &= ~cJSON_StringIsConst; }
}

// Optional pruning (live module): only the values that rule paths can reach are built; everything else is
// skipped without allocating. State = the (path, atom) pairs still alive at a node; `full` = some path ends at or
// above this node (it is kept whole: a rule may count its children). Arrays keep their length (skipped elements
// become null) so that "[n]" indexes stay right; "[Field=value]" elements are kept whole.
// Fixed size (no heap): in the live module, running out of memory must end in a clean error, so the pruned
// path only allocates through cJSON (which returns NULL) and short strings (no heap with the small-string buffer).
const size_t MP_MAX_PATHS = 128;
struct MpFilter {
    std::pair<uint16_t, uint16_t> at[MP_MAX_PATHS];
    size_t count = 0;
    bool full = false;
    bool dead() const { return !full && count == 0; }
};
typedef std::vector<std::vector<std::string>> MpPaths;

void mpAdvance(const MpPaths& paths, MpFilter& out, size_t p, size_t i) {
    if (i >= paths[p].size()) out.full = true;
    else if (out.count < MP_MAX_PATHS) out.at[out.count++] = {(uint16_t)p, (uint16_t)i};
    else out.full = true;   // (cannot happen: at most MP_MAX_PATHS paths) keep everything rather than lose a value
}
MpFilter mpChildKey(const MpPaths& paths, const MpFilter& f, const std::string& key) {
    MpFilter c;
    for (size_t k = 0; k < f.count; k++) {
        const auto& pi = f.at[k];
        const std::string& a = paths[pi.first][pi.second];
        if (a[0] != '[') { if (a == key) mpAdvance(paths, c, pi.first, pi.second + 1u); }
        else if (a == "[*]") mpAdvance(paths, c, pi.first, pi.second + 1u);   // every value of an object
        if (c.full) break;
    }
    return c;
}
MpFilter mpChildIndex(const MpPaths& paths, const MpFilter& f, uint64_t j) {
    MpFilter c;
    for (size_t k = 0; k < f.count; k++) {
        const auto& pi = f.at[k];
        const std::string& a = paths[pi.first][pi.second];
        if (a[0] != '[') continue;
        if (a == "[*]") mpAdvance(paths, c, pi.first, pi.second + 1u);
        else if (a.find('=') != std::string::npos) c.full = true;   // [Field=value]: the whole element is needed
        else if (strtoull(a.c_str() + 1, nullptr, 10) == j) mpAdvance(paths, c, pi.first, pi.second + 1u);
        if (c.full) break;
    }
    return c;
}

struct MpReader {
    const uint8_t* b; size_t n, o = 0;
    std::string err;
    // pruning (nullptr = whole tree) and field names given to [Key(n)] arrays while reading (pruned mode only)
    const MpPaths* paths = nullptr;
    const char* const* (*labeler)(const std::vector<std::string>& keys, uint64_t len) = nullptr;
    std::vector<std::string> keys;   // keys from the root to the current node (pruned mode)
    MpReader(const uint8_t* d, size_t s) : b(d), n(s) {}
    bool fail(const std::string& m) { if (err.empty()) err = m; return false; }
    bool need(size_t k) {
        if (k > n - o) { char m[64]; snprintf(m, sizeof m, "MessagePack: unexpected end at 0x%zX", o); return fail(m); }
        return true;
    }
    bool be(int k, uint64_t& v) {
        if (!need((size_t)k)) return false;
        v = 0;
        for (int i = 0; i < k; i++) v = v << 8 | b[o + i];
        o += (size_t)k;
        return true;
    }
    bool count(uint64_t c) {
        if (c > n - o) { char m[64]; snprintf(m, sizeof m, "MessagePack: bad length at 0x%zX", o); return fail(m); }
        return true;
    }
    static std::string cutStr(const uint8_t* p, size_t k) { size_t z = 0; while (z < k && p[z]) z++; return std::string((const char*)p, z); }
    cJSON* ext(int8_t type, size_t k) {
        if (!need(k)) return nullptr;
        const uint8_t* p = b + o;
        o += k;
        if (type == -1 && (k == 4 || k == 8 || k == 12)) {   // timestamp -> whole seconds
            auto rd = [&](int at, int len) { uint64_t v = 0; for (int i = 0; i < len; i++) v = v << 8 | p[at + i]; return v; };
            if (k == 4) return cJSON_CreateNumber((double)rd(0, 4));
            if (k == 8) return cJSON_CreateNumber((double)(rd(0, 8) & 0x3FFFFFFFFull));
            return cJSON_CreateNumber((double)(int64_t)rd(4, 8));
        }
        return cJSON_CreateString(("ext:" + std::to_string((int)type) + ":" + hexUpper(p, k)).c_str());
    }
    // Skips one value (no allocation).
    bool skip(int depth) {
        if (depth > MP_MAX_DEPTH) return fail("MessagePack: nested too deep");
        if (!need(1)) return false;
        uint8_t t = b[o++];
        uint64_t c = 0, ty;
        if (t <= 0x7f || t >= 0xe0 || t == 0xc0 || t == 0xc2 || t == 0xc3) return true;
        if ((t >= 0x80 && t <= 0x8f) || t == 0xde || t == 0xdf) {
            if (t >= 0x80 && t <= 0x8f) c = t & 15; else if (!be(t == 0xde ? 2 : 4, c)) return false;
            if (!count(c)) return false;
            for (uint64_t i = 0; i < 2 * c; i++) if (!skip(depth + 1)) return false;
            return true;
        }
        if ((t >= 0x90 && t <= 0x9f) || t == 0xdc || t == 0xdd) {
            if (t >= 0x90 && t <= 0x9f) c = t & 15; else if (!be(t == 0xdc ? 2 : 4, c)) return false;
            if (!count(c)) return false;
            for (uint64_t i = 0; i < c; i++) if (!skip(depth + 1)) return false;
            return true;
        }
        if (t >= 0xa0 && t <= 0xbf) c = t & 31;
        else if (t >= 0xc4 && t <= 0xc6) { if (!be(1 << (t - 0xc4), c)) return false; }
        else if (t >= 0xc7 && t <= 0xc9) { if (!be(1 << (t - 0xc7), c) || !be(1, ty)) return false; }
        else if (t == 0xca) c = 4;
        else if (t == 0xcb) c = 8;
        else if (t >= 0xcc && t <= 0xcf) c = (uint64_t)1 << (t - 0xcc);
        else if (t >= 0xd0 && t <= 0xd3) c = (uint64_t)1 << (t - 0xd0);
        else if (t >= 0xd4 && t <= 0xd8) c = 1 + ((uint64_t)1 << (t - 0xd4));
        else if (t >= 0xd9 && t <= 0xdb) { if (!be(1 << (t - 0xd9), c)) return false; }
        else { char m[80]; snprintf(m, sizeof m, "MessagePack: invalid byte 0x%02X at 0x%zX", t, o - 1); return fail(m); }
        if (!need((size_t)c)) return false;
        o += (size_t)c;
        return true;
    }
    // One value. With `key`, the value is read as a map key: *key receives its text and a dummy node is returned.
    // `f`: pruning state of this node (nullptr = build everything below).
    cJSON* value(int depth, std::string* key, const MpFilter* f = nullptr);
    cJSON* array(uint64_t c, int depth, std::string* key, const MpFilter* f) {
        if (!count(c)) return nullptr;
        if (key) {   // an array used as a map key: read it, keep nothing
            for (uint64_t i = 0; i < c; i++) if (!skip(depth + 1)) return nullptr;
            *key = "<array>";
            return cJSON_CreateNull();
        }
        const char* const* names = f && labeler ? labeler(keys, c) : nullptr;
        cJSON* a = names ? cJSON_CreateObject() : cJSON_CreateArray();
        if (!a) { fail("out of memory"); return nullptr; }
        for (uint64_t i = 0; i < c; i++) {
            MpFilter cf;
            if (f) cf = names ? mpChildKey(*paths, *f, names[i]) : mpChildIndex(*paths, *f, i);
            if (f && cf.dead()) {
                if (!skip(depth + 1)) { cJSON_Delete(a); return nullptr; }
                if (!names) cJSON_AddItemToArray(a, cJSON_CreateNull());
                continue;
            }
            if (f) keys.push_back(names ? std::string(names[i]) : std::to_string(i));
            cJSON* v = value(depth + 1, nullptr, f && !cf.full ? &cf : nullptr);
            if (f) keys.pop_back();
            if (!v) { cJSON_Delete(a); return nullptr; }
            if (names) cJSON_AddItemToObjectCS(a, names[i], v);
            else cJSON_AddItemToArray(a, v);
        }
        return a;
    }
    cJSON* map(uint64_t c, int depth, std::string* key, const MpFilter* f) {
        if (!count(c)) return nullptr;
        if (key) {   // a map used as a map key: read it, keep nothing
            for (uint64_t i = 0; i < 2 * c; i++) if (!skip(depth + 1)) return nullptr;
            *key = "<map>";
            return cJSON_CreateNull();
        }
        cJSON* m = cJSON_CreateObject();
        if (!m) { fail("out of memory"); return nullptr; }
        std::unordered_map<std::string, cJSON*> seen;
        for (uint64_t i = 0; i < c; i++) {
            std::string k;
            cJSON* kd = value(depth + 1, &k);
            if (!kd) { cJSON_Delete(m); return nullptr; }
            cJSON_Delete(kd);
            MpFilter cf;
            if (f) {
                cf = mpChildKey(*paths, *f, k);
                if (cf.dead()) { if (!skip(depth + 1)) { cJSON_Delete(m); return nullptr; } continue; }
                keys.push_back(k);
            }
            cJSON* v = value(depth + 1, nullptr, f && !cf.full ? &cf : nullptr);
            if (f) keys.pop_back();
            if (!v) { cJSON_Delete(m); return nullptr; }
            // repeated key: first place, last value (JavaScript object semantics). Pruned mode (live module): looked up
            // in the object itself, no hash map (no allocation that could abort when the heap is full).
            cJSON* prev = nullptr;
            if (paths) prev = cJSON_GetObjectItemCaseSensitive(m, k.c_str());
            else { auto it = seen.find(k); if (it != seen.end()) prev = it->second; }
            if (prev) {
                moveKey(prev, v);
                cJSON_ReplaceItemViaPointer(m, prev, v);
                if (!paths) seen[k] = v;
            } else {
                if (!cJSON_AddItemToObject(m, k.c_str(), v)) { cJSON_Delete(v); cJSON_Delete(m); fail("out of memory"); return nullptr; }
                if (!paths) seen[k] = v;
            }
        }
        if (!paths) jsKeyOrder(m);   // only the full tree is compared with the Save Lab's
        return m;
    }
};

cJSON* MpReader::value(int depth, std::string* key, const MpFilter* f) {
    if (depth > MP_MAX_DEPTH) { fail("MessagePack: nested too deep"); return nullptr; }
    if (!need(1)) return nullptr;
    uint8_t t = b[o++];
    uint64_t c;
    // scalar: node, and its text when it is a map key
    auto ret = [&](cJSON* node, const std::string& asKey) -> cJSON* {
        if (!node) { fail("out of memory"); return nullptr; }
        if (key) *key = asKey;
        return node;
    };
    auto str = [&](uint64_t k) -> cJSON* {
        if (!need((size_t)k)) return nullptr;
        std::string s = cutStr(b + o, (size_t)k);
        o += (size_t)k;
        return ret(cJSON_CreateString(s.c_str()), s);
    };
    if (t <= 0x7f) return ret(cJSON_CreateNumber(t), key ? std::to_string(t) : std::string());
    if (t >= 0xe0) return ret(cJSON_CreateNumber((int)t - 256), key ? std::to_string((int)t - 256) : std::string());
    if (t >= 0x80 && t <= 0x8f) return map(t & 15, depth, key, f);
    if (t >= 0x90 && t <= 0x9f) return array(t & 15, depth, key, f);
    if (t >= 0xa0 && t <= 0xbf) return str(t & 31);
    switch (t) {
        case 0xc0: return ret(cJSON_CreateNull(), "null");
        case 0xc2: return ret(cJSON_CreateFalse(), "false");
        case 0xc3: return ret(cJSON_CreateTrue(), "true");
        case 0xc4: case 0xc5: case 0xc6: {
            if (!be(1 << (t - 0xc4), c) || !need((size_t)c)) return nullptr;
            std::string h = hexUpper(b + o, (size_t)c);
            o += (size_t)c;
            return ret(cJSON_CreateString(h.c_str()), "<bin>");
        }
        case 0xc7: case 0xc8: case 0xc9: {
            uint64_t ty;
            if (!be(1 << (t - 0xc7), c) || !be(1, ty)) return nullptr;
            cJSON* e = ext((int8_t)(uint8_t)ty, (size_t)c);
            return e ? ret(e, "<ext>") : nullptr;
        }
        case 0xca: {
            uint64_t v;
            if (!be(4, v)) return nullptr;
            uint32_t u = (uint32_t)v;
            float fl;
            memcpy(&fl, &u, 4);
            double d = fl;
            return ret(std::isfinite(d) ? cJSON_CreateNumber(Reader::fixed6(d)) : cJSON_CreateNull(), "<float>");
        }
        case 0xcb: {
            uint64_t v;
            if (!be(8, v)) return nullptr;
            double d;
            memcpy(&d, &v, 8);
            return ret(num(d), "<float>");
        }
        case 0xcc: case 0xcd: case 0xce: case 0xcf: {
            if (!be(1 << (t - 0xcc), c)) return nullptr;
            return ret(cJSON_CreateNumber((double)c), key ? std::to_string(c) : std::string());
        }
        case 0xd0: case 0xd1: case 0xd2: case 0xd3: {
            int k = 1 << (t - 0xd0);
            if (!be(k, c)) return nullptr;
            int64_t v = k == 8 ? (int64_t)c : (int64_t)(c << (64 - 8 * k)) >> (64 - 8 * k);
            return ret(cJSON_CreateNumber((double)v), key ? std::to_string(v) : std::string());
        }
        case 0xd4: case 0xd5: case 0xd6: case 0xd7: case 0xd8: {
            uint64_t ty;
            if (!be(1, ty)) return nullptr;
            cJSON* e = ext((int8_t)(uint8_t)ty, (size_t)1 << (t - 0xd4));
            return e ? ret(e, "<ext>") : nullptr;
        }
        case 0xd9: case 0xda: case 0xdb:
            if (!be(1 << (t - 0xd9), c)) return nullptr;
            return str(c);
        case 0xdc: case 0xdd:
            if (!be(t == 0xdc ? 2 : 4, c)) return nullptr;
            return array(c, depth, key, f);
        case 0xde: case 0xdf:
            if (!be(t == 0xde ? 2 : 4, c)) return nullptr;
            return map(c, depth, key, f);
    }
    char m[80];
    snprintf(m, sizeof m, "MessagePack: invalid byte 0x%02X at 0x%zX", t, o - 1);
    fail(m);
    return nullptr;
}

// ---- THEATRHYTHM FINAL BAR LINE
const char* const TH_PLAYSTYLE[] = {"Highscore", "UpdateDateUniversal", "BestPlayRank", "MaxChainCount", "BestClearMark", "CriticalBarZones",
                                    "TotalPlayCount", "TotalClearCount", "TotalFullChainClearCount", "MaxDamage"};
const char* const TH_MYPROFICA[] = {"MyGuid", "ProficaIllustID", "ProficaBaseDesignID", "ProficaBaseColorType", "SummonStoneIndex", "LatestPlayedMusics", "EditedFlag"};
const char* const TH_RIVAL[] = {"CursorSelectedFlag", "LockedFlag", "ObtainUniversalDateTime", "LastPlayedMusic", "_4", "ProficaIllustID", "ProficaBaseDesignID",
                                "ProficaBaseColorType", "MyMoogleID", "SummonStone", "AccountName", "InternalAccountID", "TotalRhythpo", "TotalPlayTime",
                                "TotalAchievement", "GameCompletion", "PlayMusicRanking", "PartySet", "CharacterUseCount", "CollecaCategory",
                                "SeriesCompleteCount", "BestReachedEndlessStage", "ClearMusicNumber", "BestDamageRanking", "TotalMusicPlayCount",
                                "TotalWinCount", "CurrentRate", "LatestPlayedMusics"};

// [Key(n)] array -> object with the game's field names, in place (only when the length matches).
void thLabelIn(cJSON* parent, cJSON* item, const char* const* names, int n) {
    if (!cJSON_IsArray(item) || cJSON_GetArraySize(item) != n) return;
    cJSON* o = cJSON_CreateObject();
    for (int i = 0; i < n; i++) cJSON_AddItemToObject(o, names[i], cJSON_DetachItemFromArray(item, 0));
    moveKey(item, o);
    cJSON_ReplaceItemViaPointer(parent, item, o);
}
void theatrhythmLabels(cJSON* t) {
    cJSON* mi = cJSON_GetObjectItemCaseSensitive(t, "MusicInfo");
    cJSON* mr = cJSON_IsObject(mi) ? cJSON_GetObjectItemCaseSensitive(mi, "MusicRecordDictionary") : nullptr;
    if (cJSON_IsObject(mr)) for (cJSON* m = mr->child; m; m = m->next) {
        cJSON* dr = cJSON_IsObject(m) ? cJSON_GetObjectItemCaseSensitive(m, "DifficultyRecordDictionary") : nullptr;
        if (!cJSON_IsObject(dr)) continue;
        for (cJSON* d = dr->child; d; d = d->next) {
            cJSON* ps = cJSON_IsObject(d) ? cJSON_GetObjectItemCaseSensitive(d, "PlayStyleRecordDictionary") : nullptr;
            if (!cJSON_IsObject(ps)) continue;
            for (cJSON* s = ps->child; s;) { cJSON* next = s->next; thLabelIn(ps, s, TH_PLAYSTYLE, 10); s = next; }
        }
    }
    cJSON* pi = cJSON_GetObjectItemCaseSensitive(t, "ProficaInfo");
    if (cJSON_IsObject(pi)) {
        cJSON* my = cJSON_GetObjectItemCaseSensitive(pi, "MyProfica");
        if (my) thLabelIn(pi, my, TH_MYPROFICA, 7);
        cJSON* rl = cJSON_GetObjectItemCaseSensitive(pi, "RivalProficaList");
        if (cJSON_IsArray(rl)) for (cJSON* r = rl->child; r;) { cJSON* next = r->next; thLabelIn(rl, r, TH_RIVAL, 28); r = next; }
    }
}

// Ciphertext body (after the PS4 length prefix, if any), or nullptr.
const uint8_t* theatrhythmBody(const uint8_t* d, size_t n, size_t& bodyLen, bool& ps4) {
    ps4 = false;
    if (n >= 52 && (n - 4) % 16 == 0 && ((uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24) == n - 4) {
        ps4 = true;
        bodyLen = n - 4;
        return d + 4;
    }
    if (n >= 48 && n % 16 == 0) { bodyLen = n; return d; }
    return nullptr;
}

// Field names of the game's [Key(n)] arrays, by position in the tree (used while reading, pruned mode).
const char* const* theatrhythmLabeler(const std::vector<std::string>& k, uint64_t len) {
    if (len == 10 && k.size() == 7 && k[0] == "MusicInfo" && k[1] == "MusicRecordDictionary" && k[3] == "DifficultyRecordDictionary" &&
        k[5] == "PlayStyleRecordDictionary") return TH_PLAYSTYLE;
    if (len == 7 && k.size() == 2 && k[0] == "ProficaInfo" && k[1] == "MyProfica") return TH_MYPROFICA;
    if (len == 28 && k.size() == 3 && k[0] == "ProficaInfo" && k[1] == "RivalProficaList") return TH_RIVAL;
    return nullptr;
}

bool splitPaths(const std::vector<std::string>* in, MpPaths& out) {
    if (!in) return false;
    for (const std::string& p : *in) {
        std::vector<std::string> a;
        if (!treeSplitPath(p, a) || a.empty()) return false;   // unusable path: build everything (safe)
        out.push_back(a);
    }
    return true;
}

}  // namespace

cJSON* msgpackToJson(const uint8_t* data, size_t size, std::string& error, size_t* used, const std::vector<std::string>* keepPaths) {
    MpReader r(data, size);
    MpPaths paths;
    MpFilter root;
    bool pruned = splitPaths(keepPaths, paths);
    if (pruned && paths.size() <= MP_MAX_PATHS) { r.paths = &paths; r.keys.reserve(MP_MAX_DEPTH + 2); for (size_t p = 0; p < paths.size(); p++) root.at[root.count++] = {(uint16_t)p, 0}; }
    else pruned = false;
    cJSON* t = r.value(0, nullptr, pruned ? &root : nullptr);
    if (!t) { error = r.err.empty() ? "MessagePack: invalid data" : r.err; return nullptr; }
    if (used) *used = r.o;
    return t;
}

bool isTheatrhythm(const uint8_t* data, size_t size) {
    size_t bl;
    bool ps4;
    return theatrhythmBody(data, size, bl, ps4) != nullptr;
}

cJSON* theatrhythmToJson(const uint8_t* data, size_t size, const std::string& password, std::string& error, SaveFormatInfo* info,
                         const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    size_t bl = 0;
    bool ps4 = false;
    const uint8_t* body = theatrhythmBody(data, size, bl, ps4);
    if (!body) { error = "size " + std::to_string(size) + " is not a 32-byte header + AES blocks"; return nullptr; }
    if (password.empty()) { error = "no password"; return nullptr; }
    uint8_t salt[16], iv[16], key[16];
    memcpy(salt, body, 8); memcpy(salt + 8, body + 24, 8);    // q0 || q3
    memcpy(iv, body + 16, 8); memcpy(iv + 8, body + 8, 8);     // q2 || q1
    pbkdf2Sha1(password, salt, 16, 1000, key, 16);
    const uint8_t* ct = body + 32;
    size_t clen = bl - 32;
    uint8_t tail[16];
    aes128CbcDecrypt(key, ct + clen - 32, ct + clen - 16, 16, tail);   // padding check on the last block first
    int pad = tail[15];
    bool padOk = pad >= 1 && pad <= 16;
    for (int i = 16 - pad; padOk && i < 16; i++) if (tail[i] != pad) padOk = false;
    if (!padOk) { error = "wrong password or not a THEATRHYTHM save (bad padding)"; return nullptr; }
    uint8_t* pt = (uint8_t*)malloc(clen);
    if (!pt) { error = "out of memory"; return nullptr; }
    aes128CbcDecrypt(key, iv, ct, clen, pt);
    size_t maxOut = 64u << 20;
    if (memoryBudget) maxOut = std::min(maxOut, memoryBudget > clen ? (memoryBudget - clen) / 4 : 0);   // room left for the tree (x3)
    Inflater inf(pt, clen - (size_t)pad, maxOut, std::min(maxOut, clen * 80));   // ~x75 on real saves: one allocation
    bool inflated = inf.run();
    free(pt);
    if (!inflated) {
        error = inf.err == "DEFLATE: output too large" && memoryBudget ? "not enough memory (" + std::to_string(memoryBudget >> 10) + " KB free)"
                                                                          : "wrong password or damaged file (" + inf.err + ")";
        return nullptr;
    }
    if (memoryBudget && inf.on * 4 + 65536 > memoryBudget) {   // decoded MessagePack + its pruned tree (measured x2.4 + malloc overhead)
        error = "not enough memory (needs ~" + std::to_string((inf.on * 4 + 65536) >> 10) + " KB, " + std::to_string(memoryBudget >> 10) + " KB free)";
        return nullptr;
    }
    MpReader r(inf.ob, inf.on);
    MpPaths paths;
    MpFilter root;
    if (splitPaths(keepPaths, paths) && paths.size() <= MP_MAX_PATHS) {   // else: whole tree (always right, just bigger)
        r.paths = &paths;
        r.labeler = theatrhythmLabeler;
        r.keys.reserve(MP_MAX_DEPTH + 2);
        for (size_t p = 0; p < paths.size(); p++) root.at[root.count++] = {(uint16_t)p, 0};
    }
    cJSON* t = r.value(0, nullptr, r.paths ? &root : nullptr);
    if (!t) { error = r.err.empty() ? "MessagePack: invalid data" : r.err; return nullptr; }
    if (!cJSON_IsObject(t)) { cJSON_Delete(t); error = "MessagePack root is not a map"; return nullptr; }
    theatrhythmLabels(t);
    if (info) {
        cJSON* v = cJSON_GetObjectItemCaseSensitive(t, "Version");
        info->summary = std::string("THEATRHYTHM save (") + (ps4 ? "PS4" : "Switch") + ", MessagePack " + std::to_string(inf.on / 1024) +
                        " KB" + (cJSON_IsString(v) ? std::string(", v") + v->valuestring : std::string()) + (r.paths ? ", rule values only" : "") + ")";
    }
    return t;
}

bool TheatrhythmDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = theatrhythmToJson(data.data(), data.size(), password, error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    std::vector<uint8_t>().swap(data);
    if (!t) return false;
    adopt(t, false);
    return true;
}

// The password is a string literal of the game's global-metadata.dat (IL2CPP, version 24+ header: magic
// 0xFAB11BAF, then stringLiteralOffset / stringLiteralSize / stringLiteralDataOffset). Its index changes with
// game updates, so every literal is tried, nearest to the known indexes first (instant on known versions).
bool theatrhythmFindPasswordIn(const ByteReader& rd, uint64_t metaSize, const uint8_t* save, size_t saveSize, std::string& password, int* index) {
    if (metaSize < 32) return false;
    uint8_t hdr[32];
    if (!rd(0, hdr, 32)) return false;
    auto h32 = [&](size_t o) { uint32_t v; memcpy(&v, hdr + o, 4); return v; };
    if (h32(0) != 0xFAB11BAFu) return false;
    uint32_t lo = h32(8), lsz = h32(12), dO = h32(16), dsz = h32(20);
    if ((uint64_t)lo + lsz > metaSize || (uint64_t)dO + dsz > metaSize) return false;
    if (lsz > (64u << 20)) return false;   // 8 bytes per literal: millions of literals is not a metadata file
    size_t bl = 0;
    bool ps4 = false;
    const uint8_t* body = theatrhythmBody(save, saveSize, bl, ps4);
    if (!body) return false;
    std::vector<uint8_t> table(lsz);
    if (lsz && !rd(lo, table.data(), lsz)) return false;
    auto t32 = [&](size_t o) { uint32_t v; memcpy(&v, table.data() + o, 4); return v; };
    uint8_t salt[16], key[16], tail[16];
    memcpy(salt, body, 8);
    memcpy(salt + 8, body + 24, 8);
    const uint8_t* ct = body + 32;
    size_t clen = bl - 32;
    int n = (int)(lsz / 8);
    const int hints[] = {12425, 13610};   // Switch build of 2023+ / version 1.00 (rcostanza's converter)
    std::vector<std::pair<int, int>> order;   // (distance to the nearest hint, index)
    order.reserve((size_t)n);
    for (int i = 0; i < n; i++) {
        int d = 1 << 30;
        for (int h : hints) d = std::min(d, std::abs(i - h));
        order.push_back({d, i});
    }
    std::sort(order.begin(), order.end());
    std::set<std::string> tried;
    char sbuf[128];
    for (auto& o : order) {
        uint32_t len = t32(8u * (uint32_t)o.second), di = t32(8u * (uint32_t)o.second + 4);
        if (len < 4 || len > 128 || (uint64_t)di + len > dsz) continue;
        if (!rd((uint64_t)dO + di, sbuf, len)) continue;
        std::string pw(sbuf, len);
        if (!tried.insert(pw).second) continue;
        pbkdf2Sha1(pw, salt, 16, 1000, key, 16);
        aes128CbcDecrypt(key, ct + clen - 32, ct + clen - 16, 16, tail);
        int pad = tail[15];
        bool ok = pad >= 1 && pad <= 16;
        for (int i = 16 - pad; ok && i < 16; i++) if (tail[i] != pad) ok = false;
        if (!ok) continue;
        std::string err;
        cJSON* t = theatrhythmToJson(save, saveSize, pw, err);   // confirm: the whole file decodes
        if (!t) continue;
        cJSON_Delete(t);
        password = pw;
        if (index) *index = o.second;
        return true;
    }
    return false;
}

namespace savefmt {
ByteReader memoryReader(const uint8_t* d, size_t n) {
    return [d, n](uint64_t off, void* buf, size_t len) {
        if (off > n || len > n - off) return false;
        memcpy(buf, d + off, len);
        return true;
    };
}
}  // namespace savefmt


bool theatrhythmFindPassword(const uint8_t* meta, size_t metaSize, const uint8_t* save, size_t saveSize, std::string& password, int* index) {
    return theatrhythmFindPasswordIn(memoryReader(meta, metaSize), metaSize, save, saveSize, password, index);
}
