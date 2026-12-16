// TrophyNX save readers: The Drifter Save<n>.sav.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== The Drifter (Save<n>.sav)
// Mirror of parseDrifter in tools/savelab/formats.js (same tree, see include/save_formats.h).
namespace {
const uint8_t kNrbfHeader[17] = {0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 0, 0, 0, 0};

// Offset of the gzip block (right after the MessageEnd byte 0x0B of the last stream), or 0.
size_t drifterGzipAt(const uint8_t* d, size_t n) {
    for (size_t i = 1; i + 4 <= n; i++)
        if (d[i] == 0x0B && d[i + 1] == 0x1F && d[i + 2] == 0x8B && d[i + 3] == 8) return i + 1;
    return 0;
}

// Start of every .NET stream header in `d`.
void drifterStreams(const uint8_t* d, size_t n, std::vector<size_t>& starts) {
    for (size_t i = 0; i + 17 <= n; i++)
        if (d[i] == 0 && memcmp(d + i, kNrbfHeader, 17) == 0) starts.push_back(i);
}
}  // namespace

bool isDrifter(const uint8_t* d, size_t n) {
    return n > 64 && memcmp(d, kNrbfHeader, 17) == 0 && drifterGzipAt(d, n) != 0;
}

cJSON* drifterToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info,
                     const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    if (!isDrifter(data, size)) { error = "not a The Drifter save (Save<n>.sav)"; return nullptr; }
    size_t p = drifterGzipAt(data, size) + 10;   // plain gzip header (flags 0), then raw DEFLATE
    uint8_t fl = data[p - 7];
    if (fl != 0) { error = "unexpected gzip header flags"; return nullptr; }
    std::vector<uint8_t> raw;
    if (!inflateRaw(data + p, size - p, raw, 32u << 20, &error)) return nullptr;
    std::vector<size_t> starts;
    drifterStreams(raw.data(), raw.size(), starts);
    // pruned: the paths below "Global" (the one object that is kept), for the .NET reader
    std::vector<std::string> sub;
    bool prune = false;
    if (keepPaths && !keepPaths->empty()) {
        prune = true;
        for (const std::string& kp : *keepPaths) {
            if (kp == "Global") { prune = false; break; }   // the whole object
            if (kp.compare(0, 7, "Global/") == 0) sub.push_back(kp.substr(7));
            else if (kp.compare(0, 7, "Global[") == 0) { prune = false; break; }
        }
        if (prune && sub.empty()) sub.push_back("_nothing_");   // no path reaches into Global
    }
    cJSON* root = cJSON_CreateObject();
    int objects = 0;
    for (size_t k = 0; k + 2 < starts.size(); k++) {
        size_t e = starts[k + 1];
        if (e - starts[k] > 256) continue;   // a key is a short String stream
        std::string err;
        cJSON* key = nrbfToJson(raw.data() + starts[k], e - starts[k], err);
        const cJSON* v = key ? cJSON_GetObjectItemCaseSensitive(key, "value") : nullptr;
        bool isGlobal = cJSON_IsString(v) && strcmp(v->valuestring, "Global") == 0;
        if (key) cJSON_Delete(key);
        if (!isGlobal) continue;
        size_t oe = k + 3 < starts.size() ? starts[k + 3] : raw.size();   // the byte[] stream is k+1, the object k+2
        size_t budget = memoryBudget && memoryBudget > raw.size() ? memoryBudget - raw.size() : memoryBudget;   // the inflated text is held too
        cJSON* obj = nrbfToJson(raw.data() + starts[k + 2], oe - starts[k + 2], err, nullptr, prune ? &sub : nullptr, prune ? budget : 0);
        if (!obj && err == "not enough memory") { cJSON_Delete(root); error = err; return nullptr; }
        if (obj) { cJSON_AddItemToObject(root, "Global", obj); objects++; }
        break;
    }
    if (!objects) { cJSON_Delete(root); error = "no Global object in the save"; return nullptr; }
    if (info) {
        const cJSON* g = cJSON_GetObjectItemCaseSensitive(root, "Global");
        const cJSON* ch = g ? cJSON_GetObjectItemCaseSensitive(g, "m_chapter") : nullptr;
        info->summary = std::string("The Drifter save, chapter ") + (cJSON_IsNumber(ch) ? std::to_string((int)ch->valuedouble) : "?");
    }
    return root;
}

bool DrifterDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = drifterToJson(data.data(), data.size(), error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    if (!t) return false;
    adopt(t, false);
    return true;
}
