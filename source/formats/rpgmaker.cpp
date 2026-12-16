// TrophyNX save readers: RPG Maker MV / MZ saves.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== RPG Maker MV / MZ (fileN.rpgsave / fileN.rmmzsave)
// Mirror of parseRpgMaker in tools/savelab/formats.js. MV: LZString.compressToBase64(JsonEx.stringify(contents)).
// MZ: zlib (pako level 1) of the same JSON, the binary string often written back as UTF-8. Plain JSON is accepted too.
// JsonEx markers are removed: {"@a": [...]} -> the list, "@" (class) and "@c" (object id) keys dropped,
// {"@r": n} (circular reference) -> null. Tree: the save contents (system, switches, variables, actors, party...)
// plus "_header": {encoding: "lzstring"|"zlib"|"json"} (MV writes LZString, MZ and some MV ports zlib).
namespace {

}  // namespace
namespace savefmt {
int lzB64(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    if (c == '=') return 64;
    return -1;
}
}  // namespace savefmt
namespace {

// LZString.decompressFromBase64 -> UTF-16 code units. Dictionary entries are slices of the output (or one literal).
bool lzStringDecompressB64(const char* in, size_t len, std::u16string& out, size_t maxOut) {
    out.clear();
    if (!len) return false;
    struct Ent { uint32_t off, len; char16_t ch; bool lit; };
    std::vector<Ent> dict;
    dict.reserve(4096);
    for (int i = 0; i < 3; i++) dict.push_back({0, 0, (char16_t)i, true});
    uint32_t val = (uint32_t)std::max(0, lzB64(in[0])), position = 32;
    size_t index = 1;
    auto readBits = [&](int n) -> uint32_t {
        uint32_t bits = 0;
        for (int i = 0; i < n; i++) {
            uint32_t resb = val & position;
            position >>= 1;
            if (!position) {
                position = 32;
                val = index < len ? (uint32_t)std::max(0, lzB64(in[index])) : 0;
                index++;
            }
            bits |= (resb ? 1u : 0u) << i;
        }
        return bits;
    };
    uint32_t enlargeIn = 4, numBits = 3;
    uint32_t first = readBits(2);
    char16_t c0;
    if (first == 0) c0 = (char16_t)readBits(8);
    else if (first == 1) c0 = (char16_t)readBits(16);
    else return false;
    dict.push_back({0, 1, c0, false});
    out.push_back(c0);
    uint32_t wOff = 0, wLen = 1;
    for (;;) {
        if (index > len) return false;
        uint32_t c = readBits((int)numBits);
        if (c == 0 || c == 1) {
            dict.push_back({0, 0, (char16_t)readBits(c == 0 ? 8 : 16), true});
            c = (uint32_t)dict.size() - 1;
            enlargeIn--;
        } else if (c == 2) return true;
        if (!enlargeIn) { enlargeIn = 1u << numBits; numBits++; if (numBits > 31) return false; }
        uint32_t eOff = (uint32_t)out.size(), eLen;
        if (c < dict.size()) {
            const Ent e = dict[c];
            if (e.lit) { out.push_back(e.ch); eLen = 1; }
            else { for (uint32_t k = 0; k < e.len; k++) out.push_back(out[e.off + k]); eLen = e.len; }
        } else if (c == dict.size()) {
            for (uint32_t k = 0; k < wLen; k++) out.push_back(out[wOff + k]);
            out.push_back(out[wOff]);
            eLen = wLen + 1;
        } else return false;
        if (out.size() > maxOut) return false;
        // w + entry[0]: w is just before the entry in the output, so it is the slice wOff .. wLen + 1
        dict.push_back({wOff, wLen + 1, 0, false});
        enlargeIn--;
        wOff = eOff;
        wLen = eLen;
        if (!enlargeIn) { enlargeIn = 1u << numBits; numBits++; if (numBits > 31) return false; }
    }
}

void utf16ToUtf8(const std::u16string& s, std::string& o) {
    o.clear();
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        uint32_t cp = s[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        } else if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | cp >> 6); o += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | cp >> 12); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
        else { o += (char)(0xF0 | cp >> 18); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    }
}

// The MZ zip string written as UTF-8: every code point <= 0xFF becomes one byte again. false if it is not that.
bool utf8Latin1(const uint8_t* d, size_t n, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(n);
    bool multi = false;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = d[i];
        if (c < 0x80) out.push_back(c);
        else if ((c == 0xC2 || c == 0xC3) && i + 1 < n && (d[i + 1] & 0xC0) == 0x80) { out.push_back((uint8_t)((c & 3) << 6 | (d[i + 1] & 63))); i++; multi = true; }
        else return false;
    }
    return multi;
}

bool zlibInflate(const uint8_t* d, size_t n, std::vector<uint8_t>& out) {
    if (n < 6 || (d[0] & 0x0F) != 8 || ((d[0] << 8) | d[1]) % 31 != 0 || (d[1] & 0x20)) return false;
    return inflateRaw(d + 2, n - 2, out, 64u << 20);
}

