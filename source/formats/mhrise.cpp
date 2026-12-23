// TrophyNX save readers: Monster Hunter Rise (Switch) data00<n>Slot.bin.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "inflate.h"

using namespace savefmt;

// ================================================================== Monster Hunter Rise (data00<n>Slot.bin)
// Mirror of parseMhrise in tools/savelab/formats.js (same tree, see include/save_formats.h). An RE Engine save:
// "DSSS", u32 version (2), u32 flags (8 = raw DEFLATE), then the fields at 0x10, or, compressed, a longer header
// (compressed size at 0x1C, unpacked size at 0x20) and the data at 0x28. Fields are named by the MurmurHash3 of their name (seed -1); the
// awards are the first ones of the hunter's record, ~50 KB into 2 to 7 MB, so only the start is read and inflated.
namespace {
const size_t MHR_MAX = 2u << 20;      // unpacked bytes looked at, at most (seen: awards within the first 50 KB)
const uint32_t MHR_AWARDS = 100;      // 64 bits in the first versions of the game, 128 since Sunbreak
const uint32_t MHR_AWARD_FLAG = 0xAA933608, MHR_FLAG = 0x6829AAB6;   // "AwardFlag", its "_Flag"

struct MhrBuf {   // malloc: running out of memory (live module heap) is an error, never an abort
    uint8_t* p;
    explicit MhrBuf(size_t n) : p((uint8_t*)malloc(n ? n : 1)) {}
    ~MhrBuf() { free(p); }
    MhrBuf(const MhrBuf&) = delete;
    MhrBuf& operator=(const MhrBuf&) = delete;
};

uint32_t mhrU32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// AwardFlag: an object (0x11) of 1 field, its class, then _Flag: an array (-1) of u32 (type 8, 4 bytes): count, 0, values.
bool mhrFind(const uint8_t* d, size_t n, std::vector<int>& awards) {
    for (size_t o = 0; o + 36 <= n; o++) {
        if (d[o] != 0x08 || mhrU32(d + o) != MHR_AWARD_FLAG) continue;
        if (mhrU32(d + o + 4) != 0x11 || mhrU32(d + o + 8) != 1 || mhrU32(d + o + 16) != MHR_FLAG ||
            mhrU32(d + o + 20) != 0xFFFFFFFF || mhrU32(d + o + 24) != 8 || mhrU32(d + o + 28) != 4) continue;
        uint32_t count = mhrU32(d + o + 32);
        if (count < 1 || count > 8 || o + 40 + count * 4 > n || mhrU32(d + o + 36) != 0) continue;
        for (uint32_t i = 0; i < MHR_AWARDS; i++)
            awards.push_back(i < count * 32 ? (int)(mhrU32(d + o + 40 + i / 32 * 4) >> (i % 32) & 1) : 0);
        return true;
    }
    return false;
}

bool mhrRead(const ReadAtFn& read, uint64_t size, size_t memoryBudget, std::vector<int>& awards, std::string& error) {
    uint8_t h[0x28] = {0};
    if (size < sizeof h) { error = "not a Monster Hunter Rise save (too short)"; return false; }
    if (!read(0, h, sizeof h)) { error = "read error"; return false; }
    if (memcmp(h, "DSSS", 4) != 0 || mhrU32(h + 4) != 2) { error = "not a Monster Hunter Rise save (no DSSS header)"; return false; }
    const uint32_t flags = mhrU32(h + 8);
    if (flags != 0 && flags != 8) { error = "RE Engine save packed in an unknown way (flags " + std::to_string(flags) + ")"; return false; }
    const bool packed = flags == 8;
    const uint64_t at = packed ? 0x28 : 0x10;
    uint64_t len = size - at;
    if (packed) {
        if (mhrU32(h + 0x1C) > len) { error = "the save is cut short"; return false; }
        len = mhrU32(h + 0x1C);
    }
    for (size_t want = 128 * 1024; want <= MHR_MAX; want *= 4) {
        const size_t in = (size_t)std::min<uint64_t>(len, packed ? want / 4 : want);
        const bool last = want * 4 > MHR_MAX;
        const size_t in2 = last ? (size_t)std::min<uint64_t>(len, MHR_MAX) : in;   // last try: as much as allowed
        if (memoryBudget && in2 + (packed ? want : 0) + 16384 > memoryBudget) {
            error = "not enough memory (needs ~" + std::to_string((in2 + (packed ? want : 0) + 16384) >> 10) + " KB)";
            return false;
        }
        MhrBuf buf(in2);
        if (!buf.p) { error = "not enough memory"; return false; }
        if (!read(at, buf.p, in2)) { error = "read error"; return false; }
        bool whole = in2 == len;
        if (!packed) {
            if (mhrFind(buf.p, in2, awards)) return true;
        } else {
            Inflater inf(buf.p, in2, want, want);
            if (!inf.ob) { error = "not enough memory"; return false; }
            if (!inf.run()) {
                if (inf.err == "DEFLATE: output too large") whole = false;
                else if (inf.err != "DEFLATE: unexpected end" || whole) { error = inf.err; return false; }
            }
            if (mhrFind(inf.ob, inf.on, awards)) return true;
        }
        if (whole) break;
    }
    error = "no hunter's awards in this file (not a Monster Hunter Rise data00<n>Slot.bin?)";
    return false;
}

ReadAtFn mhrMemory(const uint8_t* data, size_t size) {
    return [data, size](uint64_t off, void* buf, size_t n) {
        if (off > size || n > size - off) return false;
        memcpy(buf, data + off, n);
        return true;
    };
}
}  // namespace

bool isMhrise(const uint8_t* d, size_t n) {
    std::vector<int> awards;
    std::string err;
    return n > 0x28 && memcmp(d, "DSSS", 4) == 0 && mhrRead(mhrMemory(d, n), n, 0, awards, err);
}

cJSON* mhriseToJsonStream(const ReadAtFn& read, uint64_t size, size_t memoryBudget, std::string& error, SaveFormatInfo* info) {
    std::vector<int> awards;
    if (!mhrRead(read, size, memoryBudget, awards, error)) return nullptr;
    cJSON* root = cJSON_CreateObject();
    cJSON* list = cJSON_AddArrayToObject(root, "awards");
    int earned = 0;
    for (int a : awards) { cJSON_AddItemToArray(list, cJSON_CreateNumber(a)); earned += a; }
    if (info) info->summary = "Monster Hunter Rise save, " + std::to_string(earned) + " award(s)";
    return root;
}

cJSON* mhriseToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info) {
    return mhriseToJsonStream(mhrMemory(data, size), size, 0, error, info);
}

bool MhriseDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = mhriseToJson(data.data(), data.size(), error, &info);
    if (!t) return false;
    adopt(t, false);
    return true;
}

bool MhriseDoc::parseStream(const ReadAtFn& read, uint64_t size, size_t memoryBudget) {
    cJSON* t = mhriseToJsonStream(read, size, memoryBudget, error, &info);
    if (!t) return false;
    adopt(t, false);
    return true;
}
