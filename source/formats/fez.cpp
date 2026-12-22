// TrophyNX save readers: FEZ (Switch) SaveSlot<n>.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== FEZ (SaveSlot<n>)
// Mirror of parseFez in tools/savelab/formats.js (same tree, see include/save_formats.h). The fields come in the
// order of the game's own writer, up to the achievements; what follows them isn't read.
namespace {
const uint32_t FEZ_MAX_ITEMS = 4096;

std::string fezStr(Reader& r) {   // 7-bit encoded length, UTF-8
    uint32_t n = 0;
    for (int k = 0; k < 5; k++) {
        uint8_t c = r.u8();
        n |= (uint32_t)(c & 0x7F) << (7 * k);
        if (!(c & 0x80)) break;
        if (k == 4) r.fail("bad string length");
    }
    if (n > 4096) r.fail("string too long");
    if (!r.need(n)) return std::string();
    std::string s((const char*)r.b + r.o, n);
    r.o += n;
    return s;
}

void fezBool(Reader& r) {
    if (r.u8() > 1) r.fail("not a yes/no value");
}

uint32_t fezCount(Reader& r) {
    uint32_t n = r.u32();
    if (n > FEZ_MAX_ITEMS) { r.fail("list too long"); return 0; }
    return r.bad ? 0 : n;
}

struct FezSave {
    std::string level;
    int32_t cubes = 0, antiCubes = 0;
    uint32_t artifacts = 0;
    std::vector<std::string> achievements;
    bool named = false;   // written by a started game: a creation time and a level
};

bool fezRead(const uint8_t* data, size_t size, FezSave& s, std::string& error) {
    Reader r(data, size);
    r.skip(8);   // time of the save
    int64_t version = r.get<int64_t>();
    if (!r.bad && version != 6) version = r.get<int64_t>();   // real saves have 8 more bytes here (a time in 100 ns ticks)
    if (version != 6) { error = r.bad ? r.err : "not a FEZ save (SaveSlot<n>, version 6)"; return false; }
    int64_t created = r.get<int64_t>();
    for (int k = 0; k < 6; k++) fezBool(r);
    for (uint32_t k = fezCount(r); k-- && !r.bad;) { fezStr(r); fezBool(r); }   // tutorials seen
    s.level = fezStr(r);
    r.skip(4 + 12 + 8);   // view, position, time of day
    for (uint32_t k = fezCount(r); k-- && !r.bad;) fezStr(r);
    r.skip(4);
    s.cubes = r.i32();
    s.antiCubes = r.i32();
    r.skip(12);
    for (uint32_t k = fezCount(r); k-- && !r.bad;) fezStr(r);
    s.artifacts = fezCount(r);
    r.skip((size_t)s.artifacts * 4);
    for (uint32_t k = fezCount(r); k-- && !r.bad;) s.achievements.push_back(fezStr(r));
    if (r.bad) { error = r.err; return false; }
    s.named = created != 0 && !s.level.empty();
    for (char c : s.level) if ((uint8_t)c < 32) s.named = false;
    return true;
}
}  // namespace

bool isFez(const uint8_t* d, size_t n) {
    FezSave s;
    std::string err;
    return n > 16 && fezRead(d, n, s, err) && s.named;
}

cJSON* fezToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info) {
    FezSave s;
    if (!fezRead(data, size, s, error)) return nullptr;
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "level", s.level.c_str());
    cJSON_AddNumberToObject(root, "cubes", s.cubes);
    cJSON_AddNumberToObject(root, "anti_cubes", s.antiCubes);
    cJSON_AddNumberToObject(root, "artifacts", s.artifacts);
    cJSON* list = cJSON_AddArrayToObject(root, "achievements");
    for (const std::string& a : s.achievements) cJSON_AddItemToArray(list, cJSON_CreateString(a.c_str()));
    if (info) info->summary = "FEZ save, " + std::to_string(s.achievements.size()) + " achievement(s), " + std::to_string(s.cubes) + " cube(s)";
    return root;
}

bool FezDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = fezToJson(data.data(), data.size(), error, &info);
    if (!t) return false;
    adopt(t, false);
    return true;
}
