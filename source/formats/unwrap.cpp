// TrophyNX save readers: gzip / zlib / raw deflate layers ("unwrap").
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== generic layers + Lua tables (Balatro .jkr)
// Mirror of unwrapLayers / parseLua in tools/savelab/formats.js (same tree, see include/save_formats.h).
namespace {
size_t gzipHeaderLen(const uint8_t* d, size_t n) {   // 0 = not a gzip header
    if (n < 18 || d[0] != 0x1F || d[1] != 0x8B || d[2] != 8) return 0;
    uint8_t fl = d[3];
    size_t p = 10;
    if (fl & 4) { if (p + 2 > n) return 0; p += 2 + (d[p] | d[p + 1] << 8); }
    if (fl & 8) { while (p < n && d[p]) p++; p++; }
    if (fl & 16) { while (p < n && d[p]) p++; p++; }
    if (fl & 2) p += 2;
    return p < n ? p : 0;
}
bool zlibHeader(const uint8_t* d, size_t n) { return n > 6 && (d[0] & 0x0F) == 8 && (d[0] >> 4) <= 7 && ((d[0] << 8) | d[1]) % 31 == 0 && !(d[1] & 0x20); }
}  // namespace

bool unwrapLayers(const std::vector<std::string>& steps, std::vector<uint8_t>& buf, std::string& error) {
    for (const std::string& st : steps) {
        const int rounds = st == "auto" ? 4 : 1;
        for (int r = 0; r < rounds; r++) {
            size_t skip = 0;
            if (st == "gzip") { skip = gzipHeaderLen(buf.data(), buf.size()); if (!skip) { error = "not gzip data"; return false; } }
            else if (st == "zlib") { if (!zlibHeader(buf.data(), buf.size())) { error = "not zlib data"; return false; } skip = 2; }
            else if (st == "deflate") skip = 0;
            else if (st == "auto") {
                if ((skip = gzipHeaderLen(buf.data(), buf.size())) == 0) { if (zlibHeader(buf.data(), buf.size())) skip = 2; else break; }
            } else { error = "unknown unwrap step '" + st + "'"; return false; }
            std::vector<uint8_t> out;
            std::string e;
            if (!inflateRaw(buf.data() + skip, buf.size() - skip, out, 64u << 20, &e)) { error = st + ": " + e; return false; }
            buf.swap(out);
        }
    }
    return true;
}
