// TrophyNX save readers: "decode_strings" (a text value that is itself a save).
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== "decode_strings"
// A text value that is itself a save: JSON text ({...} / [...]: Overcooked's m_JSON) or base64 of a .NET
// BinaryFormatter stream ("AAEAAAD/////...": Unity PlayerPrefs, Reigns). nullptr: leave the string as it is.
cJSON* decodeTreeString(const char* s) {
    if (!s) return nullptr;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (*s == '{' || *s == '[') {
        cJSON* t = cJSON_Parse(s);
        if (t && (cJSON_IsObject(t) || cJSON_IsArray(t))) return t;
        if (t) cJSON_Delete(t);
        return nullptr;
    }
    if (strncmp(s, "AAEAAAD/////", 12) != 0) return nullptr;
    std::vector<uint8_t> bin;
    uint32_t acc = 0;
    int bits = 0;
    for (const char* p = s; *p; p++) {
        if (*p == '\r' || *p == '\n') continue;
        int v = lzB64(*p);
        if (v < 0) return nullptr;
        if (v == 64) break;
        acc = acc << 6 | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; bin.push_back((uint8_t)(acc >> bits)); }
    }
    std::string err;
    return nrbfToJson(bin.data(), bin.size(), err);
}

namespace {
struct RegisterStringDecoder { RegisterStringDecoder() { JsonDoc::setStringDecoder(decodeTreeString); } } g_registerStringDecoder;
}