const char* const RM_KEYS[] = {"system", "screen", "timer", "switches", "variables", "selfSwitches", "actors", "party", "map", "player"};

cJSON* jsonExClean(cJSON* n, int depth) {
    if (depth > 256) { cJSON_Delete(n); return cJSON_CreateNull(); }
    if (cJSON_IsObject(n)) {
        if (cJSON_GetObjectItemCaseSensitive(n, "@r")) { cJSON_Delete(n); return cJSON_CreateNull(); }
        cJSON* a = cJSON_GetObjectItemCaseSensitive(n, "@a");
        if (a) {
            cJSON* arr = cJSON_DetachItemViaPointer(n, a);
            cJSON_Delete(n);
            return jsonExClean(arr, depth + 1);
        }
        cJSON_DeleteItemFromObjectCaseSensitive(n, "@");
        cJSON_DeleteItemFromObjectCaseSensitive(n, "@c");
    }
    if (!cJSON_IsObject(n) && !cJSON_IsArray(n)) return n;
    bool obj = cJSON_IsObject(n);
    std::vector<cJSON*> kids;
    while (n->child) kids.push_back(cJSON_DetachItemViaPointer(n, n->child));
    for (cJSON* k : kids) {
        std::string name = k->string ? k->string : "";
        cJSON* r = (cJSON_IsObject(k) || cJSON_IsArray(k)) ? jsonExClean(k, depth + 1) : k;
        if (obj) cJSON_AddItemToObject(n, name.c_str(), r);
        else {
            if (r->string && !(r->type & cJSON_StringIsConst)) cJSON_free(r->string);
            r->string = nullptr;
            cJSON_AddItemToArray(n, r);
        }
    }
    return n;
}

}  // namespace

static bool rpgMakerDecode(const uint8_t* data, size_t size, std::string& json, std::string& encoding) {
    size_t s = 0, e = size;
    if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) s = 3;
    while (s < e && (data[s] == ' ' || data[s] == '\r' || data[s] == '\n' || data[s] == '\t')) s++;
    while (e > s && (data[e - 1] == 0 || data[e - 1] == ' ' || data[e - 1] == '\r' || data[e - 1] == '\n' || data[e - 1] == '\t')) e--;
    if (e - s < 4) return false;
    if (data[s] == '{' || data[s] == '[') { json.assign((const char*)data + s, e - s); encoding = "json"; return true; }
    std::vector<uint8_t> out;
    if (zlibInflate(data, size, out)) { json.assign(out.begin(), out.end()); encoding = "zlib"; return true; }
    std::vector<uint8_t> bytes;
    if (data[0] == 0x78 && utf8Latin1(data, size, bytes) && zlibInflate(bytes.data(), bytes.size(), out)) {
        json.assign(out.begin(), out.end()); encoding = "zlib"; return true;
    }
    for (size_t i = s; i < e; i++) if (lzB64((char)data[i]) < 0) return false;
    if (e - s < 8) return false;
    std::u16string u;
    if (!lzStringDecompressB64((const char*)data + s, e - s, u, 64u << 20)) return false;
    utf16ToUtf8(u, json);
    encoding = "lzstring";
    return true;
}

bool isRpgMaker(const uint8_t* data, size_t size) {
    std::string json, enc;
    if (!rpgMakerDecode(data, size, json, enc)) return false;
    size_t i = 0;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\r' || json[i] == '\n' || json[i] == '\t')) i++;
    if (i >= json.size() || (json[i] != '{' && json[i] != '[')) return false;
    if (enc != "json") return true;   // LZString / zlib text that decodes to JSON: RPG Maker
    // plain JSON: only with RPG Maker's save keys or JsonEx markers
    if (json.find("\"@c\"") != std::string::npos || json.find("\"@a\"") != std::string::npos) return true;
    int n = 0;
    for (const char* k : RM_KEYS) if (json.find(std::string("\"") + k + "\"") != std::string::npos) n++;
    return n >= 4;
}

cJSON* rpgMakerToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info) {
    std::string json, enc;
    if (!rpgMakerDecode(data, size, json, enc)) { error = "not an RPG Maker MV/MZ save (LZString base64, zlib or JSON)"; return nullptr; }
    cJSON* t = cJSON_ParseWithLength(json.c_str(), json.size());
    if (!t || (!cJSON_IsObject(t) && !cJSON_IsArray(t))) { if (t) cJSON_Delete(t); error = "decoded text is not JSON"; return nullptr; }
    t = jsonExClean(t, 0);
    if (cJSON_IsObject(t)) {
        cJSON* h = cJSON_CreateObject();
        cJSON_AddStringToObject(h, "encoding", enc.c_str());
        cJSON_AddItemToObject(t, "_header", h);
    }
    if (info) info->summary = "RPG Maker MV/MZ save (" + enc + ", " + std::to_string(json.size()) + " bytes of JSON)";
    return t;
}

bool RpgMakerDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = rpgMakerToJson(data.data(), data.size(), error, &info);
    if (!t) return false;
    adopt(t, false);
    return true;
}
